#include "ichnos/gui/panels.hpp"

#include <QClipboard>
#include <QColorDialog>
#include <QDesktopServices>
#include <QFileDialog>
#include <QFormLayout>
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
    tree_->setHeaderLabels({tr("State"), tr("Name"), tr("Type")});
    tree_->setAccessibleName(tr("Layers Tree"));
    tree_->setRootIsDecorated(true);
    tree_->setContextMenuPolicy(Qt::CustomContextMenu);
    tree_->setColumnWidth(0, 44);
    layout->addWidget(tree_);

    auto* hint = new QLabel(tr("Double-click to rename - right-click for visibility and lock."), this);
    hint->setWordWrap(true);
    hint->setStyleSheet("color:#6B7280;font-size:11px;");
    layout->addWidget(hint);

    connect(tree_, &QTreeWidget::currentItemChanged, this,
            [this](QTreeWidgetItem* current, QTreeWidgetItem*) {
                if (updating_ || current == nullptr) {
                    return;
                }
                const auto raw_id = current->data(1, Qt::UserRole).toULongLong();
                emit object_selected(core::ObjectId{raw_id});
            });

    connect(tree_, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item, int column) {
        if (updating_ || item == nullptr || doc_ == nullptr || history_ == nullptr) {
            return;
        }
        if (column != 0) {
            return;
        }
        const core::ObjectId id{item->data(1, Qt::UserRole).toULongLong()};
        const auto* obj = doc_->find_object(id);
        if (obj == nullptr) {
            return;
        }
        const bool wants_visible = (item->checkState(0) == Qt::Checked);
        const bool wants_locked = item->data(0, Qt::UserRole + 1).toBool();
        if (wants_visible == obj->visible && wants_locked == obj->locked) {
            return;
        }
        auto cmd = std::make_unique<core::SetFlagsCommand>(id, wants_visible, wants_locked);
        if (history_->execute(*doc_, std::move(cmd))) {
            emit document_modified();
        } else {
            refresh();
        }
    });

    connect(tree_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item, int column) {
        if (item == nullptr || column != 1) {
            return;
        }
        const core::ObjectId id{item->data(1, Qt::UserRole).toULongLong()};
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
    item->setText(1, label);
    item->setText(2, kind_label(obj->kind()));
    item->setData(1, Qt::UserRole, static_cast<qulonglong>(obj->id.value));
    item->setData(0, Qt::UserRole + 1, obj->locked);
    item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
    item->setCheckState(0, obj->visible ? Qt::Checked : Qt::Unchecked);
    if (obj->locked) {
        item->setText(0, QString::fromUtf8("\u25CF"));  // locked marker dot
        item->setForeground(0, QBrush(QColor("#FBBF24")));
    }
    if (parent_item != nullptr) {
        parent_item->addChild(item);
    } else {
        tree_->addTopLevelItem(item);
    }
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
    const core::ObjectId id{item->data(1, Qt::UserRole).toULongLong()};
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
    QList<QTreeWidgetItem*> items = tree_->findItems("*", Qt::MatchWildcard | Qt::MatchRecursive, 1);
    for (auto* item : items) {
        if (item->data(1, Qt::UserRole).toULongLong() == id.value) {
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
