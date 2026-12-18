#include "ichnos/svg/svg_io.hpp"

#include <algorithm>
#include <cmath>
#include <locale>
#include <sstream>
#include <variant>

namespace ichnos::svg {

namespace {

[[nodiscard]] std::string format_num(double v, int precision) {
    if (std::abs(v) < 1e-9) {
        v = 0.0;
    }
    std::ostringstream oss;
    oss.imbue(std::locale::classic());
    oss.setf(std::ios::fixed);
    oss.precision(std::clamp(precision, 0, 8));
    oss << v;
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
    return s;
}

[[nodiscard]] std::string escape_xml(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (char ch : text) {
        switch (ch) {
            case '&':
                out += "&amp;";
                break;
            case '<':
                out += "&lt;";
                break;
            case '>':
                out += "&gt;";
                break;
            case '"':
                out += "&quot;";
                break;
            case '\'':
                out += "&apos;";
                break;
            default:
                out.push_back(ch);
                break;
        }
    }
    return out;
}

[[nodiscard]] std::string paint_to_svg(const core::Paint& paint) {
    if (std::holds_alternative<core::NoPaint>(paint)) {
        return "none";
    }
    if (const auto* color = std::get_if<core::Color>(&paint)) {
        return color->to_hex();
    }
    if (const auto* grad = std::get_if<core::GradientRef>(&paint)) {
        return "url(#" + escape_xml(grad->gradient_id) + ")";
    }
    return "none";
}

void write_indent(std::string& out, int depth, bool indent) {
    if (!indent) {
        return;
    }
    for (int i = 0; i < depth; ++i) {
        out += "  ";
    }
}

void write_newline(std::string& out, bool indent) {
    if (indent) {
        out.push_back('\n');
    }
}

void write_style_attrs(std::string& out, const core::Style& style, const SvgWriteOptions& opts) {
    const int p = opts.precision;
    out += " fill=\"" + paint_to_svg(style.fill) + "\"";
    if (!opts.compact_styles || !std::holds_alternative<core::NoPaint>(style.stroke)) {
        out += " stroke=\"" + paint_to_svg(style.stroke) + "\"";
    }
    if (!std::holds_alternative<core::NoPaint>(style.stroke) &&
        (!opts.compact_styles || std::abs(style.stroke_width - 1.0) > 1e-6)) {
        out += " stroke-width=\"" + format_num(style.stroke_width, p) + "\"";
    }
    if (!opts.compact_styles || std::abs(style.opacity - 1.0) > 1e-6) {
        out += " opacity=\"" + format_num(style.opacity, p) + "\"";
    }
    if (!opts.compact_styles || std::abs(style.fill_opacity - 1.0) > 1e-6) {
        out += " fill-opacity=\"" + format_num(style.fill_opacity, p) + "\"";
    }
    if (!opts.compact_styles || std::abs(style.stroke_opacity - 1.0) > 1e-6) {
        out += " stroke-opacity=\"" + format_num(style.stroke_opacity, p) + "\"";
    }
    if (style.fill_rule == core::FillRule::EvenOdd) {
        out += " fill-rule=\"evenodd\"";
    }
    if (style.stroke_linecap == core::LineCap::Round) {
        out += " stroke-linecap=\"round\"";
    } else if (style.stroke_linecap == core::LineCap::Square) {
        out += " stroke-linecap=\"square\"";
    }
    if (style.stroke_linejoin == core::LineJoin::Round) {
        out += " stroke-linejoin=\"round\"";
    } else if (style.stroke_linejoin == core::LineJoin::Bevel) {
        out += " stroke-linejoin=\"bevel\"";
    }
    if (style.shape_rendering_crisp) {
        out += " shape-rendering=\"crispEdges\"";
    }
}

void write_transform_attr(std::string& out, const core::Transform& t, int precision) {
    if (t.is_identity()) {
        return;
    }
    out += " transform=\"matrix(" + format_num(t.a, precision) + " " + format_num(t.b, precision) +
           " " + format_num(t.c, precision) + " " + format_num(t.d, precision) + " " +
           format_num(t.e, precision) + " " + format_num(t.f, precision) + ")\"";
}

void write_gradients(std::string& out, const core::Document& doc, const SvgWriteOptions& opts) {
    if (doc.gradients().empty()) {
        return;
    }
    const int p = opts.precision;
    write_indent(out, 1, opts.indent);
    out += "<defs>";
    write_newline(out, opts.indent);

    for (const auto& gvar : doc.gradients()) {
        write_indent(out, 2, opts.indent);
        if (const auto* lg = std::get_if<core::LinearGradient>(&gvar)) {
            out += "<linearGradient id=\"" + escape_xml(lg->id) + "\" x1=\"" +
                   format_num(lg->x1, p) + "\" y1=\"" + format_num(lg->y1, p) + "\" x2=\"" +
                   format_num(lg->x2, p) + "\" y2=\"" + format_num(lg->y2, p) + "\"";
            if (lg->user_space_on_use) {
                out += " gradientUnits=\"userSpaceOnUse\"";
            }
            out += ">";
            write_newline(out, opts.indent);
            for (const auto& stop : lg->stops) {
                write_indent(out, 3, opts.indent);
                out += "<stop offset=\"" + format_num(stop.offset, p) + "\" stop-color=\"" +
                       stop.color.to_hex() + "\"";
                if (std::abs(stop.opacity - 1.0) > 1e-6) {
                    out += " stop-opacity=\"" + format_num(stop.opacity, p) + "\"";
                }
                out += "/>";
                write_newline(out, opts.indent);
            }
            write_indent(out, 2, opts.indent);
            out += "</linearGradient>";
            write_newline(out, opts.indent);
        } else if (const auto* rg = std::get_if<core::RadialGradient>(&gvar)) {
            out += "<radialGradient id=\"" + escape_xml(rg->id) + "\" cx=\"" +
                   format_num(rg->cx, p) + "\" cy=\"" + format_num(rg->cy, p) + "\" r=\"" +
                   format_num(rg->r, p) + "\" fx=\"" + format_num(rg->fx, p) + "\" fy=\"" +
                   format_num(rg->fy, p) + "\"";
            if (rg->user_space_on_use) {
                out += " gradientUnits=\"userSpaceOnUse\"";
            }
            out += ">";
            write_newline(out, opts.indent);
            for (const auto& stop : rg->stops) {
                write_indent(out, 3, opts.indent);
                out += "<stop offset=\"" + format_num(stop.offset, p) + "\" stop-color=\"" +
                       stop.color.to_hex() + "\"";
                if (std::abs(stop.opacity - 1.0) > 1e-6) {
                    out += " stop-opacity=\"" + format_num(stop.opacity, p) + "\"";
                }
                out += "/>";
                write_newline(out, opts.indent);
            }
            write_indent(out, 2, opts.indent);
            out += "</radialGradient>";
            write_newline(out, opts.indent);
        }
    }

    write_indent(out, 1, opts.indent);
    out += "</defs>";
    write_newline(out, opts.indent);
}

void write_object(std::string& out, const core::Document& doc, core::ObjectId id, int depth,
                  const SvgWriteOptions& opts) {
    const core::SceneObject* obj = doc.find_object(id);
    if (obj == nullptr) {
        return;
    }
    const int p = opts.precision;
    write_indent(out, depth, opts.indent);

    if (const auto* grp = std::get_if<core::GroupGeometry>(&obj->geometry)) {
        out += "<g";
        if (!obj->name.empty()) {
            out += " id=\"" + escape_xml(obj->name) + "\"";
        }
        if (!obj->visible) {
            out += " display=\"none\"";
        }
        // `opacity` is not inherited, so unlike fill/stroke (which the parser
        // materializes onto every child) it would otherwise be lost on write.
        // Emit it when non-default so a group's transparency survives a
        // save/reload round-trip.
        if (std::abs(obj->style.opacity - 1.0) > 1e-6) {
            out += " opacity=\"" + format_num(obj->style.opacity, p) + "\"";
        }
        write_transform_attr(out, obj->transform, p);
        out += ">";
        write_newline(out, opts.indent);
        for (const core::ObjectId child_id : grp->children) {
            write_object(out, doc, child_id, depth + 1, opts);
        }
        write_indent(out, depth, opts.indent);
        out += "</g>";
        write_newline(out, opts.indent);
        return;
    }

    if (const auto* rect = std::get_if<core::RectGeometry>(&obj->geometry)) {
        out += "<rect";
        if (!obj->name.empty()) {
            out += " id=\"" + escape_xml(obj->name) + "\"";
        }
        out += " x=\"" + format_num(rect->x, p) + "\" y=\"" + format_num(rect->y, p) +
               "\" width=\"" + format_num(rect->width, p) + "\" height=\"" +
               format_num(rect->height, p) + "\"";
        if (rect->rx > 0.0) {
            out += " rx=\"" + format_num(rect->rx, p) + "\"";
        }
        if (rect->ry > 0.0) {
            out += " ry=\"" + format_num(rect->ry, p) + "\"";
        }
    } else if (const auto* ell = std::get_if<core::EllipseGeometry>(&obj->geometry)) {
        out += "<ellipse";
        if (!obj->name.empty()) {
            out += " id=\"" + escape_xml(obj->name) + "\"";
        }
        out += " cx=\"" + format_num(ell->cx, p) + "\" cy=\"" + format_num(ell->cy, p) +
               "\" rx=\"" + format_num(ell->rx, p) + "\" ry=\"" + format_num(ell->ry, p) + "\"";
    } else if (const auto* path = std::get_if<core::PathData>(&obj->geometry)) {
        out += "<path";
        if (!obj->name.empty()) {
            out += " id=\"" + escape_xml(obj->name) + "\"";
        }
        out += " d=\"" + path->to_svg_d(p) + "\"";
    }

    if (!obj->visible) {
        out += " display=\"none\"";
    }
    write_style_attrs(out, obj->style, opts);
    write_transform_attr(out, obj->transform, p);
    out += "/>";
    write_newline(out, opts.indent);
}

}  // namespace

core::Expected<std::string> write_svg(const core::Document& doc, const SvgWriteOptions& options) {
    if (doc.width() <= 0.0 || doc.height() <= 0.0) {
        return core::Unexpected(
            core::Error{core::ErrorCode::InvalidArgument, "Document dimensions must be positive"});
    }

    const int p = options.precision;
    std::string out;
    out.reserve(4096);
    out += "<?xml version=\"1.0\" encoding=\"UTF-8\"?>";
    write_newline(out, options.indent);

    const auto& vb = doc.view_box();
    out += "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" + format_num(doc.width(), p) +
           "\" height=\"" + format_num(doc.height(), p) + "\" viewBox=\"" +
           format_num(vb.min_x, p) + " " + format_num(vb.min_y, p) + " " +
           format_num(vb.width, p) + " " + format_num(vb.height, p) + "\">";
    write_newline(out, options.indent);

    write_gradients(out, doc, options);

    const core::SceneObject* root = doc.find_object(doc.root_id());
    if (root != nullptr) {
        if (const auto* grp = std::get_if<core::GroupGeometry>(&root->geometry)) {
            for (const core::ObjectId child_id : grp->children) {
                write_object(out, doc, child_id, 1, options);
            }
        }
    }

    out += "</svg>";
    write_newline(out, options.indent);
    return out;
}

}  // namespace ichnos::svg
