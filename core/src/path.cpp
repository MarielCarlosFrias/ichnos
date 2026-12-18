#include "ichnos/core/path.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <limits>
#include <numbers>
#include <sstream>

namespace ichnos::core {

namespace {

[[nodiscard]] bool is_command_char(char ch) noexcept {
    switch (ch) {
        case 'M':
        case 'm':
        case 'L':
        case 'l':
        case 'H':
        case 'h':
        case 'V':
        case 'v':
        case 'C':
        case 'c':
        case 'S':
        case 's':
        case 'Q':
        case 'q':
        case 'T':
        case 't':
        case 'A':
        case 'a':
        case 'Z':
        case 'z':
            return true;
        default:
            return false;
    }
}

class PathCursor {
public:
    explicit PathCursor(std::string_view input) noexcept : data_(input) {}

    void skip_separators() noexcept {
        while (pos_ < data_.size()) {
            const char ch = data_[pos_];
            if (std::isspace(static_cast<unsigned char>(ch)) != 0 || ch == ',') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    [[nodiscard]] bool at_end() const noexcept {
        return pos_ >= data_.size();
    }

    [[nodiscard]] char peek() const noexcept {
        return data_[pos_];
    }

    void advance() noexcept {
        ++pos_;
    }

    [[nodiscard]] bool has_number() const noexcept {
        if (pos_ >= data_.size()) {
            return false;
        }
        const char ch = data_[pos_];
        return (ch >= '0' && ch <= '9') || ch == '+' || ch == '-' || ch == '.';
    }

    [[nodiscard]] Expected<double> read_number() {
        skip_separators();
        if (pos_ >= data_.size()) {
            return Unexpected(Error{ErrorCode::ParseError, "Unexpected end of path data"});
        }
        const char* start = data_.data() + pos_;
        const char* end = data_.data() + data_.size();
        // std::from_chars does not accept a leading '+', but SVG path numbers do.
        const char* num_start = start;
        if (num_start != end && *num_start == '+') {
            ++num_start;
        }
        double val = 0.0;
        const auto [ptr, ec] = std::from_chars(num_start, end, val);
        if (ec != std::errc{} || ptr == num_start || !std::isfinite(val)) {
            return Unexpected(Error{ErrorCode::ParseError, "Invalid number in path data"});
        }
        pos_ = static_cast<std::size_t>(ptr - data_.data());
        return val;
    }

    [[nodiscard]] Expected<bool> read_flag() {
        skip_separators();
        if (pos_ >= data_.size()) {
            return Unexpected(Error{ErrorCode::ParseError, "Unexpected end reading arc flag"});
        }
        const char ch = data_[pos_];
        if (ch == '0') {
            ++pos_;
            return false;
        }
        if (ch == '1') {
            ++pos_;
            return true;
        }
        return Unexpected(Error{ErrorCode::ParseError, "Invalid arc flag in path data"});
    }

private:
    std::string_view data_;
    std::size_t pos_{0};
};

/// Converts an SVG elliptical arc to one or more cubic Bézier segments (W3C SVG F.6.5 / F.6.6).
void append_arc_as_cubics(PathData& out, Point p0, double rx, double ry, double x_axis_rot_deg,
                          bool large_arc, bool sweep, Point p1) {
    if (p0.x == p1.x && p0.y == p1.y) {
        return;
    }
    rx = std::abs(rx);
    ry = std::abs(ry);
    if (rx < 1e-9 || ry < 1e-9) {
        out.line_to(p1);
        return;
    }

    const double phi = x_axis_rot_deg * std::numbers::pi / 180.0;
    const double cos_phi = std::cos(phi);
    const double sin_phi = std::sin(phi);

    const double dx2 = (p0.x - p1.x) * 0.5;
    const double dy2 = (p0.y - p1.y) * 0.5;
    const double x1p = cos_phi * dx2 + sin_phi * dy2;
    const double y1p = -sin_phi * dx2 + cos_phi * dy2;

    double rx_sq = rx * rx;
    double ry_sq = ry * ry;
    const double x1p_sq = x1p * x1p;
    const double y1p_sq = y1p * y1p;

    const double lambda = x1p_sq / rx_sq + y1p_sq / ry_sq;
    if (lambda > 1.0) {
        const double scale = std::sqrt(lambda);
        rx *= scale;
        ry *= scale;
        rx_sq = rx * rx;
        ry_sq = ry * ry;
    }

    double num = rx_sq * ry_sq - rx_sq * y1p_sq - ry_sq * x1p_sq;
    const double den = rx_sq * y1p_sq + ry_sq * x1p_sq;
    if (num < 0.0) {
        num = 0.0;
    }
    const double factor = (den > 1e-18) ? std::sqrt(num / den) : 0.0;
    const double sign = (large_arc == sweep) ? -1.0 : 1.0;
    const double cxp = sign * factor * (rx * y1p / ry);
    const double cyp = sign * factor * (-ry * x1p / rx);

    const double cx = cos_phi * cxp - sin_phi * cyp + (p0.x + p1.x) * 0.5;
    const double cy = sin_phi * cxp + cos_phi * cyp + (p0.y + p1.y) * 0.5;

    auto vec_angle = [](double ux, double uy, double vx, double vy) -> double {
        const double dot = ux * vx + uy * vy;
        const double len = std::sqrt((ux * ux + uy * uy) * (vx * vx + vy * vy));
        if (len < 1e-18) {
            return 0.0;
        }
        const double ratio = std::clamp(dot / len, -1.0, 1.0);
        const double ang = std::acos(ratio);
        return (ux * vy - uy * vx < 0.0) ? -ang : ang;
    };

    const double ux = (x1p - cxp) / rx;
    const double uy = (y1p - cyp) / ry;
    const double vx = (-x1p - cxp) / rx;
    const double vy = (-y1p - cyp) / ry;

    const double theta1 = vec_angle(1.0, 0.0, ux, uy);
    double dtheta = vec_angle(ux, uy, vx, vy);
    if (!sweep && dtheta > 0.0) {
        dtheta -= 2.0 * std::numbers::pi;
    } else if (sweep && dtheta < 0.0) {
        dtheta += 2.0 * std::numbers::pi;
    }

    const int segments =
        std::max(1, static_cast<int>(std::ceil(std::abs(dtheta) / (std::numbers::pi * 0.5))));
    const double delta = dtheta / static_cast<double>(segments);
    const double alpha = (4.0 / 3.0) * std::tan(delta * 0.25);

    for (int i = 0; i < segments; ++i) {
        const double t1 = theta1 + static_cast<double>(i) * delta;
        const double t2 = t1 + delta;
        const double cos1 = std::cos(t1);
        const double sin1 = std::sin(t1);
        const double cos2 = std::cos(t2);
        const double sin2 = std::sin(t2);

        const double e1x = cos1 - alpha * sin1;
        const double e1y = sin1 + alpha * cos1;
        const double e2x = cos2 + alpha * sin2;
        const double e2y = sin2 - alpha * cos2;

        auto map_pt = [&](double ex, double ey) -> Point {
            const double px = rx * ex;
            const double py = ry * ey;
            return {cx + cos_phi * px - sin_phi * py, cy + sin_phi * px + cos_phi * py};
        };

        const Point c1 = map_pt(e1x, e1y);
        const Point c2 = map_pt(e2x, e2y);
        const Point end = (i + 1 == segments) ? p1 : map_pt(cos2, sin2);
        out.cubic_to(c1, c2, end);
    }
}

void format_number(std::string& out, double value, int precision) {
    if (std::abs(value) < 1e-9) {
        value = 0.0;
    }
    std::ostringstream oss;
    oss.imbue(std::locale::classic());
    oss.setf(std::ios::fixed);
    oss.precision(std::clamp(precision, 0, 8));
    oss << value;
    std::string s = oss.str();
    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0') {
            s.pop_back();
        }
        if (!s.empty() && s.back() == '.') {
            s.pop_back();
        }
    }
    if (s == "-0") {
        s = "0";
    }
    out += s;
}

}  // namespace

std::size_t PathData::node_count() const noexcept {
    std::size_t count = 0;
    for (const auto& seg : segments_) {
        if (seg.command != PathCommand::Close) {
            ++count;
        }
    }
    return count;
}

Rect PathData::bounding_box() const noexcept {
    if (segments_.empty()) {
        return {};
    }
    double min_x = std::numeric_limits<double>::infinity();
    double min_y = std::numeric_limits<double>::infinity();
    double max_x = -std::numeric_limits<double>::infinity();
    double max_y = -std::numeric_limits<double>::infinity();
    bool has_point = false;

    auto include = [&](Point p) {
        has_point = true;
        min_x = std::min(min_x, p.x);
        min_y = std::min(min_y, p.y);
        max_x = std::max(max_x, p.x);
        max_y = std::max(max_y, p.y);
    };

    for (const auto& seg : segments_) {
        switch (seg.command) {
            case PathCommand::MoveTo:
            case PathCommand::LineTo:
                include(seg.p1);
                break;
            case PathCommand::QuadTo:
                include(seg.p1);
                include(seg.p2);
                break;
            case PathCommand::CubicTo:
                include(seg.p1);
                include(seg.p2);
                include(seg.p3);
                break;
            case PathCommand::Close:
                break;
        }
    }

    if (!has_point) {
        return {};
    }
    return {min_x, min_y, max_x - min_x, max_y - min_y};
}

Expected<PathData> PathData::from_svg_d(std::string_view d, std::size_t max_segments) {
    PathData result;
    PathCursor cursor(d);
    Point current{0.0, 0.0};
    Point subpath_start{0.0, 0.0};
    Point last_cubic_ctrl{0.0, 0.0};
    Point last_quad_ctrl{0.0, 0.0};
    char prev_cmd = 0;
    char active_cmd = 0;

    while (true) {
        cursor.skip_separators();
        if (cursor.at_end()) {
            break;
        }
        if (result.segments().size() >= max_segments) {
            return Unexpected(
                Error{ErrorCode::LimitExceeded, "Path segment count exceeds configured limit"});
        }

        if (is_command_char(cursor.peek())) {
            active_cmd = cursor.peek();
            cursor.advance();
        } else if (active_cmd == 0 || !cursor.has_number()) {
            return Unexpected(Error{ErrorCode::ParseError, "Unexpected token in SVG path"});
        } else if (active_cmd == 'M') {
            active_cmd = 'L';
        } else if (active_cmd == 'm') {
            active_cmd = 'l';
        }

        const bool rel = (active_cmd >= 'a' && active_cmd <= 'z');
        const char upper = static_cast<char>(std::toupper(static_cast<unsigned char>(active_cmd)));

        auto abs_pt = [&](double x, double y) -> Point {
            return rel ? Point{current.x + x, current.y + y} : Point{x, y};
        };

        switch (upper) {
            case 'M': {
                auto x = cursor.read_number();
                auto y = cursor.read_number();
                if (!x || !y) {
                    return Unexpected(x ? y.error() : x.error());
                }
                current = abs_pt(*x, *y);
                subpath_start = current;
                result.move_to(current);
                active_cmd = rel ? 'l' : 'L';
                break;
            }
            case 'L': {
                auto x = cursor.read_number();
                auto y = cursor.read_number();
                if (!x || !y) {
                    return Unexpected(x ? y.error() : x.error());
                }
                current = abs_pt(*x, *y);
                result.line_to(current);
                break;
            }
            case 'H': {
                auto x = cursor.read_number();
                if (!x) {
                    return Unexpected(x.error());
                }
                current.x = rel ? (current.x + *x) : *x;
                result.line_to(current);
                break;
            }
            case 'V': {
                auto y = cursor.read_number();
                if (!y) {
                    return Unexpected(y.error());
                }
                current.y = rel ? (current.y + *y) : *y;
                result.line_to(current);
                break;
            }
            case 'C': {
                auto x1 = cursor.read_number();
                auto y1 = cursor.read_number();
                auto x2 = cursor.read_number();
                auto y2 = cursor.read_number();
                auto x = cursor.read_number();
                auto y = cursor.read_number();
                if (!x1 || !y1 || !x2 || !y2 || !x || !y) {
                    return Unexpected(Error{ErrorCode::ParseError, "Incomplete C command in path"});
                }
                const Point c1 = abs_pt(*x1, *y1);
                const Point c2 = abs_pt(*x2, *y2);
                current = abs_pt(*x, *y);
                last_cubic_ctrl = c2;
                result.cubic_to(c1, c2, current);
                break;
            }
            case 'S': {
                auto x2 = cursor.read_number();
                auto y2 = cursor.read_number();
                auto x = cursor.read_number();
                auto y = cursor.read_number();
                if (!x2 || !y2 || !x || !y) {
                    return Unexpected(Error{ErrorCode::ParseError, "Incomplete S command in path"});
                }
                const bool has_prev_cubic = (prev_cmd == 'C' || prev_cmd == 'c' ||
                                             prev_cmd == 'S' || prev_cmd == 's');
                const Point c1 =
                    has_prev_cubic
                        ? Point{2.0 * current.x - last_cubic_ctrl.x,
                                2.0 * current.y - last_cubic_ctrl.y}
                        : current;
                const Point c2 = abs_pt(*x2, *y2);
                current = abs_pt(*x, *y);
                last_cubic_ctrl = c2;
                result.cubic_to(c1, c2, current);
                break;
            }
            case 'Q': {
                auto x1 = cursor.read_number();
                auto y1 = cursor.read_number();
                auto x = cursor.read_number();
                auto y = cursor.read_number();
                if (!x1 || !y1 || !x || !y) {
                    return Unexpected(Error{ErrorCode::ParseError, "Incomplete Q command in path"});
                }
                const Point c = abs_pt(*x1, *y1);
                current = abs_pt(*x, *y);
                last_quad_ctrl = c;
                result.quad_to(c, current);
                break;
            }
            case 'T': {
                auto x = cursor.read_number();
                auto y = cursor.read_number();
                if (!x || !y) {
                    return Unexpected(Error{ErrorCode::ParseError, "Incomplete T command in path"});
                }
                const bool has_prev_quad = (prev_cmd == 'Q' || prev_cmd == 'q' ||
                                            prev_cmd == 'T' || prev_cmd == 't');
                const Point c =
                    has_prev_quad
                        ? Point{2.0 * current.x - last_quad_ctrl.x,
                                2.0 * current.y - last_quad_ctrl.y}
                        : current;
                current = abs_pt(*x, *y);
                last_quad_ctrl = c;
                result.quad_to(c, current);
                break;
            }
            case 'A': {
                auto rx = cursor.read_number();
                auto ry = cursor.read_number();
                auto rot = cursor.read_number();
                auto large_arc = cursor.read_flag();
                auto sweep = cursor.read_flag();
                auto x = cursor.read_number();
                auto y = cursor.read_number();
                if (!rx || !ry || !rot || !large_arc || !sweep || !x || !y) {
                    return Unexpected(Error{ErrorCode::ParseError, "Incomplete A command in path"});
                }
                const Point end = abs_pt(*x, *y);
                append_arc_as_cubics(result, current, *rx, *ry, *rot, *large_arc, *sweep, end);
                current = end;
                break;
            }
            case 'Z': {
                result.close();
                current = subpath_start;
                break;
            }
            default:
                return Unexpected(Error{ErrorCode::ParseError, "Unsupported path command"});
        }
        prev_cmd = upper;
    }

    return result;
}

std::string PathData::to_svg_d(int precision) const {
    std::string out;
    out.reserve(segments_.size() * 16);
    for (std::size_t i = 0; i < segments_.size(); ++i) {
        if (i > 0) {
            out.push_back(' ');
        }
        const auto& seg = segments_[i];
        switch (seg.command) {
            case PathCommand::MoveTo:
                out.push_back('M');
                format_number(out, seg.p1.x, precision);
                out.push_back(' ');
                format_number(out, seg.p1.y, precision);
                break;
            case PathCommand::LineTo:
                out.push_back('L');
                format_number(out, seg.p1.x, precision);
                out.push_back(' ');
                format_number(out, seg.p1.y, precision);
                break;
            case PathCommand::QuadTo:
                out.push_back('Q');
                format_number(out, seg.p1.x, precision);
                out.push_back(' ');
                format_number(out, seg.p1.y, precision);
                out.push_back(' ');
                format_number(out, seg.p2.x, precision);
                out.push_back(' ');
                format_number(out, seg.p2.y, precision);
                break;
            case PathCommand::CubicTo:
                out.push_back('C');
                format_number(out, seg.p1.x, precision);
                out.push_back(' ');
                format_number(out, seg.p1.y, precision);
                out.push_back(' ');
                format_number(out, seg.p2.x, precision);
                out.push_back(' ');
                format_number(out, seg.p2.y, precision);
                out.push_back(' ');
                format_number(out, seg.p3.x, precision);
                out.push_back(' ');
                format_number(out, seg.p3.y, precision);
                break;
            case PathCommand::Close:
                out.push_back('Z');
                break;
        }
    }
    return out;
}

}  // namespace ichnos::core
