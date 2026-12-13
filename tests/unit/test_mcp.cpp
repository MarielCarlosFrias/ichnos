#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cstdlib>

#include "ichnos/mcp/mcp_server.hpp"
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

int main(int argc, char* argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    return ichnos::test::run_all();
}
