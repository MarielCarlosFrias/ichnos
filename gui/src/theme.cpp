#include "ichnos/gui/design_tokens.hpp"

#include <cmath>

namespace ichnos::gui {

namespace {

// Relative luminance of an sRGB colour (WCAG 2.x definition).
[[nodiscard]] double srgb_luminance(const QColor& c) noexcept {
    const auto channel = [](double v) {
        v /= 255.0;
        return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * channel(c.red()) + 0.7152 * channel(c.green()) +
           0.0722 * channel(c.blue());
}

}  // namespace

// Text colour that stays readable on top of an arbitrary background: pick white
// or near-black, whichever yields the higher WCAG contrast ratio. A fixed dark
// ink failed AA on the Paper theme's mid-brown accent (~3.8:1).
QColor contrast_ink(const QColor& background) noexcept {
    const double lum = srgb_luminance(background);
    const double contrast_white = 1.05 / (lum + 0.05);
    const double contrast_black = (lum + 0.05) / 0.05;  // black luminance = 0
    return contrast_white >= contrast_black ? QColor("#FFFFFF") : QColor("#0B1117");
}

DesignTokens DesignTokens::for_theme(ThemeMode mode) noexcept {
    DesignTokens t;
    if (mode == ThemeMode::Dark) {
        t.bg_window = QColor("#121316");
        t.bg_surface = QColor("#1A1C21");
        t.bg_elevated = QColor("#24272E");
        t.bg_canvas_backdrop = QColor("#0D0E10");
        t.border_subtle = QColor("#2D3139");
        t.border_focus = QColor("#38BDF8");
        t.text_primary = QColor("#F1F5F9");
        t.text_secondary = QColor("#94A3B8");
        t.text_muted = QColor("#64748B");
        t.accent_primary = QColor("#38BDF8");  // Trace Cyan
        t.accent_hover = QColor("#7DD3FC");
        t.accent_subtle = QColor(56, 189, 248, 38);
        t.danger = QColor("#F87171");
        t.success = QColor("#34D399");
        t.warning = QColor("#FBBF24");
    } else if (mode == ThemeMode::Midnight) {
        // OLED black: no backlight glow, high contrast, same cyan accent.
        t.bg_window = QColor("#050507");
        t.bg_surface = QColor("#0D0D10");
        t.bg_elevated = QColor("#16161C");
        t.bg_canvas_backdrop = QColor("#000000");
        t.border_subtle = QColor("#1E2430");
        t.border_focus = QColor("#38BDF8");
        t.text_primary = QColor("#E8ECF4");
        t.text_secondary = QColor("#8A94A6");
        t.text_muted = QColor("#5B6474");
        t.accent_primary = QColor("#38BDF8");
        t.accent_hover = QColor("#7DD3FC");
        t.accent_subtle = QColor(56, 189, 248, 44);
        t.danger = QColor("#FB7185");
        t.success = QColor("#34D399");
        t.warning = QColor("#FBBF24");
    } else if (mode == ThemeMode::Nord) {
        // Nord (arctic, polar night) palette: https://www.nordtheme.com/
        t.bg_window = QColor("#2E3440");
        t.bg_surface = QColor("#3B4252");
        t.bg_elevated = QColor("#434C5E");
        t.bg_canvas_backdrop = QColor("#242933");
        t.border_subtle = QColor("#4C566A");
        t.border_focus = QColor("#88C0D0");
        t.text_primary = QColor("#ECEFF4");
        t.text_secondary = QColor("#D8DEE9");
        t.text_muted = QColor("#7B88A1");
        t.accent_primary = QColor("#88C0D0");
        t.accent_hover = QColor("#8FBCBB");
        t.accent_subtle = QColor(136, 192, 208, 40);
        t.danger = QColor("#BF616A");
        t.success = QColor("#A3BE8C");
        t.warning = QColor("#EBCB8B");
    } else if (mode == ThemeMode::Paper) {
        // Warm sepia "paper" light theme for long, paper-like editing sessions.
        t.bg_window = QColor("#F5EFE6");
        t.bg_surface = QColor("#FDFAF3");
        t.bg_elevated = QColor("#E9E2D2");
        t.bg_canvas_backdrop = QColor("#E4DCCB");
        t.border_subtle = QColor("#D8CDB8");
        t.border_focus = QColor("#B45309");
        t.text_primary = QColor("#3F3A33");
        t.text_secondary = QColor("#6B6257");
        t.text_muted = QColor("#918674");  // >=3:1 non-text contrast on the paper bg
        t.accent_primary = QColor("#B45309");
        t.accent_hover = QColor("#92400E");
        t.accent_subtle = QColor(180, 83, 9, 28);
        t.danger = QColor("#B91C1C");
        t.success = QColor("#15803D");
        t.warning = QColor("#B45309");
    } else {
        t.bg_window = QColor("#F4F5F7");
        t.bg_surface = QColor("#FFFFFF");
        t.bg_elevated = QColor("#E2E8F0");
        t.bg_canvas_backdrop = QColor("#E5E7EB");
        t.border_subtle = QColor("#CBD5E1");
        t.border_focus = QColor("#0284C7");
        t.text_primary = QColor("#0F172A");
        t.text_secondary = QColor("#475569");
        t.text_muted = QColor("#7A8DA7");  // >=3:1 non-text contrast on the light bg
        t.accent_primary = QColor("#0284C7");
        t.accent_hover = QColor("#0369A1");
        t.accent_subtle = QColor(2, 132, 199, 28);
        t.danger = QColor("#DC2626");
        t.success = QColor("#059669");
        t.warning = QColor("#B45309");
    }
    return t;
}

QString build_stylesheet(const DesignTokens& t) {
    return QString(
               "QMainWindow, QDialog, QWidget {"
               "  background-color: %1;"
               "  color: %2;"
               "  font-size: %3px;"
               "}"
               "QMenuBar {"
               "  background-color: %4;"
               "  border-bottom: 1px solid %5;"
               "  padding: 2px 6px;"
               "}"
               "QMenuBar::item:selected, QMenu::item:selected {"
               "  background-color: %6;"
               "  border-radius: %7px;"
               "}"
               "QMenu {"
               "  background-color: %4;"
               "  border: 1px solid %5;"
               "  padding: 4px;"
               "}"
               "QToolBar {"
               "  background-color: %4;"
               "  border-right: 1px solid %5;"
               "  spacing: 4px;"
               "  padding: 6px 4px;"
               "}"
               "QToolButton {"
               "  background-color: transparent;"
               "  border: 1px solid transparent;"
               "  border-radius: %7px;"
               "  padding: 6px;"
               "}"
               "QToolButton:hover {"
               "  background-color: %8;"
               "}"
               "QToolButton:checked {"
               "  background-color: %6;"
               "  border: 1px solid %9;"
               "}"
               "QPushButton {"
               "  background-color: %8;"
               "  border: 1px solid %5;"
               "  border-radius: %7px;"
               "  padding: 6px 12px;"
               "}"
               "QPushButton:hover {"
               "  border-color: %9;"
               "}"
               "QPushButton:focus, QToolButton:focus {"
               "  border: 1px solid %9;"
               "}"
               "QPushButton:pressed {"
               "  background-color: %6;"
               "  border-color: %9;"
               "}"
               "QPushButton:disabled, QToolButton:disabled {"
               "  color: %10;"
               "  border-color: %5;"
               "}"
               "QPushButton#primaryButton {"
               "  background-color: %9;"
               "  color: @@ON_ACCENT@@;"
               "  font-weight: 600;"
               "  border: none;"
               "}"
               "QLineEdit, QDoubleSpinBox, QSpinBox, QComboBox {"
               "  background-color: %1;"
               "  border: 1px solid %5;"
               "  border-radius: %7px;"
               "  padding: 4px 8px;"
               "}"
               "QLineEdit:focus, QDoubleSpinBox:focus, QSpinBox:focus {"
               "  border-color: %9;"
               "}"
               "QTreeWidget, QListWidget {"
               "  background-color: %4;"
               "  border: 1px solid %5;"
               "  border-radius: %7px;"
               "}"
               "QTreeWidget::item { padding: 2px 4px; }"
               "QTreeWidget::item:selected, QListWidget::item:selected {"
               "  background-color: %6;"
               "}"
               "QTabWidget::pane {"
               "  border-left: 1px solid %5;"
               "  background-color: %4;"
               "}"
               "QTabBar::tab {"
               "  background-color: %1;"
               "  padding: 6px 12px;"
               "  border-bottom: 2px solid transparent;"
               "}"
               "QTabBar::tab:selected {"
               "  background-color: %4;"
               "  border-bottom: 2px solid %9;"
               "}"
               "QStatusBar {"
               "  background-color: %4;"
               "  border-top: 1px solid %5;"
               "  color: %10;"
               "}")
        .arg(t.bg_window.name(), t.text_primary.name())
        .arg(t.font_size_base)
        .arg(t.bg_surface.name(), t.border_subtle.name(), t.accent_subtle.name(QColor::HexArgb))
        .arg(t.radius_md)
        .arg(t.bg_elevated.name(), t.accent_primary.name(), t.text_secondary.name())
        .replace(QStringLiteral("@@ON_ACCENT@@"),
                 contrast_ink(t.accent_primary).name());
}

}  // namespace ichnos::gui
