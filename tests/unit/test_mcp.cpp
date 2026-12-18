#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>

#include "ichnos/mcp/mcp_server.hpp"
#include "ichnos/svg/svg_io.hpp"
#include "ichnos/render/render.hpp"
#include "ichnos/trace/image.hpp"
#include "test_framework.hpp"

using namespace ichnos::mcp;

namespace {

QJsonObject call_rpc(McpServer& srv, const QString& json_line) {
    const std::string reply = srv.handle_line(json_line.toStdString());
    const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(reply));
    return doc.object();
}

QJsonObject parse_tool_json(const QJsonObject& rpc_resp) {
    const QJsonArray content = rpc_resp.value("result").toObject().value("content").toArray();
    for (const auto& item : content) {
        const auto obj = item.toObject();
        if (obj.value("type").toString() == "text") {
            return QJsonDocument::fromJson(obj.value("text").toString().toUtf8()).object();
        }
    }
    return {};
}

}  // namespace

TEST_CASE("MCP initialize, tools/list, and shape/component/preview workflow") {
    McpServer srv;

    auto init = call_rpc(srv, R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})");
    CHECK(init.value("result").toObject().value("serverInfo").toObject().value("name").toString() ==
          "ichnos-mcp");

    auto list = call_rpc(srv, R"({"jsonrpc":"2.0","id":2,"method":"tools/list","params":{}})");
    const auto tools = list.value("result").toObject().value("tools").toArray();
    CHECK(tools.size() == 23);

    auto new_doc = call_rpc(
        srv,
        R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"new_document","arguments":{"width":256,"height":256}}})");
    CHECK(parse_tool_json(new_doc).value("ok").toBool());

    auto add_star = call_rpc(
        srv,
        R"({"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"add_component","arguments":{"component":"star","size":80,"x":20,"y":20,"fill":"#38bdf8"}}})");
    const auto star_payload = parse_tool_json(add_star);
    CHECK(star_payload.value("ok").toBool());
    const qint64 star_id = star_payload.value("id").toInteger();
    CHECK(star_id > 1);

    auto add_txt = call_rpc(
        srv,
        R"({"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"add_text","arguments":{"text":"Hi","x":10,"y":200,"font_size":24,"fill":"#000000"}}})");
    CHECK(parse_tool_json(add_txt).value("ok").toBool());

    auto doc_tree = call_rpc(
        srv,
        R"({"jsonrpc":"2.0","id":6,"method":"tools/call","params":{"name":"get_document","arguments":{}}})");
    CHECK(parse_tool_json(doc_tree).value("object_count").toInt() == 3);

    auto preview = call_rpc(
        srv,
        R"({"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"render_preview","arguments":{"width":64,"height":64}}})");
    const auto content = preview.value("result").toObject().value("content").toArray();
    REQUIRE(content.size() >= 2);
    CHECK(content[0].toObject().value("type").toString() == "image");
    CHECK(content[0].toObject().value("mimeType").toString() == "image/png");
    CHECK(!content[0].toObject().value("data").toString().isEmpty());

    // Clear error message on invalid tool / invalid ID
    auto bad = call_rpc(
        srv,
        R"({"jsonrpc":"2.0","id":8,"method":"tools/call","params":{"name":"delete_object","arguments":{"id":99999}}})");
    CHECK(bad.value("result").toObject().value("isError").toBool());
    CHECK(!parse_tool_json(bad).value("error").toString().isEmpty());
}

TEST_CASE("MCP trace_image honors separation and page crop params") {
    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "ichnos_mcp_trace_test";
    std::filesystem::remove_all(tmp_dir);
    std::filesystem::create_directories(tmp_dir);
    auto img_res = ichnos::trace::ImageBuffer::create(160, 80, ichnos::core::Color::white());
    REQUIRE(img_res.has_value());
    for (int x = 20; x < 50; ++x) {
        for (int y = 20; y < 50; ++y) {
            img_res->set_pixel(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y),
                               ichnos::core::Color::black());
        }
    }
    for (int x = 90; x < 120; ++x) {
        for (int y = 20; y < 50; ++y) {
            img_res->set_pixel(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y),
                               ichnos::core::Color::black());
        }
    }
    const std::filesystem::path png = tmp_dir / "sheet.png";
    REQUIRE(ichnos::render::save_png(*img_res, png).has_value());

    McpServer srv;
    call_rpc(srv, R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})");

    const std::string png_arg = "\"path\":\"" + png.string() + "\"";
    const auto call_trace = [&srv, &png_arg](int id, const std::string& extra) {
        const std::string req =
            std::string("{\"jsonrpc\":\"2.0\",\"id\":") + std::to_string(id) +
            ",\"method\":\"tools/call\",\"params\":{\"name\":\"trace_image\","
            "\"arguments\":{" +
            png_arg + extra + "}}}";
        return call_rpc(srv, QString::fromStdString(req));
    };
    const auto doc_json = [&srv](int id) {
        const std::string req =
            std::string("{\"jsonrpc\":\"2.0\",\"id\":") + std::to_string(id) +
            ",\"method\":\"tools/call\",\"params\":{\"name\":\"get_document\","
            "\"arguments\":{}}}";
        return parse_tool_json(call_rpc(srv, QString::fromStdString(req)));
    };

    auto t_off = call_trace(2, ",\"mode\":\"mono\",\"separate_shapes\":false");
    CHECK(parse_tool_json(t_off).value("ok").toBool());
    CHECK(doc_json(3).value("object_count").toInt() == 2);

    auto t_on = call_trace(4, ",\"mode\":\"mono\"");
    CHECK(parse_tool_json(t_on).value("ok").toBool());
    CHECK(doc_json(5).value("object_count").toInt() == 3);

    auto t_fit = call_trace(6, ",\"mode\":\"mono\",\"fit_page\":true");
    CHECK(parse_tool_json(t_fit).value("ok").toBool());
    CHECK(doc_json(7).value("width").toDouble() < 160.0);
    std::filesystem::remove_all(tmp_dir);
}

// Regression: grouping must preserve each member's subtree and be atomic, and
// edit_object's visibility flag must be undoable. The old group tool shallow-
// copied objects (a grouped group lost its children) and mutated visibility
// outside the command history.
TEST_CASE("MCP group preserves subtrees atomically and edit_object visibility is undoable") {
    McpServer srv;
    (void)call_rpc(srv, R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"new_document","arguments":{"width":256,"height":256}}})");

    const auto add_rect = [&srv](int id, const QString& name) -> qint64 {
        const QString req = QString(
                                R"({"jsonrpc":"2.0","id":%1,"method":"tools/call","params":{"name":"add_shape","arguments":{"shape":"rect","x":20,"y":20,"width":40,"height":40,"name":"%2"}}})")
                                .arg(id)
                                .arg(name);
        return parse_tool_json(call_rpc(srv, req)).value("id").toInteger();
    };
    const auto doc_tree = [&srv](int id) {
        const QString req = QString(
                                R"({"jsonrpc":"2.0","id":%1,"method":"tools/call","params":{"name":"get_document","arguments":{}}})")
                                .arg(id);
        return parse_tool_json(call_rpc(srv, req)).value("tree").toObject();
    };
    // Depth-first search for a node by id.
    std::function<QJsonObject(const QJsonObject&, qint64)> find_node =
        [&](const QJsonObject& node, qint64 target) -> QJsonObject {
        if (node.value("id").toInteger() == target) {
            return node;
        }
        for (const auto& child : node.value("children").toArray()) {
            if (const auto found = find_node(child.toObject(), target); !found.isEmpty()) {
                return found;
            }
        }
        return {};
    };

    const qint64 r1 = add_rect(2, "r1");
    const qint64 r2 = add_rect(3, "r2");
    CHECK(r1 > 1);
    CHECK(r2 > 1);

    // Group the two rectangles.
    const QString group_req = QString(
                                  R"({"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"group","arguments":{"ids":[%1,%2],"name":"g1"}}})")
                                  .arg(r1)
                                  .arg(r2);
    const auto group_payload = parse_tool_json(call_rpc(srv, group_req));
    CHECK(group_payload.value("ok").toBool());
    const qint64 g1 = group_payload.value("group_id").toInteger();

    const auto tree_after_group = doc_tree(5);
    const auto g1_node = find_node(tree_after_group, g1);
    CHECK(!g1_node.isEmpty());
    CHECK(g1_node.value("type").toString() == "group");
    // Both members are still inside the group.
    CHECK(g1_node.value("children").toArray().size() == 2);

    // Group the group with a third shape: the inner group must keep its children.
    const qint64 r3 = add_rect(6, "r3");
    const QString nested_req = QString(
                                   R"({"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"group","arguments":{"ids":[%1,%2],"name":"g2"}}})")
                                   .arg(g1)
                                   .arg(r3);
    const auto nested_payload = parse_tool_json(call_rpc(srv, nested_req));
    CHECK(nested_payload.value("ok").toBool());
    const qint64 g2 = nested_payload.value("group_id").toInteger();

    const auto tree_after_nested = doc_tree(8);
    const auto g2_node = find_node(tree_after_nested, g2);
    CHECK(!g2_node.isEmpty());
    CHECK(g2_node.value("children").toArray().size() == 2);  // inner group + r3
    const auto inner = find_node(g2_node, g1);
    CHECK(!inner.isEmpty());
    CHECK(inner.value("children").toArray().size() == 2);  // r1 + r2 preserved

    // Undo the nested group: g2 dissolves and g1 (with its members) returns to
    // the root. History is [r1, r2, group_g1, r3, group_g2], so one undo pops
    // group_g2 only.
    (void)call_rpc(srv, R"({"jsonrpc":"2.0","id":9,"method":"tools/call","params":{"name":"undo","arguments":{}}})");
    const auto tree_after_undo = doc_tree(10);
    CHECK(find_node(tree_after_undo, g2).isEmpty());
    const auto g1_restored = find_node(tree_after_undo, g1);
    CHECK(!g1_restored.isEmpty());
    CHECK(g1_restored.value("children").toArray().size() == 2);  // r1 + r2 intact

    // edit_object visibility must go through history (undoable).
    const QString hide_req = QString(
                                 R"({"jsonrpc":"2.0","id":11,"method":"tools/call","params":{"name":"edit_object","arguments":{"id":%1,"visible":false}}})")
                                 .arg(r1);
    CHECK(parse_tool_json(call_rpc(srv, hide_req)).value("ok").toBool());
    auto find_visible = [&find_node](const QJsonObject& tree, qint64 id) {
        const auto node = find_node(tree, id);
        return node.value("visible").toBool(true);
    };
    CHECK(find_visible(doc_tree(12), r1) == false);
    (void)call_rpc(srv, R"({"jsonrpc":"2.0","id":13,"method":"tools/call","params":{"name":"undo","arguments":{}}})");
    CHECK(find_visible(doc_tree(14), r1) == true);
}

// Regression: with ICHNOS_MCP_ROOT set, the file tools (validate/export_svg/
// trace_image) must refuse paths outside the root; inside it they work.
TEST_CASE("MCP file tools respect the ICHNOS_MCP_ROOT sandbox") {
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / "ichnos_mcp_sandbox_root";
    const fs::path outside = fs::temp_directory_path() / "ichnos_mcp_sandbox_outside.svg";
    fs::remove_all(root);
    fs::create_directories(root);
    {
        std::ofstream out(outside);
        out << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"10\" height=\"10\">"
               "<rect width=\"5\" height=\"5\"/></svg>";
        std::ofstream inside(root / "inside.svg");
        inside << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"10\" height=\"10\">"
                  "<rect width=\"5\" height=\"5\"/></svg>";
    }

    const auto call = [](McpServer& srv, int id, const QString& name, const QJsonObject& args_obj) {
        QJsonObject params;
        params["name"] = name;
        params["arguments"] = args_obj;
        QJsonObject req;
        req["jsonrpc"] = "2.0";
        req["id"] = id;
        req["method"] = "tools/call";
        req["params"] = params;
        return parse_tool_json(call_rpc(srv, QString::fromUtf8(
                                  QJsonDocument(req).toJson(QJsonDocument::Compact))));
    };
    const QString outside_q = QString::fromStdString(outside.string());
    const QString inside_q = QString::fromStdString((root / "inside.svg").string());

    qputenv("ICHNOS_MCP_ROOT", root.string().c_str());
    QJsonObject payload_outside, payload_export_outside, payload_inside;
    {
        McpServer srv;  // reads the env var in the constructor
        payload_outside = call(srv, 1, "validate", QJsonObject{{"path", outside_q}});
        payload_export_outside =
            call(srv, 2, "export_svg", QJsonObject{{"path", outside_q}});
        payload_inside = call(srv, 3, "validate", QJsonObject{{"path", inside_q}});
    }
    qputenv("ICHNOS_MCP_ROOT", "");  // disable for any later test in this process

    CHECK(payload_outside.value("ok").toBool() == false);
    CHECK(payload_outside.value("error").toString().contains("ICHNOS_MCP_ROOT"));
    CHECK(payload_export_outside.value("ok").toBool() == false);
    CHECK(payload_export_outside.value("error").toString().contains("ICHNOS_MCP_ROOT"));
    // A path inside the root is allowed (the file is a valid SVG).
    CHECK(payload_inside.value("ok").toBool() == true);
    CHECK(payload_inside.value("valid").toBool() == true);

    fs::remove_all(root);
    fs::remove_all(outside);
}

int main(int argc, char* argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    return ichnos::test::run_all();
}
