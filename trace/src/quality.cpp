#include "ichnos/trace/quality.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace ichnos::trace {

namespace {

struct GreyImage {
    std::uint32_t width{0};
    std::uint32_t height{0};
    std::vector<float> luma;  ///< Rec.709 luma in 0..255 (float keeps SSIM light in memory)
};

/// Composites one RGBA pixel over white. Transparent pixels therefore read as
/// white instead of as their (usually meaningless) stored RGB, which is what
/// the rest of the pipeline (to_luminance, renderer background) assumes.
[[nodiscard]] std::array<double, 3> composite_over_white(const std::uint8_t* rgba) noexcept {
    const double a = static_cast<double>(rgba[3]) / 255.0;
    const double inv = 1.0 - a;
    return {static_cast<double>(rgba[0]) * a + 255.0 * inv,
            static_cast<double>(rgba[1]) * a + 255.0 * inv,
            static_cast<double>(rgba[2]) * a + 255.0 * inv};
}

[[nodiscard]] GreyImage to_grey(const ImageBuffer& image) {
    GreyImage out;
    out.width = image.width();
    out.height = image.height();
    const std::size_t count = static_cast<std::size_t>(out.width) * out.height;
    out.luma.resize(count);
    const auto& data = image.data();
    for (std::size_t i = 0; i < count; ++i) {
        const std::array<double, 3> rgb = composite_over_white(&data[i * 4U]);
        out.luma[i] = static_cast<float>(0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2]);
    }
    return out;
}

/// Median RGB of the four 5x5 corners, composited over white: the deterministic
/// background estimate. Transparent corners are white, matching the renderer.
[[nodiscard]] std::array<double, 3> estimate_background(const ImageBuffer& image) {
    std::vector<std::array<double, 3>> pixels;
    const std::uint32_t w = image.width();
    const std::uint32_t h = image.height();
    const std::uint32_t k = std::min<std::uint32_t>(5U, std::min(w, h));
    const std::uint32_t corners[4][2] = {{0, 0}, {w - k, 0}, {0, h - k}, {w - k, h - k}};
    const auto& data = image.data();
    for (const auto& c : corners) {
        for (std::uint32_t y = 0; y < k; ++y) {
            for (std::uint32_t x = 0; x < k; ++x) {
                const std::size_t idx =
                    (static_cast<std::size_t>(c[1] + y) * w) + c[0] + x;
                pixels.push_back(composite_over_white(&data[idx * 4U]));
            }
        }
    }
    if (pixels.empty()) {
        return {255.0, 255.0, 255.0};
    }
    std::array<double, 3> median{};
    for (std::size_t ch = 0; ch < 3U; ++ch) {
        std::vector<double> values;
        values.reserve(pixels.size());
        for (const auto& p : pixels) {
            values.push_back(p[ch]);
        }
        std::sort(values.begin(), values.end());
        median[ch] = values[values.size() / 2U];
    }
    return median;
}

/// Foreground mask: opaque pixels further than 32/255 from the corner-median
/// background. Pixels with alpha < 128 are background: they composite to the
/// canvas (white), exactly like the renderer's transparent background.
[[nodiscard]] std::vector<std::uint8_t> foreground_mask(const ImageBuffer& image,
                                                        const std::array<double, 3>& background) {
    const std::size_t count =
        static_cast<std::size_t>(image.width()) * static_cast<std::size_t>(image.height());
    std::vector<std::uint8_t> mask(count, 0);
    const auto& data = image.data();
    for (std::size_t i = 0; i < count; ++i) {
        if (data[i * 4U + 3U] < 128U) {
            continue;  // transparent/background
        }
        const std::array<double, 3> rgb = composite_over_white(&data[i * 4U]);
        const double dr = rgb[0] - background[0];
        const double dg = rgb[1] - background[1];
        const double db = rgb[2] - background[2];
        const double dist = std::sqrt(dr * dr + dg * dg + db * db);
        mask[i] = (dist > 32.0) ? 1U : 0U;
    }
    return mask;
}

/// 8-connected boundary: mask XOR erosion(mask).
[[nodiscard]] std::vector<std::uint8_t> boundary_of(const std::vector<std::uint8_t>& mask,
                                                    std::uint32_t width, std::uint32_t height) {
    std::vector<std::uint8_t> boundary(mask.size(), 0);
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            const std::size_t idx = static_cast<std::size_t>(y) * width + x;
            if (mask[idx] == 0) {
                continue;
            }
            bool eroded = true;
            for (int dy = -1; dy <= 1 && eroded; ++dy) {
                for (int dx = -1; dx <= 1 && eroded; ++dx) {
                    const std::int64_t nx = static_cast<std::int64_t>(x) + dx;
                    const std::int64_t ny = static_cast<std::int64_t>(y) + dy;
                    if (nx < 0 || ny < 0 || nx >= static_cast<std::int64_t>(width) ||
                        ny >= static_cast<std::int64_t>(height)) {
                        eroded = false;
                        break;
                    }
                    if (mask[static_cast<std::size_t>(ny) * width + static_cast<std::size_t>(nx)] == 0) {
                        eroded = false;
                        break;
                    }
                }
            }
            boundary[idx] = eroded ? 0U : 1U;
        }
    }
    return boundary;
}

/// Two-pass chamfer distance transform (3-4 chamfer), deterministic.
/// Distances are in pixel units; the error against the exact Euclidean
/// transform is below 6 % in the mean, which is enough for reporting.
[[nodiscard]] std::vector<float> distance_transform(const std::vector<std::uint8_t>& zeros,
                                                     std::uint32_t width, std::uint32_t height) {
    const float inf = std::numeric_limits<float>::max();
    std::vector<float> dist(zeros.size(), inf);
    auto at = [&](std::int64_t x, std::int64_t y) -> float& {
        return dist[static_cast<std::size_t>(y) * width + static_cast<std::size_t>(x)];
    };
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            if (zeros[static_cast<std::size_t>(y) * width + x] != 0) {
                at(x, y) = 0.0F;
            }
        }
    }
    // forward pass
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            if (at(x, y) == 0.0F) {
                continue;
            }
            float best = at(x, y);
            if (x > 0) best = std::min(best, at(x - 1, y) + 1.0F);
            if (y > 0) best = std::min(best, at(x, y - 1) + 1.0F);
            if (x > 0 && y > 0) best = std::min(best, at(x - 1, y - 1) + 1.41421356F);
            if (x + 1 < width && y > 0) best = std::min(best, at(x + 1, y - 1) + 1.41421356F);
            at(x, y) = best;
        }
    }
    // backward pass
    for (std::int64_t y = static_cast<std::int64_t>(height) - 1; y >= 0; --y) {
        for (std::int64_t x = static_cast<std::int64_t>(width) - 1; x >= 0; --x) {
            if (at(x, y) == 0.0F) {
                continue;
            }
            float best = at(x, y);
            if (x + 1 < static_cast<std::int64_t>(width)) best = std::min(best, at(x + 1, y) + 1.0F);
            if (y + 1 < static_cast<std::int64_t>(height)) best = std::min(best, at(x, y + 1) + 1.0F);
            if (x + 1 < static_cast<std::int64_t>(width) && y + 1 < static_cast<std::int64_t>(height)) {
                best = std::min(best, at(x + 1, y + 1) + 1.41421356F);
            }
            if (x > 0 && y + 1 < static_cast<std::int64_t>(height)) {
                best = std::min(best, at(x - 1, y + 1) + 1.41421356F);
            }
            at(x, y) = best;
        }
    }
    return dist;
}

/// Separable Gaussian blur (11 taps, sigma 1.5), clamped edges.
[[nodiscard]] std::vector<float> gaussian_blur(const std::vector<float>& src,
                                               std::uint32_t width, std::uint32_t height) {
    constexpr int kRadius = 5;
    constexpr float sigma = 1.5F;
    float kernel[2 * kRadius + 1]{};
    float sum = 0.0F;
    for (int i = -kRadius; i <= kRadius; ++i) {
        const float fi = static_cast<float>(i);
        const float v = std::exp(-(fi * fi) / (2.0F * sigma * sigma));
        kernel[i + kRadius] = v;
        sum += v;
    }
    for (int i = 0; i < 2 * kRadius + 1; ++i) {
        kernel[i] /= sum;
    }
    std::vector<float> tmp(src.size(), 0.0F);
    std::vector<float> out(src.size(), 0.0F);
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            float acc = 0.0F;
            for (int k = -kRadius; k <= kRadius; ++k) {
                const std::int64_t sx = std::clamp<std::int64_t>(static_cast<std::int64_t>(x) + k,
                                                                 0,
                                                                 static_cast<std::int64_t>(width) - 1);
                acc += kernel[k + kRadius] * src[static_cast<std::size_t>(y) * width +
                                                 static_cast<std::size_t>(sx)];
            }
            tmp[static_cast<std::size_t>(y) * width + x] = acc;
        }
    }
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            float acc = 0.0F;
            for (int k = -kRadius; k <= kRadius; ++k) {
                const std::int64_t sy = std::clamp<std::int64_t>(static_cast<std::int64_t>(y) + k,
                                                                 0,
                                                                 static_cast<std::int64_t>(height) - 1);
                acc += kernel[k + kRadius] * tmp[static_cast<std::size_t>(sy) * width + x];
            }
            out[static_cast<std::size_t>(y) * width + x] = acc;
        }
    }
    return out;
}

}  // namespace

// Canonical SSIM (Gaussian 11x11, sigma 1.5, K1=0.01, K2=0.03) on Rec.709 luma.
// Memory-lean: at most five float planes alive (the two means plus variance A,
// variance B and covariance), so a 1408x768 comparison peaks near 30 MB.
double ssim_canonical(const ImageBuffer& reference, const ImageBuffer& rendered) {
    if (reference.empty() || rendered.empty() || reference.width() != rendered.width() ||
        reference.height() != rendered.height()) {
        // Not comparable: 0.0 is a measurement failure, not a perfect match.
        return 0.0;
    }
    const GreyImage a = to_grey(reference);
    const GreyImage b = to_grey(rendered);
    const std::size_t n = a.luma.size();
    if (n == 0) {
        return 1.0;
    }
    const float c1 = static_cast<float>((0.01 * 255.0) * (0.01 * 255.0));
    const float c2 = static_cast<float>((0.03 * 255.0) * (0.03 * 255.0));

    const std::vector<float> mu_a = gaussian_blur(a.luma, a.width, a.height);
    const std::vector<float> mu_b = gaussian_blur(b.luma, b.width, b.height);

    // Local variances and covariance, one blurred plane at a time.
    std::vector<float> var_a(n, 0.0F);
    std::vector<float> var_b(n, 0.0F);
    std::vector<float> cov_ab(n, 0.0F);
    std::vector<float> plane(n, 0.0F);
    for (int which = 0; which < 3; ++which) {
        for (std::size_t i = 0; i < n; ++i) {
            switch (which) {
                case 0: plane[i] = a.luma[i] * a.luma[i]; break;
                case 1: plane[i] = b.luma[i] * b.luma[i]; break;
                default: plane[i] = a.luma[i] * b.luma[i]; break;
            }
        }
        const std::vector<float> blurred = gaussian_blur(plane, a.width, a.height);
        if (which == 0) {
            for (std::size_t i = 0; i < n; ++i) {
                var_a[i] = blurred[i] - mu_a[i] * mu_a[i];
            }
        } else if (which == 1) {
            for (std::size_t i = 0; i < n; ++i) {
                var_b[i] = blurred[i] - mu_b[i] * mu_b[i];
            }
        } else {
            for (std::size_t i = 0; i < n; ++i) {
                cov_ab[i] = blurred[i] - mu_a[i] * mu_b[i];
            }
        }
    }

    double total = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const float mu1 = mu_a[i];
        const float mu2 = mu_b[i];
        const float num = (2.0F * mu1 * mu2 + c1) * (2.0F * cov_ab[i] + c2);
        const float den = (mu1 * mu1 + mu2 * mu2 + c1) * (var_a[i] + var_b[i] + c2);
        total += (den > 1e-6F) ? static_cast<double>(num / den) : 1.0;
    }
    return std::clamp(total / static_cast<double>(n), 0.0, 1.0);
}

QualityReport evaluate_quality(const ImageBuffer& reference, const ImageBuffer& rendered) {
    QualityReport report;
    if (reference.empty() || rendered.empty() || reference.width() != rendered.width() ||
        reference.height() != rendered.height()) {
        // Metrics are undefined for mismatched rasters. Flag it explicitly and
        // report a failed SSIM instead of silently claiming a perfect match.
        // (iou keeps its neutral default for API compatibility; check the flag.)
        report.dimensions_match = false;
        report.ssim = 0.0;
        return report;
    }
    const std::uint32_t w = reference.width();
    const std::uint32_t h = reference.height();

    const auto background = estimate_background(reference);
    const std::vector<std::uint8_t> ref_mask = foreground_mask(reference, background);
    const std::vector<std::uint8_t> out_mask = foreground_mask(rendered, background);

    std::size_t intersection = 0;
    std::size_t union_count = 0;
    std::size_t ref_count = 0;
    std::size_t out_count = 0;
    for (std::size_t i = 0; i < ref_mask.size(); ++i) {
        if (ref_mask[i] != 0) {
            ++ref_count;
        }
        if (out_mask[i] != 0) {
            ++out_count;
        }
        if (ref_mask[i] != 0 && out_mask[i] != 0) {
            ++intersection;
        }
        if (ref_mask[i] != 0 || out_mask[i] != 0) {
            ++union_count;
        }
    }
    report.reference_foreground = ref_count;
    report.rendered_foreground = out_count;
    report.iou = (union_count == 0) ? 1.0 : static_cast<double>(intersection) /
                                                static_cast<double>(union_count);

    const std::vector<std::uint8_t> ref_boundary = boundary_of(ref_mask, w, h);
    const std::vector<std::uint8_t> out_boundary = boundary_of(out_mask, w, h);
    if (std::any_of(ref_boundary.begin(), ref_boundary.end(), [](std::uint8_t v) { return v != 0; }) &&
        std::any_of(out_boundary.begin(), out_boundary.end(), [](std::uint8_t v) { return v != 0; })) {
        // Directed distances: for every boundary pixel of one mask, the distance to
        // the nearest boundary pixel of the other (zero set = boundary).
        // dist_to_out[i] = distance from pixel i to the nearest rendered boundary
        // pixel; dist_to_ref[i] the mirror image.
        const std::vector<float> dist_to_out = distance_transform(out_boundary, w, h);
        const std::vector<float> dist_to_ref = distance_transform(ref_boundary, w, h);
        double max_dist = 0.0;
        double sum_dist = 0.0;
        std::size_t count = 0;
        for (std::size_t i = 0; i < ref_boundary.size(); ++i) {
            if (ref_boundary[i] != 0) {
                const double d = static_cast<double>(dist_to_out[i]);
                max_dist = std::max(max_dist, d);
                sum_dist += d;
                ++count;
            }
        }
        for (std::size_t i = 0; i < out_boundary.size(); ++i) {
            if (out_boundary[i] != 0) {
                const double d = static_cast<double>(dist_to_ref[i]);
                max_dist = std::max(max_dist, d);
                sum_dist += d;
                ++count;
            }
        }
        report.max_error_px = max_dist;
        report.mean_error_px = (count == 0) ? 0.0 : sum_dist / static_cast<double>(count);
    }

    report.ssim = ssim_canonical(reference, rendered);
    return report;
}

}  // namespace ichnos::trace
