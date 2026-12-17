#pragma once

#include <QString>

namespace ichnos::gui {

/// User-tunable preferences, persisted in QSettings("Ichnos", "Ichnos").
/// Missing or out-of-range values fall back to the defaults below.
struct Preferences {
    bool grid_enabled{false};     ///< snap/gridEnabled — Snap to grid (View menu)
    double grid_size{16.0};       ///< snap/gridSize — document units
    bool objects_enabled{true};   ///< snap/objectsEnabled — object snapping + smart guides
    int object_tolerance_px{6};   ///< snap/objectTolerancePx — magnet radius, screen px
    QString theme{"dark"};        ///< ui/theme — "dark" | "light"
    QString language{"system"};   ///< ui/language — "system" | "en" | "pt_BR"
};

[[nodiscard]] Preferences load_preferences();
void save_preferences(const Preferences& prefs);

}  // namespace ichnos::gui
