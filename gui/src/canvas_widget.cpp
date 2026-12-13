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
#include <numbers>
#include <variant>

#include "ichnos/render/render.hpp"

namespace ichnos::gui {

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
            emit status_hint(tr("Select: click to select, Shift+Click for 2nd object, drag corners to resize"));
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
    return {(screen.x() - pan_.x()) / zoom_, (screen.y() - pan_.y()) / zoom_};
}

QPointF CanvasWidget::doc_to_screen(QPointF doc_pt) const noexcept {
    return {doc_pt.x() * zoom_ + pan_.x(), doc_pt.y() * zoom_ + pan_.y()};
}

QPointF CanvasWidget::maybe_snap(QPointF doc_pt) const noexcept {
    if (!snap_to_grid_) {
        return doc_pt;
    }
    return {std::round(doc_pt.x() / grid_step_) * grid_step_,
            std::round(doc_pt.y() / grid_step_) * grid_step_};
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
    if (obj == nullptr || !obj->visible) {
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

    // Secondary selection highlight (for Boolean ops)
    if (secondary_id_.is_valid() && doc_->find_object(secondary_id_) != nullptr) {
        const core::Rect bb = doc_->object_bounds(secondary_id_);
        if (!bb.is_empty()) {
            const QRectF r(doc_to_screen({bb.x, bb.y}), doc_to_screen({bb.right(), bb.bottom()}));
            p.setPen(QPen(tokens_.success, 1.5, Qt::DotLine));
            p.setBrush(Qt::NoBrush);
            p.drawRect(r);
        }
    }

    // Primary selection overlay
    if (selected_id_.is_valid() && doc_->find_object(selected_id_) != nullptr) {
        const core::Rect bb = doc_->object_bounds(selected_id_);
        if (!bb.is_empty()) {
            const QPointF tl = doc_to_screen({bb.x, bb.y});
            const QPointF br = doc_to_screen({bb.right(), bb.bottom()});
            const QRectF sel_rect(tl, br);
            p.setPen(QPen(tokens_.accent_primary, 1.5, Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            p.drawRect(sel_rect);

            // 4 interactive corner handles
            p.setPen(QPen(tokens_.accent_primary, 1.5));
            p.setBrush(tokens_.bg_surface);
            const double hs = 4.5;
            for (const QPointF& corner :
                 {sel_rect.topLeft(), sel_rect.topRight(), sel_rect.bottomLeft(),
                  sel_rect.bottomRight()}) {
                p.drawRect(QRectF(corner.x() - hs, corner.y() - hs, hs * 2.0, hs * 2.0));
            }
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
        }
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
    last_mouse_pos_ = event->position();
    shift_held_ = (event->modifiers() & Qt::ShiftModifier) != 0;

    if (event->button() == Qt::MiddleButton ||
        (event->button() == Qt::LeftButton && space_held_)) {
        panning_ = true;
        setCursor(Qt::ClosedHandCursor);
        return;
    }

    if (doc_ == nullptr || history_ == nullptr || event->button() != Qt::LeftButton) {
        return;
    }

    const QPointF doc_pt = maybe_snap(screen_to_doc(event->position()));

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
        // Check all 4 corner resize handles of selected object
        if (selected_id_.is_valid()) {
            const core::Rect bb = doc_->object_bounds(selected_id_);
            if (!bb.is_empty()) {
                const struct {
                    ResizeCorner corner;
                    QPointF pt;
                } handles[4]{
                    {ResizeCorner::TopLeft, doc_to_screen({bb.x, bb.y})},
                    {ResizeCorner::TopRight, doc_to_screen({bb.right(), bb.y})},
                    {ResizeCorner::BottomLeft, doc_to_screen({bb.x, bb.bottom()})},
                    {ResizeCorner::BottomRight, doc_to_screen({bb.right(), bb.bottom()})},
                };
                for (const auto& h : handles) {
                    const double dx = event->position().x() - h.pt.x();
                    const double dy = event->position().y() - h.pt.y();
                    if (dx * dx + dy * dy <= 64.0) {
                        if (const auto* obj = doc_->find_object(selected_id_)) {
                            resize_corner_ = h.corner;
                            resize_orig_bounds_ = bb;
                            move_orig_transform_ = obj->transform;
                            drag_start_doc_ = doc_pt;
                            return;
                        }
                    }
                }
            }
        }

        const auto hit = hit_test({doc_pt.x(), doc_pt.y()});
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
                drag_start_doc_ = doc_pt;
                move_orig_transform_ = obj->transform;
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

    if (tool_ == ToolMode::Rect || tool_ == ToolMode::Ellipse || tool_ == ToolMode::Line) {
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

    const QPointF doc_pt = maybe_snap(screen_to_doc(event->position()));

    if (resize_corner_ != ResizeCorner::None && doc_ != nullptr && selected_id_.is_valid()) {
        if (auto* obj = doc_->find_object_mut(selected_id_)) {
            const double orig_w = std::max(1.0, resize_orig_bounds_.width);
            const double orig_h = std::max(1.0, resize_orig_bounds_.height);
            double anchor_x = resize_orig_bounds_.x;
            double anchor_y = resize_orig_bounds_.y;
            double new_w = orig_w;
            double new_h = orig_h;

            switch (resize_corner_) {
                case ResizeCorner::BottomRight:
                    anchor_x = resize_orig_bounds_.x;
                    anchor_y = resize_orig_bounds_.y;
                    new_w = std::max(2.0, doc_pt.x() - anchor_x);
                    new_h = std::max(2.0, doc_pt.y() - anchor_y);
                    break;
                case ResizeCorner::TopLeft:
                    anchor_x = resize_orig_bounds_.right();
                    anchor_y = resize_orig_bounds_.bottom();
                    new_w = std::max(2.0, anchor_x - doc_pt.x());
                    new_h = std::max(2.0, anchor_y - doc_pt.y());
                    break;
                case ResizeCorner::TopRight:
                    anchor_x = resize_orig_bounds_.x;
                    anchor_y = resize_orig_bounds_.bottom();
                    new_w = std::max(2.0, doc_pt.x() - anchor_x);
                    new_h = std::max(2.0, anchor_y - doc_pt.y());
                    break;
                case ResizeCorner::BottomLeft:
                    anchor_x = resize_orig_bounds_.right();
                    anchor_y = resize_orig_bounds_.y;
                    new_w = std::max(2.0, anchor_x - doc_pt.x());
                    new_h = std::max(2.0, doc_pt.y() - anchor_y);
                    break;
                case ResizeCorner::None:
                    break;
            }
            const double sx = new_w / orig_w;
            const double sy = new_h / orig_h;
            const core::Transform scale_around =
                core::Transform::translation(anchor_x, anchor_y)
                    .multiplied(core::Transform::scaling(sx, sy))
                    .multiplied(core::Transform::translation(-anchor_x, -anchor_y));
            obj->transform = scale_around.multiplied(move_orig_transform_);
            update();
        }
        return;
    }

    if (moving_object_ && doc_ != nullptr && selected_id_.is_valid()) {
        if (auto* obj = doc_->find_object_mut(selected_id_)) {
            const double dx = doc_pt.x() - drag_start_doc_.x();
            const double dy = doc_pt.y() - drag_start_doc_.y();
            obj->transform = core::Transform::translation(dx, dy).multiplied(move_orig_transform_);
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

    if (dragging_shape_ || (tool_ == ToolMode::Pen && !pen_nodes_.empty())) {
        drag_curr_doc_ = doc_pt;
        update();
    }
}

void CanvasWidget::mouseReleaseEvent(QMouseEvent* event) {
    shift_held_ = (event->modifiers() & Qt::ShiftModifier) != 0;

    if (panning_) {
        panning_ = false;
        set_tool(tool_);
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

    if (resize_corner_ != ResizeCorner::None && selected_id_.is_valid()) {
        resize_corner_ = ResizeCorner::None;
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
                core::PathData edited = *path;
                *path = node_orig_path_;
                auto cmd = std::make_unique<core::ModifyPathCommand>(selected_id_, std::move(edited));
                (void)history_->execute(*doc_, std::move(cmd));
                emit document_modified();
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
                }
                emit document_modified();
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
