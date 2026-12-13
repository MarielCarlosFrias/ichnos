#include <QGuiApplication>
#include <cstdlib>
#include <iostream>
#include <string>

#include "ichnos/mcp/mcp_server.hpp"

int main(int argc, char* argv[]) {
    if (std::getenv("DISPLAY") == nullptr && std::getenv("WAYLAND_DISPLAY") == nullptr &&
        std::getenv("QT_QPA_PLATFORM") == nullptr) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    QGuiApplication app(argc, argv);
    app.setApplicationName("ichnos-mcp");
    app.setApplicationVersion("0.1.0");

    ichnos::mcp::McpServer server;
    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty()) {
            continue;
        }
        const std::string reply = server.handle_line(line);
        if (!reply.empty()) {
            std::cout << reply << '\n' << std::flush;
        }
    }
    return 0;
}
