#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <filesystem>
#include <string>
#include <string_view>

#include "ichnos/core/command.hpp"
#include "ichnos/core/document.hpp"
#include "ichnos/trace/image.hpp"
#include "ichnos/trace/trace.hpp"

namespace ichnos::mcp {

/// Lightweight, 100% offline JSON-RPC 2.0 MCP server operating on an active Document.
class McpServer {
public:
    McpServer();

    /// Processes a single JSON-RPC 2.0 request line and returns a JSON-RPC response string.
    /// Returns an empty string for notifications (requests without an "id").
    [[nodiscard]] std::string handle_line(std::string_view line);

    /// Returns the MCP tool definitions (name, description, inputSchema).
    [[nodiscard]] static QJsonArray tool_schemas();

    [[nodiscard]] const core::Document& document() const noexcept {
        return doc_;
    }

private:
    core::Document doc_;
    trace::ImageBuffer trace_reference_;  ///< Source raster of the last trace (quality reports).
    core::CommandHistory history_;
    std::string mcp_root_;  ///< ICHNOS_MCP_ROOT: opt-in filesystem sandbox for file tools.

    [[nodiscard]] QJsonObject dispatch_tool(const QString& name, const QJsonObject& args);

    /// Confine a user-supplied path to ICHNOS_MCP_ROOT (when set). Absolute and
    /// relative paths are both accepted; symlinks are resolved so a link inside
    /// the root cannot point outside it. With the variable unset the path is
    /// returned unchanged (the sandbox is opt-in, since MCP is a local tool).
    [[nodiscard]] core::Expected<std::filesystem::path> sandbox_path(
        std::string_view user_path) const;

    // Tool handlers
    [[nodiscard]] QJsonObject tool_new_document(const QJsonObject& args);
    [[nodiscard]] QJsonObject tool_add_shape(const QJsonObject& args);
    [[nodiscard]] QJsonObject tool_add_path(const QJsonObject& args);
    [[nodiscard]] QJsonObject tool_add_text(const QJsonObject& args);
    [[nodiscard]] QJsonObject tool_add_component(const QJsonObject& args);
    [[nodiscard]] QJsonObject tool_edit_object(const QJsonObject& args);
    [[nodiscard]] QJsonObject tool_delete_object(const QJsonObject& args);
    [[nodiscard]] QJsonObject tool_group(const QJsonObject& args);
    [[nodiscard]] QJsonObject tool_move(const QJsonObject& args);
    [[nodiscard]] QJsonObject tool_scale(const QJsonObject& args);
    [[nodiscard]] QJsonObject tool_rotate(const QJsonObject& args);
    [[nodiscard]] QJsonObject tool_align(const QJsonObject& args);
    [[nodiscard]] QJsonObject tool_mirror(const QJsonObject& args);
    [[nodiscard]] QJsonObject tool_set_style(const QJsonObject& args);
    [[nodiscard]] QJsonObject tool_boolean_op(const QJsonObject& args);
    [[nodiscard]] QJsonObject tool_trace_image(const QJsonObject& args);
    [[nodiscard]] QJsonObject tool_get_document(const QJsonObject& args);
    [[nodiscard]] QJsonObject tool_render_preview(const QJsonObject& args);
    [[nodiscard]] QJsonObject tool_validate(const QJsonObject& args);
    [[nodiscard]] QJsonObject tool_undo(const QJsonObject& args);
    [[nodiscard]] QJsonObject tool_redo(const QJsonObject& args);
    [[nodiscard]] QJsonObject tool_export_svg(const QJsonObject& args);
    [[nodiscard]] QJsonObject tool_get_palette_presets(const QJsonObject& args);
};

/// Builds a ready-made vector component ("star", "shield", "eye", "leaf", "arrow").
[[nodiscard]] core::Expected<core::PathData> build_component_path(std::string_view kind,
                                                                  double size);

/// Returns built-in curated color palette presets as JSON.
[[nodiscard]] QJsonObject palette_presets_json();

}  // namespace ichnos::mcp
