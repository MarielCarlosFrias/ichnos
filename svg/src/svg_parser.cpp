#include "ichnos/svg/svg_io.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "ichnos/core/numeric.hpp"

namespace ichnos::svg {

namespace {

[[nodiscard]] std::string to_lower(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char ch : sv) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return out;
}

[[nodiscard]] std::string_view trim(std::string_view sv) noexcept {
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front())) != 0) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back())) != 0) {
        sv.remove_suffix(1);
    }
    return sv;
}

[[nodiscard]] bool iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] bool istarts_with(std::string_view text, std::string_view prefix) noexcept {
    if (text.size() < prefix.size()) {
        return false;
    }
    return iequals(text.substr(0, prefix.size()), prefix);
}

[[nodiscard]] std::string unescape_xml(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '&') {
            const std::string_view rest = text.substr(i);
            if (rest.starts_with("&amp;")) {
                out.push_back('&');
                i += 4;
                continue;
            }
            if (rest.starts_with("&lt;")) {
                out.push_back('<');
                i += 3;
                continue;
            }
            if (rest.starts_with("&gt;")) {
                out.push_back('>');
                i += 3;
                continue;
            }
            if (rest.starts_with("&quot;")) {
                out.push_back('"');
                i += 5;
                continue;
            }
            if (rest.starts_with("&apos;")) {
                out.push_back('\'');
                i += 5;
                continue;
            }
            // Numeric character reference: &#DEC; or &#xHEX;. Real-world SVGs
            // encode non-ASCII text this way; leaving it literal corrupts the
            // glyph. Invalid code points (surrogates, > U+10FFFF, no digits,
            // missing ';') fall through and are emitted verbatim.
            if (rest.size() > 3 && rest[1] == '#') {
                std::size_t j = 2;
                unsigned base = 10;
                if (rest.size() > 4 && (rest[2] == 'x' || rest[2] == 'X')) {
                    base = 16;
                    j = 3;
                }
                std::size_t k = j;
                unsigned long long code = 0;
                bool any_digit = false;
                bool valid = true;
                while (k < rest.size() && rest[k] != ';') {
                    const char c = rest[k];
                    unsigned digit = 0;
                    if (c >= '0' && c <= '9') {
                        digit = static_cast<unsigned>(c - '0');
                    } else if (base == 16 && c >= 'a' && c <= 'f') {
                        digit = static_cast<unsigned>(c - 'a' + 10);
                    } else if (base == 16 && (c == 'x' || c == 'X')) {
                        valid = false;  // second 'x' — malformed
                        break;
                    } else if (base == 16 && c >= 'A' && c <= 'F') {
                        digit = static_cast<unsigned>(c - 'A' + 10);
                    } else {
                        valid = false;
                        break;
                    }
                    code = code * base + digit;
                    if (code > 0x10FFFFULL) {
                        valid = false;
                        break;
                    }
                    ++k;
                    any_digit = true;
                }
                if (valid && any_digit && k < rest.size() && rest[k] == ';' && code > 0 &&
                    !(code >= 0xD800ULL && code <= 0xDFFFULL)) {
                    unsigned long long cp = code;
                    if (cp < 0x80ULL) {
                        out.push_back(static_cast<char>(cp));
                    } else if (cp < 0x800ULL) {
                        out.push_back(static_cast<char>(0xC0ULL | (cp >> 6)));
                        out.push_back(static_cast<char>(0x80ULL | (cp & 0x3FULL)));
                    } else if (cp < 0x10000ULL) {
                        out.push_back(static_cast<char>(0xE0ULL | (cp >> 12)));
                        out.push_back(static_cast<char>(0x80ULL | ((cp >> 6) & 0x3FULL)));
                        out.push_back(static_cast<char>(0x80ULL | (cp & 0x3FULL)));
                    } else {
                        out.push_back(static_cast<char>(0xF0ULL | (cp >> 18)));
                        out.push_back(static_cast<char>(0x80ULL | ((cp >> 12) & 0x3FULL)));
                        out.push_back(static_cast<char>(0x80ULL | ((cp >> 6) & 0x3FULL)));
                        out.push_back(static_cast<char>(0x80ULL | (cp & 0x3FULL)));
                    }
                    i += k;  // land on ';'; the loop increment steps past it
                    continue;
                }
            }
        }
        out.push_back(text[i]);
    }
    return out;
}

[[nodiscard]] core::Expected<double> parse_number(std::string_view sv) {
    sv = trim(sv);
    if (sv.empty()) {
        return core::Unexpected(core::Error{core::ErrorCode::ParseError, "Empty numeric value"});
    }
    // Strip common SVG unit suffixes (px, pt, etc.) or '%' handled separately.
    while (!sv.empty() && std::isalpha(static_cast<unsigned char>(sv.back())) != 0) {
        sv.remove_suffix(1);
    }
    // Portable parsing: libc++ (macOS) has no floating-point std::from_chars.
    double val = 0.0;
    if (!core::parse_double(sv, val)) {
        return core::Unexpected(core::Error{core::ErrorCode::ParseError, "Invalid numeric value"});
    }
    return val;
}

[[nodiscard]] double parse_number_or(std::string_view sv, double fallback) noexcept {
    auto res = parse_number(sv);
    return res ? *res : fallback;
}

[[nodiscard]] double parse_offset(std::string_view sv) noexcept {
    sv = trim(sv);
    if (!sv.empty() && sv.back() == '%') {
        sv.remove_suffix(1);
        return std::clamp(parse_number_or(sv, 0.0) / 100.0, 0.0, 1.0);
    }
    return std::clamp(parse_number_or(sv, 0.0), 0.0, 1.0);
}

[[nodiscard]] std::vector<double> parse_number_list(std::string_view sv) {
    std::vector<double> vals;
    std::size_t pos = 0;
    while (pos < sv.size()) {
        while (pos < sv.size() &&
               (std::isspace(static_cast<unsigned char>(sv[pos])) != 0 || sv[pos] == ',')) {
            ++pos;
        }
        if (pos >= sv.size()) {
            break;
        }
        // Scan one token then parse it portably (no floating-point
        // std::from_chars on libc++/macOS); stop at the first invalid token.
        const std::size_t stop = core::scan_number_token(sv, pos);
        if (stop == pos) {
            break;
        }
        double v = 0.0;
        if (!core::parse_double(sv.substr(pos, stop - pos), v)) {
            break;
        }
        vals.push_back(v);
        pos = stop;
    }
    return vals;
}

[[nodiscard]] core::Expected<core::Paint> parse_paint(std::string_view sv) {
    sv = trim(sv);
    if (sv.empty() || iequals(sv, "none")) {
        return core::Paint{core::NoPaint{}};
    }
    if (sv.starts_with("url(#") && sv.back() == ')') {
        std::string id(sv.substr(5, sv.size() - 6));
        return core::Paint{core::GradientRef{std::move(id)}};
    }
    auto c = core::Color::parse(sv);
    if (!c) {
        return core::Unexpected(c.error());
    }
    return core::Paint{*c};
}

[[nodiscard]] core::Transform parse_transform(std::string_view text) {
    core::Transform result = core::Transform::identity();
    std::size_t pos = 0;
    while (pos < text.size()) {
        while (pos < text.size() &&
               (std::isspace(static_cast<unsigned char>(text[pos])) != 0 || text[pos] == ',')) {
            ++pos;
        }
        if (pos >= text.size()) {
            break;
        }
        const std::size_t open_paren = text.find('(', pos);
        if (open_paren == std::string_view::npos) {
            break;
        }
        const std::size_t close_paren = text.find(')', open_paren + 1);
        if (close_paren == std::string_view::npos) {
            break;
        }
        const std::string_view fn = trim(text.substr(pos, open_paren - pos));
        const std::vector<double> args =
            parse_number_list(text.substr(open_paren + 1, close_paren - open_paren - 1));

        core::Transform op = core::Transform::identity();
        if (iequals(fn, "matrix") && args.size() == 6) {
            op = core::Transform{args[0], args[1], args[2], args[3], args[4], args[5]};
        } else if (iequals(fn, "translate") && !args.empty()) {
            const double tx = args[0];
            const double ty = (args.size() >= 2) ? args[1] : 0.0;
            op = core::Transform::translation(tx, ty);
        } else if (iequals(fn, "scale") && !args.empty()) {
            const double sx = args[0];
            const double sy = (args.size() >= 2) ? args[1] : sx;
            op = core::Transform::scaling(sx, sy);
        } else if (iequals(fn, "rotate") && !args.empty()) {
            if (args.size() >= 3) {
                op = core::Transform::rotation_around(args[0], args[1], args[2]);
            } else {
                op = core::Transform::rotation(args[0]);
            }
        }
        result = result.multiplied(op);
        pos = close_paren + 1;
    }
    return result;
}

using AttrMap = std::unordered_map<std::string, std::string>;

void apply_style_property(std::string_view key, std::string_view val, core::Style& style) {
    if (iequals(key, "fill")) {
        if (auto p = parse_paint(val)) {
            style.fill = *p;
        }
    } else if (iequals(key, "stroke")) {
        if (auto p = parse_paint(val)) {
            style.stroke = *p;
        }
    } else if (iequals(key, "stroke-width")) {
        if (auto n = parse_number(val); n && *n >= 0.0) {
            style.stroke_width = *n;
        }
    } else if (iequals(key, "opacity")) {
        if (auto n = parse_number(val)) {
            style.opacity = std::clamp(*n, 0.0, 1.0);
        }
    } else if (iequals(key, "fill-opacity")) {
        if (auto n = parse_number(val)) {
            style.fill_opacity = std::clamp(*n, 0.0, 1.0);
        }
    } else if (iequals(key, "stroke-opacity")) {
        if (auto n = parse_number(val)) {
            style.stroke_opacity = std::clamp(*n, 0.0, 1.0);
        }
    } else if (iequals(key, "fill-rule")) {
        if (iequals(val, "evenodd")) {
            style.fill_rule = core::FillRule::EvenOdd;
        } else if (iequals(val, "nonzero")) {
            style.fill_rule = core::FillRule::NonZero;
        }
    } else if (iequals(key, "stroke-linecap")) {
        if (iequals(val, "round")) {
            style.stroke_linecap = core::LineCap::Round;
        } else if (iequals(val, "square")) {
            style.stroke_linecap = core::LineCap::Square;
        } else if (iequals(val, "butt")) {
            style.stroke_linecap = core::LineCap::Butt;
        }
    } else if (iequals(key, "stroke-linejoin")) {
        if (iequals(val, "round")) {
            style.stroke_linejoin = core::LineJoin::Round;
        } else if (iequals(val, "bevel")) {
            style.stroke_linejoin = core::LineJoin::Bevel;
        } else if (iequals(val, "miter")) {
            style.stroke_linejoin = core::LineJoin::Miter;
        }
    } else if (iequals(key, "shape-rendering")) {
        if (iequals(val, "crispEdges")) {
            style.shape_rendering_crisp = true;
        }
    }
}

core::Style parse_style(const AttrMap& attrs, const core::Style& inherited) {
    core::Style style = inherited;
    // `opacity` is NOT an inherited SVG property (unlike fill/stroke and their
    // opacities): it applies to the element as a whole and is composited as one
    // group. Inheriting it made the renderer apply a group's opacity once on the
    // group and again on every child (a 0.5 group rendered children at 0.25).
    // Reset it so only an element's own opacity attribute takes effect.
    style.opacity = 1.0;
    for (const auto& [k, v] : attrs) {
        if (k != "style") {
            apply_style_property(k, v, style);
        }
    }
    if (const auto it = attrs.find("style"); it != attrs.end()) {
        std::string_view css = it->second;
        while (!css.empty()) {
            const std::size_t semi = css.find(';');
            const std::string_view decl = (semi == std::string_view::npos) ? css : css.substr(0, semi);
            const std::size_t colon = decl.find(':');
            if (colon != std::string_view::npos) {
                apply_style_property(trim(decl.substr(0, colon)), trim(decl.substr(colon + 1)), style);
            }
            if (semi == std::string_view::npos) {
                break;
            }
            css.remove_prefix(semi + 1);
        }
    }
    return style;
}

class XmlScanner {
public:
    XmlScanner(std::string_view input, const SvgLimits& limits, SvgParseResult& result)
        : input_(input), limits_(limits), result_(result) {}

    [[nodiscard]] core::Expected<void> parse() {
        bool found_svg_root = false;

        while (pos_ < input_.size()) {
            const std::size_t lt = input_.find('<', pos_);
            if (lt == std::string_view::npos) {
                break;
            }
            pos_ = lt;

            if (input_.substr(pos_).starts_with("<!--")) {
                const std::size_t end_comment = input_.find("-->", pos_ + 4);
                if (end_comment == std::string_view::npos) {
                    return core::Unexpected(
                        core::Error{core::ErrorCode::ParseError, "Unterminated XML comment"});
                }
                pos_ = end_comment + 3;
                continue;
            }
            if (input_.substr(pos_).starts_with("<?")) {
                const std::size_t end_pi = input_.find("?>", pos_ + 2);
                if (end_pi == std::string_view::npos) {
                    return core::Unexpected(
                        core::Error{core::ErrorCode::ParseError, "Unterminated XML PI"});
                }
                pos_ = end_pi + 2;
                continue;
            }
            if (istarts_with(input_.substr(pos_), "<!DOCTYPE") ||
                istarts_with(input_.substr(pos_), "<!ENTITY")) {
                return core::Unexpected(core::Error{
                    core::ErrorCode::SecurityViolation,
                    "DOCTYPE and ENTITY declarations are forbidden for security (XXE)"});
            }
            if (input_.substr(pos_).starts_with("<![CDATA[")) {
                const std::size_t end_cdata = input_.find("]]>", pos_ + 9);
                if (end_cdata == std::string_view::npos) {
                    return core::Unexpected(
                        core::Error{core::ErrorCode::ParseError, "Unterminated CDATA"});
                }
                pos_ = end_cdata + 3;
                continue;
            }
            if (input_.substr(pos_).starts_with("</")) {
                auto close_res = parse_closing_tag();
                if (!close_res) {
                    return close_res;
                }
                continue;
            }

            auto open_res = parse_opening_tag(found_svg_root);
            if (!open_res) {
                return open_res;
            }
        }

        if (!found_svg_root) {
            return core::Unexpected(
                core::Error{core::ErrorCode::ParseError, "Missing <svg> root element"});
        }
        if (!stack_.empty()) {
            return core::Unexpected(
                core::Error{core::ErrorCode::ParseError, "Unclosed XML element in SVG"});
        }
        return {};
    }

private:
    struct StackFrame {
        std::string tag;
        core::ObjectId group_id{};
        core::Style style{};
        bool is_defs{false};
        bool is_ignored_subtree{false};
        std::string active_gradient_id;
        bool active_gradient_is_radial{false};
    };

    std::string_view input_;
    std::size_t pos_{0};
    const SvgLimits& limits_;
    SvgParseResult& result_;
    std::vector<StackFrame> stack_;
    std::size_t node_count_{0};
    std::unordered_map<std::string, core::LinearGradient> linear_grads_;
    std::unordered_map<std::string, core::RadialGradient> radial_grads_;

    [[nodiscard]] core::Expected<void> parse_closing_tag() {
        pos_ += 2;  // skip "</"
        const std::size_t name_start = pos_;
        while (pos_ < input_.size() && input_[pos_] != '>' &&
               std::isspace(static_cast<unsigned char>(input_[pos_])) == 0) {
            ++pos_;
        }
        const std::string tag = to_lower(input_.substr(name_start, pos_ - name_start));
        while (pos_ < input_.size() && input_[pos_] != '>') {
            ++pos_;
        }
        if (pos_ >= input_.size()) {
            return core::Unexpected(
                core::Error{core::ErrorCode::ParseError, "Unterminated closing tag"});
        }
        ++pos_;  // skip '>'

        if (stack_.empty() || stack_.back().tag != tag) {
            return core::Unexpected(
                core::Error{core::ErrorCode::ParseError, "Mismatched closing tag: </" + tag + ">"});
        }

        if (!stack_.back().active_gradient_id.empty()) {
            if (stack_.back().active_gradient_is_radial) {
                result_.document.set_gradient(radial_grads_[stack_.back().active_gradient_id]);
            } else {
                result_.document.set_gradient(linear_grads_[stack_.back().active_gradient_id]);
            }
        }
        stack_.pop_back();
        return {};
    }

    [[nodiscard]] core::Expected<void> parse_opening_tag(bool& found_svg_root) {
        ++pos_;  // skip '<'
        const std::size_t name_start = pos_;
        while (pos_ < input_.size() && input_[pos_] != '>' && input_[pos_] != '/' &&
               std::isspace(static_cast<unsigned char>(input_[pos_])) == 0) {
            ++pos_;
        }
        if (pos_ == name_start || pos_ >= input_.size()) {
            return core::Unexpected(core::Error{core::ErrorCode::ParseError, "Malformed XML tag"});
        }
        const std::string tag = to_lower(input_.substr(name_start, pos_ - name_start));

        AttrMap attrs;
        bool self_closing = false;
        while (pos_ < input_.size()) {
            while (pos_ < input_.size() &&
                   std::isspace(static_cast<unsigned char>(input_[pos_])) != 0) {
                ++pos_;
            }
            if (pos_ >= input_.size()) {
                return core::Unexpected(
                    core::Error{core::ErrorCode::ParseError, "Unterminated XML tag"});
            }
            if (input_[pos_] == '/') {
                self_closing = true;
                ++pos_;
                while (pos_ < input_.size() &&
                       std::isspace(static_cast<unsigned char>(input_[pos_])) != 0) {
                    ++pos_;
                }
                if (pos_ >= input_.size() || input_[pos_] != '>') {
                    return core::Unexpected(
                        core::Error{core::ErrorCode::ParseError, "Expected '>' after '/'"});
                }
                ++pos_;
                break;
            }
            if (input_[pos_] == '>') {
                ++pos_;
                break;
            }

            const std::size_t attr_start = pos_;
            while (pos_ < input_.size() && input_[pos_] != '=' && input_[pos_] != '>' &&
                   input_[pos_] != '/' &&
                   std::isspace(static_cast<unsigned char>(input_[pos_])) == 0) {
                ++pos_;
            }
            const std::string attr_name = to_lower(input_.substr(attr_start, pos_ - attr_start));
            while (pos_ < input_.size() &&
                   std::isspace(static_cast<unsigned char>(input_[pos_])) != 0) {
                ++pos_;
            }
            std::string attr_val;
            if (pos_ < input_.size() && input_[pos_] == '=') {
                ++pos_;
                while (pos_ < input_.size() &&
                       std::isspace(static_cast<unsigned char>(input_[pos_])) != 0) {
                    ++pos_;
                }
                if (pos_ < input_.size() && (input_[pos_] == '"' || input_[pos_] == '\'')) {
                    const char quote = input_[pos_++];
                    const std::size_t val_start = pos_;
                    while (pos_ < input_.size() && input_[pos_] != quote) {
                        ++pos_;
                    }
                    if (pos_ >= input_.size()) {
                        return core::Unexpected(
                            core::Error{core::ErrorCode::ParseError, "Unterminated attribute"});
                    }
                    attr_val = unescape_xml(input_.substr(val_start, pos_ - val_start));
                    ++pos_;
                }
            }

            // Security sanitization on attributes.
            if (attr_name.starts_with("on")) {
                result_.warnings.push_back("Stripped event handler attribute: " + attr_name);
                continue;
            }
            if ((attr_name == "href" || attr_name == "xlink:href") && !attr_val.empty() &&
                attr_val.front() != '#') {
                result_.warnings.push_back("Stripped external href attribute: " + attr_val);
                continue;
            }
            attrs.emplace(attr_name, std::move(attr_val));
        }

        ++node_count_;
        if (node_count_ > limits_.max_node_count) {
            return core::Unexpected(
                core::Error{core::ErrorCode::LimitExceeded, "SVG node count exceeds limit"});
        }
        if (stack_.size() >= limits_.max_nesting_depth) {
            return core::Unexpected(
                core::Error{core::ErrorCode::LimitExceeded, "SVG nesting depth exceeds limit"});
        }

        const bool parent_ignored = !stack_.empty() && stack_.back().is_ignored_subtree;
        if (parent_ignored || tag == "script" || tag == "foreignobject") {
            if (!parent_ignored) {
                result_.warnings.push_back("Stripped unsafe element: <" + tag + ">");
            }
            if (!self_closing) {
                stack_.push_back(StackFrame{tag, {}, {}, false, true, "", false});
            }
            return {};
        }

        const core::Style inherited_style =
            stack_.empty() ? core::Style{} : stack_.back().style;
        const core::ObjectId parent_group =
            stack_.empty() ? result_.document.root_id() : stack_.back().group_id;
        const bool in_defs = !stack_.empty() && stack_.back().is_defs;

        StackFrame frame;
        frame.tag = tag;
        frame.group_id = parent_group;
        frame.style = parse_style(attrs, inherited_style);
        frame.is_defs = in_defs || (tag == "defs");

        if (tag == "svg" && !found_svg_root) {
            found_svg_root = true;
            frame.group_id = result_.document.root_id();
            double w = 512.0;
            double h = 512.0;
            core::ViewBox vb{0.0, 0.0, 512.0, 512.0};
            if (const auto it = attrs.find("viewbox"); it != attrs.end()) {
                const auto nums = parse_number_list(it->second);
                if (nums.size() == 4 && nums[2] > 0.0 && nums[3] > 0.0) {
                    vb = {nums[0], nums[1], nums[2], nums[3]};
                    w = nums[2];
                    h = nums[3];
                }
            }
            if (const auto it = attrs.find("width"); it != attrs.end()) {
                if (auto n = parse_number(it->second); n && *n > 0.0) {
                    w = *n;
                }
            }
            if (const auto it = attrs.find("height"); it != attrs.end()) {
                if (auto n = parse_number(it->second); n && *n > 0.0) {
                    h = *n;
                }
            }
            if (w > limits_.max_dimension || h > limits_.max_dimension ||
                vb.width > limits_.max_dimension || vb.height > limits_.max_dimension) {
                return core::Unexpected(
                    core::Error{core::ErrorCode::LimitExceeded, "SVG dimensions exceed limit"});
            }
            result_.document.set_dimensions(w, h, vb);
        } else if (tag == "lineargradient") {
            core::LinearGradient lg;
            lg.id = attrs.contains("id") ? attrs.at("id") : "";
            lg.x1 = attrs.contains("x1") ? parse_offset(attrs.at("x1")) : 0.0;
            lg.y1 = attrs.contains("y1") ? parse_offset(attrs.at("y1")) : 0.0;
            lg.x2 = attrs.contains("x2") ? parse_offset(attrs.at("x2")) : 1.0;
            lg.y2 = attrs.contains("y2") ? parse_offset(attrs.at("y2")) : 0.0;
            lg.user_space_on_use =
                attrs.contains("gradientunits") && iequals(attrs.at("gradientunits"), "userSpaceOnUse");
            if (!lg.id.empty()) {
                linear_grads_[lg.id] = lg;
                frame.active_gradient_id = lg.id;
                frame.active_gradient_is_radial = false;
                if (self_closing) {
                    result_.document.set_gradient(lg);
                }
            }
        } else if (tag == "radialgradient") {
            core::RadialGradient rg;
            rg.id = attrs.contains("id") ? attrs.at("id") : "";
            rg.cx = attrs.contains("cx") ? parse_offset(attrs.at("cx")) : 0.5;
            rg.cy = attrs.contains("cy") ? parse_offset(attrs.at("cy")) : 0.5;
            rg.r = attrs.contains("r") ? parse_offset(attrs.at("r")) : 0.5;
            rg.fx = attrs.contains("fx") ? parse_offset(attrs.at("fx")) : rg.cx;
            rg.fy = attrs.contains("fy") ? parse_offset(attrs.at("fy")) : rg.cy;
            rg.user_space_on_use =
                attrs.contains("gradientunits") && iequals(attrs.at("gradientunits"), "userSpaceOnUse");
            if (!rg.id.empty()) {
                radial_grads_[rg.id] = rg;
                frame.active_gradient_id = rg.id;
                frame.active_gradient_is_radial = true;
                if (self_closing) {
                    result_.document.set_gradient(rg);
                }
            }
        } else if (tag == "stop" && !stack_.empty() && !stack_.back().active_gradient_id.empty()) {
            core::GradientStop stop;
            stop.offset = attrs.contains("offset") ? parse_offset(attrs.at("offset")) : 0.0;
            if (attrs.contains("stop-color")) {
                if (auto c = core::Color::parse(attrs.at("stop-color"))) {
                    stop.color = *c;
                }
            }
            if (attrs.contains("stop-opacity")) {
                stop.opacity = std::clamp(parse_number_or(attrs.at("stop-opacity"), 1.0), 0.0, 1.0);
            }
            // A stop can also carry its colour in the CSS `style` attribute
            // (style="stop-color:#fff;stop-opacity:.5"); presentation attributes
            // win, so only fill in what the attributes did not set.
            if (const auto sit = attrs.find("style"); sit != attrs.end()) {
                std::string_view css = sit->second;
                bool have_color = attrs.contains("stop-color");
                bool have_opacity = attrs.contains("stop-opacity");
                while (!css.empty()) {
                    const std::size_t semi = css.find(';');
                    const std::string_view decl =
                        (semi == std::string_view::npos) ? css : css.substr(0, semi);
                    const std::size_t colon = decl.find(':');
                    if (colon != std::string_view::npos) {
                        const auto key = trim(decl.substr(0, colon));
                        const auto val = trim(decl.substr(colon + 1));
                        if (!have_color && iequals(key, "stop-color")) {
                            if (auto c = core::Color::parse(val)) {
                                stop.color = *c;
                                have_color = true;
                            }
                        } else if (!have_opacity && iequals(key, "stop-opacity")) {
                            stop.opacity =
                                std::clamp(parse_number_or(val, 1.0), 0.0, 1.0);
                            have_opacity = true;
                        }
                    }
                    if (semi == std::string_view::npos) {
                        break;
                    }
                    css.remove_prefix(semi + 1);
                }
            }
            const auto& gid = stack_.back().active_gradient_id;
            if (stack_.back().active_gradient_is_radial) {
                radial_grads_[gid].stops.push_back(stop);
            } else {
                linear_grads_[gid].stops.push_back(stop);
            }
        } else if (!in_defs) {
            auto obj_res = build_scene_object(tag, attrs, frame.style);
            if (!obj_res) {
                return core::Unexpected(obj_res.error());
            }
            if (obj_res->has_value()) {
                auto add_res = result_.document.add_object(**obj_res, parent_group);
                if (!add_res) {
                    return core::Unexpected(add_res.error());
                }
                if (tag == "g") {
                    frame.group_id = *add_res;
                }
            }
        }

        if (!self_closing) {
            stack_.push_back(std::move(frame));
        }
        return {};
    }

    // Parse a geometry length/coordinate: unit suffixes (px, pt, ...) via
    // parse_number_or, plus percentages resolved against the viewport axis
    // (`horizontal` picks width vs height). Negative results are allowed here
    // (coordinates may be negative); callers clamp dimensions separately.
    [[nodiscard]] double parse_length(std::string_view sv, double fallback,
                                      bool horizontal) const {
        sv = trim(sv);
        if (!sv.empty() && sv.back() == '%') {
            const double pct = parse_number_or(sv.substr(0, sv.size() - 1), 0.0);
            const double viewport = horizontal ? result_.document.width()
                                               : result_.document.height();
            return pct / 100.0 * viewport;
        }
        return parse_number_or(sv, fallback);
    }

    // A dimension (width/height/radii): never negative per SVG; clamp stray
    // negative values to 0 instead of propagating invalid geometry.
    [[nodiscard]] double parse_dimension(std::string_view sv, double fallback,
                                         bool horizontal) const {
        return std::max(0.0, parse_length(sv, fallback, horizontal));
    }

    [[nodiscard]] core::Expected<std::optional<core::SceneObject>> build_scene_object(
        const std::string& tag, const AttrMap& attrs, const core::Style& style) const {
        core::SceneObject obj;
        if (const auto it = attrs.find("id"); it != attrs.end()) {
            obj.name = it->second;
        }
        if (const auto it = attrs.find("display"); it != attrs.end() && iequals(it->second, "none")) {
            obj.visible = false;
        }
        if (const auto it = attrs.find("transform"); it != attrs.end()) {
            obj.transform = parse_transform(it->second);
        }
        obj.style = style;

        if (tag == "g") {
            obj.geometry = core::GroupGeometry{};
            return std::optional<core::SceneObject>{std::move(obj)};
        }
        if (tag == "rect") {
            core::RectGeometry r;
            r.x = attrs.contains("x") ? parse_length(attrs.at("x"), 0.0, true) : 0.0;
            r.y = attrs.contains("y") ? parse_length(attrs.at("y"), 0.0, false) : 0.0;
            r.width = attrs.contains("width") ? parse_dimension(attrs.at("width"), 0.0, true) : 0.0;
            r.height =
                attrs.contains("height") ? parse_dimension(attrs.at("height"), 0.0, false) : 0.0;
            r.rx = attrs.contains("rx") ? parse_dimension(attrs.at("rx"), 0.0, true) : 0.0;
            r.ry = attrs.contains("ry") ? parse_dimension(attrs.at("ry"), r.rx, false) : r.rx;
            obj.geometry = r;
            return std::optional<core::SceneObject>{std::move(obj)};
        }
        if (tag == "ellipse") {
            core::EllipseGeometry e;
            e.cx = attrs.contains("cx") ? parse_length(attrs.at("cx"), 0.0, true) : 0.0;
            e.cy = attrs.contains("cy") ? parse_length(attrs.at("cy"), 0.0, false) : 0.0;
            e.rx = attrs.contains("rx") ? parse_dimension(attrs.at("rx"), 0.0, true) : 0.0;
            e.ry = attrs.contains("ry") ? parse_dimension(attrs.at("ry"), 0.0, false) : 0.0;
            obj.geometry = e;
            return std::optional<core::SceneObject>{std::move(obj)};
        }
        if (tag == "circle") {
            core::EllipseGeometry e;
            e.cx = attrs.contains("cx") ? parse_length(attrs.at("cx"), 0.0, true) : 0.0;
            e.cy = attrs.contains("cy") ? parse_length(attrs.at("cy"), 0.0, false) : 0.0;
            const double r =
                attrs.contains("r") ? parse_dimension(attrs.at("r"), 0.0, true) : 0.0;
            e.rx = r;
            e.ry = r;
            obj.geometry = e;
            return std::optional<core::SceneObject>{std::move(obj)};
        }
        if (tag == "line") {
            const double x1 = attrs.contains("x1") ? parse_length(attrs.at("x1"), 0.0, true) : 0.0;
            const double y1 = attrs.contains("y1") ? parse_length(attrs.at("y1"), 0.0, false) : 0.0;
            const double x2 = attrs.contains("x2") ? parse_length(attrs.at("x2"), 0.0, true) : 0.0;
            const double y2 = attrs.contains("y2") ? parse_length(attrs.at("y2"), 0.0, false) : 0.0;
            core::PathData path;
            path.move_to({x1, y1});
            path.line_to({x2, y2});
            obj.geometry = std::move(path);
            return std::optional<core::SceneObject>{std::move(obj)};
        }
        if (tag == "polyline" || tag == "polygon") {
            auto pts = attrs.contains("points") ? parse_number_list(attrs.at("points"))
                                                : std::vector<double>{};
            // Bound the point count like path segments: a huge points list
            // otherwise allocates without limit (the file-size cap still applies,
            // but a few MB can hold millions of coordinates).
            const std::size_t max_points = limits_.max_path_segments;
            if (pts.size() / 2 > max_points) {
                pts.resize(max_points * 2);
                result_.warnings.push_back(
                    "Truncated <polygon>/<polyline> points at the segment limit");
            }
            core::PathData path;
            for (std::size_t i = 0; i + 1 < pts.size(); i += 2) {
                if (i == 0) {
                    path.move_to({pts[i], pts[i + 1]});
                } else {
                    path.line_to({pts[i], pts[i + 1]});
                }
            }
            if (tag == "polygon" && !path.empty()) {
                path.close();
            }
            obj.geometry = std::move(path);
            return std::optional<core::SceneObject>{std::move(obj)};
        }
        if (tag == "path") {
            const std::string d = attrs.contains("d") ? attrs.at("d") : "";
            auto path_res = core::PathData::from_svg_d(d, limits_.max_path_segments);
            if (!path_res) {
                // Per SVG spec an invalid 'd' makes the element inert: skip it
                // and keep parsing. Aborting the whole document here meant one
                // malformed path discarded every other shape.
                result_.warnings.push_back(
                    "Skipped malformed <path> element: " + path_res.error().message);
                return std::optional<core::SceneObject>{std::nullopt};
            }
            obj.geometry = std::move(*path_res);
            return std::optional<core::SceneObject>{std::move(obj)};
        }

        return std::optional<core::SceneObject>{std::nullopt};
    }
};

}  // namespace

core::Expected<SvgParseResult> parse_svg(std::string_view xml, const SvgLimits& limits) {
    if (xml.size() > limits.max_file_bytes) {
        return core::Unexpected(
            core::Error{core::ErrorCode::LimitExceeded, "SVG input exceeds max_file_bytes"});
    }
    SvgParseResult result;
    XmlScanner scanner(xml, limits, result);
    auto res = scanner.parse();
    if (!res) {
        return core::Unexpected(res.error());
    }
    return result;
}

}  // namespace ichnos::svg
