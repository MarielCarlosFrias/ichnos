#include "ichnos/mcp/mcp_server.hpp"

#include <QJsonArray>
#include <cmath>
#include <numbers>

namespace ichnos::mcp {

core::Expected<core::PathData> build_component_path(std::string_view kind, double size) {
    if (size <= 0.0) {
        return core::Unexpected(
            core::Error{core::ErrorCode::InvalidArgument, "Component size must be positive"});
    }

    const double cx = size * 0.5;
    const double cy = size * 0.5;
    core::PathData path;

    if (kind == "star") {
        constexpr int kPoints = 5;
        const double outer_r = size * 0.48;
        const double inner_r = size * 0.20;
        for (int i = 0; i < kPoints * 2; ++i) {
            const double ang =
                -std::numbers::pi * 0.5 + static_cast<double>(i) * std::numbers::pi / kPoints;
            const double r = (i % 2 == 0) ? outer_r : inner_r;
            const core::Point pt{cx + r * std::cos(ang), cy + r * std::sin(ang)};
            if (i == 0) {
                path.move_to(pt);
            } else {
                path.line_to(pt);
            }
        }
        path.close();
        return path;
    }

    if (kind == "shield") {
        path.move_to({cx, size * 0.05});
        path.line_to({size * 0.88, size * 0.18});
        path.cubic_to({size * 0.88, size * 0.58}, {size * 0.70, size * 0.82}, {cx, size * 0.95});
        path.cubic_to({size * 0.30, size * 0.82}, {size * 0.12, size * 0.58},
                      {size * 0.12, size * 0.18});
        path.close();
        return path;
    }

    if (kind == "eye") {
        path.move_to({size * 0.05, cy});
        path.cubic_to({size * 0.25, size * 0.15}, {size * 0.75, size * 0.15}, {size * 0.95, cy});
        path.cubic_to({size * 0.75, size * 0.85}, {size * 0.25, size * 0.85}, {size * 0.05, cy});
        path.close();
        return path;
    }

    if (kind == "leaf") {
        path.move_to({size * 0.15, size * 0.85});
        path.cubic_to({size * 0.10, size * 0.30}, {size * 0.55, size * 0.05},
                      {size * 0.88, size * 0.12});
        path.cubic_to({size * 0.92, size * 0.50}, {size * 0.65, size * 0.90},
                      {size * 0.15, size * 0.85});
        path.close();
        return path;
    }

    if (kind == "arrow") {
        path.move_to({size * 0.10, size * 0.38});
        path.line_to({size * 0.58, size * 0.38});
        path.line_to({size * 0.58, size * 0.18});
        path.line_to({size * 0.92, cy});
        path.line_to({size * 0.58, size * 0.82});
        path.line_to({size * 0.58, size * 0.62});
        path.line_to({size * 0.10, size * 0.62});
        path.close();
        return path;
    }

    return core::Unexpected(core::Error{
        core::ErrorCode::InvalidArgument,
        "Unknown component '" + std::string(kind) +
            "'. Available: star, shield, eye, leaf, arrow"});
}

QJsonObject palette_presets_json() {
    QJsonObject presets;
    presets["ichnos_cyan"] = QJsonArray{"#121316", "#1A1C21", "#38BDF8", "#7DD3FC", "#F1F5F9"};
    presets["nordic_minimal"] = QJsonArray{"#2E3440", "#4C566A", "#88C0D0", "#81A1C1", "#ECEFF4"};
    presets["warm_terracotta"] = QJsonArray{"#2B2118", "#6F1A07", "#D95D39", "#F0A202", "#F7F3E3"};
    presets["forest_emerald"] = QJsonArray{"#0B2027", "#1B4332", "#2D6A4F", "#52B788", "#D8F3DC"};
    presets["retro_arcade"] = QJsonArray{"#1B1B1E", "#E63946", "#F4A261", "#2A9D8F", "#F1FAEE"};
    return presets;
}

}  // namespace ichnos::mcp
