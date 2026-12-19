#include "ichnos/mcp/mcp_server.hpp"

#ifndef ICHNOS_VERSION
#define ICHNOS_VERSION "0.0.0"
#endif

#include <QBuffer>
#include <QByteArray>
#include <QFont>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QPainterPath>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <unordered_set>
#include <variant>
#include <vector>

#include "ichnos/render/render.hpp"
#include "ichnos/svg/svg_io.hpp"
#include "ichnos/trace/analyze.hpp"
#include "ichnos/trace/quality.hpp"
#include "ichnos/trace/trace.hpp"

namespace ichnos::mcp {

namespace {

[[nodiscard]] QJsonObject make_tool_result(const QJsonObject& payload, bool is_error = false) {
    QJsonObject res;
    QJsonArray content;
    QJsonObject text_item;
    text_item["type"] = "text";
    text_item["text"] =
        QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact));
    content.append(text_item);
    res["content"] = content;
    res["isError"] = is_error;
    return res;
}

[[nodiscard]] QJsonObject make_error_payload(const QString& message) {
    QJsonObject err;
    err["ok"] = false;
    err["error"] = message;
    return make_tool_result(err, true);
}

[[nodiscard]] core::ObjectId parse_id(const QJsonValue& val) {
    if (val.isDouble()) {
        const double d = val.toDouble();
        // static_cast<uint64_t> is undefined for NaN / negative / >= 2^64 values.
        // Keep the bound well under 2^63 so the conversion is well-defined; real
        // ObjectIds are nowhere near this large.
        if (std::isfinite(d) && d > 0.0 && d < 1.0e18 && d == std::floor(d)) {
            return core::ObjectId{static_cast<std::uint64_t>(d)};
        }
    } else if (val.isString()) {
        bool ok = false;
        const qulonglong v = val.toString().toULongLong(&ok);
        if (ok && v > 0) {
            return core::ObjectId{v};
        }
    }
    return {};
}

[[nodiscard]] core::Expected<core::Style> parse_style_args(const QJsonObject& args,
                                                           core::Style base = {}) {
    if (args.contains("fill")) {
        const QString f = args.value("fill").toString();
        if (f == "none") {
            base.fill = core::NoPaint{};
        } else {
            auto c = core::Color::parse(f.toStdString());
            if (!c) {
                return core::Unexpected(
                    core::Error{core::ErrorCode::InvalidArgument,
                                "Invalid 'fill' color '" + f.toStdString() + "'"});
            }
            base.fill = *c;
        }
    }
    if (args.contains("stroke")) {
        const QString s = args.value("stroke").toString();
        if (s == "none") {
            base.stroke = core::NoPaint{};
        } else {
            auto c = core::Color::parse(s.toStdString());
            if (!c) {
                return core::Unexpected(
                    core::Error{core::ErrorCode::InvalidArgument,
                                "Invalid 'stroke' color '" + s.toStdString() + "'"});
            }
            base.stroke = *c;
        }
    }
    if (args.contains("stroke_width")) {
        const double sw = args.value("stroke_width").toDouble(-1.0);
        if (sw < 0.0) {
            return core::Unexpected(
                core::Error{core::ErrorCode::InvalidArgument, "'stroke_width' must be >= 0"});
        }
        base.stroke_width = sw;
    }
    if (args.contains("opacity")) {
        const double op = args.value("opacity").toDouble(-1.0);
        if (op < 0.0 || op > 1.0) {
            return core::Unexpected(
                core::Error{core::ErrorCode::InvalidArgument, "'opacity' must be in [0, 1]"});
        }
        base.opacity = op;
    }
    return base;
}

[[nodiscard]] QPainterPath object_to_qpainter_path(const core::SceneObject& obj) {
    QPainterPath qp;
    if (const auto* r = std::get_if<core::RectGeometry>(&obj.geometry)) {
        if (r->rx > 0.0 || r->ry > 0.0) {
            qp.addRoundedRect(QRectF(r->x, r->y, r->width, r->height), r->rx, r->ry);
        } else {
            qp.addRect(QRectF(r->x, r->y, r->width, r->height));
        }
    } else if (const auto* e = std::get_if<core::EllipseGeometry>(&obj.geometry)) {
        qp.addEllipse(QPointF(e->cx, e->cy), e->rx, e->ry);
    } else if (const auto* p = std::get_if<core::PathData>(&obj.geometry)) {
        for (const auto& seg : p->segments()) {
            switch (seg.command) {
                case core::PathCommand::MoveTo:
                    qp.moveTo(seg.p1.x, seg.p1.y);
                    break;
                case core::PathCommand::LineTo:
                    qp.lineTo(seg.p1.x, seg.p1.y);
                    break;
                case core::PathCommand::QuadTo:
                    qp.quadTo(seg.p1.x, seg.p1.y, seg.p2.x, seg.p2.y);
                    break;
                case core::PathCommand::CubicTo:
                    qp.cubicTo(seg.p1.x, seg.p1.y, seg.p2.x, seg.p2.y, seg.p3.x, seg.p3.y);
                    break;
                case core::PathCommand::Close:
                    qp.closeSubpath();
                    break;
            }
        }
    }
    if (!obj.transform.is_identity()) {
        const auto& t = obj.transform;
        qp = QTransform(t.a, t.b, t.c, t.d, t.e, t.f).map(qp);
    }
    return qp;
}

[[nodiscard]] core::PathData qpainter_path_to_path_data(const QPainterPath& qp) {
    core::PathData out;
    const int count = qp.elementCount();
    int i = 0;
    while (i < count) {
        const auto el = qp.elementAt(i);
        if (el.type == QPainterPath::MoveToElement) {
            out.move_to({el.x, el.y});
            ++i;
        } else if (el.type == QPainterPath::LineToElement) {
            out.line_to({el.x, el.y});
            ++i;
        } else if (el.type == QPainterPath::CurveToElement && i + 2 < count) {
            const auto c2 = qp.elementAt(i + 1);
            const auto end = qp.elementAt(i + 2);
            out.cubic_to({el.x, el.y}, {c2.x, c2.y}, {end.x, end.y});
            i += 3;
        } else {
            ++i;
        }
    }
    return out;
}

[[nodiscard]] QJsonObject serialize_object_tree(const core::Document& doc, core::ObjectId id) {
    const auto* obj = doc.find_object(id);
    if (obj == nullptr) {
        return {};
    }
    QJsonObject node;
    node["id"] = static_cast<qint64>(obj->id.value);
    node["name"] = QString::fromStdString(obj->name);
    node["visible"] = obj->visible;
    const core::Rect bb = doc.object_bounds(id);
    QJsonObject bounds;
    bounds["x"] = bb.x;
    bounds["y"] = bb.y;
    bounds["width"] = bb.width;
    bounds["height"] = bb.height;
    node["bounds"] = bounds;

    switch (obj->kind()) {
        case core::ObjectKind::Group: {
            node["type"] = "group";
            QJsonArray children;
            const auto& grp = std::get<core::GroupGeometry>(obj->geometry);
            for (const core::ObjectId cid : grp.children) {
                children.append(serialize_object_tree(doc, cid));
            }
            node["children"] = children;
            break;
        }
        case core::ObjectKind::Rect:
            node["type"] = "rect";
            break;
        case core::ObjectKind::Ellipse:
            node["type"] = "ellipse";
            break;
        case core::ObjectKind::Path:
            node["type"] = "path";
            break;
    }
    return node;
}

[[nodiscard]] QJsonObject make_schema(const QString& name, const QString& desc,
                                      const QJsonObject& props,
                                      const QJsonArray& required = {}) {
    QJsonObject s;
    s["name"] = name;
    s["description"] = desc;
    QJsonObject input;
    input["type"] = "object";
    input["properties"] = props;
    if (!required.isEmpty()) {
        input["required"] = required;
    }
    s["inputSchema"] = input;
    return s;
}

}  // namespace

McpServer::McpServer() {
    doc_.set_dimensions(512.0, 512.0, {0.0, 0.0, 512.0, 512.0});
    if (const char* root = std::getenv("ICHNOS_MCP_ROOT"); root != nullptr && *root != '\0') {
        mcp_root_ = root;
    }
}

core::Expected<std::filesystem::path> McpServer::sandbox_path(std::string_view user_path) const {
    const std::filesystem::path requested{std::string(user_path)};
    if (mcp_root_.empty()) {
        return requested;  // sandbox is opt-in; no root configured
    }
    std::error_code ec;
    const auto root = std::filesystem::weakly_canonical(std::filesystem::path(mcp_root_), ec);
    if (ec || !root.is_absolute()) {
        return core::Unexpected(
            core::Error{core::ErrorCode::IoError, "Invalid ICHNOS_MCP_ROOT directory"});
    }
    // Resolve against the root (relative paths) or canonicalize as-is
    // (absolute paths); weakly_canonical also resolves symlinks so a link
    // inside the root cannot escape it.
    const auto candidate = requested.is_absolute()
                               ? std::filesystem::weakly_canonical(requested, ec)
                               : std::filesystem::weakly_canonical(root / requested, ec);
    if (ec || !candidate.is_absolute()) {
        return core::Unexpected(
            core::Error{core::ErrorCode::IoError, "Failed to resolve sandboxed path"});
    }
    auto root_it = root.begin();
    auto cand_it = candidate.begin();
    for (; root_it != root.end(); ++root_it, ++cand_it) {
        if (cand_it == candidate.end() || *root_it != *cand_it) {
            return core::Unexpected(
                core::Error{core::ErrorCode::SecurityViolation,
                            "Path is outside ICHNOS_MCP_ROOT"});
        }
    }
    return candidate;
}

QJsonArray McpServer::tool_schemas() {
    QJsonArray arr;
    arr.append(make_schema("new_document", "Create a blank SVG document",
                           {{"width", QJsonObject{{"type", "number"}}},
                            {"height", QJsonObject{{"type", "number"}}}}));
    arr.append(make_schema("add_shape", "Add rect, ellipse, or circle to the document",
                           {{"shape", QJsonObject{{"type", "string"}}},
                            {"x", QJsonObject{{"type", "number"}}},
                            {"y", QJsonObject{{"type", "number"}}},
                            {"width", QJsonObject{{"type", "number"}}},
                            {"height", QJsonObject{{"type", "number"}}},
                            {"cx", QJsonObject{{"type", "number"}}},
                            {"cy", QJsonObject{{"type", "number"}}},
                            {"rx", QJsonObject{{"type", "number"}}},
                            {"ry", QJsonObject{{"type", "number"}}},
                            {"fill", QJsonObject{{"type", "string"}}},
                            {"stroke", QJsonObject{{"type", "string"}}},
                            {"name", QJsonObject{{"type", "string"}}}},
                           {"shape"}));
    arr.append(make_schema("add_path", "Add an SVG path using a 'd' command string",
                           {{"d", QJsonObject{{"type", "string"}}},
                            {"fill", QJsonObject{{"type", "string"}}},
                            {"stroke", QJsonObject{{"type", "string"}}},
                            {"name", QJsonObject{{"type", "string"}}}},
                           {"d"}));
    arr.append(make_schema("add_text", "Convert text into vector path curves and add to document",
                           {{"text", QJsonObject{{"type", "string"}}},
                            {"x", QJsonObject{{"type", "number"}}},
                            {"y", QJsonObject{{"type", "number"}}},
                            {"font_size", QJsonObject{{"type", "number"}}},
                            {"font_family", QJsonObject{{"type", "string"}}},
                            {"fill", QJsonObject{{"type", "string"}}}},
                           {"text"}));
    arr.append(make_schema("add_component",
                           "Add a ready-made component (star, shield, eye, leaf, arrow)",
                           {{"component", QJsonObject{{"type", "string"}}},
                            {"size", QJsonObject{{"type", "number"}}},
                            {"x", QJsonObject{{"type", "number"}}},
                            {"y", QJsonObject{{"type", "number"}}},
                            {"fill", QJsonObject{{"type", "string"}}}},
                           {"component"}));
    arr.append(make_schema("edit_object", "Rename or toggle visibility of an object by ID",
                           {{"id", QJsonObject{{"type", "integer"}}},
                            {"name", QJsonObject{{"type", "string"}}},
                            {"visible", QJsonObject{{"type", "boolean"}}}},
                           {"id"}));
    arr.append(make_schema("delete_object", "Delete an object (or group) by ID",
                           {{"id", QJsonObject{{"type", "integer"}}}}, {"id"}));
    arr.append(make_schema("group", "Group multiple object IDs into a new group",
                           {{"ids", QJsonObject{{"type", "array"}}},
                            {"name", QJsonObject{{"type", "string"}}}},
                           {"ids"}));
    arr.append(make_schema("move", "Translate an object by (dx, dy)",
                           {{"id", QJsonObject{{"type", "integer"}}},
                            {"dx", QJsonObject{{"type", "number"}}},
                            {"dy", QJsonObject{{"type", "number"}}}},
                           {"id", "dx", "dy"}));
    arr.append(make_schema("scale", "Scale an object by (sx, sy)",
                           {{"id", QJsonObject{{"type", "integer"}}},
                            {"sx", QJsonObject{{"type", "number"}}},
                            {"sy", QJsonObject{{"type", "number"}}}},
                           {"id", "sx"}));
    arr.append(make_schema("rotate", "Rotate an object by degrees around its center",
                           {{"id", QJsonObject{{"type", "integer"}}},
                            {"degrees", QJsonObject{{"type", "number"}}}},
                           {"id", "degrees"}));
    arr.append(make_schema("align", "Align object(s) relative to canvas (left, center, right, top, middle, bottom)",
                           {{"id", QJsonObject{{"type", "integer"}}},
                            {"horizontal", QJsonObject{{"type", "string"}}},
                            {"vertical", QJsonObject{{"type", "string"}}}},
                           {"id"}));
    arr.append(make_schema("mirror", "Mirror an object horizontally or vertically around its center",
                           {{"id", QJsonObject{{"type", "integer"}}},
                            {"axis", QJsonObject{{"type", "string"}}}},
                           {"id", "axis"}));
    arr.append(make_schema("set_style", "Update fill, stroke, stroke_width, or opacity of an object",
                           {{"id", QJsonObject{{"type", "integer"}}},
                            {"fill", QJsonObject{{"type", "string"}}},
                            {"stroke", QJsonObject{{"type", "string"}}},
                            {"stroke_width", QJsonObject{{"type", "number"}}},
                            {"opacity", QJsonObject{{"type", "number"}}}},
                           {"id"}));
    arr.append(make_schema("boolean_op", "Combine two objects (union, subtract, intersect, xor)",
                           {{"a_id", QJsonObject{{"type", "integer"}}},
                            {"b_id", QJsonObject{{"type", "integer"}}},
                            {"op", QJsonObject{{"type", "string"}}}},
                           {"a_id", "b_id", "op"}));
    arr.append(make_schema("trace_image", "Vectorize a local PNG/JPG image into the document",
                           {{"path", QJsonObject{{"type", "string"}}},
                            {"mode", QJsonObject{{"type", "string"}}},
                            {"colors", QJsonObject{{"type", "integer"}}},
                            {"separate_shapes", QJsonObject{{"type", "boolean"}}},
                            {"fit_page", QJsonObject{{"type", "boolean"}}}},
                           {"path"}));
    arr.append(make_schema("get_document", "Inspect document dimensions and object tree with IDs & bounds", {}));
    arr.append(make_schema("render_preview", "Render current document to base64 PNG for visual inspection",
                           {{"width", QJsonObject{{"type", "integer"}}},
                            {"height", QJsonObject{{"type", "integer"}}}}));
    arr.append(make_schema("validate", "Validate an SVG string or file against safety & geometry rules",
                           {{"svg", QJsonObject{{"type", "string"}}},
                            {"path", QJsonObject{{"type", "string"}}}}));
    arr.append(make_schema("undo", "Undo the last command", {}));
    arr.append(make_schema("redo", "Redo the previously undone command", {}));
    arr.append(make_schema("export_svg", "Export current document as SVG text (or atomically to file)",
                           {{"path", QJsonObject{{"type", "string"}}},
                            {"precision", QJsonObject{{"type", "integer"}}}}));
    arr.append(make_schema("get_palette_presets", "Return curated color palette presets", {}));
    return arr;
}

std::string McpServer::handle_line(std::string_view line) {
    QJsonParseError parse_err{};
    const QJsonDocument req_doc =
        QJsonDocument::fromJson(QByteArray(line.data(), static_cast<int>(line.size())), &parse_err);
    if (parse_err.error != QJsonParseError::NoError || !req_doc.isObject()) {
        QJsonObject err_resp;
        err_resp["jsonrpc"] = "2.0";
        err_resp["id"] = QJsonValue::Null;
        err_resp["error"] = QJsonObject{{"code", -32700},
                                        {"message", "Parse error: " + parse_err.errorString()}};
        return QJsonDocument(err_resp).toJson(QJsonDocument::Compact).toStdString();
    }

    const QJsonObject req = req_doc.object();
    const bool has_id = req.contains("id") && !req.value("id").isNull();
    const QJsonValue id_val = req.value("id");
    const QString method = req.value("method").toString();

    if (!has_id) {
        return {};
    }

    QJsonObject resp;
    resp["jsonrpc"] = "2.0";
    resp["id"] = id_val;

    if (method == "initialize") {
        QJsonObject result;
        result["protocolVersion"] = "2024-11-05";
        result["serverInfo"] = QJsonObject{{"name", "ichnos-mcp"}, {"version", ICHNOS_VERSION}};
        result["capabilities"] = QJsonObject{{"tools", QJsonObject{}}};
        resp["result"] = result;
    } else if (method == "ping") {
        resp["result"] = QJsonObject{};
    } else if (method == "tools/list") {
        resp["result"] = QJsonObject{{"tools", tool_schemas()}};
    } else if (method == "tools/call") {
        const QJsonObject params = req.value("params").toObject();
        const QString tool_name = params.value("name").toString();
        const QJsonObject args = params.value("arguments").toObject();
        resp["result"] = dispatch_tool(tool_name, args);
    } else {
        resp["error"] = QJsonObject{{"code", -32601},
                                    {"message", "Method not found: " + method}};
    }

    return QJsonDocument(resp).toJson(QJsonDocument::Compact).toStdString();
}

QJsonObject McpServer::dispatch_tool(const QString& name, const QJsonObject& args) {
    if (name == "new_document") return tool_new_document(args);
    if (name == "add_shape") return tool_add_shape(args);
    if (name == "add_path") return tool_add_path(args);
    if (name == "add_text") return tool_add_text(args);
    if (name == "add_component") return tool_add_component(args);
    if (name == "edit_object") return tool_edit_object(args);
    if (name == "delete_object") return tool_delete_object(args);
    if (name == "group") return tool_group(args);
    if (name == "move") return tool_move(args);
    if (name == "scale") return tool_scale(args);
    if (name == "rotate") return tool_rotate(args);
    if (name == "align") return tool_align(args);
    if (name == "mirror") return tool_mirror(args);
    if (name == "set_style") return tool_set_style(args);
    if (name == "boolean_op") return tool_boolean_op(args);
    if (name == "trace_image") return tool_trace_image(args);
    if (name == "get_document") return tool_get_document(args);
    if (name == "render_preview") return tool_render_preview(args);
    if (name == "validate") return tool_validate(args);
    if (name == "undo") return tool_undo(args);
    if (name == "redo") return tool_redo(args);
    if (name == "export_svg") return tool_export_svg(args);
    if (name == "get_palette_presets") return tool_get_palette_presets(args);
    return make_error_payload("Unknown tool '" + name + "'. Call tools/list to inspect available tools.");
}

QJsonObject McpServer::tool_new_document(const QJsonObject& args) {
    const double w = args.value("width").toDouble(512.0);
    const double h = args.value("height").toDouble(512.0);
    if (w <= 0.0 || h <= 0.0 || w > 32768.0 || h > 32768.0) {
        return make_error_payload("Document width and height must be in (0, 32768].");
    }
    doc_ = core::Document{};
    doc_.set_dimensions(w, h, {0.0, 0.0, w, h});
    history_.clear();
    return make_tool_result({{"ok", true}, {"width", w}, {"height", h}});
}

QJsonObject McpServer::tool_add_shape(const QJsonObject& args) {
    const QString shape = args.value("shape").toString();
    auto st = parse_style_args(args);
    if (!st) {
        return make_error_payload(QString::fromStdString(st.error().message));
    }

    core::SceneObject obj;
    obj.name = args.value("name").toString().toStdString();
    obj.style = *st;

    if (shape == "rect") {
        const double w = args.value("width").toDouble(100.0);
        const double h = args.value("height").toDouble(100.0);
        if (w <= 0.0 || h <= 0.0) {
            return make_error_payload("Rectangle 'width' and 'height' must be positive.");
        }
        obj.geometry = core::RectGeometry{args.value("x").toDouble(0.0), args.value("y").toDouble(0.0),
                                          w, h, args.value("rx").toDouble(0.0),
                                          args.value("ry").toDouble(0.0)};
    } else if (shape == "ellipse" || shape == "circle") {
        const double rx = args.value("rx").toDouble(args.value("r").toDouble(50.0));
        const double ry = (shape == "circle") ? rx : args.value("ry").toDouble(rx);
        if (rx <= 0.0 || ry <= 0.0) {
            return make_error_payload("Ellipse radii 'rx' and 'ry' must be positive.");
        }
        obj.geometry =
            core::EllipseGeometry{args.value("cx").toDouble(0.0), args.value("cy").toDouble(0.0), rx, ry};
    } else {
        return make_error_payload("Unknown shape '" + shape + "'. Expected 'rect', 'ellipse', or 'circle'.");
    }

    auto cmd = std::make_unique<core::AddObjectCommand>(std::move(obj));
    const auto* cmd_ptr = cmd.get();
    if (auto res = history_.execute(doc_, std::move(cmd)); !res) {
        return make_error_payload(QString::fromStdString(res.error().message));
    }
    return make_tool_result({{"ok", true}, {"id", static_cast<qint64>(cmd_ptr->created_id().value)}});
}

QJsonObject McpServer::tool_add_path(const QJsonObject& args) {
    const QString d = args.value("d").toString();
    if (d.isEmpty()) {
        return make_error_payload("Missing required 'd' path string.");
    }
    auto path_res = core::PathData::from_svg_d(d.toStdString());
    if (!path_res) {
        return make_error_payload("Invalid SVG path 'd': " +
                                  QString::fromStdString(path_res.error().message));
    }
    auto st = parse_style_args(args);
    if (!st) {
        return make_error_payload(QString::fromStdString(st.error().message));
    }

    core::SceneObject obj;
    obj.name = args.value("name").toString().toStdString();
    obj.style = *st;
    obj.geometry = std::move(*path_res);

    auto cmd = std::make_unique<core::AddObjectCommand>(std::move(obj));
    const auto* cmd_ptr = cmd.get();
    if (auto res = history_.execute(doc_, std::move(cmd)); !res) {
        return make_error_payload(QString::fromStdString(res.error().message));
    }
    return make_tool_result({{"ok", true}, {"id", static_cast<qint64>(cmd_ptr->created_id().value)}});
}

QJsonObject McpServer::tool_add_text(const QJsonObject& args) {
    const QString text = args.value("text").toString();
    if (text.isEmpty()) {
        return make_error_payload("Missing required 'text' string.");
    }
    const double x = args.value("x").toDouble(20.0);
    const double y = args.value("y").toDouble(60.0);
    const double font_size = std::clamp(args.value("font_size").toDouble(32.0), 4.0, 500.0);
    const QString family = args.value("font_family").toString("Sans");

    QFont font(family);
    font.setPixelSize(static_cast<int>(font_size));
    QPainterPath qp;
    qp.addText(QPointF(x, y), font, text);

    auto st = parse_style_args(args);
    if (!st) {
        return make_error_payload(QString::fromStdString(st.error().message));
    }

    core::SceneObject obj;
    obj.name = "text";
    obj.style = *st;
    obj.geometry = qpainter_path_to_path_data(qp);

    auto cmd = std::make_unique<core::AddObjectCommand>(std::move(obj));
    const auto* cmd_ptr = cmd.get();
    if (auto res = history_.execute(doc_, std::move(cmd)); !res) {
        return make_error_payload(QString::fromStdString(res.error().message));
    }
    return make_tool_result({{"ok", true}, {"id", static_cast<qint64>(cmd_ptr->created_id().value)}});
}

QJsonObject McpServer::tool_add_component(const QJsonObject& args) {
    const QString comp = args.value("component").toString();
    const double size = args.value("size").toDouble(100.0);
    auto path_res = build_component_path(comp.toStdString(), size);
    if (!path_res) {
        return make_error_payload(QString::fromStdString(path_res.error().message));
    }
    auto st = parse_style_args(args);
    if (!st) {
        return make_error_payload(QString::fromStdString(st.error().message));
    }
    core::SceneObject obj;
    obj.name = comp.toStdString();
    obj.style = *st;
    obj.transform = core::Transform::translation(args.value("x").toDouble(0.0),
                                                 args.value("y").toDouble(0.0));
    obj.geometry = std::move(*path_res);

    auto cmd = std::make_unique<core::AddObjectCommand>(std::move(obj));
    const auto* cmd_ptr = cmd.get();
    if (auto res = history_.execute(doc_, std::move(cmd)); !res) {
        return make_error_payload(QString::fromStdString(res.error().message));
    }
    return make_tool_result({{"ok", true}, {"id", static_cast<qint64>(cmd_ptr->created_id().value)}});
}

QJsonObject McpServer::tool_edit_object(const QJsonObject& args) {
    const core::ObjectId id = parse_id(args.value("id"));
    const auto* obj = doc_.find_object(id);
    if (obj == nullptr) {
        return make_error_payload("Object ID not found.");
    }
    // Every edit goes through the command history so it is undoable: the
    // visibility flag used to be mutated directly, escaping undo/redo.
    std::vector<std::unique_ptr<core::ICommand>> steps;
    if (args.contains("name")) {
        steps.push_back(std::make_unique<core::RenameObjectCommand>(
            id, args.value("name").toString().toStdString()));
    }
    if (args.contains("visible")) {
        steps.push_back(std::make_unique<core::SetFlagsCommand>(
            id, args.value("visible").toBool(true), obj->locked));
    }
    if (!steps.empty()) {
        if (auto res = history_.execute(
                doc_, std::make_unique<core::CompoundCommand>("Edit object", std::move(steps)));
            !res) {
            return make_error_payload(QString::fromStdString(res.error().message));
        }
    }
    return make_tool_result({{"ok", true}, {"id", static_cast<qint64>(id.value)}});
}

QJsonObject McpServer::tool_delete_object(const QJsonObject& args) {
    const core::ObjectId id = parse_id(args.value("id"));
    if (auto res = history_.execute(doc_, std::make_unique<core::DeleteObjectCommand>(id)); !res) {
        return make_error_payload(QString::fromStdString(res.error().message));
    }
    return make_tool_result({{"ok", true}});
}

QJsonObject McpServer::tool_group(const QJsonObject& args) {
    const QJsonArray ids = args.value("ids").toArray();
    if (ids.isEmpty()) {
        return make_error_payload("'ids' array must contain at least one object ID.");
    }
    std::vector<core::ObjectId> targets;
    std::unordered_set<std::uint64_t> seen;
    for (const auto& v : ids) {
        const core::ObjectId cid = parse_id(v);
        if (!cid.is_valid() || cid == doc_.root_id() || doc_.find_object(cid) == nullptr) {
            return make_error_payload("Invalid object ID in 'ids' array.");
        }
        if (seen.insert(cid.value).second) {
            targets.push_back(cid);
        }
    }
    if (targets.empty()) {
        return make_error_payload("'ids' array must contain at least one object ID.");
    }

    // Atomic, subtree-preserving group: create the group (pre-allocated id),
    // then move each subtree into it. The old code shallow-copied the objects,
    // so grouping a group silently dropped its children, and the separate
    // history executes were not atomic.
    const core::ObjectId group_id = doc_.allocate_id();
    core::SceneObject grp;
    grp.id = group_id;
    grp.name = args.value("name").toString("group").toStdString();
    grp.geometry = core::GroupGeometry{};

    std::vector<std::unique_ptr<core::ICommand>> steps;
    steps.push_back(std::make_unique<core::AddObjectCommand>(std::move(grp), doc_.root_id()));
    steps.push_back(std::make_unique<core::ReparentSubtreesCommand>(
        std::move(targets), group_id, std::string("Group objects")));
    if (auto res = history_.execute(
            doc_, std::make_unique<core::CompoundCommand>("Group objects", std::move(steps)));
        !res) {
        return make_error_payload(QString::fromStdString(res.error().message));
    }
    return make_tool_result({{"ok", true}, {"group_id", static_cast<qint64>(group_id.value)}});
}

QJsonObject McpServer::tool_move(const QJsonObject& args) {
    const core::ObjectId id = parse_id(args.value("id"));
    const auto* obj = doc_.find_object(id);
    if (obj == nullptr) {
        return make_error_payload("Object ID not found for 'move'.");
    }
    const core::Transform next =
        core::Transform::translation(args.value("dx").toDouble(0.0), args.value("dy").toDouble(0.0))
            .multiplied(obj->transform);
    if (auto res = history_.execute(doc_, std::make_unique<core::ModifyTransformCommand>(id, next));
        !res) {
        return make_error_payload(QString::fromStdString(res.error().message));
    }
    return make_tool_result({{"ok", true}});
}

QJsonObject McpServer::tool_scale(const QJsonObject& args) {
    const core::ObjectId id = parse_id(args.value("id"));
    const auto* obj = doc_.find_object(id);
    if (obj == nullptr) {
        return make_error_payload("Object ID not found for 'scale'.");
    }
    const double sx = args.value("sx").toDouble(1.0);
    const double sy = args.value("sy").toDouble(sx);
    const core::Transform next = core::Transform::scaling(sx, sy).multiplied(obj->transform);
    if (auto res = history_.execute(doc_, std::make_unique<core::ModifyTransformCommand>(id, next));
        !res) {
        return make_error_payload(QString::fromStdString(res.error().message));
    }
    return make_tool_result({{"ok", true}});
}

QJsonObject McpServer::tool_rotate(const QJsonObject& args) {
    const core::ObjectId id = parse_id(args.value("id"));
    const auto* obj = doc_.find_object(id);
    if (obj == nullptr) {
        return make_error_payload("Object ID not found for 'rotate'.");
    }
    const core::Rect bb = doc_.object_bounds(id);
    const double cx = bb.x + bb.width * 0.5;
    const double cy = bb.y + bb.height * 0.5;
    const core::Transform next =
        core::Transform::rotation_around(args.value("degrees").toDouble(0.0), cx, cy)
            .multiplied(obj->transform);
    if (auto res = history_.execute(doc_, std::make_unique<core::ModifyTransformCommand>(id, next));
        !res) {
        return make_error_payload(QString::fromStdString(res.error().message));
    }
    return make_tool_result({{"ok", true}});
}

QJsonObject McpServer::tool_align(const QJsonObject& args) {
    const core::ObjectId id = parse_id(args.value("id"));
    const auto* obj = doc_.find_object(id);
    if (obj == nullptr) {
        return make_error_payload("Object ID not found for 'align'.");
    }
    const core::Rect bb = doc_.object_bounds(id);
    double dx = 0.0;
    double dy = 0.0;
    const QString h = args.value("horizontal").toString();
    const QString v = args.value("vertical").toString();
    if (h == "left") dx = -bb.x;
    else if (h == "center") dx = (doc_.width() - bb.width) * 0.5 - bb.x;
    else if (h == "right") dx = (doc_.width() - bb.width) - bb.x;

    if (v == "top") dy = -bb.y;
    else if (v == "middle") dy = (doc_.height() - bb.height) * 0.5 - bb.y;
    else if (v == "bottom") dy = (doc_.height() - bb.height) - bb.y;

    const core::Transform next = core::Transform::translation(dx, dy).multiplied(obj->transform);
    if (auto res = history_.execute(doc_, std::make_unique<core::ModifyTransformCommand>(id, next));
        !res) {
        return make_error_payload(QString::fromStdString(res.error().message));
    }
    return make_tool_result({{"ok", true}});
}

QJsonObject McpServer::tool_mirror(const QJsonObject& args) {
    const core::ObjectId id = parse_id(args.value("id"));
    const auto* obj = doc_.find_object(id);
    if (obj == nullptr) {
        return make_error_payload("Object ID not found for 'mirror'.");
    }
    const QString axis = args.value("axis").toString();
    if (axis != "x" && axis != "y" && axis != "horizontal" && axis != "vertical") {
        return make_error_payload("Invalid 'axis'. Expected 'horizontal' ('x') or 'vertical' ('y').");
    }
    const core::Rect bb = doc_.object_bounds(id);
    const double cx = bb.x + bb.width * 0.5;
    const double cy = bb.y + bb.height * 0.5;
    const bool flip_x = (axis == "x" || axis == "horizontal");
    const core::Transform flip = core::Transform::translation(cx, cy)
                                     .multiplied(core::Transform::scaling(flip_x ? -1.0 : 1.0,
                                                                          flip_x ? 1.0 : -1.0))
                                     .multiplied(core::Transform::translation(-cx, -cy));
    const core::Transform next = flip.multiplied(obj->transform);
    if (auto res = history_.execute(doc_, std::make_unique<core::ModifyTransformCommand>(id, next));
        !res) {
        return make_error_payload(QString::fromStdString(res.error().message));
    }
    return make_tool_result({{"ok", true}});
}

QJsonObject McpServer::tool_set_style(const QJsonObject& args) {
    const core::ObjectId id = parse_id(args.value("id"));
    const auto* obj = doc_.find_object(id);
    if (obj == nullptr) {
        return make_error_payload("Object ID not found for 'set_style'.");
    }
    auto st = parse_style_args(args, obj->style);
    if (!st) {
        return make_error_payload(QString::fromStdString(st.error().message));
    }
    if (auto res = history_.execute(doc_, std::make_unique<core::ModifyStyleCommand>(id, *st));
        !res) {
        return make_error_payload(QString::fromStdString(res.error().message));
    }
    return make_tool_result({{"ok", true}});
}

QJsonObject McpServer::tool_boolean_op(const QJsonObject& args) {
    const core::ObjectId a_id = parse_id(args.value("a_id"));
    const core::ObjectId b_id = parse_id(args.value("b_id"));
    const auto* obj_a = doc_.find_object(a_id);
    const auto* obj_b = doc_.find_object(b_id);
    if (obj_a == nullptr || obj_b == nullptr) {
        return make_error_payload("Both 'a_id' and 'b_id' must reference existing objects.");
    }
    const QPainterPath pa = object_to_qpainter_path(*obj_a);
    const QPainterPath pb = object_to_qpainter_path(*obj_b);
    const QString op = args.value("op").toString();

    QPainterPath out;
    if (op == "union") out = pa.united(pb);
    else if (op == "subtract") out = pa.subtracted(pb);
    else if (op == "intersect") out = pa.intersected(pb);
    else if (op == "xor") out = pa.united(pb).subtracted(pa.intersected(pb));
    else {
        return make_error_payload("Invalid 'op'. Expected union, subtract, intersect, or xor.");
    }

    core::SceneObject res_obj;
    res_obj.name = "boolean_" + op.toStdString();
    res_obj.style = obj_a->style;
    res_obj.geometry = qpainter_path_to_path_data(out);

    auto cmd = std::make_unique<core::AddObjectCommand>(std::move(res_obj));
    const auto* cmd_ptr = cmd.get();
    if (auto res = history_.execute(doc_, std::move(cmd)); !res) {
        return make_error_payload(QString::fromStdString(res.error().message));
    }
    return make_tool_result({{"ok", true}, {"id", static_cast<qint64>(cmd_ptr->created_id().value)}});
}

QJsonObject McpServer::tool_trace_image(const QJsonObject& args) {
    const QString path_str = args.value("path").toString();
    if (path_str.isEmpty()) {
        return make_error_payload("Missing required 'path' to raster image.");
    }
    const auto sandboxed = sandbox_path(path_str.toStdString());
    if (!sandboxed) {
        return make_error_payload(QString::fromStdString(sandboxed.error().message));
    }
    auto img_res = render::load_raster_image(*sandboxed);
    if (!img_res) {
        return make_error_payload(QString::fromStdString(img_res.error().message));
    }
    trace::TraceOptions opts = trace::TraceOptions::from_preset(trace::TracePreset::Logo);
    // auto: true analyses the image and uses the suggested pipeline as the base;
    // explicit mode/colors still win.
    QJsonObject analysis_json;
    if (args.value("auto").toBool()) {
        const auto analysis = trace::analyze_image(*img_res);
        opts = trace::suggested_options(analysis);
        analysis_json["type"] = QString::fromStdString(std::string(trace::to_string(analysis.type)));
        analysis_json["confidence"] = analysis.confidence;
        analysis_json["distinct_colors"] = static_cast<qint64>(analysis.distinct_colors);
        analysis_json["effective_colors"] = static_cast<qint64>(analysis.effective_colors);
        analysis_json["detail"] = QString::fromStdString(analysis.detail);
    }
    // Only an explicit 'mode' overrides the auto-suggested pipeline. Reading it
    // with a "color" default used to clobber the mode chosen by auto:true, so
    // the analysis suggestion never took effect unless the client also passed
    // mode. With no mode and no auto, keep the historical Color default.
    if (args.contains("mode")) {
        const QString mode = args.value("mode").toString("color");
        if (mode == "mono") opts.mode = trace::TraceMode::Monochrome;
        else if (mode == "sprite") opts.mode = trace::TraceMode::PixelArt;
        else if (mode == "centerline") opts.mode = trace::TraceMode::Centerline;
        else opts.mode = trace::TraceMode::Color;
    } else if (!args.value("auto").toBool()) {
        opts.mode = trace::TraceMode::Color;
    }

    if (args.contains("colors")) {
        opts.auto_colors = false;
        opts.max_colors = static_cast<std::size_t>(std::clamp(args.value("colors").toInt(8), 2, 64));
    }
    if (args.contains("separate_shapes")) {
        opts.separate_shapes = args.value("separate_shapes").toBool();
    }
    if (args.contains("fit_page")) {
        opts.fit_page_to_content = args.value("fit_page").toBool();
    }

    auto tr = trace::trace_image(*img_res, opts);
    if (!tr) {
        return make_error_payload(QString::fromStdString(tr.error().message));
    }
    // Quality report: render at the source resolution and compare (ADR 0008).
    QJsonObject quality;
    const bool dims_match = tr->document.width() == static_cast<double>(img_res->width()) &&
                            tr->document.height() == static_cast<double>(img_res->height());
    if (dims_match) {
        auto ren_res = render::render_document(tr->document, img_res->width(), img_res->height(),
                                               core::Color::white());
        if (ren_res) {
            trace_reference_ = std::move(*img_res);
            const trace::QualityReport rep = trace::evaluate_quality(trace_reference_, *ren_res);
            quality["iou"] = rep.iou;
            quality["ssim"] = rep.ssim;
            quality["hausdorff_max_px"] = rep.max_error_px;
            quality["hausdorff_mean_px"] = rep.mean_error_px;
        }
    }
    doc_ = std::move(tr->document);
    history_.clear();
    QJsonObject payload{{"ok", true},
                        {"nodes", static_cast<qint64>(tr->stats.node_count)},
                        {"colors", static_cast<qint64>(tr->stats.color_count)},
                        {"paths", static_cast<qint64>(tr->stats.path_count)}};
    if (!quality.isEmpty()) {
        payload["quality"] = quality;
    }
    if (!analysis_json.isEmpty()) {
        payload["analysis"] = analysis_json;
    }
    return make_tool_result(payload);
}

QJsonObject McpServer::tool_get_document(const QJsonObject& /*args*/) {
    QJsonObject out;
    out["ok"] = true;
    out["width"] = doc_.width();
    out["height"] = doc_.height();
    out["object_count"] = static_cast<qint64>(doc_.object_count());
    out["total_path_nodes"] = static_cast<qint64>(doc_.total_path_nodes());
    out["tree"] = serialize_object_tree(doc_, doc_.root_id());
    return make_tool_result(out);
}

QJsonObject McpServer::tool_render_preview(const QJsonObject& args) {
    const auto w = static_cast<std::uint32_t>(std::max(0, args.value("width").toInt(0)));
    const auto h = static_cast<std::uint32_t>(std::max(0, args.value("height").toInt(0)));
    auto img_res = render::render_document(doc_, w, h, core::Color::white());
    if (!img_res) {
        return make_error_payload(QString::fromStdString(img_res.error().message));
    }
    QImage qimg(img_res->data().data(), static_cast<int>(img_res->width()),
                static_cast<int>(img_res->height()),
                static_cast<qsizetype>(img_res->width() * 4U), QImage::Format_RGBA8888);
    QByteArray png_bytes;
    QBuffer buf(&png_bytes);
    buf.open(QIODevice::WriteOnly);
    if (!qimg.save(&buf, "PNG")) {
        return make_error_payload("Failed to encode PNG preview.");
    }

    QJsonObject res;
    if (!trace_reference_.empty() && trace_reference_.width() == img_res->width() &&
        trace_reference_.height() == img_res->height()) {
        const trace::QualityReport rep = trace::evaluate_quality(trace_reference_, *img_res);
        res["iou"] = rep.iou;
        res["ssim"] = rep.ssim;
        res["hausdorff_max_px"] = rep.max_error_px;
        res["hausdorff_mean_px"] = rep.mean_error_px;
    }
    QJsonArray content;
    content.append(QJsonObject{{"type", "image"},
                               {"data", QString::fromLatin1(png_bytes.toBase64())},
                               {"mimeType", "image/png"}});
    content.append(QJsonObject{
        {"type", "text"},
        {"text", QString("{\"ok\":true,\"width\":%1,\"height\":%2,\"png_bytes\":%3}")
                     .arg(img_res->width())
                     .arg(img_res->height())
                     .arg(png_bytes.size())}});
    res["content"] = content;
    res["isError"] = false;
    return res;
}

QJsonObject McpServer::tool_validate(const QJsonObject& args) {
    const auto parsed = [&]() -> core::Expected<svg::SvgParseResult> {
        if (args.contains("path")) {
            const auto sandboxed = sandbox_path(args.value("path").toString().toStdString());
            if (!sandboxed) {
                return core::Unexpected(sandboxed.error());
            }
            return svg::load_svg_file(*sandboxed);
        }
        return svg::parse_svg(args.value("svg").toString().toStdString());
    }();
    if (!parsed) {
        return make_error_payload(QString::fromStdString(parsed.error().message));
    }
    return make_tool_result({{"ok", true},
                             {"valid", true},
                             {"objects", static_cast<qint64>(parsed->document.object_count())},
                             {"warnings", static_cast<qint64>(parsed->warnings.size())}});
}

QJsonObject McpServer::tool_undo(const QJsonObject& /*args*/) {
    if (auto res = history_.undo(doc_); !res) {
        return make_error_payload(QString::fromStdString(res.error().message));
    }
    return make_tool_result({{"ok", true}});
}

QJsonObject McpServer::tool_redo(const QJsonObject& /*args*/) {
    if (auto res = history_.redo(doc_); !res) {
        return make_error_payload(QString::fromStdString(res.error().message));
    }
    return make_tool_result({{"ok", true}});
}

QJsonObject McpServer::tool_export_svg(const QJsonObject& args) {
    svg::SvgWriteOptions opts;
    opts.precision = std::clamp(args.value("precision").toInt(3), 0, 8);
    auto svg_res = svg::write_svg(doc_, opts);
    if (!svg_res) {
        return make_error_payload(QString::fromStdString(svg_res.error().message));
    }
    if (args.contains("path")) {
        const auto sandboxed = sandbox_path(args.value("path").toString().toStdString());
        if (!sandboxed) {
            return make_error_payload(QString::fromStdString(sandboxed.error().message));
        }
        if (auto wr = svg::write_file_atomic(*sandboxed, *svg_res); !wr) {
            return make_error_payload(QString::fromStdString(wr.error().message));
        }
        return make_tool_result({{"ok", true},
                                 {"path", args.value("path").toString()},
                                 {"bytes", static_cast<qint64>(svg_res->size())}});
    }
    return make_tool_result({{"ok", true}, {"svg", QString::fromStdString(*svg_res)}});
}

QJsonObject McpServer::tool_get_palette_presets(const QJsonObject& /*args*/) {
    return make_tool_result({{"ok", true}, {"presets", palette_presets_json()}});
}

}  // namespace ichnos::mcp
