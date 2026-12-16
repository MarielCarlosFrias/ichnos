#include "ichnos/gui/panels.hpp"

#include <QClipboard>
#include <QColorDialog>
#include <QDesktopServices>
#include <QFileDialog>
#include <QFormLayout>
#include <QHeaderView>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMessageBox>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <variant>

#include "ichnos/ai/ai_engine.hpp"
#include "icons.hpp"

#include <QPainter>
#include <QPainterPath>

namespace ichnos::gui {

namespace {

[[nodiscard]] QString kind_label(core::ObjectKind k) {
    switch (k) {
        case core::ObjectKind::Group:
            return QObject::tr("Group");
        case core::ObjectKind::Rect:
            return QObject::tr("Rectangle");
        case core::ObjectKind::Ellipse:
            return QObject::tr("Ellipse");
        case core::ObjectKind::Path:
            return QObject::tr("Path");
    }
    return QObject::tr("Object");
}

}  // namespace

// 24 px layer thumbnail: the object's own fill/stroke rendered tiny, so a
// color layer reads as its color swatch and shapes as their silhouette.
[[nodiscard]] QIcon layer_thumbnail(const core::SceneObject& obj) {
    QPixmap pm(48, 48);
    pm.setDevicePixelRatio(2.0);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QColor fill_c = std::holds_alternative<core::Color>(obj.style.fill)
                              ? [&] {
                                    const auto& c = std::get<core::Color>(obj.style.fill);
                                    return QColor(c.r, c.g, c.b, c.a);
                                }()
                              : QColor(0, 0, 0, 0);
    const QColor stroke_c = std::holds_alternative<core::Color>(obj.style.stroke)
                                ? [&] {
                                      const auto& c = std::get<core::Color>(obj.style.stroke);
                                      return QColor(c.r, c.g, c.b, c.a);
                                  }()
                                : QColor("#9CA3AF");
    const QPen pen(stroke_c.alpha() > 0 ? stroke_c : QColor("#9CA3AF"), 2.0);
    p.setPen(pen);
    p.setBrush(QColor(128, 128, 128, 55));
    p.drawRoundedRect(QRectF(3.0, 3.0, 42.0, 42.0), 5.0, 5.0);
    if (fill_c.alpha() > 0) {
        p.setBrush(fill_c);
    }
    if (const auto* r = std::get_if<core::RectGeometry>(&obj.geometry)) {
        const double w = std::max(1.0, r->width);
        const double h = std::max(1.0, r->height);
        const double scale = 28.0 / std::max(w, h);
        p.drawRoundedRect(QRectF(24.0 - w * scale * 0.5, 24.0 - h * scale * 0.5, w * scale, h * scale),
                          3.0, 3.0);
    } else if (const auto* e = std::get_if<core::EllipseGeometry>(&obj.geometry)) {
        const double w = std::max(1.0, e->rx * 2.0);
        const double h = std::max(1.0, e->ry * 2.0);
        const double scale = 28.0 / std::max(w, h);
        p.drawEllipse(QRectF(24.0 - w * scale * 0.5, 24.0 - h * scale * 0.5, w * scale, h * scale));
    } else if (const auto* path = std::get_if<core::PathData>(&obj.geometry)) {
        const core::Rect bb = path->bounding_box();
        const double bw = std::max(1.0, bb.width);
        const double bh = std::max(1.0, bb.height);
        const double scale = 28.0 / std::max(bw, bh);
        const auto map = [&](core::Point pt) {
            return QPointF(24.0 + (pt.x - bb.x - bw * 0.5) * scale,
                           24.0 + (pt.y - bb.y - bh * 0.5) * scale);
        };
        QPainterPath qp;
        core::Point cur{};
        bool started = false;
        for (const auto& seg : path->segments()) {
            if (seg.command == core::PathCommand::MoveTo) {
                qp.moveTo(map(seg.p1));
                cur = seg.p1;
                started = true;
            } else if (seg.command == core::PathCommand::LineTo && started) {
                qp.lineTo(map(seg.p1));
                cur = seg.p1;
            } else if (seg.command == core::PathCommand::CubicTo && started) {
                qp.cubicTo(map(seg.p1), map(seg.p2), map(seg.p3));
                cur = seg.p3;
            } else if (seg.command == core::PathCommand::Close && started) {
                qp.closeSubpath();
            }
        }
        (void)cur;
        if (fill_c.alpha() > 0) {
            p.drawPath(qp);
        } else {
            p.drawPath(qp);
        }
    }
    p.end();
    return QIcon(pm);
}

[[nodiscard]] QIcon eye_icon(bool visible) {
    QPixmap pm(48, 48);
    pm.setDevicePixelRatio(2.0);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QColor c = visible ? QColor("#9CA3AF") : QColor("#6B7280");
    p.setPen(QPen(c, 4.0));
    p.drawEllipse(QPointF(24.0, 24.0), 17.0, 11.0);
    p.setBrush(c);
    p.drawEllipse(QPointF(24.0, 24.0), 6.0, 6.0);
    if (!visible) {
        p.setPen(QPen(QColor("#F87171"), 3.5));
        p.drawLine(QPointF(9.0, 39.0), QPointF(39.0, 9.0));
    }
    p.end();
    return QIcon(pm);
}

[[nodiscard]] QIcon lock_icon(bool locked) {
    QPixmap pm(48, 48);
    pm.setDevicePixelRatio(2.0);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QColor c = locked ? QColor("#FBBF24") : QColor("#9CA3AF");
    p.setPen(QPen(c, 4.0));
    p.drawArc(QRectF(15.0, 8.0, 18.0, 18.0), 0 * 16, 180 * 16);
    if (locked) {
        p.setBrush(c);
    }
    p.drawRoundedRect(QRectF(11.0, 20.0, 26.0, 20.0), 3.0, 3.0);
    p.end();
    return QIcon(pm);
}

LayersPanel::LayersPanel(QWidget* parent) : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(6);

    auto* desc = new QLabel(tr("Every object in the document, topmost first (drawn last = on top). "
                               "Click to select, double-click a name to rename, checkbox toggles "
                               "visibility, right-click for lock, duplicate or delete."),
                            this);
    desc->setWordWrap(true);
    desc->setStyleSheet("color:#6B7280;font-size:11px;");
    layout->addWidget(desc);

    tree_ = new QTreeWidget(this);
    tree_->setHeaderHidden(true);
    tree_->setAccessibleName(tr("Layers Tree"));
    tree_->setRootIsDecorated(true);
    tree_->setUniformRowHeights(true);
    tree_->setContextMenuPolicy(Qt::CustomContextMenu);
    tree_->setColumnCount(3);
    tree_->setColumnWidth(1, 32);
    tree_->setColumnWidth(2, 32);
    tree_->header()->setStretchLastSection(false);
    tree_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree_->header()->setSectionResizeMode(1, QHeaderView::Fixed);
    tree_->header()->setSectionResizeMode(2, QHeaderView::Fixed);
    tree_->setToolTip(tr("Document tree, topmost layer first. Click a row to select it on the canvas; "
                        "eye toggles visibility, lock prevents canvas selection."));
    layout->addWidget(tree_);

    auto* hint = new QLabel(tr("Double-click a name to rename · right-click a row for more actions."), this);
    hint->setWordWrap(true);
    hint->setStyleSheet("color:#6B7280;font-size:11px;");
    layout->addWidget(hint);

    connect(tree_, &QTreeWidget::currentItemChanged, this,
            [this](QTreeWidgetItem* current, QTreeWidgetItem*) {
                if (updating_ || current == nullptr) {
                    return;
                }
                const auto raw_id = current->data(0, Qt::UserRole).toULongLong();
                emit object_selected(core::ObjectId{raw_id});
            });


    connect(tree_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item, int column) {
        if (item == nullptr || column != 0) {
            return;
        }
        const core::ObjectId id{item->data(0, Qt::UserRole).toULongLong()};
        const auto* obj = doc_->find_object(id);
        if (obj == nullptr) {
            return;
        }
        bool ok = false;
        const QString name = QInputDialog::getText(this, tr("Rename Layer"),
                                                   tr("Name:"), QLineEdit::Normal,
                                                   QString::fromStdString(obj->name), &ok);
        if (!ok || name.isEmpty()) {
            return;
        }
        if (history_->execute(*doc_, std::make_unique<core::RenameObjectCommand>(
                                         id, name.toStdString()))) {
            emit document_modified();
        }
    });

    connect(tree_, &QTreeWidget::customContextMenuRequested, this,
            [this](const QPoint& pos) { show_context_menu(pos); });
}

void LayersPanel::set_document(core::Document* doc, core::CommandHistory* history) {
    doc_ = doc;
    history_ = history;
    refresh();
}

void LayersPanel::refresh() {
    updating_ = true;
    tree_->clear();
    if (doc_ != nullptr) {
        if (const auto* root = doc_->find_object(doc_->root_id())) {
            if (const auto* grp = std::get_if<core::GroupGeometry>(&root->geometry)) {
                for (auto it = grp->children.rbegin(); it != grp->children.rend(); ++it) {
                    populate_node(*it, nullptr);
                }
            }
        }
    }
    tree_->expandAll();
    updating_ = false;
}

void LayersPanel::populate_node(core::ObjectId id, QTreeWidgetItem* parent_item) {
    const auto* obj = doc_->find_object(id);
    if (obj == nullptr) {
        return;
    }
    auto* item = new QTreeWidgetItem();
    const QString label = obj->name.empty() ? kind_label(obj->kind()) : QString::fromStdString(obj->name);
    item->setText(0, label);
    item->setToolTip(0, tr("%1 — %2").arg(label, kind_label(obj->kind())));
    item->setIcon(0, obj->is_group() ? make_tool_icon(ToolIcon::Layers, QColor("#9CA3AF"), 18)
                                     : layer_thumbnail(*obj));
    item->setData(0, Qt::UserRole, static_cast<qulonglong>(obj->id.value));
    item->setSizeHint(0, QSize(0, 30));
    if (obj->is_group()) {
        QFont font = item->font(0);
        font.setBold(true);
        item->setFont(0, font);
    }
    if (!obj->visible) {
        item->setForeground(0, QBrush(QColor("#6B7280")));
    }
    if (parent_item != nullptr) {
        parent_item->addChild(item);
    } else {
        tree_->addTopLevelItem(item);
    }

    // Eye toggle (visibility)
    auto* eye_btn = new QPushButton(eye_icon(obj->visible), QString(), tree_);
    eye_btn->setFlat(true);
    eye_btn->setFixedSize(28, 28);
    eye_btn->setToolTip(obj->visible ? tr("Hide this object") : tr("Show this object"));
    eye_btn->setStyleSheet("QPushButton { border: none; background: transparent; } "
                           "QPushButton:hover { background: rgba(128,128,128,0.25); border-radius: 4px; }");
    connect(eye_btn, &QPushButton::clicked, this, [this, id]() {
        const auto* o = doc_ != nullptr ? doc_->find_object(id) : nullptr;
        if (o == nullptr || history_ == nullptr) {
            return;
        }
        if (history_->execute(*doc_, std::make_unique<core::SetFlagsCommand>(id, !o->visible, o->locked))) {
            emit document_modified();
        }
    });
    tree_->setItemWidget(item, 1, eye_btn);

    // Lock toggle
    auto* lock_btn = new QPushButton(lock_icon(obj->locked), QString(), tree_);
    lock_btn->setFlat(true);
    lock_btn->setFixedSize(28, 28);
    lock_btn->setToolTip(obj->locked ? tr("Unlock (allow selecting on the canvas)")
                                     : tr("Lock (prevent selecting on the canvas)"));
    lock_btn->setStyleSheet("QPushButton { border: none; background: transparent; } "
                            "QPushButton:hover { background: rgba(128,128,128,0.25); border-radius: 4px; }");
    connect(lock_btn, &QPushButton::clicked, this, [this, id]() {
        const auto* o = doc_ != nullptr ? doc_->find_object(id) : nullptr;
        if (o == nullptr || history_ == nullptr) {
            return;
        }
        if (history_->execute(*doc_, std::make_unique<core::SetFlagsCommand>(id, o->visible, !o->locked))) {
            emit document_modified();
        }
    });
    tree_->setItemWidget(item, 2, lock_btn);

    if (const auto* grp = std::get_if<core::GroupGeometry>(&obj->geometry)) {
        for (auto it = grp->children.rbegin(); it != grp->children.rend(); ++it) {
            populate_node(*it, item);
        }
    }
}

void LayersPanel::show_context_menu(const QPoint& pos) {
    QTreeWidgetItem* item = tree_->itemAt(pos);
    if (item == nullptr || doc_ == nullptr || history_ == nullptr) {
        return;
    }
    const core::ObjectId id{item->data(0, Qt::UserRole).toULongLong()};
    const auto* obj = doc_->find_object(id);
    if (obj == nullptr) {
        return;
    }
    QMenu menu(this);
    QAction* rename = menu.addAction(tr("Rename..."), QKeySequence(Qt::Key_F2));
    QAction* duplicate = menu.addAction(tr("Duplicate"));
    menu.addSeparator();
    QAction* visibility = menu.addAction(obj->visible ? tr("Hide") : tr("Show"));
    QAction* lock = menu.addAction(obj->locked ? tr("Unlock") : tr("Lock"));
    menu.addSeparator();
    QAction* remove = menu.addAction(tr("Delete"), QKeySequence::Delete);
    QAction* chosen = menu.exec(tree_->viewport()->mapToGlobal(pos));
    if (chosen == nullptr) {
        return;
    }
    if (chosen == rename) {
        bool ok = false;
        const QString name = QInputDialog::getText(this, tr("Rename Layer"), tr("Name:"),
                                                   QLineEdit::Normal,
                                                   QString::fromStdString(obj->name), &ok);
        if (ok && !name.isEmpty() &&
            history_->execute(*doc_, std::make_unique<core::RenameObjectCommand>(
                                         id, name.toStdString()))) {
            emit document_modified();
        }
    } else if (chosen == duplicate) {
        core::SceneObject copy = *obj;
        copy.id = {};
        copy.name += "_copy";
        copy.transform = core::Transform::translation(16.0, 16.0).multiplied(copy.transform);
        if (history_->execute(*doc_, std::make_unique<core::AddObjectCommand>(std::move(copy)))) {
            emit document_modified();
        }
    } else if (chosen == visibility || chosen == lock) {
        const bool new_visible = (chosen == visibility) ? !obj->visible : obj->visible;
        const bool new_locked = (chosen == lock) ? !obj->locked : obj->locked;
        if (history_->execute(*doc_, std::make_unique<core::SetFlagsCommand>(id, new_visible,
                                                                             new_locked))) {
            emit document_modified();
        }
    } else if (chosen == remove) {
        if (history_->execute(*doc_, std::make_unique<core::DeleteObjectCommand>(id))) {
            emit document_modified();
        }
    }
}

void LayersPanel::select_object(core::ObjectId id) {
    updating_ = true;
    if (!id.is_valid()) {
        tree_->clearSelection();
        updating_ = false;
        return;
    }
    QList<QTreeWidgetItem*> items = tree_->findItems("*", Qt::MatchWildcard | Qt::MatchRecursive, 0);
    for (auto* item : items) {
        if (item->data(0, Qt::UserRole).toULongLong() == id.value) {
            tree_->setCurrentItem(item);
            break;
        }
    }
    updating_ = false;
}

PropertiesPanel::PropertiesPanel(QWidget* parent) : QWidget(parent) {
    auto* root_layout = new QVBoxLayout(this);
    root_layout->setContentsMargins(10, 10, 10, 10);

    empty_label_ = new QLabel(tr("Nothing selected.\nClick an object on the canvas (Select tool, V) "
                                 "or in the Layers tab to edit its properties here."),
                              this);
    empty_label_->setWordWrap(true);
    empty_label_->setAlignment(Qt::AlignCenter);
    root_layout->addWidget(empty_label_);

    auto* props_desc =
        new QLabel(tr("Appearance and geometry of the selected object. Position, Size and Rotation "
                      "describe its bounding box on the canvas — you can also drag the selection "
                      "handles (and the rotation circle) directly on the canvas."),
                   this);
    props_desc->setWordWrap(true);
    props_desc->setStyleSheet("color:#6B7280;font-size:11px;");
    root_layout->addWidget(props_desc);

    form_widget_ = new QWidget(this);
    auto* form = new QFormLayout(form_widget_);
    form->setContentsMargins(0, 0, 0, 0);
    form->setSpacing(8);

    const auto section = [&form, this](const char* title) {
        auto* label = new QLabel(tr(title), form_widget_);
        label->setStyleSheet("font-weight:700;");
        form->addRow(label);
    };
    section("Appearance");

    name_edit_ = new QLineEdit(form_widget_);
    name_edit_->setAccessibleName(tr("Object Name"));
    name_edit_->setToolTip(tr("Layer name, as shown in the Layers tab."));
    form->addRow(tr("Name:"), name_edit_);

    auto* fill_row = new QHBoxLayout();
    fill_btn_ = new QPushButton(tr("Choose..."), form_widget_);
    fill_btn_->setAccessibleName(tr("Fill Color"));
    fill_btn_->setToolTip(tr("Interior fill color. Click to pick a color (alpha included)."));
    no_fill_btn_ = new QPushButton(tr("None"), form_widget_);
    no_fill_btn_->setToolTip(tr("Remove the fill (interior becomes transparent)."));
    fill_row->addWidget(fill_btn_);
    fill_row->addWidget(no_fill_btn_);
    form->addRow(tr("Fill:"), fill_row);

    auto* stroke_row = new QHBoxLayout();
    stroke_btn_ = new QPushButton(tr("Choose..."), form_widget_);
    stroke_btn_->setToolTip(tr("Outline (stroke) color. Click to pick a color (alpha included)."));
    no_stroke_btn_ = new QPushButton(tr("None"), form_widget_);
    no_stroke_btn_->setToolTip(tr("Remove the outline stroke entirely."));
    stroke_row->addWidget(stroke_btn_);
    stroke_row->addWidget(no_stroke_btn_);
    form->addRow(tr("Stroke:"), stroke_row);

    stroke_width_spin_ = new QDoubleSpinBox(form_widget_);
    stroke_width_spin_->setRange(0.0, 100.0);
    stroke_width_spin_->setSingleStep(0.5);
    stroke_width_spin_->setSuffix(tr(" px"));
    stroke_width_spin_->setToolTip(tr("Outline thickness in document units (px)."));
    form->addRow(tr("Stroke Width:"), stroke_width_spin_);

    opacity_spin_ = new QDoubleSpinBox(form_widget_);
    opacity_spin_->setRange(0.0, 1.0);
    opacity_spin_->setSingleStep(0.05);
    opacity_spin_->setToolTip(tr("0 = fully transparent, 1 = fully opaque."));
    form->addRow(tr("Opacity:"), opacity_spin_);

    section("Geometry (bounding box)");

    pos_x_spin_ = new QDoubleSpinBox(form_widget_);
    pos_x_spin_->setRange(-10000.0, 10000.0);
    pos_x_spin_->setSuffix(tr(" px"));
    pos_x_spin_->setToolTip(tr("Left edge of the object's bounding box, in document units."));
    form->addRow(tr("Position X:"), pos_x_spin_);

    pos_y_spin_ = new QDoubleSpinBox(form_widget_);
    pos_y_spin_->setRange(-10000.0, 10000.0);
    pos_y_spin_->setSuffix(tr(" px"));
    pos_y_spin_->setToolTip(tr("Top edge of the object's bounding box, in document units."));
    form->addRow(tr("Position Y:"), pos_y_spin_);

    size_w_spin_ = new QDoubleSpinBox(form_widget_);
    size_w_spin_->setRange(0.0, 100000.0);
    size_w_spin_->setSuffix(tr(" px"));
    size_w_spin_->setToolTip(tr("Bounding-box width. Zero-width objects (vertical lines) cannot be "
                                 "scaled on this axis — drag them sideways instead."));
    form->addRow(tr("Size W:"), size_w_spin_);

    size_h_spin_ = new QDoubleSpinBox(form_widget_);
    size_h_spin_->setRange(0.0, 100000.0);
    size_h_spin_->setSuffix(tr(" px"));
    size_h_spin_->setToolTip(tr("Bounding-box height. Zero-height objects (horizontal lines) cannot be "
                                 "scaled on this axis — drag them vertically instead."));
    form->addRow(tr("Size H:"), size_h_spin_);

    rot_spin_ = new QDoubleSpinBox(form_widget_);
    rot_spin_->setRange(0.0, 360.0);
    rot_spin_->setSingleStep(5.0);
    rot_spin_->setSuffix(QStringLiteral(" \u00B0"));
    rot_spin_->setToolTip(tr("Rotation around the object's center, in degrees (clockwise). "
                             "Or drag the circle handle above the selection on the canvas (Shift = 15° steps)."));
    form->addRow(tr("Rotation:"), rot_spin_);

    root_layout->addWidget(form_widget_);
    root_layout->addStretch();
    form_widget_->hide();

    connect(name_edit_, &QLineEdit::editingFinished, this, [this]() {
        if (updating_ || doc_ == nullptr || history_ == nullptr || !selected_id_.is_valid()) {
            return;
        }
        auto cmd = std::make_unique<core::RenameObjectCommand>(selected_id_,
                                                               name_edit_->text().toStdString());
        if (history_->execute(*doc_, std::move(cmd))) {
            emit document_modified();
        }
    });

    connect(fill_btn_, &QPushButton::clicked, this, [this]() {
        if (doc_ == nullptr || history_ == nullptr || !selected_id_.is_valid()) {
            return;
        }
        const auto* obj = doc_->find_object(selected_id_);
        if (obj == nullptr) {
            return;
        }
        QColor init(56, 189, 248);
        if (const auto* c = std::get_if<core::Color>(&obj->style.fill)) {
            init = QColor(c->r, c->g, c->b, c->a);
        }
        const QColor chosen =
            QColorDialog::getColor(init, this, tr("Fill Color"), QColorDialog::ShowAlphaChannel);
        if (!chosen.isValid()) {
            return;
        }
        core::Style st = obj->style;
        const core::Color col{static_cast<std::uint8_t>(chosen.red()),
                              static_cast<std::uint8_t>(chosen.green()),
                              static_cast<std::uint8_t>(chosen.blue()),
                              static_cast<std::uint8_t>(chosen.alpha())};
        st.fill = col;
        if (history_->execute(*doc_, std::make_unique<core::ModifyStyleCommand>(selected_id_, st))) {
            emit active_fill_changed(col);
            emit document_modified();
            refresh();
        }
    });

    connect(no_fill_btn_, &QPushButton::clicked, this, [this]() {
        if (doc_ == nullptr || history_ == nullptr || !selected_id_.is_valid()) {
            return;
        }
        const auto* obj = doc_->find_object(selected_id_);
        if (obj == nullptr) {
            return;
        }
        core::Style st = obj->style;
        st.fill = core::NoPaint{};
        if (history_->execute(*doc_, std::make_unique<core::ModifyStyleCommand>(selected_id_, st))) {
            emit document_modified();
            refresh();
        }
    });

    connect(stroke_btn_, &QPushButton::clicked, this, [this]() {
        if (doc_ == nullptr || history_ == nullptr || !selected_id_.is_valid()) {
            return;
        }
        const auto* obj = doc_->find_object(selected_id_);
        if (obj == nullptr) {
            return;
        }
        QColor init(0, 0, 0);
        if (const auto* c = std::get_if<core::Color>(&obj->style.stroke)) {
            init = QColor(c->r, c->g, c->b, c->a);
        }
        const QColor chosen =
            QColorDialog::getColor(init, this, tr("Stroke Color"), QColorDialog::ShowAlphaChannel);
        if (!chosen.isValid()) {
            return;
        }
        core::Style st = obj->style;
        st.stroke = core::Color{static_cast<std::uint8_t>(chosen.red()),
                                static_cast<std::uint8_t>(chosen.green()),
                                static_cast<std::uint8_t>(chosen.blue()),
                                static_cast<std::uint8_t>(chosen.alpha())};
        if (st.stroke_width <= 0.0) {
            st.stroke_width = 2.0;
        }
        if (history_->execute(*doc_, std::make_unique<core::ModifyStyleCommand>(selected_id_, st))) {
            emit document_modified();
            refresh();
        }
    });

    connect(no_stroke_btn_, &QPushButton::clicked, this, [this]() {
        if (doc_ == nullptr || history_ == nullptr || !selected_id_.is_valid()) {
            return;
        }
        const auto* obj = doc_->find_object(selected_id_);
        if (obj == nullptr) {
            return;
        }
        core::Style st = obj->style;
        st.stroke = core::NoPaint{};
        if (history_->execute(*doc_, std::make_unique<core::ModifyStyleCommand>(selected_id_, st))) {
            emit document_modified();
            refresh();
        }
    });

    connect(stroke_width_spin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this](double val) {
                if (updating_ || doc_ == nullptr || history_ == nullptr ||
                    !selected_id_.is_valid()) {
                    return;
                }
                const auto* obj = doc_->find_object(selected_id_);
                if (obj == nullptr) {
                    return;
                }
                core::Style st = obj->style;
                st.stroke_width = val;
                if (history_->execute(*doc_,
                                      std::make_unique<core::ModifyStyleCommand>(selected_id_, st))) {
                    emit document_modified();
                }
            });

    connect(opacity_spin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this](double val) {
                if (updating_ || doc_ == nullptr || history_ == nullptr ||
                    !selected_id_.is_valid()) {
                    return;
                }
                const auto* obj = doc_->find_object(selected_id_);
                if (obj == nullptr) {
                    return;
                }
                core::Style st = obj->style;
                st.opacity = val;
                if (history_->execute(*doc_,
                                      std::make_unique<core::ModifyStyleCommand>(selected_id_, st))) {
                    emit document_modified();
                }
            });

    // Geometry edits act on the bounding box (what the user sees on the
    // canvas), not on raw transform components: position moves by delta,
    // size scales around the box's top-left, rotation turns around its center.
    auto apply_transform = [this](const core::Transform& t) {
        if (history_->execute(*doc_,
                              std::make_unique<core::ModifyTransformCommand>(selected_id_, t))) {
            emit document_modified();
        }
    };
    auto apply_pos = [this, apply_transform]() {
        if (updating_ || doc_ == nullptr || history_ == nullptr || !selected_id_.is_valid()) {
            return;
        }
        const auto* obj = doc_->find_object(selected_id_);
        if (obj == nullptr) {
            return;
        }
        const core::Rect bb = doc_->object_bounds(selected_id_);
        const double dx = pos_x_spin_->value() - bb.x;
        const double dy = pos_y_spin_->value() - bb.y;
        if (std::abs(dx) < 1e-9 && std::abs(dy) < 1e-9) {
            return;
        }
        apply_transform(core::Transform::translation(dx, dy).multiplied(obj->transform));
    };
    auto apply_size = [this, apply_transform]() {
        if (updating_ || doc_ == nullptr || history_ == nullptr || !selected_id_.is_valid()) {
            return;
        }
        const auto* obj = doc_->find_object(selected_id_);
        if (obj == nullptr) {
            return;
        }
        const core::Rect bb = doc_->object_bounds(selected_id_);
        const double sx = bb.width >= 1.0 ? size_w_spin_->value() / bb.width : 1.0;
        const double sy = bb.height >= 1.0 ? size_h_spin_->value() / bb.height : 1.0;
        if (std::abs(sx - 1.0) < 1e-9 && std::abs(sy - 1.0) < 1e-9) {
            return;
        }
        const core::Transform scale_around =
            core::Transform::translation(bb.x, bb.y)
                .multiplied(core::Transform::scaling(sx, sy))
                .multiplied(core::Transform::translation(-bb.x, -bb.y));
        apply_transform(scale_around.multiplied(obj->transform));
    };
    auto apply_rotation = [this, apply_transform]() {
        if (updating_ || doc_ == nullptr || history_ == nullptr || !selected_id_.is_valid()) {
            return;
        }
        const auto* obj = doc_->find_object(selected_id_);
        if (obj == nullptr) {
            return;
        }
        const core::Rect bb = doc_->object_bounds(selected_id_);
        const double current =
            std::atan2(obj->transform.b, obj->transform.a) * 180.0 / std::numbers::pi;
        double delta = rot_spin_->value() - current;
        while (delta > 180.0) delta -= 360.0;
        while (delta < -180.0) delta += 360.0;
        if (std::abs(delta) < 1e-9) {
            return;
        }
        const double cx = bb.x + bb.width * 0.5;
        const double cy = bb.y + bb.height * 0.5;
        apply_transform(core::Transform::rotation_around(delta, cx, cy)
                            .multiplied(obj->transform));
    };
    connect(pos_x_spin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, apply_pos);
    connect(pos_y_spin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, apply_pos);
    connect(size_w_spin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, apply_size);
    connect(size_h_spin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, apply_size);
    connect(rot_spin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, apply_rotation);
}

void PropertiesPanel::set_document(core::Document* doc, core::CommandHistory* history) {
    doc_ = doc;
    history_ = history;
    selected_id_ = {};
    refresh();
}

void PropertiesPanel::set_selected_id(core::ObjectId id) {
    selected_id_ = id;
    refresh();
}

void PropertiesPanel::refresh() {
    updating_ = true;
    const core::SceneObject* obj =
        (doc_ != nullptr && selected_id_.is_valid()) ? doc_->find_object(selected_id_) : nullptr;
    if (obj == nullptr) {
        form_widget_->hide();
        empty_label_->show();
        updating_ = false;
        return;
    }

    empty_label_->hide();
    form_widget_->show();
    name_edit_->setText(QString::fromStdString(obj->name));

    if (const auto* c = std::get_if<core::Color>(&obj->style.fill)) {
        fill_btn_->setText(QString::fromStdString(c->to_hex()));
    } else {
        fill_btn_->setText(tr("None / Gradient"));
    }

    if (const auto* c = std::get_if<core::Color>(&obj->style.stroke)) {
        stroke_btn_->setText(QString::fromStdString(c->to_hex()));
    } else {
        stroke_btn_->setText(tr("None"));
    }

    stroke_width_spin_->setValue(obj->style.stroke_width);
    opacity_spin_->setValue(obj->style.opacity);
    const core::Rect bb = doc_->object_bounds(selected_id_);
    pos_x_spin_->setValue(bb.x);
    pos_y_spin_->setValue(bb.y);
    size_w_spin_->setValue(bb.width);
    size_h_spin_->setValue(bb.height);
    size_w_spin_->setEnabled(bb.width >= 1.0);
    size_h_spin_->setEnabled(bb.height >= 1.0);
    double angle = std::atan2(obj->transform.b, obj->transform.a) * 180.0 / std::numbers::pi;
    if (angle < 0.0) angle += 360.0;
    rot_spin_->setValue(angle);
    updating_ = false;
}

WelcomeWidget::WelcomeWidget(QWidget* parent) : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setAlignment(Qt::AlignCenter);
    layout->setSpacing(14);

    auto* title = new QLabel(tr("Ichnos"), this);
    title->setStyleSheet("font-size: 28px; font-weight: 700;");
    title->setAlignment(Qt::AlignCenter);

    auto* subtitle =
        new QLabel(tr("Vectorizar é traçar o rastro de uma imagem.\n"
                      "100% offline SVG editor & vectorizer."),
                   this);
    subtitle->setAlignment(Qt::AlignCenter);

    auto* btn_row = new QHBoxLayout();
    btn_row->setSpacing(10);

    auto* new_btn = new QPushButton(tr("New SVG Document"), this);
    new_btn->setObjectName("primaryButton");
    auto* open_btn = new QPushButton(tr("Open SVG..."), this);
    auto* trace_btn = new QPushButton(tr("Trace Image..."), this);

    btn_row->addWidget(new_btn);
    btn_row->addWidget(open_btn);
    btn_row->addWidget(trace_btn);

    auto* drop_hint = new QLabel(tr("Tip: Drag and drop any SVG, PNG, or JPG file anywhere."), this);
    drop_hint->setAlignment(Qt::AlignCenter);

    layout->addWidget(title);
    layout->addWidget(subtitle);
    layout->addLayout(btn_row);
    layout->addWidget(drop_hint);

    connect(new_btn, &QPushButton::clicked, this, &WelcomeWidget::new_document_requested);
    connect(open_btn, &QPushButton::clicked, this, &WelcomeWidget::open_file_requested);
    connect(trace_btn, &QPushButton::clicked, this, &WelcomeWidget::trace_image_requested);
}

CommandPalette::CommandPalette(const std::vector<QAction*>& actions, QWidget* parent)
    : QDialog(parent), actions_(actions) {
    setWindowTitle(tr("Command Palette"));
    resize(420, 320);

    auto* layout = new QVBoxLayout(this);
    search_ = new QLineEdit(this);
    search_->setPlaceholderText(tr("Type a command..."));
    list_ = new QListWidget(this);

    layout->addWidget(search_);
    layout->addWidget(list_);

    filter_list({});

    connect(search_, &QLineEdit::textChanged, this, &CommandPalette::filter_list);
    connect(list_, &QListWidget::itemActivated, this, [this](QListWidgetItem*) { trigger_selected(); });
    connect(search_, &QLineEdit::returnPressed, this, &CommandPalette::trigger_selected);
}

void CommandPalette::filter_list(const QString& query) {
    list_->clear();
    const QString q = query.trimmed().toLower();
    for (std::size_t i = 0; i < actions_.size(); ++i) {
        QAction* act = actions_[i];
        if (act == nullptr || act->text().isEmpty()) {
            continue;
        }
        QString label = act->text().remove('&');
        if (!act->shortcut().isEmpty()) {
            label += "  (" + act->shortcut().toString(QKeySequence::NativeText) + ")";
        }
        if (q.isEmpty() || label.toLower().contains(q)) {
            auto* item = new QListWidgetItem(label, list_);
            item->setData(Qt::UserRole, static_cast<qulonglong>(i));
        }
    }
    if (list_->count() > 0) {
        list_->setCurrentRow(0);
    }
}

void CommandPalette::trigger_selected() {
    auto* item = list_->currentItem();
    if (item != nullptr) {
        const auto idx = static_cast<std::size_t>(item->data(Qt::UserRole).toULongLong());
        if (idx < actions_.size() && actions_[idx] != nullptr) {
            actions_[idx]->trigger();
        }
    }
    accept();
}

ManageModelsDialog::ManageModelsDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle(tr("Manage Offline AI Models & Catalog"));
    resize(640, 480);

    auto* layout = new QVBoxLayout(this);
    ai::AiEngine engine;
    const auto status = engine.probe_runtime();

    runtime_label_ = new QLabel(QString::fromStdString(status.status_message), this);
    runtime_label_->setWordWrap(true);
    layout->addWidget(runtime_label_);

    auto* cat_label = new QLabel(tr("Recommended Models Catalog (for Vectorization):"), this);
    layout->addWidget(cat_label);

    catalog_list_ = new QListWidget(this);
    layout->addWidget(catalog_list_);

    catalog_detail_ = new QLabel(tr("Select a catalog model to view details and download URL."), this);
    catalog_detail_->setWordWrap(true);
    layout->addWidget(catalog_detail_);

    auto* cat_btns = new QHBoxLayout();
    auto* copy_url_btn = new QPushButton(tr("Copy Download URL"), this);
    auto* open_dir_btn = new QPushButton(tr("Open Models Folder"), this);
    cat_btns->addWidget(copy_url_btn);
    cat_btns->addWidget(open_dir_btn);
    cat_btns->addStretch();
    layout->addLayout(cat_btns);

    auto* inst_label = new QLabel(tr("Installed Local .onnx Models:"), this);
    layout->addWidget(inst_label);

    models_list_ = new QListWidget(this);
    layout->addWidget(models_list_);

    auto* btn_row = new QHBoxLayout();
    auto* import_btn = new QPushButton(tr("Import .onnx Model..."), this);
    import_btn->setObjectName("primaryButton");
    auto* close_btn = new QPushButton(tr("Close"), this);
    btn_row->addWidget(import_btn);
    btn_row->addStretch();
    btn_row->addWidget(close_btn);
    layout->addLayout(btn_row);

    connect(catalog_list_, &QListWidget::currentRowChanged, this, [this](int row) {
        const auto catalog = ai::AiEngine::recommended_models();
        if (row < 0 || static_cast<std::size_t>(row) >= catalog.size()) {
            return;
        }
        const auto& m = catalog[static_cast<std::size_t>(row)];
        catalog_detail_->setText(
            QString("%1\nSize: %2 | Est. RAM: %3 MB | License: %4\nURL: %5")
                .arg(QString::fromStdString(m.purpose))
                .arg(QString::fromStdString(m.approx_size))
                .arg(m.estimated_ram_mb)
                .arg(QString::fromStdString(m.license))
                .arg(QString::fromStdString(m.source_url)));
    });
    connect(copy_url_btn, &QPushButton::clicked, this, &ManageModelsDialog::on_copy_url);
    connect(open_dir_btn, &QPushButton::clicked, this, &ManageModelsDialog::on_open_folder);
    connect(import_btn, &QPushButton::clicked, this, &ManageModelsDialog::on_import_model);
    connect(close_btn, &QPushButton::clicked, this, &QDialog::accept);

    refresh_models();
}

void ManageModelsDialog::refresh_models() {
    const auto dir = ai::AiEngine::default_models_dir();
    const auto installed = ai::AiEngine::list_installed_models(dir);
    const auto catalog = ai::AiEngine::recommended_models();

    catalog_list_->clear();
    for (const auto& spec : catalog) {
        bool is_installed = false;
        for (const auto& inst : installed) {
            if (inst.spec.id == spec.id) {
                is_installed = true;
                break;
            }
        }
        catalog_list_->addItem(
            QString("[%1] %2 (%3, %4)")
                .arg(is_installed ? tr("Installed") : tr("Not Installed"))
                .arg(QString::fromStdString(spec.display_name))
                .arg(QString::fromStdString(spec.approx_size))
                .arg(QString::fromStdString(spec.license)));
    }
    if (catalog_list_->count() > 0) {
        catalog_list_->setCurrentRow(0);
    }

    models_list_->clear();
    if (installed.empty()) {
        models_list_->addItem(tr("No local .onnx models installed in: %1")
                                  .arg(QString::fromStdString(dir.string())));
        return;
    }
    for (const auto& m : installed) {
        const double mb = static_cast<double>(m.file_size_bytes) / (1024.0 * 1024.0);
        models_list_->addItem(QString("%1 (%2 MB) — SHA-256: %3...")
                                  .arg(QString::fromStdString(m.spec.display_name))
                                  .arg(mb, 0, 'f', 1)
                                  .arg(QString::fromStdString(m.sha256.substr(0, 12))));
    }
}

void ManageModelsDialog::on_copy_url() {
    const int row = catalog_list_->currentRow();
    const auto catalog = ai::AiEngine::recommended_models();
    if (row >= 0 && static_cast<std::size_t>(row) < catalog.size()) {
        QGuiApplication::clipboard()->setText(
            QString::fromStdString(catalog[static_cast<std::size_t>(row)].source_url));
    }
}

void ManageModelsDialog::on_open_folder() {
    const auto dir = ai::AiEngine::default_models_dir();
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromStdString(dir.string())));
}

void ManageModelsDialog::on_import_model() {
    const QString file =
        QFileDialog::getOpenFileName(this, tr("Import ONNX Model"), {}, tr("ONNX Models (*.onnx)"));
    if (file.isEmpty()) {
        return;
    }
    const std::filesystem::path src(file.toStdString());
    ai::ModelSpec spec;
    spec.id = src.stem().string();
    spec.display_name = spec.id;
    auto res = ai::AiEngine::import_model(src, ai::AiEngine::default_models_dir(), spec);
    if (!res) {
        QMessageBox::warning(this, tr("Import Failed"),
                             QString::fromStdString(res.error().message));
        return;
    }
    refresh_models();
}

}  // namespace ichnos::gui
