#pragma once

#include <QColor>
#include <QString>

namespace ichnos::gui {

enum class ThemeMode { Dark, Light };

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

/// Generates the complete Qt Style Sheet (QSS) from DesignTokens.
[[nodiscard]] QString build_stylesheet(const DesignTokens& tokens);

}  // namespace ichnos::gui
