#pragma once

#include <QAction>
#include <QPointF>
#include <QActionGroup>
#include <QLabel>
#include <QMainWindow>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTimer>
#include <QToolBar>
#include <filesystem>
#include <memory>
#include <vector>

#include "ichnos/core/command.hpp"
#include "ichnos/core/document.hpp"
#include "ichnos/gui/canvas_widget.hpp"
#include "ichnos/gui/batch_trace.hpp"
#include "ichnos/gui/design_tokens.hpp"
#include "ichnos/gui/panels.hpp"
#include "ichnos/gui/settings.hpp"
#include "ichnos/gui/trace_panel.hpp"

#include <QCloseEvent>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QShowEvent>

namespace ichnos::gui {

/// Primary application window orchestrating Document, CommandHistory, Canvas, and Panels.
class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);

    void new_document();
    void open_svg_file(const std::filesystem::path& path);
    void open_raster_for_trace(const std::filesystem::path& path);

    [[nodiscard]] core::Document& document() noexcept {
        return doc_;
    }
    [[nodiscard]] core::CommandHistory& history() noexcept {
        return history_;
    }
    [[nodiscard]] CanvasWidget* canvas() const noexcept {
        return canvas_;
    }
    [[nodiscard]] TracePanel* trace_panel() const noexcept {
        return trace_panel_;
    }

protected:
    void closeEvent(QCloseEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    core::Document doc_;
    core::CommandHistory history_;
    std::vector<core::SceneObject> clipboard_subtree_;
    std::filesystem::path current_path_;
    bool dirty_{false};
    bool draft_offer_shown_{false};

    ThemeMode theme_mode_{ThemeMode::Dark};
    DesignTokens tokens_{DesignTokens::for_theme(ThemeMode::Dark)};

    QStackedWidget* central_stack_{nullptr};
    WelcomeWidget* welcome_{nullptr};
    CanvasWidget* canvas_{nullptr};
    QTabWidget* right_tabs_{nullptr};
    LayersPanel* layers_panel_{nullptr};
    PropertiesPanel* props_panel_{nullptr};
    TracePanel* trace_panel_{nullptr};
    QToolBar* tool_bar_{nullptr};
    QLabel* zoom_label_{nullptr};
    QLabel* hint_label_{nullptr};
    QTimer* autosave_timer_{nullptr};

    // Tool actions
    QActionGroup* tool_group_{nullptr};
    QAction* act_select_{nullptr};
    QAction* act_rect_{nullptr};
    QAction* act_ellipse_{nullptr};
    QAction* act_line_{nullptr};
    QAction* act_pen_{nullptr};
    QAction* act_node_{nullptr};
    QAction* act_eyedropper_{nullptr};
    QAction* act_hand_{nullptr};
    QAction* act_zoom_tool_{nullptr};
    QAction* act_text_{nullptr};
    QAction* act_freehand_{nullptr};
    QAction* act_polygon_{nullptr};

    // Edit/File/View actions
    QAction* act_undo_{nullptr};
    QAction* act_redo_{nullptr};
    QAction* act_delete_{nullptr};
    QAction* act_zoom_fit_{nullptr};
    QAction* act_toggle_theme_{nullptr};
    QAction* act_snap_grid_{nullptr};
    QAction* act_snap_objects_{nullptr};
    std::vector<QAction*> palette_actions_;

    [[nodiscard]] std::filesystem::path draft_path() const;
    void offer_draft_recovery();
    [[nodiscard]] bool confirm_discard_changes(const QString& action);

    void setup_ui();
    void setup_actions();
    void apply_theme(ThemeMode mode);
    void apply_preferences(const Preferences& prefs);
    void on_preferences();
    void show_editor();
    void sync_after_edit();
    void update_title();

    void on_open_dialog();
    void on_trace_dialog();
    void on_catalog();
    void on_save();
    void on_save_as();
    void on_export_png();
    void on_batch_trace();
    void show_batch_report(const std::vector<BatchRow>& rows);
    void on_undo();
    void on_redo();
    void on_delete_selected();
    void on_command_palette();
    void on_boolean_op(const QString& op);
    void on_align_center();
    void on_mirror(bool horizontal);
    void on_group_selected();
    void on_ungroup_selected();
    void on_copy();
    void on_paste();
    void on_duplicate();
    void on_copy_svg();
    void on_paste_svg();
    void on_paste_image();
    void on_reorder(bool to_front);
    void on_insert_text();
    void insert_text_at(QPointF doc_point);
};

}  // namespace ichnos::gui
