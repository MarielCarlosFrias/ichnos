#include "ichnos/core/types.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>

namespace ichnos::core {

namespace {

[[nodiscard]] std::string to_lower_ascii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char ch : sv) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return out;
}

[[nodiscard]] std::string_view trim_ascii(std::string_view sv) noexcept {
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front())) != 0) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back())) != 0) {
        sv.remove_suffix(1);
    }
    return sv;
}

[[nodiscard]] Expected<std::uint8_t> parse_hex_byte(std::string_view sv) {
    std::uint8_t val = 0;
    const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), val, 16);
    if (ec != std::errc{} || ptr != sv.data() + sv.size()) {
        return Unexpected(Error{ErrorCode::ParseError, "Invalid hex color component"});
    }
    return val;
}

[[nodiscard]] Expected<std::uint8_t> parse_hex_nibble(char ch) {
    std::uint8_t val = 0;
    const auto [ptr, ec] = std::from_chars(&ch, &ch + 1, val, 16);
    if (ec != std::errc{}) {
        return Unexpected(Error{ErrorCode::ParseError, "Invalid hex color nibble"});
    }
    return static_cast<std::uint8_t>(val * 17U);
}

struct NamedColor {
    std::string_view name;
    Color color;
};

constexpr std::array<NamedColor, 18> kNamedColors{{
    {"black", {0, 0, 0, 255}},
    {"white", {255, 255, 255, 255}},
    {"red", {255, 0, 0, 255}},
    {"green", {0, 128, 0, 255}},
    {"lime", {0, 255, 0, 255}},
    {"blue", {0, 0, 255, 255}},
    {"yellow", {255, 255, 0, 255}},
    {"cyan", {0, 255, 255, 255}},
    {"aqua", {0, 255, 255, 255}},
    {"magenta", {255, 0, 255, 255}},
    {"fuchsia", {255, 0, 255, 255}},
    {"gray", {128, 128, 128, 255}},
    {"grey", {128, 128, 128, 255}},
    {"silver", {192, 192, 192, 255}},
    {"maroon", {128, 0, 0, 255}},
    {"navy", {0, 0, 128, 255}},
    {"orange", {255, 165, 0, 255}},
    {"transparent", {0, 0, 0, 0}},
}};

}  // namespace

Rect Rect::united(const Rect& other) const noexcept {
    // Negative sizes mark the unset box; zero-width/height boxes (lines,
    // points) are real geometry and participate normally. Callers that
    // accumulate from scratch use std::optional (Document::object_bounds).
    if (width < 0.0 || height < 0.0) {
        return other;
    }
    if (other.width < 0.0 || other.height < 0.0) {
        return *this;
    }
    const double min_x = std::min(x, other.x);
    const double min_y = std::min(y, other.y);
    const double max_x = std::max(right(), other.right());
    const double max_y = std::max(bottom(), other.bottom());
    return {min_x, min_y, max_x - min_x, max_y - min_y};
}

Transform Transform::rotation(double degrees) noexcept {
    const double rad = degrees * std::numbers::pi / 180.0;
    const double cos_a = std::cos(rad);
    const double sin_a = std::sin(rad);
    return {cos_a, sin_a, -sin_a, cos_a, 0.0, 0.0};
}

Transform Transform::rotation_around(double degrees, double cx, double cy) noexcept {
    return translation(cx, cy).multiplied(rotation(degrees)).multiplied(translation(-cx, -cy));
}

Point Transform::apply(Point p) const noexcept {
    return {a * p.x + c * p.y + e, b * p.x + d * p.y + f};
}

Rect Transform::apply_bounds(const Rect& r) const noexcept {
    // Degenerate-but-valid boxes (zero-width vertical lines, zero-height
    // horizontals, points) must transform normally; only negative sizes are
    // invalid. is_empty() conflates the two and used to erase line bounds.
    if (r.width < 0.0 || r.height < 0.0) {
        return {};
    }
    const std::array<Point, 4> corners{{
        apply({r.x, r.y}),
        apply({r.right(), r.y}),
        apply({r.x, r.bottom()}),
        apply({r.right(), r.bottom()}),
    }};
    double min_x = corners[0].x;
    double max_x = corners[0].x;
    double min_y = corners[0].y;
    double max_y = corners[0].y;
    for (std::size_t i = 1; i < corners.size(); ++i) {
        min_x = std::min(min_x, corners[i].x);
        max_x = std::max(max_x, corners[i].x);
        min_y = std::min(min_y, corners[i].y);
        max_y = std::max(max_y, corners[i].y);
    }
    return {min_x, min_y, max_x - min_x, max_y - min_y};
}

Transform Transform::multiplied(const Transform& rhs) const noexcept {
    return {
        a * rhs.a + c * rhs.b,
        b * rhs.a + d * rhs.b,
        a * rhs.c + c * rhs.d,
        b * rhs.c + d * rhs.d,
        a * rhs.e + c * rhs.f + e,
        b * rhs.e + d * rhs.f + f,
    };
}

Transform Transform::inverted() const noexcept {
    const double det = a * d - b * c;
    if (std::abs(det) < 1e-12) {
        return identity();
    }
    const double inv = 1.0 / det;
    return {
        d * inv,
        -b * inv,
        -c * inv,
        a * inv,
        (c * f - d * e) * inv,
        (b * e - a * f) * inv,
    };
}

Expected<Color> Color::parse(std::string_view text) {
    const std::string lower = to_lower_ascii(trim_ascii(text));
    if (lower.empty()) {
        return Unexpected(Error{ErrorCode::ParseError, "Empty color string"});
    }

    if (lower.front() == '#') {
        const std::string_view hex(lower.data() + 1, lower.size() - 1);
        if (hex.size() == 3) {
            auto r_res = parse_hex_nibble(hex[0]);
            auto g_res = parse_hex_nibble(hex[1]);
            auto b_res = parse_hex_nibble(hex[2]);
            if (!r_res || !g_res || !b_res) {
                return Unexpected(Error{ErrorCode::ParseError, "Invalid #RGB color"});
            }
            return Color{*r_res, *g_res, *b_res, 255};
        }
        if (hex.size() == 6 || hex.size() == 8) {
            auto r_res = parse_hex_byte(hex.substr(0, 2));
            auto g_res = parse_hex_byte(hex.substr(2, 2));
            auto b_res = parse_hex_byte(hex.substr(4, 2));
            if (!r_res || !g_res || !b_res) {
                return Unexpected(Error{ErrorCode::ParseError, "Invalid #RRGGBB color"});
            }
            std::uint8_t alpha = 255;
            if (hex.size() == 8) {
                auto a_res = parse_hex_byte(hex.substr(6, 2));
                if (!a_res) {
                    return Unexpected(Error{ErrorCode::ParseError, "Invalid #RRGGBBAA alpha"});
                }
                alpha = *a_res;
            }
            return Color{*r_res, *g_res, *b_res, alpha};
        }
        return Unexpected(Error{ErrorCode::ParseError, "Unsupported hex color length"});
    }

    if (lower.starts_with("rgb(") && lower.back() == ')') {
        std::string_view body(lower.data() + 4, lower.size() - 5);
        std::array<std::uint8_t, 3> channels{};
        for (std::size_t i = 0; i < 3; ++i) {
            const std::size_t comma = body.find(',');
            if ((i < 2 && comma == std::string_view::npos) ||
                (i == 2 && comma != std::string_view::npos)) {
                return Unexpected(Error{ErrorCode::ParseError, "Malformed rgb() color"});
            }
            const std::string_view token =
                trim_ascii(i < 2 ? body.substr(0, comma) : body);
            int parsed = 0;
            const auto [ptr, ec] =
                std::from_chars(token.data(), token.data() + token.size(), parsed);
            if (ec != std::errc{} || ptr != token.data() + token.size() || parsed < 0 ||
                parsed > 255) {
                return Unexpected(Error{ErrorCode::ParseError, "rgb() channel out of range"});
            }
            channels[i] = static_cast<std::uint8_t>(parsed);
            if (i < 2) {
                body.remove_prefix(comma + 1);
            }
        }
        return Color{channels[0], channels[1], channels[2], 255};
    }

    for (const auto& entry : kNamedColors) {
        if (entry.name == lower) {
            return entry.color;
        }
    }

    return Unexpected(Error{ErrorCode::ParseError, "Unknown color: " + lower});
}

std::string Color::to_hex() const {
    std::array<char, 10> buf{};
    if (a == 255) {
        std::snprintf(buf.data(), buf.size(), "#%02x%02x%02x", r, g, b);
    } else {
        std::snprintf(buf.data(), buf.size(), "#%02x%02x%02x%02x", r, g, b, a);
    }
    return std::string(buf.data());
}

}  // namespace ichnos::core
