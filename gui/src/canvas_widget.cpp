#include "ichnos/gui/canvas_widget.hpp"

#include <QImage>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <variant>

#include "ichnos/geom/geom.hpp"
#include "ichnos/render/render.hpp"

namespace ichnos::gui {

// --- Object snap (smart guides) ------------------------------------------------

std::vector<SnapRect> collect_snap_targets(const core::Document& doc, core::ObjectId exclude) {
    std::vector<SnapRect> out;
    const auto* root = doc.find_object(doc.root_id());
    const auto* root_group = root != nullptr ? std::get_if<core::GroupGeometry>(&root->geometry) : nullptr;
    if (root_group == nullptr) {
        return out;
    }
    const auto subtree_contains = [&doc](core::ObjectId root_id, core::ObjectId target) {
        std::vector<core::ObjectId> stack{root_id};
        while (!stack.empty()) {
            const core::ObjectId cur = stack.back();
            stack.pop_back();
            if (cur == target) {
                return true;
            }
            if (const auto* obj = doc.find_object(cur)) {
                if (const auto* grp = std::get_if<core::GroupGeometry>(&obj->geometry)) {
                    stack.insert(stack.end(), grp->children.begin(), grp->children.end());
                }
            }
        }
        return false;
    };
    for (const core::ObjectId child : root_group->children) {
        if (child == exclude) {
            continue;
        }
        const auto* obj = doc.find_object(child);
        if (obj == nullptr || !obj->visible) {
            continue;
        }
        if (subtree_contains(child, exclude)) {
            continue;  // bounds include the dragged object itself
        }
        const core::Rect b = doc.object_bounds(child);
        out.push_back(SnapRect{b.x, b.y, b.width, b.height});
    }
    return out;
}

ObjectSnapResult compute_object_snap(double dx, double dy, SnapRect moving,
                                     const std::vector<SnapRect>& targets,
                                     double tolerance_doc) {
    ObjectSnapResult result{dx, dy, std::nullopt, std::nullopt};

    const double mx = moving.x + dx;
    const double my = moving.y + dy;
    const double mx_lines[3] = {mx, mx + moving.w * 0.5, mx + moving.w};
    const double my_lines[3] = {my, my + moving.h * 0.5, my + moving.h};

    double best_dx = 0.0;
    double best_dy = 0.0;
    bool found_x = false;
    bool found_y = false;
    double best_x = std::numeric_limits<double>::max();
    double best_y = std::numeric_limits<double>::max();

    for (const SnapRect& t : targets) {
        const double tx_lines[3] = {t.x, t.x + t.w * 0.5, t.x + t.w};
        const double ty_lines[3] = {t.y, t.y + t.h * 0.5, t.y + t.h};
        for (const double ml : mx_lines) {
            for (const double tl : tx_lines) {
                const double correction = tl - ml;
                const double abs_c = std::abs(correction);
                if (abs_c <= tolerance_doc && abs_c < best_x) {
                    best_x = abs_c;
                    best_dx = correction;
                    result.guide_x = tl;
                    found_x = true;
                }
            }
        }
        for (const double ml : my_lines) {
            for (const double tl : ty_lines) {
                const double correction = tl - ml;
                const double abs_c = std::abs(correction);
                if (abs_c <= tolerance_doc && abs_c < best_y) {
                    best_y = abs_c;
                    best_dy = correction;
                    result.guide_y = tl;
                    found_y = true;
                }
            }
        }
    }

    if (found_x) {
        result.dx = dx + best_dx;
    }
    if (found_y) {
        result.dy = dy + best_dy;
    }
    return result;
}

namespace {

[[nodiscard]] QPainterPath build_hit_path(const core::SceneObject& obj) {
    QPainterPath qp;
    if (const auto* r = std::get_if<core::RectGeometry>(&obj.geometry)) {
        if (r->rx > 0.0 || r->ry > 0.0) {
            qp.addRoundedRect(QRectF(r->x, r->y, r->width, r->height), r->rx, r->ry);
        } else {
            qp.addRect(QRectF(r->x, r->y, r->width, r->height));
        }
    } else if (const auto* e = std::get_if<core::EllipseGeometry>(&obj.geometry)) {
        qp.addEllipse(QPointF(e->cx, e->cy), e->rx, e->ry);
    } else if (const auto* p = std::get_if<core::PathData>(&obj.geometry)) {
        qp.setFillRule(obj.style.fill_rule == core::FillRule::EvenOdd ? Qt::OddEvenFill
                                                                      : Qt::WindingFill);
        for (const auto& seg : p->segments()) {
            switch (seg.command) {
                case core::PathCommand::MoveTo:
                    qp.moveTo(seg.p1.x, seg.p1.y);
                    break;
                case core::PathCommand::LineTo:
                    qp.lineTo(seg.p1.x, seg.p1.y);
                    break;
                case core::PathCommand::QuadTo:
                    qp.quadTo(seg.p1.x, seg.p1.y, seg.p2.x, seg.p2.y);
                    break;
                case core::PathCommand::CubicTo:
                    qp.cubicTo(seg.p1.x, seg.p1.y, seg.p2.x, seg.p2.y, seg.p3.x, seg.p3.y);
                    break;
                case core::PathCommand::Close:
                    qp.closeSubpath();
                    break;
            }
        }
    }
    return qp;
}

}  // namespace

CanvasWidget::CanvasWidget(QWidget* parent) : QWidget(parent) {
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setAccessibleName(tr("Vector Canvas"));
    setAccessibleDescription(tr("Interactive area for editing and viewing SVG documents"));
}

void CanvasWidget::set_document(core::Document* doc, core::CommandHistory* history) {
    doc_ = doc;
    history_ = history;
    selected_id_ = {};
    secondary_id_ = {};
    pen_nodes_.clear();
    pen_dragging_handle_ = false;
    active_node_idx_.reset();
    needs_initial_fit_ = true;
    zoom_to_fit();
    update();
}

void CanvasWidget::set_tokens(const DesignTokens& tokens) {
    tokens_ = tokens;
    update();
}

void CanvasWidget::set_tool(ToolMode tool) {
    snap_guide_x_.reset();
    snap_guide_y_.reset();
    if (tool_ == ToolMode::Pen && tool != ToolMode::Pen && pen_nodes_.size() >= 2) {
        commit_pen_path(false);
    }
    pen_nodes_.clear();
    pen_dragging_handle_ = false;
    active_node_idx_.reset();
    tool_ = tool;
    switch (tool_) {
        case ToolMode::Select:
            setCursor(Qt::ArrowCursor);
            emit status_hint(tr("Select: drag to move, corners/edges to resize, top circle to rotate (Shift = 15°)"));
            break;
        case ToolMode::Rect:
            setCursor(Qt::CrossCursor);
            emit status_hint(tr("Rectangle: drag to draw (Shift for square)"));
            break;
        case ToolMode::Ellipse:
            setCursor(Qt::CrossCursor);
            emit status_hint(tr("Ellipse: drag to draw (Shift for circle)"));
            break;
        case ToolMode::Line:
            setCursor(Qt::CrossCursor);
            emit status_hint(tr("Line: drag to draw (Shift for 45° snap)"));
            break;
        case ToolMode::Pen:
            setCursor(Qt::CrossCursor);
            emit status_hint(tr("Pen: click for corner, drag for Bezier curve, double-click or Enter to finish"));
            break;
        case ToolMode::NodeEdit:
            setCursor(Qt::ArrowCursor);
            emit status_hint(tr("Node Edit: select a path and drag anchor nodes or Bezier handles"));
            break;
        case ToolMode::Eyedropper:
            setCursor(Qt::CrossCursor);
            emit status_hint(tr("Eyedropper: click anywhere on the canvas to sample color"));
            break;
        case ToolMode::Hand:
            setCursor(Qt::OpenHandCursor);
            emit status_hint(tr("Hand: drag to pan the canvas (or hold Space with any tool)"));
            break;
        case ToolMode::Zoom:
            setCursor(Qt::CrossCursor);
            emit status_hint(tr("Zoom: click to zoom in, Alt+click or right-click to zoom out"));
            break;
        case ToolMode::Text:
            setCursor(Qt::CrossCursor);
            emit status_hint(tr("Text: click where the text should start, then type in the dialog"));
            break;
        case ToolMode::Freehand:
            setCursor(Qt::CrossCursor);
            emit status_hint(tr("Freehand: drag to draw a freehand stroke"));
            break;
        case ToolMode::Polygon:
            setCursor(Qt::CrossCursor);
            emit status_hint(tr("Polygon: drag to draw a hexagon (Shift keeps it regular)"));
            break;
    }
    update();
}

void CanvasWidget::set_selected_id(core::ObjectId id) {
    if (selected_id_ == id) {
        return;
    }
    selected_id_ = id;
    if (secondary_id_ == selected_id_ || !id.is_valid()) {
        secondary_id_ = {};
    }
    active_node_idx_.reset();
    emit selection_changed(selected_id_);
    update();
}

void CanvasWidget::set_active_fill(core::Color color) {
    active_fill_ = color;
}

void CanvasWidget::set_active_stroke(core::Paint stroke) {
    active_stroke_ = std::move(stroke);
}

void CanvasWidget::set_snap_to_grid(bool enabled) {
    snap_to_grid_ = enabled;
    update();
}

void CanvasWidget::set_snap_objects(bool enabled) {
    snap_objects_ = enabled;
    update();
}

void CanvasWidget::set_snap_tolerance_px(int px) {
    snap_tolerance_px_ = std::clamp(px, 1, 64);
}

void CanvasWidget::set_grid_step(double step) {
    grid_step_ = std::clamp(step, 1.0, 256.0);
    update();
}

void CanvasWidget::set_zoom(double zoom) {
    const double clamped = std::clamp(zoom, 0.05, 32.0);
    if (std::abs(clamped - zoom_) < 1e-6) {
        return;
    }
    zoom_ = clamped;
    emit zoom_changed(zoom_);
    update();
}

void CanvasWidget::zoom_to_fit() {
    if (doc_ == nullptr || width() <= 0 || height() <= 0) {
        return;
    }
    const double dw = std::max(1.0, doc_->width());
    const double dh = std::max(1.0, doc_->height());
    const double pad = 48.0;
    const double sx = std::max(0.1, (static_cast<double>(width()) - pad) / dw);
    const double sy = std::max(0.1, (static_cast<double>(height()) - pad) / dh);
    zoom_ = std::clamp(std::min(sx, sy), 0.1, 8.0);
    pan_.setX((static_cast<double>(width()) - dw * zoom_) * 0.5);
    pan_.setY((static_cast<double>(height()) - dh * zoom_) * 0.5);
    emit zoom_changed(zoom_);
    update();
}

QPointF CanvasWidget::screen_to_doc(QPointF screen) const noexcept {
    QPointF s{(screen.x() - pan_.x()) / zoom_, (screen.y() - pan_.y()) / zoom_};
    // Mirror the painter transform in paintEvent(): pan → zoom → viewBox →
    // translate(-vb.min). Documents whose viewBox differs from their width/height
    // (imported SVGs) used to hit-test and draw at the wrong place.
    if (doc_ != nullptr) {
        const auto& vb = doc_->view_box();
        const double dw = std::max(1e-9, doc_->width());
        const double dh = std::max(1e-9, doc_->height());
        if (vb.width > 0.0 && vb.height > 0.0) {
            s.setX(vb.min_x + s.x() * (vb.width / dw));
            s.setY(vb.min_y + s.y() * (vb.height / dh));
        }
    }
    return s;
}

QPointF CanvasWidget::doc_to_screen(QPointF doc_pt) const noexcept {
    QPointF s{doc_pt.x(), doc_pt.y()};
    if (doc_ != nullptr) {
        const auto& vb = doc_->view_box();
        const double dw = std::max(1e-9, doc_->width());
        const double dh = std::max(1e-9, doc_->height());
        if (vb.width > 0.0 && vb.height > 0.0) {
            s.setX((s.x() - vb.min_x) * (dw / vb.width));
            s.setY((s.y() - vb.min_y) * (dh / vb.height));
        }
    }
    return {s.x() * zoom_ + pan_.x(), s.y() * zoom_ + pan_.y()};
}

std::optional<CanvasWidget::SelectionGeom> CanvasWidget::selection_geometry(core::ObjectId id) const {
    if (doc_ == nullptr || !id.is_valid() || doc_->find_object(id) == nullptr) {
        return std::nullopt;
    }
    const core::Rect bb = doc_->object_bounds(id);
    // Expand degenerate bounds to a minimum on-screen size: a vertical line
    // has zero width and Rect::is_empty() used to suppress its overlay (and
    // handles) entirely, leaving it unselectable-looking and unmovable.
    const double min_dim = 14.0 / std::max(zoom_, 1e-6);
    const double cx = bb.x + bb.width * 0.5;
    const double cy = bb.y + bb.height * 0.5;
    const double w = std::max(bb.width, min_dim);
    const double h = std::max(bb.height, min_dim);
    const double x = cx - w * 0.5;
    const double y = cy - h * 0.5;
    SelectionGeom geom;
    const QPointF tl = doc_to_screen({x, y});
    const QPointF br = doc_to_screen({x + w, y + h});
    geom.rect = QRectF(tl, br).normalized();
    const double mid_x = (geom.rect.left() + geom.rect.right()) * 0.5;
    const double mid_y = (geom.rect.top() + geom.rect.bottom()) * 0.5;
    geom.handles = {geom.rect.topLeft(), QPointF(mid_x, geom.rect.top()),
                    geom.rect.topRight(), QPointF(geom.rect.right(), mid_y),
                    geom.rect.bottomRight(), QPointF(mid_x, geom.rect.bottom()),
                    geom.rect.bottomLeft(), QPointF(geom.rect.left(), mid_y)};
    geom.rotate_handle = QPointF(mid_x, geom.rect.top() - 26.0);
    geom.center = {cx, cy};
    return geom;
}

// Magnetic snap radius: about 6 screen pixels, converted to document units,
// capped at 45% of the grid step so a free-movement zone always remains.
double CanvasWidget::snap_threshold_doc() const noexcept {
    return std::min(6.0 / std::max(zoom_, 1e-6), grid_step_ * 0.45);
}

QPointF CanvasWidget::maybe_snap(QPointF doc_pt) const noexcept {
    if (!snap_to_grid_) {
        return doc_pt;
    }
    // When the grid is too dense on screen to hit lines reliably, disable
    // snapping instead of trapping the cursor on every pixel.
    if (grid_step_ * zoom_ < 6.0) {
        return doc_pt;
    }
    const double threshold = snap_threshold_doc();
    const double snapped_x = std::round(doc_pt.x() / grid_step_) * grid_step_;
    const double snapped_y = std::round(doc_pt.y() / grid_step_) * grid_step_;
    return {std::abs(snapped_x - doc_pt.x()) <= threshold ? snapped_x : doc_pt.x(),
            std::abs(snapped_y - doc_pt.y()) <= threshold ? snapped_y : doc_pt.y()};
}

QPointF CanvasWidget::snap_move_delta(double dx, double dy) const noexcept {
    if (!snap_to_grid_ || grid_step_ * zoom_ < 6.0) {
        return {dx, dy};
    }
    // Photoshop-style object snap: magnetically align the object's snapped
    // bounding-box lines (left/center/right, top/middle/bottom) to grid
    // lines, keeping the smallest correction per axis. Free movement
    // everywhere else.
    const double threshold = snap_threshold_doc();
    const double left = move_orig_bounds_.x + dx;
    const double center_x = left + move_orig_bounds_.width * 0.5;
    const double right = left + move_orig_bounds_.width;
    const double top = move_orig_bounds_.y + dy;
    const double center_y = top + move_orig_bounds_.height * 0.5;
    const double bottom = top + move_orig_bounds_.height;
    const auto axis_adjust = [this, threshold](double a, double b, double c) {
        double best = 0.0;
        double best_abs = threshold + 1.0;
        for (const double line : {a, b, c}) {
            const double adjust = std::round(line / grid_step_) * grid_step_ - line;
            if (std::abs(adjust) < best_abs) {
                best_abs = std::abs(adjust);
                best = adjust;
            }
        }
        return best_abs <= threshold ? best : 0.0;
    };
    return {dx + axis_adjust(left, center_x, right),
            dy + axis_adjust(top, center_y, bottom)};
}

QPointF CanvasWidget::constrain_drag(QPointF start, QPointF curr, bool shift) const noexcept {
    if (!shift) {
        return curr;
    }
    const double dx = curr.x() - start.x();
    const double dy = curr.y() - start.y();
    if (tool_ == ToolMode::Rect || tool_ == ToolMode::Ellipse) {
        const double side = std::max(std::abs(dx), std::abs(dy));
        return {start.x() + (dx >= 0.0 ? side : -side),
                start.y() + (dy >= 0.0 ? side : -side)};
    }
    if (tool_ == ToolMode::Line) {
        const double len = std::hypot(dx, dy);
        if (len < 1e-6) {
            return curr;
        }
        const double ang = std::atan2(dy, dx);
        constexpr double kStep = std::numbers::pi / 4.0;
        const double snapped_ang = std::round(ang / kStep) * kStep;
        return {start.x() + len * std::cos(snapped_ang),
                start.y() + len * std::sin(snapped_ang)};
    }
    return curr;
}

core::ObjectId CanvasWidget::hit_test(core::Point doc_pt) const {
    if (doc_ == nullptr) {
        return {};
    }
    return hit_test_recursive(doc_->root_id(), doc_pt);
}

core::ObjectId CanvasWidget::hit_test_recursive(core::ObjectId id, core::Point doc_pt) const {
    const auto* obj = doc_->find_object(id);
    if (obj == nullptr || !obj->visible || obj->locked) {
        return {};
    }
    if (const auto* grp = std::get_if<core::GroupGeometry>(&obj->geometry)) {
        for (auto it = grp->children.rbegin(); it != grp->children.rend(); ++it) {
            const core::ObjectId hit = hit_test_recursive(*it, doc_pt);
            if (hit.is_valid()) {
                return hit;
            }
        }
        return {};
    }

    const core::Point local_pt = obj->transform.inverted().apply(doc_pt);
    const QPointF qpt(local_pt.x, local_pt.y);
    const QPainterPath qp = build_hit_path(*obj);
    if (!std::holds_alternative<core::NoPaint>(obj->style.fill) && qp.contains(qpt)) {
        return id;
    }
    if (!std::holds_alternative<core::NoPaint>(obj->style.stroke) ||
        std::holds_alternative<core::NoPaint>(obj->style.fill)) {
        QPainterPathStroker stroker;
        stroker.setWidth(std::max(obj->style.stroke_width, 8.0 / zoom_));
        if (stroker.createStroke(qp).contains(qpt)) {
            return id;
        }
    }
    return {};
}

void CanvasWidget::commit_pen_path(bool close_path) {
    if (doc_ == nullptr || history_ == nullptr || pen_nodes_.size() < 2) {
        pen_nodes_.clear();
        pen_dragging_handle_ = false;
        return;
    }
    core::PathData path;
    path.move_to(pen_nodes_.front().anchor);

    auto append_seg = [&](const PenNode& prev, const PenNode& cur) {
        const bool straight = (prev.handle_out == prev.anchor && cur.handle_in == cur.anchor);
        if (straight) {
            path.line_to(cur.anchor);
        } else {
            path.cubic_to(prev.handle_out, cur.handle_in, cur.anchor);
        }
    };

    for (std::size_t i = 1; i < pen_nodes_.size(); ++i) {
        append_seg(pen_nodes_[i - 1], pen_nodes_[i]);
    }
    if (close_path) {
        append_seg(pen_nodes_.back(), pen_nodes_.front());
        path.close();
    }

    core::SceneObject obj;
    obj.name = "path_" + std::to_string(doc_->object_count());
    obj.style.fill = close_path ? core::Paint{active_fill_} : core::Paint{core::NoPaint{}};
    obj.style.stroke = close_path ? active_stroke_ : core::Paint{active_fill_};
    obj.style.stroke_width = 2.0;
    obj.geometry = std::move(path);

    auto cmd = std::make_unique<core::AddObjectCommand>(std::move(obj));
    if (history_->execute(*doc_, std::move(cmd))) {
        const auto& children =
            std::get<core::GroupGeometry>(doc_->find_object(doc_->root_id())->geometry).children;
        if (!children.empty()) {
            set_selected_id(children.back());
        }
        emit document_modified();
    }
    pen_nodes_.clear();
    pen_dragging_handle_ = false;
    update();
}

void CanvasWidget::paintEvent(QPaintEvent* /*event*/) {
    QPainter p(this);
    p.fillRect(rect(), tokens_.bg_canvas_backdrop);

    if (doc_ == nullptr) {
        return;
    }

    const QRectF artboard(pan_.x(), pan_.y(), doc_->width() * zoom_, doc_->height() * zoom_);

    // Artboard shadow & white background
    p.fillRect(artboard.translated(3, 3), QColor(0, 0, 0, 60));
    p.fillRect(artboard, Qt::white);

    // Optional grid
    if (snap_to_grid_ && grid_step_ * zoom_ >= 6.0) {
        p.save();
        p.setClipRect(artboard);
        p.setPen(QPen(QColor(128, 128, 128, 45), 1.0));
        for (double gx = 0.0; gx <= doc_->width(); gx += grid_step_) {
            const double sx = pan_.x() + gx * zoom_;
            p.drawLine(QPointF(sx, artboard.top()), QPointF(sx, artboard.bottom()));
        }
        for (double gy = 0.0; gy <= doc_->height(); gy += grid_step_) {
            const double sy = pan_.y() + gy * zoom_;
            p.drawLine(QPointF(artboard.left(), sy), QPointF(artboard.right(), sy));
        }
        p.restore();
    }

    // Render SVG document
    p.save();
    p.translate(pan_);
    p.scale(zoom_, zoom_);
    const auto& vb = doc_->view_box();
    if (vb.width > 0.0 && vb.height > 0.0) {
        p.scale(doc_->width() / vb.width, doc_->height() / vb.height);
        p.translate(-vb.min_x, -vb.min_y);
    }
    render::render_to_painter(p, *doc_);
    p.restore();

    // Artboard border
    p.setPen(QPen(tokens_.border_subtle, 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawRect(artboard);

    // Hover highlight (Select tool, no drag in progress)
    if (hover_id_.is_valid() && hover_id_ != selected_id_) {
        if (const auto geom = selection_geometry(hover_id_)) {
            p.setPen(QPen(tokens_.accent_hover, 1.25, Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            p.drawRect(geom->rect);
        }
    }

    // Secondary selection highlight (for Boolean ops)
    if (secondary_id_.is_valid() && doc_->find_object(secondary_id_) != nullptr) {
        if (const auto geom = selection_geometry(secondary_id_)) {
            p.setPen(QPen(tokens_.success, 1.5, Qt::DotLine));
            p.setBrush(Qt::NoBrush);
            p.drawRect(geom->rect);
        }
    }

    // Primary selection overlay: dashed bounds (always drawn, degenerate
    // bounds expanded), 8 resize handles, and a rotation handle above the
    // top-center with its connector.
    if (selected_id_.is_valid() && doc_->find_object(selected_id_) != nullptr) {
        if (const auto geom = selection_geometry(selected_id_)) {
            p.setPen(QPen(tokens_.accent_primary, 1.5, Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            p.drawRect(geom->rect);

            p.setPen(QPen(tokens_.accent_primary, 1.5));
            p.setBrush(tokens_.bg_surface);
            const double hs = 4.5;
            for (const QPointF& h : geom->handles) {
                p.drawRect(QRectF(h.x() - hs, h.y() - hs, hs * 2.0, hs * 2.0));
            }

            // Rotation handle: connector + circled dot above top-center.
            const QPointF top_center(geom->handles[1]);
            p.setPen(QPen(tokens_.accent_primary, 1.25));
            p.drawLine(top_center, geom->rotate_handle);
            p.setBrush(tokens_.accent_primary);
            p.drawEllipse(geom->rotate_handle, 7.0, 7.0);
            p.setBrush(tokens_.bg_surface);
            p.drawEllipse(geom->rotate_handle, 2.5, 2.5);
        }

        // NodeEdit overlay: anchors + cubic Bezier control handles
        if (tool_ == ToolMode::NodeEdit) {
            const auto* obj = doc_->find_object(selected_id_);
            if (obj != nullptr) {
                if (const auto* path = std::get_if<core::PathData>(&obj->geometry)) {
                    core::Point cur_anchor{};
                    for (std::size_t i = 0; i < path->segments().size(); ++i) {
                        const auto& seg = path->segments()[i];
                        if (seg.command == core::PathCommand::Close) {
                            continue;
                        }
                        if (seg.command == core::PathCommand::CubicTo) {
                            const QPointF a0 = doc_to_screen({obj->transform.apply(cur_anchor).x,
                                                              obj->transform.apply(cur_anchor).y});
                            const QPointF c1 = doc_to_screen({obj->transform.apply(seg.p1).x,
                                                              obj->transform.apply(seg.p1).y});
                            const QPointF c2 = doc_to_screen({obj->transform.apply(seg.p2).x,
                                                              obj->transform.apply(seg.p2).y});
                            const QPointF a1 = doc_to_screen({obj->transform.apply(seg.p3).x,
                                                              obj->transform.apply(seg.p3).y});
                            p.setPen(QPen(tokens_.text_muted, 1.0));
                            p.drawLine(a0, c1);
                            p.drawLine(a1, c2);
                            p.setPen(QPen(tokens_.accent_hover, 1.25));
                            p.setBrush(tokens_.bg_elevated);
                            p.drawEllipse(c1, 3.5, 3.5);
                            p.drawEllipse(c2, 3.5, 3.5);
                        }
                        const core::Point pt =
                            (seg.command == core::PathCommand::CubicTo)
                                ? seg.p3
                                : (seg.command == core::PathCommand::QuadTo ? seg.p2 : seg.p1);
                        cur_anchor = pt;
                        const core::Point wpt = obj->transform.apply(pt);
                        const QPointF s = doc_to_screen({wpt.x, wpt.y});
                        const bool is_active = active_node_idx_.has_value() &&
                                               *active_node_idx_ == i &&
                                               active_node_part_ == NodePart::Anchor;
                        p.setPen(QPen(tokens_.accent_primary, 1.5));
                        p.setBrush(is_active ? tokens_.accent_primary : tokens_.bg_surface);
                        p.drawRect(QRectF(s.x() - 4.0, s.y() - 4.0, 8.0, 8.0));
                    }
                }
            }
        }
    }

    if (snap_guide_x_.has_value() || snap_guide_y_.has_value()) {
        p.setPen(QPen(tokens_.accent_primary, 1.0, Qt::DashLine));
        if (snap_guide_x_.has_value()) {
            const double sx = doc_to_screen(QPointF(*snap_guide_x_, 0.0)).x();
            p.drawLine(QPointF(sx, 0.0), QPointF(sx, static_cast<double>(height())));
        }
        if (snap_guide_y_.has_value()) {
            const double sy = doc_to_screen(QPointF(0.0, *snap_guide_y_)).y();
            p.drawLine(QPointF(0.0, sy), QPointF(static_cast<double>(width()), sy));
        }
    }

    // Live shape preview while dragging
    if (dragging_shape_) {
        const QPointF constrained = constrain_drag(drag_start_doc_, drag_curr_doc_, shift_held_);
        const QPointF a = doc_to_screen(drag_start_doc_);
        const QPointF b = doc_to_screen(constrained);
        p.setPen(QPen(tokens_.accent_primary, 1.5, Qt::SolidLine));
        p.setBrush(tokens_.accent_subtle);
        if (tool_ == ToolMode::Rect) {
            p.drawRect(QRectF(a, b).normalized());
        } else if (tool_ == ToolMode::Ellipse) {
            p.drawEllipse(QRectF(a, b).normalized());
        } else if (tool_ == ToolMode::Line) {
            p.drawLine(a, b);
        } else if (tool_ == ToolMode::Polygon) {
            QPolygonF poly;
            const double rx = (b.x() - a.x()) * 0.5;
            const double ry = (b.y() - a.y()) * 0.5;
            for (int i = 0; i < 6; ++i) {
                const double ang = (-90.0 + 60.0 * i) * std::numbers::pi / 180.0;
                poly << QPointF(a.x() + rx + std::cos(ang) * std::abs(rx),
                                a.y() + ry + std::sin(ang) * std::abs(ry));
            }
            p.drawPolygon(poly);
        }
    }

    // Freehand live preview
    if (freehand_active_ && freehand_points_.size() >= 2) {
        p.setPen(QPen(tokens_.accent_primary, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        QPainterPath stroke;
        stroke.moveTo(doc_to_screen(freehand_points_.front()));
        for (const QPointF& pt : freehand_points_) {
            stroke.lineTo(doc_to_screen(pt));
        }
        p.drawPath(stroke);
    }

    // Live Pen preview (including Bezier handles)
    if (tool_ == ToolMode::Pen && !pen_nodes_.empty()) {
        p.setPen(QPen(tokens_.accent_primary, 1.75));
        p.setBrush(Qt::NoBrush);
        QPainterPath preview;
        preview.moveTo(doc_to_screen({pen_nodes_[0].anchor.x, pen_nodes_[0].anchor.y}));
        for (std::size_t i = 1; i < pen_nodes_.size(); ++i) {
            const auto& prev = pen_nodes_[i - 1];
            const auto& cur = pen_nodes_[i];
            if (prev.handle_out == prev.anchor && cur.handle_in == cur.anchor) {
                preview.lineTo(doc_to_screen({cur.anchor.x, cur.anchor.y}));
            } else {
                preview.cubicTo(doc_to_screen({prev.handle_out.x, prev.handle_out.y}),
                                doc_to_screen({cur.handle_in.x, cur.handle_in.y}),
                                doc_to_screen({cur.anchor.x, cur.anchor.y}));
            }
        }
        if (!pen_dragging_handle_) {
            const auto& last = pen_nodes_.back();
            const QPointF cursor_s = doc_to_screen(drag_curr_doc_);
            if (last.handle_out == last.anchor) {
                preview.lineTo(cursor_s);
            } else {
                preview.cubicTo(doc_to_screen({last.handle_out.x, last.handle_out.y}), cursor_s,
                                cursor_s);
            }
        }
        p.drawPath(preview);

        for (const auto& node : pen_nodes_) {
            const QPointF a = doc_to_screen({node.anchor.x, node.anchor.y});
            if (!(node.handle_out == node.anchor)) {
                const QPointF ho = doc_to_screen({node.handle_out.x, node.handle_out.y});
                const QPointF hi = doc_to_screen({node.handle_in.x, node.handle_in.y});
                p.setPen(QPen(tokens_.text_muted, 1.0));
                p.drawLine(hi, ho);
                p.setBrush(tokens_.bg_elevated);
                p.drawEllipse(hi, 3.0, 3.0);
                p.drawEllipse(ho, 3.0, 3.0);
            }
            p.setPen(QPen(tokens_.accent_primary, 1.5));
            p.setBrush(tokens_.bg_surface);
            p.drawRect(QRectF(a.x() - 3.5, a.y() - 3.5, 7.0, 7.0));
        }
    }
}

void CanvasWidget::mousePressEvent(QMouseEvent* event) {
    snap_guide_x_.reset();
    snap_guide_y_.reset();
    last_mouse_pos_ = event->position();
    shift_held_ = (event->modifiers() & Qt::ShiftModifier) != 0;

    if (event->button() == Qt::MiddleButton ||
        (event->button() == Qt::LeftButton && (space_held_ || tool_ == ToolMode::Hand))) {
        panning_ = true;
        setCursor(Qt::ClosedHandCursor);
        return;
    }

    // The Zoom tool accepts right-click (zoom out) too: the early return below
    // used to reject every non-left button before the Zoom branch ran.
    const bool zoom_right_click =
        doc_ != nullptr && tool_ == ToolMode::Zoom && event->button() == Qt::RightButton;
    if (doc_ == nullptr || history_ == nullptr ||
        (event->button() != Qt::LeftButton && !zoom_right_click)) {
        return;
    }

    const QPointF raw_doc_pt = screen_to_doc(event->position());
    const QPointF doc_pt = maybe_snap(raw_doc_pt);

    if (tool_ == ToolMode::Zoom) {
        const bool zoom_out = (event->modifiers() & Qt::AltModifier) != 0 ||
                              event->button() == Qt::RightButton;
        const QPointF before = screen_to_doc(event->position());
        set_zoom(zoom_ * (zoom_out ? (1.0 / 1.25) : 1.25));
        pan_ += event->position() - doc_to_screen(before);
        update();
        return;
    }
    if (tool_ == ToolMode::Text) {
        emit text_place_requested(doc_pt);
        return;
    }
    if (tool_ == ToolMode::Freehand) {
        freehand_active_ = true;
        freehand_points_ = {doc_pt};
        drag_curr_doc_ = doc_pt;
        update();
        return;
    }

    if (tool_ == ToolMode::Eyedropper) {
        // Sample exact rendered pixel color at cursor
        QImage sample(1, 1, QImage::Format_ARGB32_Premultiplied);
        sample.fill(Qt::white);
        QPainter sp(&sample);
        sp.translate(-event->position() + pan_);
        sp.scale(zoom_, zoom_);
        const auto& vb = doc_->view_box();
        if (vb.width > 0.0 && vb.height > 0.0) {
            sp.scale(doc_->width() / vb.width, doc_->height() / vb.height);
            sp.translate(-vb.min_x, -vb.min_y);
        }
        render::render_to_painter(sp, *doc_);
        sp.end();
        const QColor qc = sample.pixelColor(0, 0);
        const core::Color picked{static_cast<std::uint8_t>(qc.red()),
                                 static_cast<std::uint8_t>(qc.green()),
                                 static_cast<std::uint8_t>(qc.blue()),
                                 static_cast<std::uint8_t>(qc.alpha())};
        active_fill_ = picked;
        emit color_picked(picked);
        return;
    }

    if (tool_ == ToolMode::Select) {
        // Rotation handle first, then the 8 resize handles (10 px hit radius
        // in screen space, independent of zoom).
        if (selected_id_.is_valid()) {
            if (const auto geom = selection_geometry(selected_id_)) {
                const auto within = [&](QPointF pt, double r) {
                    const double dx = event->position().x() - pt.x();
                    const double dy = event->position().y() - pt.y();
                    return dx * dx + dy * dy <= r * r;
                };
                if (within(geom->rotate_handle, 11.0)) {
                    if (const auto* obj = doc_->find_object(selected_id_)) {
                        rotating_ = true;
                        rotate_center_ = geom->center;
                        rotate_start_angle_ = std::atan2(raw_doc_pt.y() - geom->center.y,
                                                         raw_doc_pt.x() - geom->center.x);
                        move_orig_transform_ = obj->transform;
                        drag_start_doc_ = raw_doc_pt;
                        emit status_hint(tr("Rotate: drag to rotate (Shift snaps to 15°)"));
                        return;
                    }
                }
                static constexpr ResizeHandle kHandles[8] = {
                    ResizeHandle::TopLeft, ResizeHandle::Top, ResizeHandle::TopRight,
                    ResizeHandle::Right,   ResizeHandle::BottomRight, ResizeHandle::Bottom,
                    ResizeHandle::BottomLeft, ResizeHandle::Left};
                for (std::size_t hi = 0; hi < geom->handles.size(); ++hi) {
                    if (within(geom->handles[hi], 10.0)) {
                        if (const auto* obj = doc_->find_object(selected_id_)) {
                            resize_handle_ = kHandles[hi];
                            resize_orig_bounds_ = doc_->object_bounds(selected_id_);
                            move_orig_transform_ = obj->transform;
                            drag_start_doc_ = raw_doc_pt;
                            return;
                        }
                    }
                }
            }
        }

        const auto hit = hit_test({raw_doc_pt.x(), raw_doc_pt.y()});
        if (shift_held_ && hit.is_valid() && selected_id_.is_valid() && hit != selected_id_) {
            secondary_id_ = hit;
            emit status_hint(tr("2 objects selected — ready for Boolean or Group operation"));
            update();
            return;
        }
        set_selected_id(hit);
        if (hit.is_valid()) {
            if (const auto* obj = doc_->find_object(hit)) {
                moving_object_ = true;
                drag_start_doc_ = raw_doc_pt;
                move_orig_transform_ = obj->transform;
                move_orig_bounds_ = doc_->object_bounds(hit);
            }
        }
        return;
    }

    if (tool_ == ToolMode::NodeEdit && selected_id_.is_valid()) {
        const auto* obj = doc_->find_object(selected_id_);
        if (obj != nullptr) {
            if (const auto* path = std::get_if<core::PathData>(&obj->geometry)) {
                const double tol_sq = (8.0 / zoom_) * (8.0 / zoom_);
                auto hit_pt = [&](core::Point local_p) -> bool {
                    const core::Point wp = obj->transform.apply(local_p);
                    const double dx = wp.x - doc_pt.x();
                    const double dy = wp.y - doc_pt.y();
                    return (dx * dx + dy * dy) <= tol_sq;
                };

                for (std::size_t i = 0; i < path->segments().size(); ++i) {
                    const auto& seg = path->segments()[i];
                    if (seg.command == core::PathCommand::Close) {
                        continue;
                    }
                    if (seg.command == core::PathCommand::CubicTo) {
                        if (hit_pt(seg.p1)) {
                            active_node_idx_ = i;
                            active_node_part_ = NodePart::Ctrl1;
                            node_orig_path_ = *path;
                            update();
                            return;
                        }
                        if (hit_pt(seg.p2)) {
                            active_node_idx_ = i;
                            active_node_part_ = NodePart::Ctrl2;
                            node_orig_path_ = *path;
                            update();
                            return;
                        }
                    }
                    const core::Point anchor =
                        (seg.command == core::PathCommand::CubicTo)
                            ? seg.p3
                            : (seg.command == core::PathCommand::QuadTo ? seg.p2 : seg.p1);
                    if (hit_pt(anchor)) {
                        active_node_idx_ = i;
                        active_node_part_ = NodePart::Anchor;
                        node_orig_path_ = *path;
                        update();
                        return;
                    }
                }
            }
        }
        return;
    }

    if (tool_ == ToolMode::Pen) {
        if (pen_nodes_.size() >= 3) {
            const double tol = 8.0 / zoom_;
            const double dx = pen_nodes_.front().anchor.x - doc_pt.x();
            const double dy = pen_nodes_.front().anchor.y - doc_pt.y();
            if (dx * dx + dy * dy <= tol * tol) {
                commit_pen_path(true);
                return;
            }
        }
        // Avoid adding a duplicate point on the 2nd press of a double-click
        if (!pen_nodes_.empty()) {
            const double dx = pen_nodes_.back().anchor.x - doc_pt.x();
            const double dy = pen_nodes_.back().anchor.y - doc_pt.y();
            if (dx * dx + dy * dy <= (2.0 / zoom_) * (2.0 / zoom_)) {
                return;
            }
        }
        const core::Point pt{doc_pt.x(), doc_pt.y()};
        pen_nodes_.push_back({pt, pt, pt});
        pen_dragging_handle_ = true;
        drag_curr_doc_ = doc_pt;
        update();
        return;
    }

    if (tool_ == ToolMode::Rect || tool_ == ToolMode::Ellipse || tool_ == ToolMode::Line ||
        tool_ == ToolMode::Polygon) {
        dragging_shape_ = true;
        drag_start_doc_ = doc_pt;
        drag_curr_doc_ = doc_pt;
        update();
    }
}

void CanvasWidget::mouseMoveEvent(QMouseEvent* event) {
    shift_held_ = (event->modifiers() & Qt::ShiftModifier) != 0;

    if (panning_) {
        const QPointF delta = event->position() - last_mouse_pos_;
        pan_ += delta;
        last_mouse_pos_ = event->position();
        update();
        return;
    }

    const QPointF raw_doc_pt = screen_to_doc(event->position());
    const QPointF doc_pt = maybe_snap(raw_doc_pt);

    if (rotating_ && doc_ != nullptr && selected_id_.is_valid()) {
        if (auto* obj = doc_->find_object_mut(selected_id_)) {
            const double cur_angle =
                std::atan2(raw_doc_pt.y() - rotate_center_.y, raw_doc_pt.x() - rotate_center_.x);
            double delta_deg = (cur_angle - rotate_start_angle_) * 180.0 / std::numbers::pi;
            if (shift_held_) {
                delta_deg = std::round(delta_deg / 15.0) * 15.0;
            }
            obj->transform =
                core::Transform::rotation_around(delta_deg, rotate_center_.x, rotate_center_.y)
                    .multiplied(move_orig_transform_);
            update();
        }
        return;
    }

    if (resize_handle_ != ResizeHandle::None && doc_ != nullptr && selected_id_.is_valid()) {
        if (auto* obj = doc_->find_object_mut(selected_id_)) {
            const double orig_w = resize_orig_bounds_.width;
            const double orig_h = resize_orig_bounds_.height;
            const bool west = resize_handle_ == ResizeHandle::TopLeft ||
                              resize_handle_ == ResizeHandle::Left ||
                              resize_handle_ == ResizeHandle::BottomLeft;
            const bool east = resize_handle_ == ResizeHandle::TopRight ||
                              resize_handle_ == ResizeHandle::Right ||
                              resize_handle_ == ResizeHandle::BottomRight;
            const bool north = resize_handle_ == ResizeHandle::TopLeft ||
                               resize_handle_ == ResizeHandle::Top ||
                               resize_handle_ == ResizeHandle::TopRight;
            const bool south = resize_handle_ == ResizeHandle::BottomLeft ||
                               resize_handle_ == ResizeHandle::Bottom ||
                               resize_handle_ == ResizeHandle::BottomRight;
            const double anchor_x = west ? resize_orig_bounds_.right() : resize_orig_bounds_.x;
            const double anchor_y = north ? resize_orig_bounds_.bottom() : resize_orig_bounds_.y;
            double sx = 1.0;
            double sy = 1.0;
            if (east && orig_w >= 1.0) {
                sx = std::clamp((doc_pt.x() - anchor_x) / orig_w, 0.05, 50.0);
            }
            if (west && orig_w >= 1.0) {
                sx = std::clamp((anchor_x - doc_pt.x()) / orig_w, 0.05, 50.0);
            }
            if (south && orig_h >= 1.0) {
                sy = std::clamp((doc_pt.y() - anchor_y) / orig_h, 0.05, 50.0);
            }
            if (north && orig_h >= 1.0) {
                sy = std::clamp((anchor_y - doc_pt.y()) / orig_h, 0.05, 50.0);
            }
            core::Transform result =
                core::Transform::translation(anchor_x, anchor_y)
                    .multiplied(core::Transform::scaling(sx, sy))
                    .multiplied(core::Transform::translation(-anchor_x, -anchor_y))
                    .multiplied(move_orig_transform_);
            // Degenerate axis (vertical/horizontal line): dragging the handle
            // sideways translates the object along that axis instead of
            // scaling a zero dimension.
            if (orig_w < 1.0 && (east || west)) {
                result = core::Transform::translation(raw_doc_pt.x() - drag_start_doc_.x(), 0.0)
                             .multiplied(result);
            }
            if (orig_h < 1.0 && (north || south)) {
                result = core::Transform::translation(0.0, raw_doc_pt.y() - drag_start_doc_.y())
                             .multiplied(result);
            }
            obj->transform = result;
            update();
        }
        return;
    }

    if (moving_object_ && doc_ != nullptr && selected_id_.is_valid()) {
        if (auto* obj = doc_->find_object_mut(selected_id_)) {
            const double dx = raw_doc_pt.x() - drag_start_doc_.x();
            const double dy = raw_doc_pt.y() - drag_start_doc_.y();
            // Grid snap is the per-axis fallback; a successful object snap wins on that axis.
            const QPointF grid = snap_move_delta(dx, dy);
            double sdx = grid.x();
            double sdy = grid.y();
            snap_guide_x_.reset();
            snap_guide_y_.reset();
            if (snap_objects_) {
                const std::vector<SnapRect> targets = collect_snap_targets(*doc_, selected_id_);
                const SnapRect moving{move_orig_bounds_.x, move_orig_bounds_.y,
                                      move_orig_bounds_.width, move_orig_bounds_.height};
                const auto osnap = compute_object_snap(
                    dx, dy, moving, targets,
                    static_cast<double>(snap_tolerance_px_) / std::max(zoom_, 1e-6));
                if (osnap.guide_x.has_value()) {
                    sdx = osnap.dx;
                    snap_guide_x_ = osnap.guide_x;
                }
                if (osnap.guide_y.has_value()) {
                    sdy = osnap.dy;
                    snap_guide_y_ = osnap.guide_y;
                }
            }
            obj->transform =
                core::Transform::translation(sdx, sdy).multiplied(move_orig_transform_);
            update();
        }
        return;
    }

    if (active_node_idx_.has_value() && doc_ != nullptr && selected_id_.is_valid()) {
        if (auto* obj = doc_->find_object_mut(selected_id_)) {
            if (auto* path = std::get_if<core::PathData>(&obj->geometry)) {
                auto segs = path->segments();
                if (*active_node_idx_ < segs.size()) {
                    auto& seg = segs[*active_node_idx_];
                    const core::Point local_pt =
                        obj->transform.inverted().apply({doc_pt.x(), doc_pt.y()});
                    if (active_node_part_ == NodePart::Ctrl1 &&
                        seg.command == core::PathCommand::CubicTo) {
                        seg.p1 = local_pt;
                    } else if (active_node_part_ == NodePart::Ctrl2 &&
                               seg.command == core::PathCommand::CubicTo) {
                        seg.p2 = local_pt;
                    } else if (seg.command == core::PathCommand::CubicTo) {
                        seg.p3 = local_pt;
                    } else if (seg.command == core::PathCommand::QuadTo) {
                        seg.p2 = local_pt;
                    } else if (seg.command != core::PathCommand::Close) {
                        seg.p1 = local_pt;
                    }
                    *path = core::PathData(std::move(segs));
                    update();
                }
            }
        }
        return;
    }

    if (tool_ == ToolMode::Pen && pen_dragging_handle_ && !pen_nodes_.empty()) {
        auto& node = pen_nodes_.back();
        node.handle_out = {doc_pt.x(), doc_pt.y()};
        node.handle_in = {2.0 * node.anchor.x - doc_pt.x(), 2.0 * node.anchor.y - doc_pt.y()};
        update();
        return;
    }

    if (freehand_active_) {
        if (freehand_points_.empty() ||
            std::hypot(doc_pt.x() - freehand_points_.back().x(),
                       doc_pt.y() - freehand_points_.back().y()) >= 1.5 / zoom_) {
            freehand_points_.push_back(doc_pt);
        }
        drag_curr_doc_ = doc_pt;
        update();
        return;
    }

    if (dragging_shape_ || (tool_ == ToolMode::Pen && !pen_nodes_.empty())) {
        drag_curr_doc_ = doc_pt;
        update();
        return;
    }

    // Hover feedback (Select tool, no buttons held): highlight the object
    // under the cursor and show the affordance cursor for handles/body.
    if (tool_ == ToolMode::Select && event->buttons() == Qt::NoButton && doc_ != nullptr) {
        const QPointF pos = event->position();
        const auto dist_sq = [&](QPointF pt) {
            const double dx = pos.x() - pt.x();
            const double dy = pos.y() - pt.y();
            return dx * dx + dy * dy;
        };
        Qt::CursorShape cursor = Qt::ArrowCursor;
        core::ObjectId new_hover{};
        if (selected_id_.is_valid()) {
            if (const auto geom = selection_geometry(selected_id_)) {
                if (dist_sq(geom->rotate_handle) <= 121.0) {
                    cursor = Qt::CrossCursor;
                } else {
                    static constexpr Qt::CursorShape kCursors[8] = {
                        Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor,
                        Qt::SizeHorCursor,   Qt::SizeFDiagCursor, Qt::SizeVerCursor,
                        Qt::SizeBDiagCursor, Qt::SizeHorCursor};
                    for (std::size_t hi = 0; hi < geom->handles.size(); ++hi) {
                        if (dist_sq(geom->handles[hi]) <= 100.0) {
                            cursor = kCursors[hi];
                            break;
                        }
                    }
                }
            }
        }
        if (cursor == Qt::ArrowCursor) {
            new_hover = hit_test({raw_doc_pt.x(), raw_doc_pt.y()});
            if (new_hover.is_valid()) {
                cursor = Qt::SizeAllCursor;
            }
        }
        setCursor(cursor);
        if (new_hover != hover_id_) {
            hover_id_ = new_hover;
            update();
        }
    }
}

void CanvasWidget::mouseReleaseEvent(QMouseEvent* event) {
    snap_guide_x_.reset();
    snap_guide_y_.reset();
    shift_held_ = (event->modifiers() & Qt::ShiftModifier) != 0;

    if (panning_) {
        panning_ = false;
        // Restore the tool cursor directly: set_tool(tool_) would clear an
        // in-progress pen path and re-announce the tool hint after every pan.
        switch (tool_) {
            case ToolMode::Hand:
                setCursor(Qt::OpenHandCursor);
                break;
            case ToolMode::Select:
            case ToolMode::NodeEdit:
                setCursor(Qt::ArrowCursor);
                break;
            default:
                setCursor(Qt::CrossCursor);
                break;
        }
        return;
    }

    if (doc_ == nullptr || history_ == nullptr || event->button() != Qt::LeftButton) {
        return;
    }

    if (tool_ == ToolMode::Pen && pen_dragging_handle_) {
        pen_dragging_handle_ = false;
        update();
        return;
    }

    const QPointF doc_pt = maybe_snap(screen_to_doc(event->position()));

    if (rotating_ && selected_id_.is_valid()) {
        rotating_ = false;
        if (auto* obj = doc_->find_object_mut(selected_id_)) {
            const core::Transform final_t = obj->transform;
            obj->transform = move_orig_transform_;
            if (!(final_t == move_orig_transform_)) {
                auto cmd = std::make_unique<core::ModifyTransformCommand>(selected_id_, final_t);
                (void)history_->execute(*doc_, std::move(cmd));
                emit document_modified();
            }
        }
        update();
        return;
    }

    if (resize_handle_ != ResizeHandle::None && selected_id_.is_valid()) {
        resize_handle_ = ResizeHandle::None;
        if (auto* obj = doc_->find_object_mut(selected_id_)) {
            const core::Transform final_t = obj->transform;
            obj->transform = move_orig_transform_;
            if (!(final_t == move_orig_transform_)) {
                auto cmd = std::make_unique<core::ModifyTransformCommand>(selected_id_, final_t);
                (void)history_->execute(*doc_, std::move(cmd));
                emit document_modified();
            }
        }
        update();
        return;
    }

    if (moving_object_ && selected_id_.is_valid()) {
        moving_object_ = false;
        if (auto* obj = doc_->find_object_mut(selected_id_)) {
            const core::Transform final_t = obj->transform;
            obj->transform = move_orig_transform_;
            if (!(final_t == move_orig_transform_)) {
                auto cmd = std::make_unique<core::ModifyTransformCommand>(selected_id_, final_t);
                (void)history_->execute(*doc_, std::move(cmd));
                emit document_modified();
            }
        }
        update();
        return;
    }

    if (active_node_idx_.has_value() && selected_id_.is_valid()) {
        active_node_idx_.reset();
        if (auto* obj = doc_->find_object_mut(selected_id_)) {
            if (auto* path = std::get_if<core::PathData>(&obj->geometry)) {
                const core::PathData edited = *path;
                *path = node_orig_path_;
                // A click that never moved a node must not push a no-op undo
                // entry into the history.
                if (edited != node_orig_path_) {
                    auto cmd = std::make_unique<core::ModifyPathCommand>(selected_id_, edited);
                    (void)history_->execute(*doc_, std::move(cmd));
                    emit document_modified();
                }
            }
        }
        update();
        return;
    }

    if (freehand_active_) {
        freehand_active_ = false;
        std::vector<core::Point> pts;
        pts.reserve(freehand_points_.size());
        for (const QPointF& p : freehand_points_) {
            pts.push_back({p.x(), p.y()});
        }
        freehand_points_.clear();
        if (pts.size() >= 2) {
            geom::BezierFitOptions fit_opts;
            fit_opts.max_error = 1.5;
            auto fit_res = geom::fit_bezier(geom::simplify_rdp(pts, 1.0, false), false, fit_opts);
            if (fit_res && !fit_res->empty()) {
                core::SceneObject obj;
                obj.name = "freehand_" + std::to_string(doc_->object_count());
                obj.style.fill = core::NoPaint{};
                obj.style.stroke = active_fill_;
                obj.style.stroke_width = 2.0;
                obj.geometry = std::move(*fit_res);
                if (history_->execute(*doc_, std::make_unique<core::AddObjectCommand>(std::move(obj)))) {
                    const auto& children =
                        std::get<core::GroupGeometry>(doc_->find_object(doc_->root_id())->geometry)
                            .children;
                    if (!children.empty()) {
                        set_selected_id(children.back());
                    }
                    emit document_modified();
                    set_tool(ToolMode::Select);
                }
            }
        }
        update();
        return;
    }

    if (dragging_shape_) {
        dragging_shape_ = false;
        drag_curr_doc_ = constrain_drag(drag_start_doc_, doc_pt, shift_held_);
        const QRectF r = QRectF(drag_start_doc_, drag_curr_doc_).normalized();
        if (tool_ == ToolMode::Rect && r.width() >= 2.0 && r.height() >= 2.0) {
            core::SceneObject obj;
            obj.name = "rect_" + std::to_string(doc_->object_count());
            obj.style.fill = active_fill_;
            obj.style.stroke = active_stroke_;
            obj.geometry = core::RectGeometry{r.x(), r.y(), r.width(), r.height(), 0.0, 0.0};
            if (history_->execute(*doc_, std::make_unique<core::AddObjectCommand>(std::move(obj)))) {
                const auto& children =
                    std::get<core::GroupGeometry>(doc_->find_object(doc_->root_id())->geometry)
                        .children;
                if (!children.empty()) {
                    set_selected_id(children.back());
                    set_tool(ToolMode::Select);  // draw once, then move/resize/rotate it
                }
                emit document_modified();
            }
        } else if (tool_ == ToolMode::Ellipse && r.width() >= 2.0 && r.height() >= 2.0) {
            core::SceneObject obj;
            obj.name = "ellipse_" + std::to_string(doc_->object_count());
            obj.style.fill = active_fill_;
            obj.style.stroke = active_stroke_;
            obj.geometry = core::EllipseGeometry{r.center().x(), r.center().y(), r.width() * 0.5,
                                                 r.height() * 0.5};
            if (history_->execute(*doc_, std::make_unique<core::AddObjectCommand>(std::move(obj)))) {
                const auto& children =
                    std::get<core::GroupGeometry>(doc_->find_object(doc_->root_id())->geometry)
                        .children;
                if (!children.empty()) {
                    set_selected_id(children.back());
                    set_tool(ToolMode::Select);  // draw once, then move/resize/rotate it
                }
                emit document_modified();
            }
        } else if (tool_ == ToolMode::Polygon && r.width() >= 2.0 && r.height() >= 2.0) {
            core::PathData poly;
            const double cx = r.center().x();
            const double cy = r.center().y();
            for (int i = 0; i < 6; ++i) {
                const double ang = (-90.0 + 60.0 * i) * std::numbers::pi / 180.0;
                const core::Point v{cx + std::cos(ang) * r.width() * 0.5,
                                    cy + std::sin(ang) * r.height() * 0.5};
                if (i == 0) {
                    poly.move_to(v);
                } else {
                    poly.line_to(v);
                }
            }
            poly.close();
            core::SceneObject obj;
            obj.name = "polygon_" + std::to_string(doc_->object_count());
            obj.style.fill = active_fill_;
            obj.style.stroke = active_stroke_;
            obj.geometry = std::move(poly);
            if (history_->execute(*doc_, std::make_unique<core::AddObjectCommand>(std::move(obj)))) {
                const auto& children =
                    std::get<core::GroupGeometry>(doc_->find_object(doc_->root_id())->geometry)
                        .children;
                if (!children.empty()) {
                    set_selected_id(children.back());
                }
                emit document_modified();
                set_tool(ToolMode::Select);
            }
        } else if (tool_ == ToolMode::Line &&
                   (std::hypot(drag_curr_doc_.x() - drag_start_doc_.x(),
                               drag_curr_doc_.y() - drag_start_doc_.y()) >= 2.0)) {
            core::PathData path;
            path.move_to({drag_start_doc_.x(), drag_start_doc_.y()});
            path.line_to({drag_curr_doc_.x(), drag_curr_doc_.y()});
            core::SceneObject obj;
            obj.name = "line_" + std::to_string(doc_->object_count());
            obj.style.fill = core::NoPaint{};
            obj.style.stroke = active_fill_;
            obj.style.stroke_width = 2.0;
            obj.geometry = std::move(path);
            if (history_->execute(*doc_, std::make_unique<core::AddObjectCommand>(std::move(obj)))) {
                const auto& children =
                    std::get<core::GroupGeometry>(doc_->find_object(doc_->root_id())->geometry)
                        .children;
                if (!children.empty()) {
                    set_selected_id(children.back());
                    set_tool(ToolMode::Select);  // draw once, then move/resize/rotate it
                }
                emit document_modified();
            }
        }
        update();
    }
}

void CanvasWidget::mouseDoubleClickEvent(QMouseEvent* event) {
    if (tool_ == ToolMode::Pen && event->button() == Qt::LeftButton) {
        pen_dragging_handle_ = false;
        commit_pen_path(false);
    }
}

void CanvasWidget::wheelEvent(QWheelEvent* event) {
    const double factor = (event->angleDelta().y() > 0) ? 1.15 : (1.0 / 1.15);
    const QPointF cursor = event->position();
    const QPointF before = screen_to_doc(cursor);
    set_zoom(zoom_ * factor);
    const QPointF after = doc_to_screen(before);
    pan_ += (cursor - after);
    update();
}

void CanvasWidget::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Shift) {
        shift_held_ = true;
        update();
    }
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        space_held_ = true;
        setCursor(Qt::OpenHandCursor);
        return;
    }
    if (tool_ == ToolMode::Pen) {
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            commit_pen_path(false);
            return;
        }
        if (event->key() == Qt::Key_Escape) {
            pen_nodes_.clear();
            pen_dragging_handle_ = false;
            update();
            return;
        }
    }
    if (event->key() == Qt::Key_Escape && active_node_idx_.has_value() &&
        doc_ != nullptr && selected_id_.is_valid()) {
        // Cancel an in-progress node drag: restore the pre-drag path.
        if (auto* obj = doc_->find_object_mut(selected_id_)) {
            if (auto* path = std::get_if<core::PathData>(&obj->geometry)) {
                *path = node_orig_path_;
            }
        }
        active_node_idx_.reset();
        update();
        return;
    }
    QWidget::keyPressEvent(event);
}

void CanvasWidget::keyReleaseEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Shift) {
        shift_held_ = false;
        update();
    }
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        space_held_ = false;
        set_tool(tool_);
        return;
    }
    QWidget::keyReleaseEvent(event);
}

void CanvasWidget::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (needs_initial_fit_ && width() > 120 && height() > 120) {
        needs_initial_fit_ = false;
        zoom_to_fit();
    }
}

}  // namespace ichnos::gui
