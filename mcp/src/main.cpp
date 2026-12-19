#include <QGuiApplication>
#include <cstdlib>
#include <iostream>
#include <string>

#include "ichnos/mcp/mcp_server.hpp"

#ifndef ICHNOS_VERSION
#define ICHNOS_VERSION "0.0.0"
#endif

int main(int argc, char* argv[]) {
    if (std::getenv("DISPLAY") == nullptr && std::getenv("WAYLAND_DISPLAY") == nullptr &&
        std::getenv("QT_QPA_PLATFORM") == nullptr) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    QGuiApplication app(argc, argv);
    app.setApplicationName("ichnos-mcp");
    app.setApplicationVersion(ICHNOS_VERSION);

    ichnos::mcp::McpServer server;

    // Cap the line length while reading: std::getline would happily buffer an
    // unbounded single line (a malicious client could OOM the process). JSON-RPC
    // messages here are small; 16 MiB is generous headroom for inline SVG.
    constexpr std::size_t kMaxLineBytes = 16ULL * 1024ULL * 1024ULL;
    std::string line;
    line.reserve(8192);
    char c = 0;
    bool oversize = false;
    while (std::cin.get(c)) {
        if (c == '\n') {
            if (!line.empty() && !oversize) {
                const std::string reply = server.handle_line(line);
                if (!reply.empty()) {
                    std::cout << reply << '\n' << std::flush;
                }
            } else if (oversize) {
                std::cout << "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32600,"
                             "\"message\":\"Line exceeds the maximum allowed size\"}}\n"
                          << std::flush;
            }
            line.clear();
            oversize = false;
            continue;
        }
        if (c == '\r') {
            continue;
        }
        line.push_back(c);
        if (line.size() > kMaxLineBytes) {
            oversize = true;
            line.clear();  // stop buffering; keep scanning to the next newline
        }
    }
    return 0;
}
