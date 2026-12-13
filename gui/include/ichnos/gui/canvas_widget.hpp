#pragma once

#include <QPointF>
#include <QWidget>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "ichnos/core/command.hpp"
#include "ichnos/core/document.hpp"
#include "ichnos/core/types.hpp"
#include "ichnos/gui/design_tokens.hpp"

namespace ichnos::gui {

enum class ToolMode : std::uint8_t {
    Select,
    Rect,
    Ellipse,
    Line,
    Pen,
    NodeEdit,
    Eyedropper,
};

/// Interactive vector canvas with fluid zoom/pan, snapping, shape creation, and node editing.
class CanvasWidget final : public QWidget {
    Q_OBJECT

public:
    explicit CanvasWidget(QWidget* parent = nullptr);

    void set_document(core::Document* doc, core::CommandHistory* history);
    void set_tokens(const DesignTokens& tokens);

    void set_tool(ToolMode tool);
    [[nodiscard]] ToolMode tool() const noexcept {
        return tool_;
    }

    void set_selected_id(core::ObjectId id);
    [[nodiscard]] core::ObjectId selected_id() const noexcept {
        return selected_id_;
    }
    [[nodiscard]] core::ObjectId secondary_id() const noexcept {
        return secondary_id_;
    }

    void set_active_fill(core::Color color);
    void set_active_stroke(core::Paint stroke);
    void set_snap_to_grid(bool enabled);
    [[nodiscard]] bool snap_to_grid() const noexcept {
        return snap_to_grid_;
    }

    [[nodiscard]] double zoom() const noexcept {
        return zoom_;
    }
    void set_zoom(double zoom);
    void zoom_to_fit();

signals:
    void selection_changed(ichnos::core::ObjectId id);
    void document_modified();
    void zoom_changed(double zoom);
    void status_hint(const QString& hint);
    void color_picked(ichnos::core::Color color);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    core::Document* doc_{nullptr};
    core::CommandHistory* history_{nullptr};
    DesignTokens tokens_{DesignTokens::for_theme(ThemeMode::Dark)};

    ToolMode tool_{ToolMode::Select};
    core::ObjectId selected_id_{};
    core::ObjectId secondary_id_{};
    core::Color active_fill_{56, 189, 248, 255};
    core::Paint active_stroke_{core::NoPaint{}};

    double zoom_{1.0};
    QPointF pan_{40.0, 40.0};
    bool needs_initial_fit_{false};
    bool snap_to_grid_{false};
    double grid_step_{16.0};

    // Interaction state
    bool panning_{false};
    bool space_held_{false};
    QPointF last_mouse_pos_;
    QPointF drag_start_doc_;
    QPointF drag_curr_doc_;
    bool dragging_shape_{false};
    bool moving_object_{false};
    bool resizing_object_{false};
    core::Rect resize_orig_bounds_{};
    core::Transform move_orig_transform_{};

    // Pen tool state
    std::vector<core::Point> pen_points_;

    // NodeEdit state
    std::optional<std::size_t> active_node_idx_;
    core::PathData node_orig_path_;

    [[nodiscard]] QPointF screen_to_doc(QPointF screen) const noexcept;
    [[nodiscard]] QPointF doc_to_screen(QPointF doc_pt) const noexcept;
    [[nodiscard]] QPointF maybe_snap(QPointF doc_pt) const noexcept;
    [[nodiscard]] core::ObjectId hit_test(core::Point doc_pt) const noexcept;
    void commit_pen_path(bool close_path);
};

}  // namespace ichnos::gui
