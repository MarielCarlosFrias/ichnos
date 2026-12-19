#pragma once

#include <QColor>
#include <QString>

namespace ichnos::gui {

enum class ThemeMode { Dark, Light, Midnight, Paper, Nord };

[[nodiscard]] inline const char* theme_mode_name(ThemeMode mode) noexcept {
    switch (mode) {
        case ThemeMode::Light: return "light";
        case ThemeMode::Midnight: return "midnight";
        case ThemeMode::Paper: return "paper";
        case ThemeMode::Nord: return "nord";
        case ThemeMode::Dark: default: return "dark";
    }
}

[[nodiscard]] inline ThemeMode theme_mode_from_name(const QString& name) noexcept {
    if (name == QLatin1String("light")) return ThemeMode::Light;
    if (name == QLatin1String("midnight")) return ThemeMode::Midnight;
    if (name == QLatin1String("paper")) return ThemeMode::Paper;
    if (name == QLatin1String("nord")) return ThemeMode::Nord;
    return ThemeMode::Dark;
}

/// Single source of truth for Ichnos visual design tokens.
struct DesignTokens {
    // Colors
    QColor bg_window;
    QColor bg_surface;
    QColor bg_elevated;
    QColor bg_canvas_backdrop;
    QColor border_subtle;
    QColor border_focus;
    QColor text_primary;
    QColor text_secondary;
    QColor text_muted;
    QColor accent_primary;
    QColor accent_hover;
    QColor accent_subtle;
    QColor danger;
    QColor success;
    QColor warning;

    // Spacing & Geometry (px)
    int space_xs{4};
    int space_sm{8};
    int space_md{12};
    int space_lg{20};
    int radius_sm{4};
    int radius_md{6};
    int radius_lg{10};
    int toolbar_width{48};
    int panel_width{290};

    // Typography
    int font_size_sm{11};
    int font_size_base{13};
    int font_size_lg{16};
    int font_size_xl{22};

    [[nodiscard]] static DesignTokens for_theme(ThemeMode mode) noexcept;
};

/// Picks near-white or near-black ink that maximises WCAG contrast on `background`.
[[nodiscard]] QColor contrast_ink(const QColor& background) noexcept;

/// Muted helper-text style (token colour + small type size).
[[nodiscard]] inline QString muted_label_qss(const DesignTokens& t) {
    return QStringLiteral("color:%1;font-size:%2px;").arg(t.text_muted.name()).arg(t.font_size_sm);
}

/// Borderless icon button with a token-coloured hover surface.
[[nodiscard]] inline QString flat_icon_button_qss(const DesignTokens& t) {
    return QStringLiteral("QPushButton { border: none; background: transparent; } "
                          "QPushButton:hover { background: %1; border-radius: %2px; }")
        .arg(t.bg_elevated.name())
        .arg(t.radius_sm);
}

/// Generates the complete Qt Style Sheet (QSS) from DesignTokens.
[[nodiscard]] QString build_stylesheet(const DesignTokens& tokens);

}  // namespace ichnos::gui
