#include "ichnos/trace/analyze.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "lab.hpp"
#include "pixel_art.hpp"

namespace ichnos::trace {

namespace {

[[nodiscard]] std::uint32_t pack_rgb(core::Color c) noexcept {
    return (static_cast<std::uint32_t>(c.r) << 16U) | (static_cast<std::uint32_t>(c.g) << 8U) |
           static_cast<std::uint32_t>(c.b);
}

}  // namespace

std::string_view to_string(ImageType type) noexcept {
    switch (type) {
        case ImageType::PixelArt: return "pixel_art";
        case ImageType::Logo: return "logo";
        case ImageType::LineArt: return "line_art";
        case ImageType::Photo: return "photo";
        case ImageType::Unknown: break;
    }
    return "unknown";
}

ImageAnalysis analyze_image(const ImageBuffer& image) {
    ImageAnalysis out;
    if (image.empty()) {
        out.detail = "empty image";
        return out;
    }
    // The statistics do not need full resolution: analyse at most 256 px on the
    // long side via a box downsample, which keeps the analysis cheap without
    // aliasing thin lines away (point sampling dropped 1 px strokes on photos).
    const std::uint32_t full_w = image.width();
    const std::uint32_t full_h = image.height();
    const std::uint32_t longest = std::max(full_w, full_h);
    ImageBuffer downsampled;
    const ImageBuffer* analysis_img = &image;
    if (longest > 256U) {
        const double scale = 256.0 / static_cast<double>(longest);
        const std::uint32_t w = std::max(1U, static_cast<std::uint32_t>(full_w * scale));
        const std::uint32_t h = std::max(1U, static_cast<std::uint32_t>(full_h * scale));
        auto res = ImageBuffer::create(w, h, core::Color::transparent());
        if (res) {
            const auto& src = image.data();
            for (std::uint32_t y = 0; y < h; ++y) {
                const std::uint32_t y0 =
                    std::min(full_h - 1U, static_cast<std::uint32_t>(
                                              (static_cast<std::uint64_t>(y) * full_h) / h));
                std::uint32_t y1 = static_cast<std::uint32_t>(
                    (static_cast<std::uint64_t>(y + 1U) * full_h) / h);
                y1 = std::clamp(y1, y0 + 1U, full_h);
                for (std::uint32_t x = 0; x < w; ++x) {
                    const std::uint32_t x0 =
                        std::min(full_w - 1U, static_cast<std::uint32_t>(
                                                  (static_cast<std::uint64_t>(x) * full_w) / w));
                    std::uint32_t x1 = static_cast<std::uint32_t>(
                        (static_cast<std::uint64_t>(x + 1U) * full_w) / w);
                    x1 = std::clamp(x1, x0 + 1U, full_w);
                    std::uint64_t sum_a = 0;
                    std::uint64_t sum_r = 0;
                    std::uint64_t sum_g = 0;
                    std::uint64_t sum_b = 0;
                    std::uint64_t samples = 0;
                    for (std::uint32_t sy = y0; sy < y1; ++sy) {
                        for (std::uint32_t sx = x0; sx < x1; ++sx) {
                            const std::size_t idx =
                                (static_cast<std::size_t>(sy) * full_w + sx) * 4U;
                            const std::uint64_t a = src[idx + 3U];
                            sum_a += a;
                            sum_r += static_cast<std::uint64_t>(src[idx + 0U]) * a;
                            sum_g += static_cast<std::uint64_t>(src[idx + 1U]) * a;
                            sum_b += static_cast<std::uint64_t>(src[idx + 2U]) * a;
                            ++samples;
                        }
                    }
                    if (sum_a > 0U && samples > 0U) {
                        const auto avg = [&](std::uint64_t sum) -> std::uint8_t {
                            return static_cast<std::uint8_t>((sum + sum_a / 2U) / sum_a);
                        };
                        const std::uint8_t alpha = static_cast<std::uint8_t>(
                            (sum_a + samples / 2U) / samples);
                        res->set_pixel(x, y, core::Color{avg(sum_r), avg(sum_g), avg(sum_b), alpha});
                    }
                }
            }
            downsampled = std::move(*res);
            analysis_img = &downsampled;
        }
    }
    const std::uint32_t w = analysis_img->width();
    const std::uint32_t h = analysis_img->height();
    const std::size_t count = static_cast<std::size_t>(w) * h;
    const auto& data = analysis_img->data();

    // 1. Exact-color histogram over opaque pixels (bounded).
    std::unordered_map<std::uint32_t, std::uint64_t> histogram;
    histogram.reserve(std::min<std::size_t>(count, 1U << 15U));
    for (std::size_t i = 0; i < count; ++i) {
        if (data[i * 4U + 3U] < 128U) {
            continue;
        }
        ++histogram[pack_rgb(core::Color{data[i * 4U], data[i * 4U + 1U], data[i * 4U + 2U], 255})];
    }
    out.distinct_colors = histogram.size();
    if (histogram.empty()) {
        out.detail = "fully transparent image";
        return out;
    }

    // 2. Entropy of the histogram (how many colours really carry pixels).
    // Sum in sorted key order: unordered_map iteration order is unspecified, so
    // floating-point addition order (and the last bits of the entropy) used to
    // depend on the hash seed / insertion layout.
    double entropy = 0.0;
    std::uint64_t total = 0;
    std::vector<std::uint32_t> entropy_keys;
    entropy_keys.reserve(histogram.size());
    for (const auto& [key, n] : histogram) {
        (void)n;
        entropy_keys.push_back(key);
    }
    std::sort(entropy_keys.begin(), entropy_keys.end());
    for (const std::uint32_t key : entropy_keys) {
        total += histogram.at(key);
    }
    if (total > 0) {
        for (const std::uint32_t key : entropy_keys) {
            const double p = static_cast<double>(histogram.at(key)) / static_cast<double>(total);
            entropy -= p * std::log2(p);
        }
    }
    out.color_entropy = entropy;

    // 3. Edge statistics: strong gradients (hard edges) vs soft ones.
    std::size_t edge_pixels = 0;
    std::size_t strong_edges = 0;
    std::vector<std::uint8_t> same(static_cast<std::size_t>(w) * h, 0);
    auto lum_at = [&](std::uint32_t x, std::uint32_t y) noexcept -> std::uint32_t {
        const std::size_t i = (static_cast<std::size_t>(y) * w + x) * 4U;
        return (77U * static_cast<std::uint32_t>(data[i]) + 150U * static_cast<std::uint32_t>(data[i + 1U]) +
                29U * static_cast<std::uint32_t>(data[i + 2U])) >> 8U;
    };
    for (std::uint32_t y = 0; y < h; ++y) {
        for (std::uint32_t x = 0; x < w; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * w + x;
            same[i] = 1U;
            if (x + 1U < w && lum_at(x, y) != lum_at(x + 1U, y)) {
                same[i] = 0U;
                ++edge_pixels;
                const std::uint32_t dl =
                    lum_at(x, y) > lum_at(x + 1U, y) ? lum_at(x, y) - lum_at(x + 1U, y)
                                                    : lum_at(x + 1U, y) - lum_at(x, y);
                if (dl >= 48U) {
                    ++strong_edges;
                }
            }
            if (y + 1U < h && lum_at(x, y) != lum_at(x, y + 1U)) {
                same[i] = 0U;
            }
        }
    }
    out.edge_sharpness = (edge_pixels == 0) ? 0.0
                                            : static_cast<double>(strong_edges) /
                                                  static_cast<double>(edge_pixels);
    out.detected_grid = static_cast<double>(detail::detect_pixel_scale(*analysis_img));

    // 4. Effective colours: the number of clusters the pipeline palette would
    //    really produce (same quantizer, budget 64), which is both
    //    deterministic and consistent with the tracing itself.
    {
        std::vector<core::Color> pixels;
        pixels.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            if (data[i * 4U + 3U] < 128U) {
                continue;
            }
            pixels.push_back(core::Color{data[i * 4U], data[i * 4U + 1U], data[i * 4U + 2U], 255});
        }
        if (pixels.empty()) {
            out.effective_colors = 0;
        } else {
            const auto palette = detail::quantize_lab(pixels.data(), pixels.size(), 64, 12.0,
                                                      0.0, nullptr);
            out.effective_colors = palette.size();
        }
    }

    // 5. Classification (statistics only, deterministic). The anti-aliasing
    //    ratio (distinct / effective colours) separates flat art from photos:
    //    a JPEG photo has hundreds of near-duplicate tones, a flat logo only a
    //    thin fringe.
    const std::size_t effective = out.effective_colors;
    const double aa_ratio = (effective == 0) ? 1.0
                                             : static_cast<double>(out.distinct_colors) /
                                                   static_cast<double>(effective);
    if (out.detected_grid >= 2.0 && effective <= 64U) {
        out.type = ImageType::PixelArt;
        out.confidence = 0.9F;
        out.detail = "pixel grid period " + std::to_string(static_cast<int>(out.detected_grid)) +
                     " with " + std::to_string(effective) + " flat colours";
    } else if (effective <= 16U && aa_ratio <= 1.5 && out.edge_sharpness >= 0.35) {
        // No anti-aliasing at all and very few colours: native pixel art.
        out.type = ImageType::PixelArt;
        out.confidence = 0.8F;
        out.detail = std::to_string(effective) + " colours without anti-aliasing";
    } else if (effective <= 8U && aa_ratio <= 6.0) {
        // Very few colours and almost no anti-aliasing: thin line art, which the
        // centerline mode serves better than a filled silhouette.
        out.type = ImageType::LineArt;
        out.confidence = 0.6F;
        out.detail = "few colours with sparse thin structure";
    } else if (effective <= 64U && aa_ratio <= 20.0) {
        out.type = ImageType::Logo;
        out.confidence = 0.85F;
        out.detail = std::to_string(effective) + " effective colours with a thin AA fringe (" +
                     std::to_string(static_cast<int>(aa_ratio)) + "x)";
    } else {
        out.type = ImageType::Photo;
        out.confidence = 0.7F;
        out.detail = std::to_string(effective) + " effective colours, AA ratio " +
                     std::to_string(static_cast<int>(aa_ratio)) + "x";
    }
    return out;
}



trace::TraceOptions suggested_options(const ImageAnalysis& analysis) {
    switch (analysis.type) {
        case ImageType::PixelArt:
            return TraceOptions::from_preset(TracePreset::Sprite);
        case ImageType::LineArt:
            return TraceOptions::from_preset(TracePreset::Sketch);
        case ImageType::Photo:
            return TraceOptions::from_preset(TracePreset::Logo);
        case ImageType::Logo:
        case ImageType::Unknown:
            break;
    }
    TraceOptions opts = TraceOptions::from_preset(TracePreset::Logo);
    // A two-colour flat image is better served by the monochrome pipeline.
    if (analysis.effective_colors <= 2U) {
        opts.mode = TraceMode::Monochrome;
    }
    return opts;
}
}  // namespace ichnos::trace
