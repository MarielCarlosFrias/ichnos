#include "quantize.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <vector>

namespace ichnos::trace::detail {

namespace {

struct HistBucket {
    // 64-bit accumulators: a 5-bit bucket can hold >16.8M pixels, where the
    // 8-bit channel sum overflows uint32_t. The public image limit (16384^2)
    // fits comfortably in uint64_t.
    std::uint64_t sum_r{0};
    std::uint64_t sum_g{0};
    std::uint64_t sum_b{0};
    std::uint64_t count{0};
    std::uint8_t rep_r{0};
    std::uint8_t rep_g{0};
    std::uint8_t rep_b{0};
};

struct ColorBox {
    std::vector<std::uint16_t> bins;
    std::uint64_t total_pixels{0};
    std::uint8_t min_r{255}, max_r{0};
    std::uint8_t min_g{255}, max_g{0};
    std::uint8_t min_b{255}, max_b{0};
    double variance{0.0};

    void recompute(const std::vector<HistBucket>& hist) {
        total_pixels = 0;
        min_r = 255;
        max_r = 0;
        min_g = 255;
        max_g = 0;
        min_b = 255;
        max_b = 0;
        double sum_r = 0.0;
        double sum_g = 0.0;
        double sum_b = 0.0;
        for (const std::uint16_t idx : bins) {
            const auto& b = hist[idx];
            total_pixels += b.count;
            min_r = std::min(min_r, b.rep_r);
            max_r = std::max(max_r, b.rep_r);
            min_g = std::min(min_g, b.rep_g);
            max_g = std::max(max_g, b.rep_g);
            min_b = std::min(min_b, b.rep_b);
            max_b = std::max(max_b, b.rep_b);
            sum_r += static_cast<double>(b.sum_r);
            sum_g += static_cast<double>(b.sum_g);
            sum_b += static_cast<double>(b.sum_b);
        }
        if (total_pixels == 0) {
            variance = 0.0;
            return;
        }
        const double mr = sum_r / static_cast<double>(total_pixels);
        const double mg = sum_g / static_cast<double>(total_pixels);
        const double mb = sum_b / static_cast<double>(total_pixels);
        double sse = 0.0;
        for (const std::uint16_t idx : bins) {
            const auto& b = hist[idx];
            const double c = static_cast<double>(b.count);
            const double dr = static_cast<double>(b.rep_r) - mr;
            const double dg = static_cast<double>(b.rep_g) - mg;
            const double db = static_cast<double>(b.rep_b) - mb;
            sse += c * (dr * dr + dg * dg + db * db);
        }
        variance = sse / static_cast<double>(total_pixels);
    }

    [[nodiscard]] core::Color mean_color(const std::vector<HistBucket>& hist) const noexcept {
        if (total_pixels == 0) {
            return core::Color::black();
        }
        std::uint64_t sr = 0;
        std::uint64_t sg = 0;
        std::uint64_t sb = 0;
        for (const std::uint16_t idx : bins) {
            sr += hist[idx].sum_r;
            sg += hist[idx].sum_g;
            sb += hist[idx].sum_b;
        }
        return {
            static_cast<std::uint8_t>((sr + total_pixels / 2U) / total_pixels),
            static_cast<std::uint8_t>((sg + total_pixels / 2U) / total_pixels),
            static_cast<std::uint8_t>((sb + total_pixels / 2U) / total_pixels),
            255U,
        };
    }
};

[[nodiscard]] std::uint16_t rgb_to_bin(std::uint8_t r, std::uint8_t g, std::uint8_t b) noexcept {
    return static_cast<std::uint16_t>(((r >> 3U) << 10U) | ((g >> 3U) << 5U) | (b >> 3U));
}

[[nodiscard]] std::uint32_t color_dist_sq(core::Color a, core::Color b) noexcept {
    const std::int32_t dr = static_cast<std::int32_t>(a.r) - static_cast<std::int32_t>(b.r);
    const std::int32_t dg = static_cast<std::int32_t>(a.g) - static_cast<std::int32_t>(b.g);
    const std::int32_t db = static_cast<std::int32_t>(a.b) - static_cast<std::int32_t>(b.b);
    return static_cast<std::uint32_t>(dr * dr + dg * dg + db * db);
}

}  // namespace

std::vector<std::uint8_t> denoise_rgba(const ImageBuffer& image, double strength) {
    if (strength <= 0.0 || image.width() < 3 || image.height() < 3) {
        return image.data();
    }
    const double clamped = std::clamp(strength, 0.0, 1.0);
    const double color_sigma_sq = (15.0 + 45.0 * clamped) * (15.0 + 45.0 * clamped);
    const std::uint32_t w = image.width();
    const std::uint32_t h = image.height();
    const auto& src = image.data();
    std::vector<std::uint8_t> dst = src;

    for (std::uint32_t y = 1; y + 1 < h; ++y) {
        for (std::uint32_t x = 1; x + 1 < w; ++x) {
            const std::size_t c_idx = (static_cast<std::size_t>(y) * w + x) * 4U;
            if (src[c_idx + 3U] < 128U) {
                continue;
            }
            const double cr = src[c_idx + 0U];
            const double cg = src[c_idx + 1U];
            const double cb = src[c_idx + 2U];

            double sum_w = 0.0;
            double sum_r = 0.0;
            double sum_g = 0.0;
            double sum_b = 0.0;

            for (std::int32_t dy = -1; dy <= 1; ++dy) {
                for (std::int32_t dx = -1; dx <= 1; ++dx) {
                    const std::uint32_t nx = static_cast<std::uint32_t>(static_cast<std::int32_t>(x) + dx);
                    const std::uint32_t ny = static_cast<std::uint32_t>(static_cast<std::int32_t>(y) + dy);
                    const std::size_t n_idx = (static_cast<std::size_t>(ny) * w + nx) * 4U;
                    if (src[n_idx + 3U] < 128U) {
                        continue;
                    }
                    const double nr = src[n_idx + 0U];
                    const double ng = src[n_idx + 1U];
                    const double nb = src[n_idx + 2U];
                    const double d2 = (nr - cr) * (nr - cr) + (ng - cg) * (ng - cg) +
                                      (nb - cb) * (nb - cb);
                    const double weight = std::exp(-d2 / (2.0 * color_sigma_sq));
                    sum_w += weight;
                    sum_r += weight * nr;
                    sum_g += weight * ng;
                    sum_b += weight * nb;
                }
            }
            if (sum_w > 1e-6) {
                dst[c_idx + 0U] = static_cast<std::uint8_t>(std::clamp(sum_r / sum_w, 0.0, 255.0));
                dst[c_idx + 1U] = static_cast<std::uint8_t>(std::clamp(sum_g / sum_w, 0.0, 255.0));
                dst[c_idx + 2U] = static_cast<std::uint8_t>(std::clamp(sum_b / sum_w, 0.0, 255.0));
            }
        }
    }
    return dst;
}

core::Expected<QuantizedImage> quantize_colors(const std::vector<std::uint8_t>& rgba,
                                               std::uint32_t width, std::uint32_t height,
                                               std::size_t max_colors, bool auto_colors,
                                               const std::atomic<bool>* cancel_flag) {
    const std::size_t total_pixels = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    const std::size_t target_k = std::clamp<std::size_t>(max_colors, 2, 64);

    std::vector<HistBucket> hist(32768);
    std::vector<std::uint16_t> active_bins;
    active_bins.reserve(1024);

    for (std::size_t i = 0; i < total_pixels; ++i) {
        if (rgba[i * 4U + 3U] < 128U) {
            continue;
        }
        const std::uint8_t r = rgba[i * 4U + 0U];
        const std::uint8_t g = rgba[i * 4U + 1U];
        const std::uint8_t b = rgba[i * 4U + 2U];
        const std::uint16_t bin = rgb_to_bin(r, g, b);
        if (hist[bin].count == 0) {
            active_bins.push_back(bin);
        }
        hist[bin].sum_r += r;
        hist[bin].sum_g += g;
        hist[bin].sum_b += b;
        ++hist[bin].count;
    }

    QuantizedImage result;
    result.labels.assign(total_pixels, -1);

    if (active_bins.empty()) {
        return result;
    }

    for (const std::uint16_t bin : active_bins) {
        auto& b = hist[bin];
        b.rep_r = static_cast<std::uint8_t>(b.sum_r / b.count);
        b.rep_g = static_cast<std::uint8_t>(b.sum_g / b.count);
        b.rep_b = static_cast<std::uint8_t>(b.sum_b / b.count);
    }

    // Median Cut
    std::vector<ColorBox> boxes;
    boxes.reserve(target_k);
    ColorBox initial;
    initial.bins = active_bins;
    initial.recompute(hist);
    boxes.push_back(std::move(initial));

    constexpr double kAutoStopVariance = 180.0;
    while (boxes.size() < target_k) {
        if (cancel_flag != nullptr && cancel_flag->load(std::memory_order_relaxed)) {
            return core::Unexpected(core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
        }

        // Pick box with largest (variance * total_pixels) that has >= 2 bins.
        std::size_t best_idx = boxes.size();
        double best_score = -1.0;
        for (std::size_t i = 0; i < boxes.size(); ++i) {
            if (boxes[i].bins.size() < 2) {
                continue;
            }
            const double score = boxes[i].variance * static_cast<double>(boxes[i].total_pixels);
            if (score > best_score) {
                best_score = score;
                best_idx = i;
            }
        }
        if (best_idx == boxes.size()) {
            break;
        }
        if (auto_colors && boxes[best_idx].variance < kAutoStopVariance && boxes.size() >= 2) {
            break;
        }

        ColorBox box = std::move(boxes[best_idx]);
        boxes.erase(boxes.begin() + static_cast<std::ptrdiff_t>(best_idx));

        const std::uint8_t span_r = static_cast<std::uint8_t>(box.max_r - box.min_r);
        const std::uint8_t span_g = static_cast<std::uint8_t>(box.max_g - box.min_g);
        const std::uint8_t span_b = static_cast<std::uint8_t>(box.max_b - box.min_b);

        std::sort(box.bins.begin(), box.bins.end(), [&](std::uint16_t a, std::uint16_t b_idx) {
            const auto& ba = hist[a];
            const auto& bb = hist[b_idx];
            if (span_r >= span_g && span_r >= span_b) {
                return ba.rep_r < bb.rep_r;
            }
            if (span_g >= span_b) {
                return ba.rep_g < bb.rep_g;
            }
            return ba.rep_b < bb.rep_b;
        });

        std::uint64_t half = box.total_pixels / 2U;
        std::uint64_t accum = 0;
        std::size_t split = 1;
        for (std::size_t i = 0; i + 1 < box.bins.size(); ++i) {
            accum += hist[box.bins[i]].count;
            if (accum >= half) {
                split = i + 1;
                break;
            }
        }

        ColorBox left;
        left.bins.assign(box.bins.begin(), box.bins.begin() + static_cast<std::ptrdiff_t>(split));
        left.recompute(hist);

        ColorBox right;
        right.bins.assign(box.bins.begin() + static_cast<std::ptrdiff_t>(split), box.bins.end());
        right.recompute(hist);

        boxes.push_back(std::move(left));
        boxes.push_back(std::move(right));
    }

    std::vector<core::Color> palette;
    palette.reserve(boxes.size());
    for (const auto& box : boxes) {
        palette.push_back(box.mean_color(hist));
    }

    // 4 deterministic Lloyd k-means refinement iterations on active histogram bins.
    std::vector<std::uint16_t> bin_to_palette(32768, 0);
    for (int iter = 0; iter < 4; ++iter) {
        std::vector<std::uint64_t> sr(palette.size(), 0);
        std::vector<std::uint64_t> sg(palette.size(), 0);
        std::vector<std::uint64_t> sb(palette.size(), 0);
        std::vector<std::uint64_t> cnt(palette.size(), 0);

        for (const std::uint16_t bin : active_bins) {
            const core::Color rep{hist[bin].rep_r, hist[bin].rep_g, hist[bin].rep_b, 255};
            std::size_t best_p = 0;
            std::uint32_t best_d = std::numeric_limits<std::uint32_t>::max();
            for (std::size_t p = 0; p < palette.size(); ++p) {
                const std::uint32_t d = color_dist_sq(rep, palette[p]);
                if (d < best_d) {
                    best_d = d;
                    best_p = p;
                }
            }
            bin_to_palette[bin] = static_cast<std::uint16_t>(best_p);
            sr[best_p] += hist[bin].sum_r;
            sg[best_p] += hist[bin].sum_g;
            sb[best_p] += hist[bin].sum_b;
            cnt[best_p] += hist[bin].count;
        }

        for (std::size_t p = 0; p < palette.size(); ++p) {
            if (cnt[p] > 0) {
                palette[p] = {
                    static_cast<std::uint8_t>((sr[p] + cnt[p] / 2U) / cnt[p]),
                    static_cast<std::uint8_t>((sg[p] + cnt[p] / 2U) / cnt[p]),
                    static_cast<std::uint8_t>((sb[p] + cnt[p] / 2U) / cnt[p]),
                    255U,
                };
            }
        }
    }

    // Merge perceptually near-identical palette centroids (e.g. #000000 vs #070707 from AA).
    constexpr std::uint32_t kMergeDistSq = 24U * 24U;
    std::vector<core::Color> merged_palette;
    for (const auto& col : palette) {
        bool merged = false;
        for (const auto& existing : merged_palette) {
            if (color_dist_sq(col, existing) <= kMergeDistSq) {
                merged = true;
                break;
            }
        }
        if (!merged) {
            merged_palette.push_back(col);
        }
    }
    palette = std::move(merged_palette);

    // Assign pixel labels deterministically.
    std::vector<std::size_t> counts(palette.size(), 0);
    for (std::size_t i = 0; i < total_pixels; ++i) {
        if (rgba[i * 4U + 3U] < 128U) {
            continue;
        }
        const std::uint8_t r = rgba[i * 4U + 0U];
        const std::uint8_t g = rgba[i * 4U + 1U];
        const std::uint8_t b = rgba[i * 4U + 2U];
        const core::Color px{r, g, b, 255};
        std::size_t best_p = 0;
        std::uint32_t best_d = std::numeric_limits<std::uint32_t>::max();
        for (std::size_t p = 0; p < palette.size(); ++p) {
            const std::uint32_t d = color_dist_sq(px, palette[p]);
            if (d < best_d) {
                best_d = d;
                best_p = p;
            }
        }
        result.labels[i] = static_cast<std::int32_t>(best_p);
        ++counts[best_p];
    }

    // Filter out empty palette entries deterministically.
    std::vector<std::int32_t> remap(palette.size(), -1);
    for (std::size_t p = 0; p < palette.size(); ++p) {
        if (counts[p] > 0) {
            remap[p] = static_cast<std::int32_t>(result.palette.size());
            result.palette.push_back(palette[p]);
            result.counts.push_back(counts[p]);
        }
    }
    for (std::size_t i = 0; i < total_pixels; ++i) {
        if (result.labels[i] >= 0) {
            result.labels[i] = remap[static_cast<std::size_t>(result.labels[i])];
        }
    }

    // 3x3 majority-vote label smoothing to clean isolated anti-aliased fringe pixels.
    if (width >= 3 && height >= 3 && result.palette.size() >= 2) {
        std::vector<std::int32_t> smoothed = result.labels;
        for (std::uint32_t y = 1; y + 1 < height; ++y) {
            for (std::uint32_t x = 1; x + 1 < width; ++x) {
                const std::size_t c_idx = static_cast<std::size_t>(y) * width + x;
                const std::int32_t cur = result.labels[c_idx];
                if (cur < 0) {
                    continue;
                }
                std::array<std::int32_t, 9> nbrs{};
                int k = 0;
                for (std::int32_t dy = -1; dy <= 1; ++dy) {
                    for (std::int32_t dx = -1; dx <= 1; ++dx) {
                        const std::size_t n_idx =
                            static_cast<std::size_t>(static_cast<std::int32_t>(y) + dy) * width +
                            static_cast<std::size_t>(static_cast<std::int32_t>(x) + dx);
                        nbrs[static_cast<std::size_t>(k++)] = result.labels[n_idx];
                    }
                }
                std::int32_t best_lbl = cur;
                int best_cnt = 0;
                int cur_cnt = 0;
                for (int i = 0; i < 9; ++i) {
                    if (nbrs[static_cast<std::size_t>(i)] == cur) {
                        ++cur_cnt;
                    }
                    if (nbrs[static_cast<std::size_t>(i)] < 0) {
                        continue;
                    }
                    int cnt = 0;
                    for (int j = 0; j < 9; ++j) {
                        if (nbrs[static_cast<std::size_t>(j)] ==
                            nbrs[static_cast<std::size_t>(i)]) {
                            ++cnt;
                        }
                    }
                    if (cnt > best_cnt) {
                        best_cnt = cnt;
                        best_lbl = nbrs[static_cast<std::size_t>(i)];
                    }
                }
                // Replace only if current label is an isolated minority (<= 2 of 9)
                if (cur_cnt <= 2 && best_cnt >= 5) {
                    smoothed[c_idx] = best_lbl;
                }
            }
        }
        result.labels = std::move(smoothed);
    }

    return result;
}

}  // namespace ichnos::trace::detail
