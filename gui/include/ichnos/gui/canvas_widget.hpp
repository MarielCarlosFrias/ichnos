#pragma once

#include <QPointF>
#include <QWidget>
#include <array>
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
    Hand,
    Zoom,
    Text,
    Freehand,
    Polygon,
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
    void set_snap_objects(bool enabled);
    [[nodiscard]] bool snap_objects() const noexcept {
        return snap_objects_;
    }
    void set_snap_tolerance_px(int px);
    [[nodiscard]] int snap_tolerance_px() const noexcept {
        return snap_tolerance_px_;
    }
    void set_grid_step(double step);
    [[nodiscard]] double grid_step() const noexcept {
        return grid_step_;
    }

    [[nodiscard]] double zoom() const noexcept {
        return zoom_;
    }
    void set_zoom(double zoom);
    void zoom_to_fit();

    // Coordinate mapping (public for tests and host embedding).
    [[nodiscard]] QPointF screen_to_doc(QPointF screen) const noexcept;
    [[nodiscard]] QPointF doc_to_screen(QPointF doc_pt) const noexcept;

signals:
    void selection_changed(ichnos::core::ObjectId id);
    void document_modified();
    void zoom_changed(double zoom);
    void status_hint(const QString& hint);
    void color_picked(ichnos::core::Color color);
    /// Emitted when the Text tool is clicked: the host shows the text dialog
    /// and inserts outlined text at the document point.
    void text_place_requested(QPointF doc_point);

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
    enum class ResizeHandle : std::uint8_t {
        None,
        TopLeft,
        Top,
        TopRight,
        Right,
        BottomRight,
        Bottom,
        BottomLeft,
        Left
    };
    enum class NodePart : std::uint8_t { Anchor, Ctrl1, Ctrl2 };

    struct PenNode {
        core::Point anchor{};
        core::Point handle_in{};
        core::Point handle_out{};
    };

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
    bool snap_objects_{true};
    int snap_tolerance_px_{6};
    double grid_step_{16.0};

    // Interaction state
    bool panning_{false};
    bool space_held_{false};
    bool shift_held_{false};
    QPointF last_mouse_pos_;
    QPointF drag_start_doc_;
    QPointF drag_curr_doc_;
    bool dragging_shape_{false};
    bool moving_object_{false};
    std::optional<double> snap_guide_x_;  // doc-x of the active vertical guide line
    std::optional<double> snap_guide_y_;  // doc-y of the active horizontal guide line
    ResizeHandle resize_handle_{ResizeHandle::None};
    core::Rect resize_orig_bounds_{};
    core::Transform move_orig_transform_{};
    bool rotating_{false};
    double rotate_start_angle_{0.0};
    core::Point rotate_center_{};
    core::Rect move_orig_bounds_{};
    core::ObjectId hover_id_{};

    // Freehand tool state
    bool freehand_active_{false};
    std::vector<QPointF> freehand_points_;

    // Pen tool state (click = corner, click+drag = smooth cubic handles)
    std::vector<PenNode> pen_nodes_;
    bool pen_dragging_handle_{false};

    // NodeEdit state
    std::optional<std::size_t> active_node_idx_;
    NodePart active_node_part_{NodePart::Anchor};
    core::PathData node_orig_path_;

    // Screen-space selection geometry: display bounds expanded to a minimum
    // on-screen size (zero-width/height objects such as vertical/horizontal
    // lines still get a usable overlay), 8 handles (TL,T,TR,R,BR,B,BL,L) and
    // a rotation handle above the top-center.
    struct SelectionGeom {
        QRectF rect;
        std::array<QPointF, 8> handles{};
        QPointF rotate_handle;
        core::Point center{};
    };
    [[nodiscard]] std::optional<SelectionGeom> selection_geometry(core::ObjectId id) const;

    [[nodiscard]] double snap_threshold_doc() const noexcept;
    [[nodiscard]] QPointF maybe_snap(QPointF doc_pt) const noexcept;
    [[nodiscard]] QPointF snap_move_delta(double dx, double dy) const noexcept;
    [[nodiscard]] QPointF constrain_drag(QPointF start, QPointF curr, bool shift) const noexcept;
    [[nodiscard]] core::ObjectId hit_test(core::Point doc_pt) const;
    [[nodiscard]] core::ObjectId hit_test_recursive(core::ObjectId id, core::Point doc_pt) const;
    void commit_pen_path(bool close_path);
};

// --- Object snap (smart guides) ---------------------------------------------

/// Axis-aligned bounds in document coordinates, used as snap candidates.
struct SnapRect {
    double x{0.0}, y{0.0}, w{0.0}, h{0.0};
};

/// Result of a snap computation: the corrected delta to apply and, per axis,
/// the document coordinate of the alignment line to draw as a guide.
struct ObjectSnapResult {
    double dx{0.0};
    double dy{0.0};
    std::optional<double> guide_x;
    std::optional<double> guide_y;
};

/// Snaps the dragged box's left/center/right (and top/center/bottom) lines to
/// the same lines of `targets`. Per axis, keeps the smallest correction within
/// `tolerance_doc`; ties resolve to the earlier candidate line (deterministic).
/// Axes snap independently. `moving` is the *untranslated* box; `dx`/`dy` are
/// the drag delta applied so far.
[[nodiscard]] ObjectSnapResult compute_object_snap(double dx, double dy, SnapRect moving,
                                                   const std::vector<SnapRect>& targets,
                                                   double tolerance_doc);

/// Snap candidates for one dragged object: every visible top-level object of
/// the document except the dragged subtree itself (a top-level group that
/// *contains* the dragged object is skipped too, since its bounds include the
/// dragged object's own bbox). Hidden objects are never candidates. Groups
/// contribute a single rect covering their children.
[[nodiscard]] std::vector<SnapRect> collect_snap_targets(const core::Document& doc,
                                                         core::ObjectId exclude);

}  // namespace ichnos::gui
