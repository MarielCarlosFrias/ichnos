#include "lab.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <unordered_map>

namespace ichnos::trace::detail {

namespace {

constexpr double kXn = 95.047;
constexpr double kYn = 100.000;
constexpr double kZn = 108.883;

[[nodiscard]] double pivot_rgb(double v) noexcept {
    return (v <= 0.04045) ? (v / 12.92) : std::pow((v + 0.055) / 1.055, 2.4);
}

[[nodiscard]] double pivot_xyz(double t) noexcept {
    return (t > 0.008856) ? std::cbrt(t) : (7.787 * t + 16.0 / 116.0);
}

[[nodiscard]] double pivot_xyz_inv(double t) noexcept {
    const double t3 = t * t * t;
    return (t3 > 0.008856) ? t3 : ((t - 16.0 / 116.0) / 7.787);
}

struct ClusterSeed {
    Lab lab{};
    std::uint64_t pixels{0};
};

struct Rgba {
    std::uint8_t r{0};
    std::uint8_t g{0};
    std::uint8_t b{0};
    std::uint8_t a{0};
};

}  // namespace

Lab rgb_to_lab(core::Color rgb) noexcept {
    const double r = pivot_rgb(static_cast<double>(rgb.r) / 255.0);
    const double g = pivot_rgb(static_cast<double>(rgb.g) / 255.0);
    const double b = pivot_rgb(static_cast<double>(rgb.b) / 255.0);
    const double x = (r * 0.4124564 + g * 0.3575761 + b * 0.1804375) * 100.0;
    const double y = (r * 0.2126729 + g * 0.7151522 + b * 0.0721750) * 100.0;
    const double z = (r * 0.0193339 + g * 0.1191920 + b * 0.9503041) * 100.0;
    const double fx = pivot_xyz(x / kXn);
    const double fy = pivot_xyz(y / kYn);
    const double fz = pivot_xyz(z / kZn);
    return {116.0 * fy - 16.0, 500.0 * (fx - fy), 200.0 * (fy - fz)};
}

core::Color lab_to_rgb(Lab lab) noexcept {
    const double fy = (lab.L + 16.0) / 116.0;
    const double fx = fy + lab.a / 500.0;
    const double fz = fy - lab.b / 200.0;
    const double x = pivot_xyz_inv(fx) * kXn;
    const double y = pivot_xyz_inv(fy) * kYn;
    const double z = pivot_xyz_inv(fz) * kZn;
    const double rx = (x * 3.2404542 + y * -1.5371385 + z * -0.4985314) / 100.0;
    const double gy = (x * -0.9692660 + y * 1.8760108 + z * 0.0415560) / 100.0;
    const double bz = (x * 0.0556434 + y * -0.2040259 + z * 1.0572252) / 100.0;
    auto to_byte = [](double v) noexcept -> std::uint8_t {
        const double c = (v <= 0.0031308) ? (12.92 * v) : (1.055 * std::pow(v, 1.0 / 2.4) - 0.055);
        return static_cast<std::uint8_t>(
            std::lround(std::clamp(c, 0.0, 1.0) * 255.0));
    };
    return {to_byte(rx), to_byte(gy), to_byte(bz), 255};
}

double delta_e(Lab x, Lab y) noexcept {
    const double dL = x.L - y.L;
    const double da = x.a - y.a;
    const double db = x.b - y.b;
    return std::sqrt(dL * dL + da * da + db * db);
}

// Perceptual distance for the "phantom" merge pass (identical-looking colours).
// In deep shadows the Lab L axis overstates how different two colours look:
// #0b0b0b and #1f1f1f both read as plain black ink, yet sit ~9 delta-E apart.
// The lightness difference is discounted there while the chromatic difference
// stays strict, so a dark navy next to black still separates.
[[nodiscard]] double phantom_delta_e(Lab x, Lab y) noexcept {
    const double dL = x.L - y.L;
    const double da = x.a - y.a;
    const double db = y.b - x.b;
    const double min_l = std::min(x.L, y.L);
    const double w_l = min_l < 15.0 ? 0.10 : (min_l < 30.0 ? 0.40 : 1.0);
    return std::sqrt(w_l * dL * dL + da * da + db * db);
}

namespace {

template <typename PixelAt>
std::vector<ColorCluster> quantize_lab_impl(PixelAt pixel_at,
                                            std::size_t count,
                                            std::size_t max_colors,
                                            double merge_delta_e,
                                            double min_fraction,
                                            const std::atomic<bool>* cancel_flag) {
    if (count == 0) {
        return {};
    }
    const std::size_t budget = std::clamp<std::size_t>(max_colors, 2, 256);

    // 1. Exact-color histogram (opaque pixels only).
    std::unordered_map<std::uint32_t, std::uint64_t> histogram;
    histogram.reserve(std::min<std::size_t>(count, 1U << 16U));
    for (std::size_t i = 0; i < count; ++i) {
        const Rgba px = pixel_at(i);
        if (px.a < 128U) {
            continue;
        }
        const std::uint32_t key = (static_cast<std::uint32_t>(px.r) << 16U) |
                                  (static_cast<std::uint32_t>(px.g) << 8U) |
                                  static_cast<std::uint32_t>(px.b);
        ++histogram[key];
    }
    if (histogram.empty()) {
        return {};
    }

    struct Sample {
        Lab lab;
        core::Color rgb;
        std::uint64_t pixels;
    };
    std::vector<Sample> samples;
    samples.reserve(histogram.size());
    for (const auto& [key, n] : histogram) {
        const core::Color rgb{static_cast<std::uint8_t>((key >> 16U) & 0xFFU),
                              static_cast<std::uint8_t>((key >> 8U) & 0xFFU),
                              static_cast<std::uint8_t>(key & 0xFFU), 255};
        samples.push_back({rgb_to_lab(rgb), rgb, n});
    }
    // Total order independent of unordered_map iteration: pixel count, then
    // Lab, then RGB (which is unique per histogram key). Without the final
    // tie-breakers equal-count/equal-L colors stayed in hash order.
    std::sort(samples.begin(), samples.end(), [](const Sample& x, const Sample& y) {
        if (x.pixels != y.pixels) {
            return x.pixels > y.pixels;
        }
        if (x.lab.L != y.lab.L) {
            return x.lab.L < y.lab.L;
        }
        if (x.lab.a != y.lab.a) {
            return x.lab.a < y.lab.a;
        }
        if (x.lab.b != y.lab.b) {
            return x.lab.b < y.lab.b;
        }
        if (x.rgb.r != y.rgb.r) {
            return x.rgb.r < y.rgb.r;
        }
        if (x.rgb.g != y.rgb.g) {
            return x.rgb.g < y.rgb.g;
        }
        return x.rgb.b < y.rgb.b;
    });

    // 2. Seed clusters: each distinct color becomes a cluster, but when the
    //    color count explodes (photos) we first merge down with median-cut in
    //    Lab: split the box with the largest channel range at the largest
    //    internal gap, recursively, until at most `budget * 4` boxes remain.
    std::vector<ClusterSeed> seeds;
    const std::size_t seed_cap = budget * 4U;
    if (samples.size() <= seed_cap) {
        for (const auto& s : samples) {
            ClusterSeed seed;
            seed.lab = s.lab;
            seed.pixels = s.pixels;
            seeds.push_back(std::move(seed));
        }
    } else {
        // Median-cut in Lab with splits at the largest gap (visual gaps are
        // what separate flat colors, so this isolates them reliably).
        struct Box {
            std::size_t first{0};
            std::size_t last{0};
        };
        std::vector<Sample> work = samples;  // sorted by count; re-sorted per box
        std::vector<Box> boxes;
        boxes.push_back({0, work.size()});
        auto split_box = [&](const Box& box) -> bool {
            if (box.last - box.first < 2) {
                return false;
            }
            Lab mn{std::numeric_limits<double>::max(), std::numeric_limits<double>::max(),
                   std::numeric_limits<double>::max()};
            Lab mx{std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest(),
                   std::numeric_limits<double>::lowest()};
            for (std::size_t i = box.first; i < box.last; ++i) {
                mn.L = std::min(mn.L, work[i].lab.L);
                mx.L = std::max(mx.L, work[i].lab.L);
                mn.a = std::min(mn.a, work[i].lab.a);
                mx.a = std::max(mx.a, work[i].lab.a);
                mn.b = std::min(mn.b, work[i].lab.b);
                mx.b = std::max(mx.b, work[i].lab.b);
            }
            const double span[3] = {mx.L - mn.L, mx.a - mn.a, mx.b - mn.b};
            int axis = 0;
            for (int i = 1; i < 3; ++i) {
                if (span[i] > span[axis]) {
                    axis = i;
                }
            }
            if (span[axis] <= 0.0) {
                return false;
            }
            const auto axis_value = [axis](const Lab& lab) noexcept -> double {
                return (axis == 0) ? lab.L : ((axis == 1) ? lab.a : lab.b);
            };
            std::sort(work.begin() + static_cast<std::ptrdiff_t>(box.first),
                      work.begin() + static_cast<std::ptrdiff_t>(box.last),
                      [&](const Sample& x, const Sample& y) {
                          const double vx = axis_value(x.lab);
                          const double vy = axis_value(y.lab);
                          if (vx != vy) {
                              return vx < vy;
                          }
                          if (x.lab.L != y.lab.L) {
                              return x.lab.L < y.lab.L;
                          }
                          if (x.lab.a != y.lab.a) {
                              return x.lab.a < y.lab.a;
                          }
                          if (x.lab.b != y.lab.b) {
                              return x.lab.b < y.lab.b;
                          }
                          if (x.rgb.r != y.rgb.r) {
                              return x.rgb.r < y.rgb.r;
                          }
                          if (x.rgb.g != y.rgb.g) {
                              return x.rgb.g < y.rgb.g;
                          }
                          return x.rgb.b < y.rgb.b;
                      });
            // Largest gap split: isolates visually separated colors.
            std::size_t best_split = box.first;
            double best_gap = -1.0;
            for (std::size_t i = box.first + 1; i < box.last; ++i) {
                const double gap = axis_value(work[i].lab) - axis_value(work[i - 1].lab);
                if (gap > best_gap) {
                    best_gap = gap;
                    best_split = i;
                }
            }
            if (best_gap <= 0.0 || best_split == box.first) {
                return false;
            }
            boxes.push_back({box.first, best_split});
            boxes.push_back({best_split, box.last});
            return true;
        };
        std::size_t cursor = 0;
        while (boxes.size() < seed_cap && cursor < boxes.size()) {
            const Box box = boxes[cursor];
            const std::size_t before = boxes.size();
            if (!split_box(box)) {
                ++cursor;
                continue;
            }
            // Remove the split box (it was replaced by two halves).
            boxes.erase(std::remove_if(boxes.begin(), boxes.end(),
                                       [&](const Box& b) {
                                           return b.first == box.first && b.last == box.last;
                                       }),
                        boxes.end());
            (void)before;
            cursor = 0;  // restart splitting from the largest remaining box
        }
        for (const Box& box : boxes) {
            ClusterSeed seed;
            double wl = 0.0;
            double wa = 0.0;
            double wb = 0.0;
            std::uint64_t total = 0;
            for (std::size_t i = box.first; i < box.last; ++i) {
                wl += work[i].lab.L * static_cast<double>(work[i].pixels);
                wa += work[i].lab.a * static_cast<double>(work[i].pixels);
                wb += work[i].lab.b * static_cast<double>(work[i].pixels);
                total += work[i].pixels;
            }
            if (total == 0) {
                continue;
            }
            const double w = static_cast<double>(total);
            seed.lab = {wl / w, wa / w, wb / w};
            seed.pixels = total;
            seeds.push_back(std::move(seed));
        }
    }

    // 3. Agglomerative merge of the nearest pair while it stays under the
    //    perceptual threshold and we are above the color budget.
    while (seeds.size() > budget) {
        if (cancel_flag != nullptr && cancel_flag->load(std::memory_order_relaxed)) {
            break;
        }
        double best = std::numeric_limits<double>::max();
        std::size_t best_i = 0;
        std::size_t best_j = 0;
        for (std::size_t i = 0; i < seeds.size(); ++i) {
            for (std::size_t j = i + 1; j < seeds.size(); ++j) {
                const double d = delta_e(seeds[i].lab, seeds[j].lab);
                if (d < best) {
                    best = d;
                    best_i = i;
                    best_j = j;
                }
            }
        }
        if (best > merge_delta_e) {
            break;
        }
        ClusterSeed merged;
        merged.pixels = seeds[best_i].pixels + seeds[best_j].pixels;
        const double w0 = static_cast<double>(seeds[best_i].pixels);
        const double w1 = static_cast<double>(seeds[best_j].pixels);
        const double w = w0 + w1;
        merged.lab = {(seeds[best_i].lab.L * w0 + seeds[best_j].lab.L * w1) / w,
                      (seeds[best_i].lab.a * w0 + seeds[best_j].lab.a * w1) / w,
                      (seeds[best_i].lab.b * w0 + seeds[best_j].lab.b * w1) / w};
        seeds[best_i] = std::move(merged);
        seeds.erase(seeds.begin() + static_cast<std::ptrdiff_t>(best_j));
    }

    // 3b. Unconditional "phantom" pass: anti-aliasing fringe colors are
    //     perceptually indistinguishable from their parent color, so they are
    //     absorbed even when the color budget would allow them. This is what
    //     keeps AA pixels from becoming their own layers. The distance uses the
    //     shadow-aware metric: the denoise stage leaves several near-black
    //     shades (#0b0b0b / #161616 / #1f1f1f) that are one visual black but up
    //     to 9 plain delta-E apart, and letting them stay separate split a
    //     single ink into three layers — no layer then held a complete shape,
    //     so holes vanished and every edge was drawn 2-3 times.
    const double phantom_threshold = std::clamp(merge_delta_e * 0.3, 1.0, 6.0);
    while (seeds.size() > 2U) {
        double best = std::numeric_limits<double>::max();
        std::size_t best_i = 0;
        std::size_t best_j = 0;
        for (std::size_t i = 0; i < seeds.size(); ++i) {
            for (std::size_t j = i + 1; j < seeds.size(); ++j) {
                const double d = phantom_delta_e(seeds[i].lab, seeds[j].lab);
                if (d < best) {
                    best = d;
                    best_i = i;
                    best_j = j;
                }
            }
        }
        if (best > phantom_threshold) {
            break;
        }
        ClusterSeed merged;
        merged.pixels = seeds[best_i].pixels + seeds[best_j].pixels;
        const double w0 = static_cast<double>(seeds[best_i].pixels);
        const double w1 = static_cast<double>(seeds[best_j].pixels);
        const double w = w0 + w1;
        merged.lab = {(seeds[best_i].lab.L * w0 + seeds[best_j].lab.L * w1) / w,
                      (seeds[best_i].lab.a * w0 + seeds[best_j].lab.a * w1) / w,
                      (seeds[best_i].lab.b * w0 + seeds[best_j].lab.b * w1) / w};
        seeds[best_i] = std::move(merged);
        seeds.erase(seeds.begin() + static_cast<std::ptrdiff_t>(best_j));
    }

    // 4. Drop tiny clusters (below the minimum pixel fraction): they are the
    //    anti-aliasing fringe, not colors. Their pixels go to the nearest
    //    surviving cluster when labels are assigned by the caller.
    const std::uint64_t total_opaque = [&]() {
        std::uint64_t sum = 0;
        for (const auto& s : seeds) {
            sum += s.pixels;
        }
        return sum;
    }();
    if (total_opaque == 0) {
        return {};
    }
    const std::uint64_t minimum =
        static_cast<std::uint64_t>(std::llround(static_cast<double>(total_opaque) *
                                                 std::clamp(min_fraction, 0.0, 10.0) / 100.0));
    std::vector<ColorCluster> result;
    result.reserve(seeds.size());
    for (auto& seed : seeds) {
        if (seed.pixels < minimum && result.size() + seeds.size() > 2U) {
            continue;
        }
        ColorCluster cluster;
        cluster.lab = seed.lab;
        cluster.rgb = lab_to_rgb(seed.lab);
        cluster.pixels = seed.pixels;
        result.push_back(cluster);
    }
    if (result.empty() && !seeds.empty()) {
        ColorCluster cluster;
        cluster.lab = seeds.front().lab;
        cluster.rgb = lab_to_rgb(seeds.front().lab);
        cluster.pixels = seeds.front().pixels;
        result.push_back(cluster);
    }
    return result;
}

}  // namespace

std::vector<ColorCluster> quantize_lab(const core::Color* pixels,
                                      std::size_t count,
                                      std::size_t max_colors,
                                      double merge_delta_e,
                                      double min_fraction,
                                      const std::atomic<bool>* cancel_flag) {
    if (pixels == nullptr) {
        return {};
    }
    return quantize_lab_impl(
        [pixels](std::size_t i) -> Rgba {
            return {pixels[i].r, pixels[i].g, pixels[i].b, pixels[i].a};
        },
        count, max_colors, merge_delta_e, min_fraction, cancel_flag);
}

std::vector<ColorCluster> quantize_lab_rgba(const std::uint8_t* rgba,
                                            std::size_t count,
                                            std::size_t max_colors,
                                            double merge_delta_e,
                                            double min_fraction,
                                            const std::atomic<bool>* cancel_flag) {
    if (rgba == nullptr) {
        return {};
    }
    return quantize_lab_impl(
        [rgba](std::size_t i) -> Rgba {
            return {rgba[i * 4U + 0U], rgba[i * 4U + 1U], rgba[i * 4U + 2U],
                    rgba[i * 4U + 3U]};
        },
        count, max_colors, merge_delta_e, min_fraction, cancel_flag);
}

}  // namespace ichnos::trace::detail
