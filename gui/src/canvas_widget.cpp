#include "ichnos/gui/canvas_widget.hpp"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <variant>

#include "ichnos/render/render.hpp"

namespace ichnos::gui {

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
    pen_points_.clear();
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
    if (tool_ == ToolMode::Pen && tool != ToolMode::Pen && pen_points_.size() >= 2) {
        commit_pen_path(false);
    }
    pen_points_.clear();
    active_node_idx_.reset();
    tool_ = tool;
    switch (tool_) {
        case ToolMode::Select:
            setCursor(Qt::ArrowCursor);
            emit status_hint(tr("Select: click object to select, drag to move"));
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
            emit status_hint(tr("Line: drag to draw a straight segment"));
            break;
        case ToolMode::Pen:
            setCursor(Qt::CrossCursor);
            emit status_hint(tr("Pen: click to add points, double-click or Enter to finish"));
            break;
        case ToolMode::NodeEdit:
            setCursor(Qt::ArrowCursor);
            emit status_hint(tr("Node Edit: select a path and drag nodes"));
            break;
        case ToolMode::Eyedropper:
            setCursor(Qt::CrossCursor);
            emit status_hint(tr("Eyedropper: click to pick fill color"));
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

core::ObjectId CanvasWidget::hit_test(core::Point doc_pt) const noexcept {
    if (doc_ == nullptr) {
        return {};
    }
    const auto* root = doc_->find_object(doc_->root_id());
    if (root == nullptr) {
        return {};
    }
    const auto* grp = std::get_if<core::GroupGeometry>(&root->geometry);
    if (grp == nullptr) {
        return {};
    }
    // Reverse paint order (top-most first)
    for (auto it = grp->children.rbegin(); it != grp->children.rend(); ++it) {
        const core::ObjectId cid = *it;
        const auto* obj = doc_->find_object(cid);
        if (obj == nullptr || !obj->visible) {
            continue;
        }
        const core::Rect bb = doc_->object_bounds(cid);
        const double tol = 4.0 / zoom_;
        if (doc_pt.x >= bb.x - tol && doc_pt.x <= bb.right() + tol &&
            doc_pt.y >= bb.y - tol && doc_pt.y <= bb.bottom() + tol) {
            return cid;
        }
    }
    return {};
}

void CanvasWidget::commit_pen_path(bool close_path) {
    if (doc_ == nullptr || history_ == nullptr || pen_points_.size() < 2) {
        pen_points_.clear();
        return;
    }
    core::PathData path;
    path.move_to(pen_points_.front());
    for (std::size_t i = 1; i < pen_points_.size(); ++i) {
        path.line_to(pen_points_[i]);
    }
    if (close_path) {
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
    pen_points_.clear();
    update();
}

void CanvasWidget::paintEvent(QPaintEvent* /*event*/) {
    QPainter p(this);
    p.fillRect(rect(), tokens_.bg_canvas_backdrop);

    if (doc_ == nullptr) {
        return;
    }

    const QRectF artboard(pan_.x(), pan_.y(), doc_->width() * zoom_, doc_->height() * zoom_);

    // Subtle artboard shadow & white background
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

    // Render SVG document (unclipped so objects outside artboard remain visible)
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

    // Selection overlay
    if (selected_id_.is_valid() && doc_->find_object(selected_id_) != nullptr) {
        const core::Rect bb = doc_->object_bounds(selected_id_);
        if (!bb.is_empty()) {
            const QPointF tl = doc_to_screen({bb.x, bb.y});
            const QPointF br = doc_to_screen({bb.right(), bb.bottom()});
            const QRectF sel_rect(tl, br);
            p.setPen(QPen(tokens_.accent_primary, 1.5, Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            p.drawRect(sel_rect);

            // Corner handles
            p.setPen(QPen(tokens_.accent_primary, 1.5));
            p.setBrush(tokens_.bg_surface);
            const double hs = 4.0;
            for (const QPointF& corner :
                 {sel_rect.topLeft(), sel_rect.topRight(), sel_rect.bottomLeft(),
                  sel_rect.bottomRight()}) {
                p.drawRect(QRectF(corner.x() - hs, corner.y() - hs, hs * 2.0, hs * 2.0));
            }
        }

        // Node edit overlay
        if (tool_ == ToolMode::NodeEdit) {
            const auto* obj = doc_->find_object(selected_id_);
            if (obj != nullptr) {
                if (const auto* path = std::get_if<core::PathData>(&obj->geometry)) {
                    p.setPen(QPen(tokens_.accent_primary, 1.5));
                    p.setBrush(tokens_.bg_surface);
                    for (std::size_t i = 0; i < path->segments().size(); ++i) {
                        const auto& seg = path->segments()[i];
                        if (seg.command == core::PathCommand::Close) {
                            continue;
                        }
                        const core::Point pt =
                            (seg.command == core::PathCommand::CubicTo)
                                ? obj->transform.apply(seg.p3)
                                : (seg.command == core::PathCommand::QuadTo
                                       ? obj->transform.apply(seg.p2)
                                       : obj->transform.apply(seg.p1));
                        const QPointF s = doc_to_screen({pt.x, pt.y});
                        if (active_node_idx_.has_value() && *active_node_idx_ == i) {
                            p.setBrush(tokens_.accent_primary);
                        } else {
                            p.setBrush(tokens_.bg_surface);
                        }
                        p.drawEllipse(s, 4.5, 4.5);
                    }
                }
            }
        }
    }

    // Live shape preview while dragging
    if (dragging_shape_) {
        const QPointF a = doc_to_screen(drag_start_doc_);
        const QPointF b = doc_to_screen(drag_curr_doc_);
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

    // Live pen preview
    if (tool_ == ToolMode::Pen && !pen_points_.empty()) {
        p.setPen(QPen(tokens_.accent_primary, 1.75));
        p.setBrush(Qt::NoBrush);
        QPainterPath preview;
        const QPointF first_s = doc_to_screen({pen_points_[0].x, pen_points_[0].y});
        preview.moveTo(first_s);
        for (std::size_t i = 1; i < pen_points_.size(); ++i) {
            preview.lineTo(doc_to_screen({pen_points_[i].x, pen_points_[i].y}));
        }
        preview.lineTo(doc_to_screen(drag_curr_doc_));
        p.drawPath(preview);
        p.setBrush(tokens_.bg_surface);
        for (const auto& pt : pen_points_) {
            p.drawEllipse(doc_to_screen({pt.x, pt.y}), 4.0, 4.0);
        }
    }
}

void CanvasWidget::mousePressEvent(QMouseEvent* event) {
    last_mouse_pos_ = event->position();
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
        const auto hit = hit_test({doc_pt.x(), doc_pt.y()});
        if (hit.is_valid()) {
            if (const auto* obj = doc_->find_object(hit)) {
                if (const auto* col = std::get_if<core::Color>(&obj->style.fill)) {
                    active_fill_ = *col;
                    emit color_picked(*col);
                }
            }
        }
        return;
    }

    if (tool_ == ToolMode::Select) {
        const auto hit = hit_test({doc_pt.x(), doc_pt.y()});
        if ((event->modifiers() & Qt::ShiftModifier) != 0 && hit.is_valid() &&
            selected_id_.is_valid() && hit != selected_id_) {
            secondary_id_ = hit;
            emit status_hint(tr("2 objects selected — ready for Boolean operation"));
            update();
            return;
        }
        // Check if clicking bottom-right resize handle of currently selected object
        if (selected_id_.is_valid()) {
            const core::Rect bb = doc_->object_bounds(selected_id_);
            if (!bb.is_empty()) {
                const QPointF br_screen = doc_to_screen({bb.right(), bb.bottom()});
                const double dist_sq =
                    std::pow(event->position().x() - br_screen.x(), 2) +
                    std::pow(event->position().y() - br_screen.y(), 2);
                if (dist_sq <= 64.0) {
                    if (const auto* obj = doc_->find_object(selected_id_)) {
                        resizing_object_ = true;
                        resize_orig_bounds_ = bb;
                        move_orig_transform_ = obj->transform;
                        drag_start_doc_ = doc_pt;
                        return;
                    }
                }
            }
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
                const double tol = 8.0 / zoom_;
                for (std::size_t i = 0; i < path->segments().size(); ++i) {
                    const auto& seg = path->segments()[i];
                    if (seg.command == core::PathCommand::Close) {
                        continue;
                    }
                    const core::Point pt =
                        (seg.command == core::PathCommand::CubicTo)
                            ? seg.p3
                            : (seg.command == core::PathCommand::QuadTo ? seg.p2 : seg.p1);
                    const core::Point world_pt = obj->transform.apply(pt);
                    const double dx = world_pt.x - doc_pt.x();
                    const double dy = world_pt.y - doc_pt.y();
                    if (dx * dx + dy * dy <= tol * tol) {
                        active_node_idx_ = i;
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
        if (pen_points_.size() >= 3) {
            const double tol = 8.0 / zoom_;
            const double dx = pen_points_.front().x - doc_pt.x();
            const double dy = pen_points_.front().y - doc_pt.y();
            if (dx * dx + dy * dy <= tol * tol) {
                commit_pen_path(true);
                return;
            }
        }
        pen_points_.push_back({doc_pt.x(), doc_pt.y()});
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
    if (panning_) {
        const QPointF delta = event->position() - last_mouse_pos_;
        pan_ += delta;
        last_mouse_pos_ = event->position();
        update();
        return;
    }

    const QPointF doc_pt = maybe_snap(screen_to_doc(event->position()));

    if (resizing_object_ && doc_ != nullptr && selected_id_.is_valid()) {
        if (auto* obj = doc_->find_object_mut(selected_id_)) {
            const double orig_w = std::max(1.0, resize_orig_bounds_.width);
            const double orig_h = std::max(1.0, resize_orig_bounds_.height);
            const double sx = std::max(0.1, (doc_pt.x() - resize_orig_bounds_.x) / orig_w);
            const double sy = std::max(0.1, (doc_pt.y() - resize_orig_bounds_.y) / orig_h);
            const core::Transform scale_around =
                core::Transform::translation(resize_orig_bounds_.x, resize_orig_bounds_.y)
                    .multiplied(core::Transform::scaling(sx, sy))
                    .multiplied(
                        core::Transform::translation(-resize_orig_bounds_.x, -resize_orig_bounds_.y));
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
                    const core::Point local_pt{doc_pt.x() - obj->transform.e,
                                               doc_pt.y() - obj->transform.f};
                    if (seg.command == core::PathCommand::CubicTo) {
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

    if (dragging_shape_ || (tool_ == ToolMode::Pen && !pen_points_.empty())) {
        drag_curr_doc_ = doc_pt;
        update();
    }
}

void CanvasWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (panning_) {
        panning_ = false;
        set_tool(tool_);
        return;
    }

    if (doc_ == nullptr || history_ == nullptr || event->button() != Qt::LeftButton) {
        return;
    }

    const QPointF doc_pt = maybe_snap(screen_to_doc(event->position()));

    if (resizing_object_ && selected_id_.is_valid()) {
        resizing_object_ = false;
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
        drag_curr_doc_ = doc_pt;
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
            pen_points_.clear();
            update();
            return;
        }
    }
    QWidget::keyPressEvent(event);
}

void CanvasWidget::keyReleaseEvent(QKeyEvent* event) {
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
