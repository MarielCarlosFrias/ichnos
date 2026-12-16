#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cstdlib>
#include <filesystem>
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

int main(int argc, char* argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    return ichnos::test::run_all();
}
