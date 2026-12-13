#include "pixel_art.hpp"

#include <algorithm>
#include <map>
#include <numeric>
#include <queue>

namespace ichnos::trace::detail {

namespace {

[[nodiscard]] std::uint32_t pack_rgba(core::Color c) noexcept {
    return (static_cast<std::uint32_t>(c.r) << 24U) | (static_cast<std::uint32_t>(c.g) << 16U) |
           (static_cast<std::uint32_t>(c.b) << 8U) | static_cast<std::uint32_t>(c.a);
}

[[nodiscard]] bool same_rgba(core::Color a, core::Color b) noexcept {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

}  // namespace

std::uint32_t detect_pixel_scale(const ImageBuffer& image) noexcept {
    const std::uint32_t w = image.width();
    const std::uint32_t h = image.height();
    if (w < 2 || h < 2) {
        return 1U;
    }

    std::uint32_t gcd_val = 0U;

    // Horizontal run-lengths
    for (std::uint32_t y = 0; y < h; ++y) {
        std::uint32_t run = 1U;
        core::Color prev = image.pixel(0, y);
        for (std::uint32_t x = 1; x < w; ++x) {
            const core::Color cur = image.pixel(x, y);
            if (same_rgba(cur, prev)) {
                ++run;
            } else {
                gcd_val = (gcd_val == 0U) ? run : std::gcd(gcd_val, run);
                if (gcd_val == 1U) {
                    return 1U;
                }
                prev = cur;
                run = 1U;
            }
        }
        gcd_val = (gcd_val == 0U) ? run : std::gcd(gcd_val, run);
        if (gcd_val == 1U) {
            return 1U;
        }
    }

    // Vertical run-lengths
    for (std::uint32_t x = 0; x < w; ++x) {
        std::uint32_t run = 1U;
        core::Color prev = image.pixel(x, 0);
        for (std::uint32_t y = 1; y < h; ++y) {
            const core::Color cur = image.pixel(x, y);
            if (same_rgba(cur, prev)) {
                ++run;
            } else {
                gcd_val = (gcd_val == 0U) ? run : std::gcd(gcd_val, run);
                if (gcd_val == 1U) {
                    return 1U;
                }
                prev = cur;
                run = 1U;
            }
        }
        gcd_val = (gcd_val == 0U) ? run : std::gcd(gcd_val, run);
        if (gcd_val == 1U) {
            return 1U;
        }
    }

    if (gcd_val == 0U || (w % gcd_val != 0U) || (h % gcd_val != 0U)) {
        return 1U;
    }
    return gcd_val;
}

core::Expected<ImageBuffer> downsample_grid(const ImageBuffer& image, std::uint32_t scale) {
    if (scale <= 1U) {
        return image;
    }
    const std::uint32_t gw = std::max(1U, image.width() / scale);
    const std::uint32_t gh = std::max(1U, image.height() / scale);
    auto out_res = ImageBuffer::create(gw, gh, core::Color::transparent());
    if (!out_res) {
        return out_res;
    }
    ImageBuffer out = std::move(*out_res);
    const std::uint32_t off = scale / 2U;
    for (std::uint32_t gy = 0; gy < gh; ++gy) {
        const std::uint32_t sy = std::min(gy * scale + off, image.height() - 1U);
        for (std::uint32_t gx = 0; gx < gw; ++gx) {
            const std::uint32_t sx = std::min(gx * scale + off, image.width() - 1U);
            out.set_pixel(gx, gy, image.pixel(sx, sy));
        }
    }
    return out;
}

core::Expected<ImageBuffer> apply_scale2x(const ImageBuffer& image) {
    const std::uint32_t w = image.width();
    const std::uint32_t h = image.height();
    auto out_res = ImageBuffer::create(w * 2U, h * 2U, core::Color::transparent());
    if (!out_res) {
        return out_res;
    }
    ImageBuffer out = std::move(*out_res);

    auto at_clamped = [&](std::int64_t x, std::int64_t y) noexcept -> core::Color {
        const std::uint32_t cx =
            static_cast<std::uint32_t>(std::clamp<std::int64_t>(x, 0, static_cast<std::int64_t>(w) - 1));
        const std::uint32_t cy =
            static_cast<std::uint32_t>(std::clamp<std::int64_t>(y, 0, static_cast<std::int64_t>(h) - 1));
        return image.pixel(cx, cy);
    };

    for (std::uint32_t y = 0; y < h; ++y) {
        for (std::uint32_t x = 0; x < w; ++x) {
            const auto ix = static_cast<std::int64_t>(x);
            const auto iy = static_cast<std::int64_t>(y);
            const core::Color p = image.pixel(x, y);
            const core::Color a = at_clamped(ix, iy - 1);
            const core::Color b = at_clamped(ix + 1, iy);
            const core::Color c = at_clamped(ix - 1, iy);
            const core::Color d = at_clamped(ix, iy + 1);

            const bool ca = same_rgba(c, a);
            const bool cd = same_rgba(c, d);
            const bool ab = same_rgba(a, b);
            const bool bd = same_rgba(b, d);

            const core::Color p1 = (ca && !cd && !ab) ? a : p;
            const core::Color p2 = (ab && !ca && !bd) ? b : p;
            const core::Color p3 = (cd && !bd && !ca) ? c : p;
            const core::Color p4 = (bd && !ab && !cd) ? d : p;

            out.set_pixel(x * 2U, y * 2U, p1);
            out.set_pixel(x * 2U + 1U, y * 2U, p2);
            out.set_pixel(x * 2U, y * 2U + 1U, p3);
            out.set_pixel(x * 2U + 1U, y * 2U + 1U, p4);
        }
    }
    return out;
}

std::vector<SpriteColorRects> extract_merged_rects(const ImageBuffer& grid, double unit_scale,
                                                   const std::atomic<bool>* cancel_flag) {
    const std::uint32_t w = grid.width();
    const std::uint32_t h = grid.height();

    std::map<std::uint32_t, core::Color> palette_map;
    for (std::uint32_t y = 0; y < h; ++y) {
        for (std::uint32_t x = 0; x < w; ++x) {
            const core::Color c = grid.pixel(x, y);
            if (c.a >= 128U) {
                palette_map.try_emplace(pack_rgba(c), c);
            }
        }
    }

    std::vector<SpriteColorRects> result;
    result.reserve(palette_map.size());
    std::vector<std::uint8_t> visited(static_cast<std::size_t>(w) * h, 0U);

    for (const auto& [key, color] : palette_map) {
        if (cancel_flag != nullptr && cancel_flag->load(std::memory_order_relaxed)) {
            return result;
        }
        std::fill(visited.begin(), visited.end(), 0U);
        SpriteColorRects group;
        group.color = color;

        auto matches = [&](std::uint32_t px, std::uint32_t py) noexcept -> bool {
            const std::size_t idx = static_cast<std::size_t>(py) * w + px;
            if (visited[idx] != 0U) {
                return false;
            }
            return pack_rgba(grid.pixel(px, py)) == key;
        };

        for (std::uint32_t y = 0; y < h; ++y) {
            for (std::uint32_t x = 0; x < w; ++x) {
                if (!matches(x, y)) {
                    continue;
                }
                std::uint32_t rw = 1U;
                while (x + rw < w && matches(x + rw, y)) {
                    ++rw;
                }
                std::uint32_t rh = 1U;
                while (y + rh < h) {
                    bool row_ok = true;
                    for (std::uint32_t dx = 0; dx < rw; ++dx) {
                        if (!matches(x + dx, y + rh)) {
                            row_ok = false;
                            break;
                        }
                    }
                    if (!row_ok) {
                        break;
                    }
                    ++rh;
                }

                for (std::uint32_t dy = 0; dy < rh; ++dy) {
                    for (std::uint32_t dx = 0; dx < rw; ++dx) {
                        visited[static_cast<std::size_t>(y + dy) * w + (x + dx)] = 1U;
                    }
                }

                core::RectGeometry rect;
                rect.x = static_cast<double>(x) * unit_scale;
                rect.y = static_cast<double>(y) * unit_scale;
                rect.width = static_cast<double>(rw) * unit_scale;
                rect.height = static_cast<double>(rh) * unit_scale;
                group.rects.push_back(rect);
            }
        }

        if (!group.rects.empty()) {
            result.push_back(std::move(group));
        }
    }

    return result;
}

core::Expected<std::vector<SpriteFrameBox>> detect_sprite_frames(
    const ImageBuffer& sheet, const std::atomic<bool>* cancel_flag) {
    const std::uint32_t w = sheet.width();
    const std::uint32_t h = sheet.height();
    const std::size_t total = static_cast<std::size_t>(w) * h;
    std::vector<std::uint8_t> visited(total, 0U);
    std::queue<std::size_t> q;
    std::vector<SpriteFrameBox> boxes;

    for (std::uint32_t sy = 0; sy < h; ++sy) {
        if (cancel_flag != nullptr && cancel_flag->load(std::memory_order_relaxed)) {
            return core::Unexpected(core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
        }
        for (std::uint32_t sx = 0; sx < w; ++sx) {
            const std::size_t sidx = static_cast<std::size_t>(sy) * w + sx;
            if (visited[sidx] != 0U || sheet.pixel(sx, sy).a < 128U) {
                continue;
            }
            visited[sidx] = 1U;
            q.push(sidx);

            std::uint32_t min_x = sx;
            std::uint32_t max_x = sx;
            std::uint32_t min_y = sy;
            std::uint32_t max_y = sy;

            while (!q.empty()) {
                const std::size_t cur = q.front();
                q.pop();
                const std::uint32_t cx = static_cast<std::uint32_t>(cur % w);
                const std::uint32_t cy = static_cast<std::uint32_t>(cur / w);
                min_x = std::min(min_x, cx);
                max_x = std::max(max_x, cx);
                min_y = std::min(min_y, cy);
                max_y = std::max(max_y, cy);

                for (std::int32_t dy = -1; dy <= 1; ++dy) {
                    for (std::int32_t dx = -1; dx <= 1; ++dx) {
                        if (dx == 0 && dy == 0) {
                            continue;
                        }
                        const std::int64_t nx = static_cast<std::int64_t>(cx) + dx;
                        const std::int64_t ny = static_cast<std::int64_t>(cy) + dy;
                        if (nx < 0 || ny < 0 || nx >= static_cast<std::int64_t>(w) ||
                            ny >= static_cast<std::int64_t>(h)) {
                            continue;
                        }
                        const auto ux = static_cast<std::uint32_t>(nx);
                        const auto uy = static_cast<std::uint32_t>(ny);
                        const std::size_t nidx = static_cast<std::size_t>(uy) * w + ux;
                        if (visited[nidx] == 0U && sheet.pixel(ux, uy).a >= 128U) {
                            visited[nidx] = 1U;
                            q.push(nidx);
                        }
                    }
                }
            }

            boxes.push_back({min_x, min_y, max_x - min_x + 1U, max_y - min_y + 1U});
        }
    }

    // Merge overlapping bounding boxes deterministically.
    bool merged_any = true;
    while (merged_any) {
        merged_any = false;
        for (std::size_t i = 0; i < boxes.size(); ++i) {
            for (std::size_t j = i + 1; j < boxes.size(); ++j) {
                const auto& a = boxes[i];
                const auto& b = boxes[j];
                const bool overlap_x = a.x < b.x + b.width && b.x < a.x + a.width;
                const bool overlap_y = a.y < b.y + b.height && b.y < a.y + a.height;
                if (overlap_x && overlap_y) {
                    const std::uint32_t nx = std::min(a.x, b.x);
                    const std::uint32_t ny = std::min(a.y, b.y);
                    const std::uint32_t nr = std::max(a.x + a.width, b.x + b.width);
                    const std::uint32_t nb = std::max(a.y + a.height, b.y + b.height);
                    boxes[i] = {nx, ny, nr - nx, nb - ny};
                    boxes.erase(boxes.begin() + static_cast<std::ptrdiff_t>(j));
                    merged_any = true;
                    break;
                }
            }
            if (merged_any) {
                break;
            }
        }
    }

    std::sort(boxes.begin(), boxes.end(), [](const SpriteFrameBox& a, const SpriteFrameBox& b) {
        if (a.y != b.y) {
            return a.y < b.y;
        }
        return a.x < b.x;
    });

    return boxes;
}

core::Expected<ImageBuffer> crop_image(const ImageBuffer& image, const SpriteFrameBox& box) {
    if (box.width == 0 || box.height == 0 || box.x + box.width > image.width() ||
        box.y + box.height > image.height()) {
        return core::Unexpected(
            core::Error{core::ErrorCode::InvalidArgument, "Invalid crop region"});
    }
    auto out_res = ImageBuffer::create(box.width, box.height, core::Color::transparent());
    if (!out_res) {
        return out_res;
    }
    ImageBuffer out = std::move(*out_res);
    for (std::uint32_t y = 0; y < box.height; ++y) {
        for (std::uint32_t x = 0; x < box.width; ++x) {
            out.set_pixel(x, y, image.pixel(box.x + x, box.y + y));
        }
    }
    return out;
}

}  // namespace ichnos::trace::detail
