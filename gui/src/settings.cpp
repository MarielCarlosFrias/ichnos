#include "ichnos/gui/settings.hpp"

#include <QSettings>
#include <algorithm>

namespace ichnos::gui {

namespace {
constexpr auto kGridEnabled = "snap/gridEnabled";
constexpr auto kGridSize = "snap/gridSize";
constexpr auto kObjectsEnabled = "snap/objectsEnabled";
constexpr auto kObjectTolerancePx = "snap/objectTolerancePx";
constexpr auto kTheme = "ui/theme";
constexpr auto kLanguage = "ui/language";
}  // namespace

Preferences load_preferences() {
    const QSettings s("Ichnos", "Ichnos");
    Preferences p;
    p.grid_enabled = s.value(kGridEnabled, false).toBool();
    p.grid_size = std::clamp(s.value(kGridSize, 16.0).toDouble(), 1.0, 256.0);
    p.objects_enabled = s.value(kObjectsEnabled, true).toBool();
    p.object_tolerance_px = std::clamp(s.value(kObjectTolerancePx, 6).toInt(), 1, 64);
    const QString theme = s.value(kTheme, QStringLiteral("dark")).toString();
    p.theme = (theme == QStringLiteral("light") || theme == QStringLiteral("midnight") ||
               theme == QStringLiteral("paper") || theme == QStringLiteral("nord"))
                  ? theme
                  : QStringLiteral("dark");
    const QString language = s.value(kLanguage, QStringLiteral("system")).toString();
    if (language == QStringLiteral("en") || language == QStringLiteral("pt_BR")) {
        p.language = language;
    } else {
        p.language = QStringLiteral("system");
    }
    return p;
}

void save_preferences(const Preferences& prefs) {
    QSettings s("Ichnos", "Ichnos");
    s.setValue(kGridEnabled, prefs.grid_enabled);
    s.setValue(kGridSize, std::clamp(prefs.grid_size, 1.0, 256.0));
    s.setValue(kObjectsEnabled, prefs.objects_enabled);
    s.setValue(kObjectTolerancePx, std::clamp(prefs.object_tolerance_px, 1, 64));
    s.setValue(kTheme, (prefs.theme == QStringLiteral("light") || prefs.theme == QStringLiteral("midnight") ||
                        prefs.theme == QStringLiteral("paper") || prefs.theme == QStringLiteral("nord"))
                           ? prefs.theme
                           : QStringLiteral("dark"));
    s.setValue(kLanguage, prefs.language);
}

}  // namespace ichnos::gui
