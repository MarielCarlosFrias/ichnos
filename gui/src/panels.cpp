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
#include <QScrollArea>
#include <QMessageBox>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <numbers>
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
// Form label with a small leading glyph, so each row scans by icon + word.
[[nodiscard]] QWidget* make_field_label(ToolIcon icon, const QString& text, QWidget* parent,
                                        const DesignTokens& tokens) {
    auto* w = new QWidget(parent);
    auto* lay = new QHBoxLayout(w);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(5);
    auto* ic = new QLabel(w);
    // Remember the glyph so a theme switch can recolour it without rebuilding.
    ic->setProperty("fieldIcon", static_cast<int>(icon));
    ic->setPixmap(make_tool_icon(icon, tokens.text_muted, 16).pixmap(16, 16));
    lay->addWidget(ic);
    lay->addWidget(new QLabel(text, w));
    lay->addStretch();
    return w;
}

void paint_swatch(QPushButton* btn, const QString& background_css, const QColor& bg_for_text,
                  const DesignTokens& tokens) {
    // A transparent swatch shows the panel behind it, so its label must use the
    // theme text colour; a painted swatch gets white/near-black, whichever reads.
    const bool transparent = background_css == QStringLiteral("transparent");
    const QColor fg = transparent ? tokens.text_primary : contrast_ink(bg_for_text);
    btn->setStyleSheet(QStringLiteral("QPushButton { background: %1; color: %2; border-radius: 6px; "
                                      "padding: 4px 8px; }")
                           .arg(background_css, fg.name()));
}

[[nodiscard]] QIcon layer_thumbnail(const core::SceneObject& obj, const DesignTokens& tokens) {
    QPixmap pm(48, 48);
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
                                : tokens.text_muted;
    const QPen pen(stroke_c.alpha() > 0 ? stroke_c : tokens.text_muted, 2.0);
    p.setPen(pen);
    p.setBrush(tokens.bg_elevated);
    p.drawRoundedRect(QRectF(3.0, 3.0, 42.0, 42.0), 5.0, 5.0);
    if (fill_c.alpha() > 0) {
        p.setBrush(fill_c);
    }
    if (const auto* r = std::get_if<core::RectGeometry>(&obj.geometry)) {
        const double w = std::max(1.0, r->width);
        const double h = std::max(1.0, r->height);
        const double scale = 24.0 / std::max(w, h);
        p.drawRoundedRect(QRectF(24.0 - w * scale * 0.5, 24.0 - h * scale * 0.5, w * scale, h * scale),
                          3.0, 3.0);
    } else if (const auto* e = std::get_if<core::EllipseGeometry>(&obj.geometry)) {
        const double w = std::max(1.0, e->rx * 2.0);
        const double h = std::max(1.0, e->ry * 2.0);
        const double scale = 24.0 / std::max(w, h);
        p.drawEllipse(QRectF(24.0 - w * scale * 0.5, 24.0 - h * scale * 0.5, w * scale, h * scale));
    } else if (const auto* path = std::get_if<core::PathData>(&obj.geometry)) {
        const core::Rect bb = path->bounding_box();
        const double bw = std::max(1.0, bb.width);
        const double bh = std::max(1.0, bb.height);
        const double scale = 24.0 / std::max(bw, bh);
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

[[nodiscard]] QIcon eye_icon(bool visible, const DesignTokens& tokens) {
    QPixmap pm(48, 48);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    // Visible eyes read as active chrome; hidden ones dim and take a red slash.
    const QColor c = visible ? tokens.text_secondary : tokens.text_muted;
    p.setPen(QPen(c, 5.0));
    p.drawEllipse(QPointF(24.0, 24.0), 19.0, 13.0);
    p.setBrush(c);
    p.drawEllipse(QPointF(24.0, 24.0), 7.0, 7.0);
    if (!visible) {
        p.setPen(QPen(tokens.danger, 5.0));
        p.drawLine(QPointF(8.0, 40.0), QPointF(40.0, 8.0));
    }
    p.end();
    return QIcon(pm);
}

[[nodiscard]] QIcon lock_icon(bool locked, const DesignTokens& tokens) {
    QPixmap pm(48, 48);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QColor c = locked ? tokens.warning : tokens.text_muted;
    p.setPen(QPen(c, 6.0));
    p.drawArc(QRectF(13.0, 5.0, 22.0, 22.0), 0 * 16, 180 * 16);
    QColor unlocked_fill = tokens.text_muted;
    unlocked_fill.setAlpha(150);
    p.setBrush(locked ? c : unlocked_fill);
    p.drawRoundedRect(QRectF(9.0, 19.0, 30.0, 22.0), 4.0, 4.0);
    p.end();
    return QIcon(pm);
}

LayersPanel::LayersPanel(QWidget* parent) : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(6);

    desc_label_ = new QLabel(tr("Every object in the document, topmost first (drawn last = on top). "
                                "Click to select, double-click a name to rename, eye toggles "
                                "visibility, lock prevents canvas selection, right-click for more."),
                             this);
    desc_label_->setWordWrap(true);
    desc_label_->setStyleSheet(muted_label_qss(tokens_));
    layout->addWidget(desc_label_);

    tree_ = new QTreeWidget(this);
    tree_->setHeaderHidden(true);
    tree_->setAccessibleName(tr("Layers Tree"));
    tree_->setRootIsDecorated(true);
    tree_->setUniformRowHeights(true);
    tree_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    tree_->setIndentation(14);
    tree_->setContextMenuPolicy(Qt::CustomContextMenu);
    tree_->setToolTip(tr("Document tree, topmost layer first. Click a row to select it on the canvas; "
                        "eye toggles visibility, lock prevents canvas selection."));
    layout->addWidget(tree_);

    hint_label_ = new QLabel(
        tr("Double-click a name to rename · right-click a row for more actions."), this);
    hint_label_->setWordWrap(true);
    hint_label_->setStyleSheet(muted_label_qss(tokens_));
    layout->addWidget(hint_label_);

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

void LayersPanel::set_tokens(const DesignTokens& tokens) {
    tokens_ = tokens;
    if (desc_label_ != nullptr) {
        desc_label_->setStyleSheet(muted_label_qss(tokens_));
    }
    if (hint_label_ != nullptr) {
        hint_label_->setStyleSheet(muted_label_qss(tokens_));
    }
    refresh();  // rows are rebuilt, so their icons and colours pick up the tokens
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
    item->setToolTip(0, tr("%1 — %2").arg(label, kind_label(obj->kind())));
    item->setData(0, Qt::UserRole, static_cast<qulonglong>(obj->id.value));
    item->setSizeHint(0, QSize(0, 32));
    if (parent_item != nullptr) {
        parent_item->addChild(item);
    } else {
        tree_->addTopLevelItem(item);
    }

    // One cell widget holds thumbnail, name and the eye/lock toggles, so the
    // buttons always stay inside the row at any panel width.
    auto* row = new QWidget(tree_);
    auto* lay = new QHBoxLayout(row);
    lay->setContentsMargins(4, 2, 4, 2);
    lay->setSpacing(6);
    auto* thumb = new QLabel(row);
    thumb->setPixmap(obj->is_group()
                         ? make_tool_icon(ToolIcon::Layers, tokens_.text_muted, 18).pixmap(20, 20)
                         : layer_thumbnail(*obj, tokens_).pixmap(20, 20));
    lay->addWidget(thumb);
    auto* name_label = new QLabel(label, row);
    name_label->setMinimumWidth(0);
    name_label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    if (obj->is_group()) {
        QFont font = name_label->font();
        font.setBold(true);
        name_label->setFont(font);
    }
    if (!obj->visible) {
        name_label->setStyleSheet(QStringLiteral("color:%1;").arg(tokens_.text_muted.name()));
    }
    lay->addWidget(name_label, 1);

    auto* eye_btn = new QPushButton(eye_icon(obj->visible, tokens_), QString(), row);
    eye_btn->setFlat(true);
    eye_btn->setFixedSize(26, 26);
    eye_btn->setIconSize(QSize(20, 20));
    eye_btn->setToolTip(obj->visible ? tr("Hide this object") : tr("Show this object"));
    eye_btn->setStyleSheet(flat_icon_button_qss(tokens_));
    connect(eye_btn, &QPushButton::clicked, this, [this, id]() {
        const auto* o = doc_ != nullptr ? doc_->find_object(id) : nullptr;
        if (o == nullptr || history_ == nullptr) {
            return;
        }
        if (history_->execute(*doc_, std::make_unique<core::SetFlagsCommand>(id, !o->visible, o->locked))) {
            emit document_modified();
        }
    });
    lay->addWidget(eye_btn);

    auto* lock_btn = new QPushButton(lock_icon(obj->locked, tokens_), QString(), row);
    lock_btn->setFlat(true);
    lock_btn->setFixedSize(26, 26);
    lock_btn->setIconSize(QSize(20, 20));
    lock_btn->setToolTip(obj->locked ? tr("Unlock (allow selecting on the canvas)")
                                     : tr("Lock (prevent selecting on the canvas)"));
    lock_btn->setStyleSheet(flat_icon_button_qss(tokens_));
    connect(lock_btn, &QPushButton::clicked, this, [this, id]() {
        const auto* o = doc_ != nullptr ? doc_->find_object(id) : nullptr;
        if (o == nullptr || history_ == nullptr) {
            return;
        }
        if (history_->execute(*doc_, std::make_unique<core::SetFlagsCommand>(id, o->visible, !o->locked))) {
            emit document_modified();
        }
    });
    lay->addWidget(lock_btn);
    tree_->setItemWidget(item, 0, row);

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
    QTreeWidgetItemIterator it(tree_);
    while (*it != nullptr) {
        if ((*it)->data(0, Qt::UserRole).toULongLong() == id.value) {
            tree_->setCurrentItem(*it);
            break;
        }
        ++it;
    }
    updating_ = false;
}

PropertiesPanel::PropertiesPanel(QWidget* parent) : QWidget(parent) {
    auto* root_layout = new QVBoxLayout(this);
    root_layout->setContentsMargins(10, 10, 10, 10);

    // The form's minimum width (quick-action buttons, spin suffixes) can
    // exceed a narrow dock, which used to clip controls at the right edge.
    // A vertical-only scroll area guarantees nothing is ever cut off.
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFrameShape(QFrame::NoFrame);
    root_layout->addWidget(scroll);
    auto* inner = new QWidget(scroll);
    scroll->setWidget(inner);
    auto* inner_layout = new QVBoxLayout(inner);
    inner_layout->setContentsMargins(2, 2, 10, 2);

    empty_label_ = new QLabel(tr("Nothing selected.\nClick an object on the canvas (Select tool, V) "
                                 "or in the Layers tab to edit its properties here."),
                              this);
    empty_label_->setWordWrap(true);
    empty_label_->setAlignment(Qt::AlignCenter);
    inner_layout->addWidget(empty_label_);

    props_desc_ =
        new QLabel(tr("Appearance and geometry of the selected object. Position, Size and Rotation "
                      "describe its bounding box on the canvas — you can also drag the selection "
                      "handles (and the rotation circle) directly on the canvas."),
                   this);
    props_desc_->setWordWrap(true);
    props_desc_->setStyleSheet(muted_label_qss(tokens_));
    inner_layout->addWidget(props_desc_);

    form_widget_ = new QWidget(this);
    auto* form = new QFormLayout(form_widget_);
    form->setContentsMargins(0, 0, 0, 0);
    form->setSpacing(8);
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    form->setHorizontalSpacing(6);

    const auto section = [&form, this](const char* title) {
        auto* label = new QLabel(tr(title), form_widget_);
        label->setStyleSheet("font-weight:700;");
        form->addRow(label);
    };
    section("Appearance");

    auto* name_row = new QHBoxLayout();
    name_edit_ = new QLineEdit(form_widget_);
    name_edit_->setAccessibleName(tr("Object Name"));
    name_edit_->setToolTip(tr("Layer name, as shown in the Layers tab."));
    eye_btn_ = new QPushButton(form_widget_);
    eye_btn_->setFlat(true);
    eye_btn_->setFixedSize(26, 26);
    eye_btn_->setIconSize(QSize(20, 20));
    eye_btn_->setStyleSheet(flat_icon_button_qss(tokens_));
    lock_btn_ = new QPushButton(form_widget_);
    lock_btn_->setFlat(true);
    lock_btn_->setFixedSize(26, 26);
    lock_btn_->setIconSize(QSize(20, 20));
    lock_btn_->setStyleSheet(flat_icon_button_qss(tokens_));
    name_row->addWidget(name_edit_);
    name_row->addWidget(eye_btn_);
    name_row->addWidget(lock_btn_);
    form->addRow(make_field_label(ToolIcon::Tag, tr("Name:"), form_widget_, tokens_), name_row);

    fill_type_combo_ = new QComboBox(form_widget_);
    fill_type_combo_->addItem(tr("Solid"));
    fill_type_combo_->addItem(tr("None"));
    fill_type_combo_->addItem(tr("Linear gradient"));
    fill_type_combo_->addItem(tr("Radial gradient"));
    fill_type_combo_->setToolTip(tr("Fill paint type: solid color, no fill, or a gradient "
                                    "(object bounding-box coordinates)."));
    fill_btn_ = new QPushButton(tr("Choose..."), form_widget_);
    fill_btn_->setAccessibleName(tr("Fill Color"));
    fill_btn_->setToolTip(tr("Pick the solid fill color (alpha included). For gradients, edit the "
                             "start/end colors below."));
    auto* fill_row = new QHBoxLayout();
    fill_row->addWidget(fill_type_combo_);
    fill_row->addWidget(fill_btn_);
    form->addRow(make_field_label(ToolIcon::Bucket, tr("Fill:"), form_widget_, tokens_), fill_row);

    grad_row_ = new QWidget(form_widget_);
    auto* grad_lay = new QHBoxLayout(grad_row_);
    grad_lay->setContentsMargins(0, 0, 0, 0);
    grad_start_btn_ = new QPushButton(tr("Start"), grad_row_);
    grad_start_btn_->setToolTip(tr("Gradient start color (stop at 0%)."));
    grad_end_btn_ = new QPushButton(tr("End"), grad_row_);
    grad_end_btn_->setToolTip(tr("Gradient end color (stop at 100%)."));
    grad_angle_spin_ = new QDoubleSpinBox(grad_row_);
    grad_angle_spin_->setRange(0.0, 360.0);
    grad_angle_spin_->setSingleStep(5.0);
    grad_angle_spin_->setSuffix(QStringLiteral(" \u00B0"));
    grad_angle_spin_->setToolTip(tr("Linear gradient direction in degrees (0 = left to right)."));
    grad_lay->addWidget(grad_start_btn_);
    grad_lay->addWidget(grad_end_btn_);
    grad_lay->addWidget(grad_angle_spin_);
    grad_row_index_ = form->rowCount();
    form->addRow(tr("Gradient:"), grad_row_);

    auto* stroke_row = new QHBoxLayout();
    stroke_btn_ = new QPushButton(tr("Choose..."), form_widget_);
    stroke_btn_->setToolTip(tr("Outline (stroke) color. Click to pick a color (alpha included)."));
    no_stroke_btn_ = new QPushButton(tr("None"), form_widget_);
    no_stroke_btn_->setToolTip(tr("Remove the outline stroke entirely."));
    stroke_row->addWidget(stroke_btn_);
    stroke_row->addWidget(no_stroke_btn_);
    form->addRow(make_field_label(ToolIcon::StrokePen, tr("Stroke:"), form_widget_, tokens_), stroke_row);

    stroke_width_spin_ = new QDoubleSpinBox(form_widget_);
    stroke_width_spin_->setRange(0.0, 100.0);
    stroke_width_spin_->setSingleStep(0.5);
    stroke_width_spin_->setSuffix(tr(" px"));
    stroke_width_spin_->setToolTip(tr("Outline thickness in document units (px)."));
    form->addRow(make_field_label(ToolIcon::Ruler, tr("Stroke Width:"), form_widget_, tokens_), stroke_width_spin_);

    linecap_combo_ = new QComboBox(form_widget_);
    linecap_combo_->addItem(tr("Butt"));
    linecap_combo_->addItem(tr("Round"));
    linecap_combo_->addItem(tr("Square"));
    linecap_combo_->setToolTip(tr("How open stroke ends are capped."));
    form->addRow(make_field_label(ToolIcon::StrokePen, tr("Line Cap:"), form_widget_, tokens_), linecap_combo_);

    linejoin_combo_ = new QComboBox(form_widget_);
    linejoin_combo_->addItem(tr("Miter"));
    linejoin_combo_->addItem(tr("Round"));
    linejoin_combo_->addItem(tr("Bevel"));
    linejoin_combo_->setToolTip(tr("How stroke corners are joined."));
    form->addRow(make_field_label(ToolIcon::Expand, tr("Line Join:"), form_widget_, tokens_), linejoin_combo_);

    opacity_spin_ = new QDoubleSpinBox(form_widget_);
    opacity_spin_->setRange(0.0, 1.0);
    opacity_spin_->setSingleStep(0.05);
    opacity_spin_->setToolTip(tr("Whole-object opacity: 0 = fully transparent, 1 = fully opaque."));
    opacity_slider_ = new QSlider(Qt::Horizontal, form_widget_);
    opacity_slider_->setRange(0, 100);
    opacity_slider_->setToolTip(tr("Whole-object opacity (drag, or type the exact value)."));
    auto* opacity_row = new QHBoxLayout();
    opacity_row->addWidget(opacity_slider_);
    opacity_row->addWidget(opacity_spin_);
    form->addRow(make_field_label(ToolIcon::Droplet, tr("Opacity:"), form_widget_, tokens_), opacity_row);

    fill_opacity_spin_ = new QDoubleSpinBox(form_widget_);
    fill_opacity_spin_->setRange(0.0, 1.0);
    fill_opacity_spin_->setSingleStep(0.05);
    fill_opacity_spin_->setToolTip(tr("Opacity of the fill only, independent of the stroke."));
    form->addRow(make_field_label(ToolIcon::Droplet, tr("Fill Opacity:"), form_widget_, tokens_), fill_opacity_spin_);

    stroke_opacity_spin_ = new QDoubleSpinBox(form_widget_);
    stroke_opacity_spin_->setRange(0.0, 1.0);
    stroke_opacity_spin_->setSingleStep(0.05);
    stroke_opacity_spin_->setToolTip(tr("Opacity of the stroke only, independent of the fill."));
    form->addRow(make_field_label(ToolIcon::Droplet, tr("Stroke Opacity:"), form_widget_, tokens_), stroke_opacity_spin_);

    section("Geometry (bounding box)");

    pos_x_spin_ = new QDoubleSpinBox(form_widget_);
    pos_x_spin_->setRange(-10000.0, 10000.0);
    pos_x_spin_->setSuffix(tr(" px"));
    pos_x_spin_->setToolTip(tr("Left edge of the object's bounding box, in document units."));
    form->addRow(make_field_label(ToolIcon::Crosshair, tr("Position X:"), form_widget_, tokens_), pos_x_spin_);

    pos_y_spin_ = new QDoubleSpinBox(form_widget_);
    pos_y_spin_->setRange(-10000.0, 10000.0);
    pos_y_spin_->setSuffix(tr(" px"));
    pos_y_spin_->setToolTip(tr("Top edge of the object's bounding box, in document units."));
    form->addRow(make_field_label(ToolIcon::Crosshair, tr("Position Y:"), form_widget_, tokens_), pos_y_spin_);

    size_w_spin_ = new QDoubleSpinBox(form_widget_);
    size_w_spin_->setRange(0.0, 100000.0);
    size_w_spin_->setSuffix(tr(" px"));
    size_w_spin_->setToolTip(tr("Bounding-box width. Zero-width objects (vertical lines) cannot be "
                                 "scaled on this axis — drag them sideways instead."));
    size_h_spin_ = new QDoubleSpinBox(form_widget_);
    size_h_spin_->setRange(0.0, 100000.0);
    size_h_spin_->setSuffix(tr(" px"));
    size_h_spin_->setToolTip(tr("Bounding-box height. Zero-height objects (horizontal lines) cannot be "
                                 "scaled on this axis — drag them vertically instead."));
    aspect_btn_ = new QPushButton(tr("Link"), form_widget_);
    aspect_btn_->setCheckable(true);
    aspect_btn_->setFixedWidth(48);
    aspect_btn_->setToolTip(tr("Keep the width/height ratio when resizing (chain-link)."));
    auto* sizew_row = new QHBoxLayout();
    sizew_row->addWidget(size_w_spin_);
    sizew_row->addWidget(aspect_btn_);
    form->addRow(make_field_label(ToolIcon::Expand, tr("Size W:"), form_widget_, tokens_), sizew_row);
    form->addRow(make_field_label(ToolIcon::Expand, tr("Size H:"), form_widget_, tokens_), size_h_spin_);

    rot_spin_ = new QDoubleSpinBox(form_widget_);
    rot_spin_->setRange(0.0, 360.0);
    rot_spin_->setSingleStep(5.0);
    rot_spin_->setSuffix(QStringLiteral(" \u00B0"));
    rot_spin_->setToolTip(tr("Rotation around the object's center, in degrees (clockwise). "
                             "Or drag the circle handle above the selection on the canvas (Shift = 15° steps)."));
    rot_slider_ = new QSlider(Qt::Horizontal, form_widget_);
    rot_slider_->setRange(0, 359);
    rot_slider_->setToolTip(tr("Rotation in degrees (drag, or type the exact value)."));
    auto* rot_row = new QHBoxLayout();
    rot_row->addWidget(rot_slider_);
    rot_row->addWidget(rot_spin_);
    form->addRow(make_field_label(ToolIcon::RotateArrow, tr("Rotation:"), form_widget_, tokens_), rot_row);

    section("Quick actions");
    auto* actions_row = new QHBoxLayout();
    auto* dup_btn = new QPushButton(tr("Duplicate"), form_widget_);
    dup_btn->setToolTip(tr("Duplicate this object, offset by 16 px."));
    auto* del_btn = new QPushButton(tr("Delete"), form_widget_);
    del_btn->setToolTip(tr("Delete this object (undoable)."));
    auto* front_btn = new QPushButton(tr("To Front"), form_widget_);
    front_btn->setToolTip(tr("Draw this object above all others."));
    auto* back_btn = new QPushButton(tr("To Back"), form_widget_);
    back_btn->setToolTip(tr("Draw this object below all others."));
    auto* center_btn = new QPushButton(tr("Center"), form_widget_);
    center_btn->setToolTip(tr("Center this object on the artboard."));
    actions_row->addWidget(dup_btn);
    actions_row->addWidget(del_btn);
    actions_row->addWidget(front_btn);
    form->addRow(actions_row);
    auto* actions_row2 = new QHBoxLayout();
    actions_row2->addWidget(back_btn);
    actions_row2->addWidget(center_btn);
    actions_row2->addStretch();
    form->addRow(actions_row2);
    quick_dup_btn_ = dup_btn;
    quick_del_btn_ = del_btn;
    quick_front_btn_ = front_btn;
    quick_back_btn_ = back_btn;
    quick_center_btn_ = center_btn;

    for (QDoubleSpinBox* spin : form_widget_->findChildren<QDoubleSpinBox*>()) {
        spin->setMinimumWidth(0);
        spin->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    for (QComboBox* combo : form_widget_->findChildren<QComboBox*>()) {
        combo->setMinimumWidth(0);
        combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    name_edit_->setMinimumWidth(40);
    for (QPushButton* btn : form_widget_->findChildren<QPushButton*>()) {
        btn->setMinimumWidth(0);
    }
    for (QSlider* slider : form_widget_->findChildren<QSlider*>()) {
        slider->setMinimumWidth(0);
    }

    inner_layout->addWidget(form_widget_);
    inner_layout->addStretch();
    form_widget_->hide();

    connect(name_edit_, &QLineEdit::editingFinished, this, [this]() {
        if (updating_ || doc_ == nullptr || history_ == nullptr || !selected_id_.is_valid()) {
            return;
        }
        const auto* obj = doc_->find_object(selected_id_);
        if (obj == nullptr) {
            return;
        }
        const std::string new_name = name_edit_->text().toStdString();
        if (new_name == obj->name) {
            return;  // no change: do not push a no-op undo entry
        }
        auto cmd = std::make_unique<core::RenameObjectCommand>(selected_id_, new_name);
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

    auto register_gradient = [this](bool radial) {
        const QString id = QStringLiteral("panel-gradient");
        const std::vector<core::GradientStop> stops{
            {0.0, grad_start_color_, 1.0},
            {1.0, grad_end_color_, 1.0}};
        if (radial) {
            doc_->set_gradient(core::RadialGradient{id.toStdString(), 0.5, 0.5, 0.5, 0.5, 0.5, false, stops});
        } else {
            const double a = grad_angle_spin_->value() * std::numbers::pi / 180.0;
            const double dx = std::cos(a) * 0.5;
            const double dy = std::sin(a) * 0.5;
            doc_->set_gradient(core::LinearGradient{id.toStdString(), 0.5 - dx, 0.5 - dy, 0.5 + dx,
                                                    0.5 + dy, false, stops});
        }
        return id;
    };
    auto apply_paint = [this](const core::Paint& fill) {
        const auto* obj = doc_->find_object(selected_id_);
        if (obj == nullptr) {
            return;
        }
        core::Style st = obj->style;
        st.fill = fill;
        if (history_->execute(*doc_, std::make_unique<core::ModifyStyleCommand>(selected_id_, st))) {
            emit document_modified();
            refresh();
        }
    };
    connect(fill_type_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this, apply_paint, register_gradient](int idx) {
                if (updating_ || doc_ == nullptr || history_ == nullptr || !selected_id_.is_valid()) {
                    return;
                }
                if (idx == 0) {
                    apply_paint(grad_start_color_);
                } else if (idx == 1) {
                    apply_paint(core::NoPaint{});
                } else {
                    const QString id = register_gradient(idx == 3);
                    apply_paint(core::GradientRef{id.toStdString()});
                }
            });
    auto pick_grad_color = [this, register_gradient](bool start_stop) {
        if (doc_ == nullptr || history_ == nullptr || !selected_id_.is_valid()) {
            return;
        }
        const core::Color& cur = start_stop ? grad_start_color_ : grad_end_color_;
        const QColor chosen = QColorDialog::getColor(QColor(cur.r, cur.g, cur.b, cur.a), this,
                                                     start_stop ? tr("Gradient Start Color")
                                                                : tr("Gradient End Color"),
                                                     QColorDialog::ShowAlphaChannel);
        if (!chosen.isValid()) {
            return;
        }
        const core::Color col{static_cast<std::uint8_t>(chosen.red()),
                              static_cast<std::uint8_t>(chosen.green()),
                              static_cast<std::uint8_t>(chosen.blue()),
                              static_cast<std::uint8_t>(chosen.alpha())};
        if (start_stop) {
            grad_start_color_ = col;
        } else {
            grad_end_color_ = col;
        }
        const bool radial = fill_type_combo_->currentIndex() == 3;
        const QString id = register_gradient(radial);
        if (const auto* obj = doc_->find_object(selected_id_)) {
            core::Style st = obj->style;
            st.fill = core::GradientRef{id.toStdString()};
            if (history_->execute(*doc_, std::make_unique<core::ModifyStyleCommand>(selected_id_, st))) {
                emit document_modified();
                refresh();
            }
        }
    };
    connect(grad_start_btn_, &QPushButton::clicked, this, [pick_grad_color]() { pick_grad_color(true); });
    connect(grad_end_btn_, &QPushButton::clicked, this, [pick_grad_color]() { pick_grad_color(false); });
    connect(grad_angle_spin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this, register_gradient](double) {
                if (updating_ || doc_ == nullptr || history_ == nullptr || !selected_id_.is_valid() ||
                    fill_type_combo_->currentIndex() != 2) {
                    return;
                }
                const QString id = register_gradient(false);
                if (const auto* obj = doc_->find_object(selected_id_)) {
                    core::Style st = obj->style;
                    st.fill = core::GradientRef{id.toStdString()};
                    if (history_->execute_coalesced(
                            *doc_, std::make_unique<core::ModifyStyleCommand>(selected_id_, st),
                            "grad_angle")) {
                        emit document_modified();
                        refresh();
                    }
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
                if (history_->execute_coalesced(
                        *doc_, std::make_unique<core::ModifyStyleCommand>(selected_id_, st),
                        "stroke_width")) {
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
                if (history_->execute_coalesced(
                        *doc_, std::make_unique<core::ModifyStyleCommand>(selected_id_, st),
                        "opacity")) {
                    emit document_modified();
                }
            });

    connect(linecap_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int idx) {
                if (updating_ || doc_ == nullptr || history_ == nullptr || !selected_id_.is_valid()) {
                    return;
                }
                const auto* obj = doc_->find_object(selected_id_);
                if (obj == nullptr) return;
                core::Style st = obj->style;
                st.stroke_linecap = static_cast<core::LineCap>(idx);
                if (history_->execute(*doc_, std::make_unique<core::ModifyStyleCommand>(selected_id_, st))) {
                    emit document_modified();
                }
            });
    connect(linejoin_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int idx) {
                if (updating_ || doc_ == nullptr || history_ == nullptr || !selected_id_.is_valid()) {
                    return;
                }
                const auto* obj = doc_->find_object(selected_id_);
                if (obj == nullptr) return;
                core::Style st = obj->style;
                st.stroke_linejoin = static_cast<core::LineJoin>(idx);
                if (history_->execute(*doc_, std::make_unique<core::ModifyStyleCommand>(selected_id_, st))) {
                    emit document_modified();
                }
            });
    connect(opacity_slider_, &QSlider::valueChanged, this, [this](int v) {
        if (!updating_) {
            opacity_spin_->setValue(static_cast<double>(v) / 100.0);
        }
    });
    connect(fill_opacity_spin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this](double val) {
                if (updating_ || doc_ == nullptr || history_ == nullptr || !selected_id_.is_valid()) {
                    return;
                }
                const auto* obj = doc_->find_object(selected_id_);
                if (obj == nullptr) return;
                core::Style st = obj->style;
                st.fill_opacity = val;
                if (history_->execute_coalesced(
                        *doc_, std::make_unique<core::ModifyStyleCommand>(selected_id_, st),
                        "fill_opacity")) {
                    emit document_modified();
                }
            });
    connect(stroke_opacity_spin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this](double val) {
                if (updating_ || doc_ == nullptr || history_ == nullptr || !selected_id_.is_valid()) {
                    return;
                }
                const auto* obj = doc_->find_object(selected_id_);
                if (obj == nullptr) return;
                core::Style st = obj->style;
                st.stroke_opacity = val;
                if (history_->execute_coalesced(
                        *doc_, std::make_unique<core::ModifyStyleCommand>(selected_id_, st),
                        "stroke_opacity")) {
                    emit document_modified();
                }
            });
    connect(aspect_btn_, &QPushButton::toggled, this, [this](bool on) { aspect_linked_ = on; });
    connect(rot_slider_, &QSlider::valueChanged, this, [this](int v) {
        if (!updating_) {
            rot_spin_->setValue(static_cast<double>(v));
        }
    });
    connect(eye_btn_, &QPushButton::clicked, this, [this]() {
        if (doc_ == nullptr || history_ == nullptr || !selected_id_.is_valid()) return;
        const auto* obj = doc_->find_object(selected_id_);
        if (obj == nullptr) return;
        if (history_->execute(*doc_, std::make_unique<core::SetFlagsCommand>(
                                        selected_id_, !obj->visible, obj->locked))) {
            emit document_modified();
            refresh();
        }
    });
    connect(lock_btn_, &QPushButton::clicked, this, [this]() {
        if (doc_ == nullptr || history_ == nullptr || !selected_id_.is_valid()) return;
        const auto* obj = doc_->find_object(selected_id_);
        if (obj == nullptr) return;
        if (history_->execute(*doc_, std::make_unique<core::SetFlagsCommand>(
                                         selected_id_, obj->visible, !obj->locked))) {
            emit document_modified();
            refresh();
        }
    });
    connect(quick_dup_btn_, &QPushButton::clicked, this, [this]() {
        if (doc_ == nullptr || history_ == nullptr || !selected_id_.is_valid()) return;
        const auto* obj = doc_->find_object(selected_id_);
        if (obj == nullptr) return;
        core::SceneObject copy = *obj;
        copy.id = {};
        copy.name += "_copy";
        copy.transform = core::Transform::translation(16.0, 16.0).multiplied(copy.transform);
        if (history_->execute(*doc_, std::make_unique<core::AddObjectCommand>(std::move(copy)))) {
            emit document_modified();
            refresh();
        }
    });
    connect(quick_del_btn_, &QPushButton::clicked, this, [this]() {
        if (doc_ == nullptr || history_ == nullptr || !selected_id_.is_valid()) return;
        if (history_->execute(*doc_, std::make_unique<core::DeleteObjectCommand>(selected_id_))) {
            emit document_modified();
            refresh();
        }
    });
    connect(quick_front_btn_, &QPushButton::clicked, this, [this]() {
        if (doc_ == nullptr || !selected_id_.is_valid()) return;
        if (doc_->reorder_object(selected_id_, true).has_value()) {
            emit document_modified();
            refresh();
        }
    });
    connect(quick_back_btn_, &QPushButton::clicked, this, [this]() {
        if (doc_ == nullptr || !selected_id_.is_valid()) return;
        if (doc_->reorder_object(selected_id_, false).has_value()) {
            emit document_modified();
            refresh();
        }
    });
    connect(quick_center_btn_, &QPushButton::clicked, this, [this]() {
        if (doc_ == nullptr || history_ == nullptr || !selected_id_.is_valid()) return;
        const auto* obj = doc_->find_object(selected_id_);
        if (obj == nullptr) return;
        const core::Rect bb = doc_->object_bounds(selected_id_);
        const double dx = doc_->width() * 0.5 - (bb.x + bb.width * 0.5);
        const double dy = doc_->height() * 0.5 - (bb.y + bb.height * 0.5);
        const core::Transform t =
            core::Transform::translation(dx, dy).multiplied(obj->transform);
        if (history_->execute(*doc_, std::make_unique<core::ModifyTransformCommand>(selected_id_, t))) {
            emit document_modified();
            refresh();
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
    auto apply_pos = [this]() {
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
        // The spinbox holds the absolute target, so the composed delta lands on
        // the same transform regardless of how many ticks it took: coalesce the
        // whole drag into one undoable step.
        const core::Transform t = core::Transform::translation(dx, dy).multiplied(obj->transform);
        if (history_->execute_coalesced(*doc_,
                                        std::make_unique<core::ModifyTransformCommand>(selected_id_, t),
                                        "pos")) {
            emit document_modified();
        }
    };
    connect(pos_x_spin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, apply_pos);
    connect(pos_y_spin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, apply_pos);
    auto apply_size_axis = [this, apply_transform](bool width_axis) {
        if (updating_ || doc_ == nullptr || history_ == nullptr || !selected_id_.is_valid()) {
            return;
        }
        const auto* obj = doc_->find_object(selected_id_);
        if (obj == nullptr) {
            return;
        }
        const core::Rect bb = doc_->object_bounds(selected_id_);
        double sx = 1.0;
        double sy = 1.0;
        if (width_axis && bb.width >= 1.0) {
            sx = size_w_spin_->value() / bb.width;
            if (aspect_linked_) {
                sy = sx;
            }
        } else if (!width_axis && bb.height >= 1.0) {
            sy = size_h_spin_->value() / bb.height;
            if (aspect_linked_) {
                sx = sy;
            }
        } else {
            return;
        }
        if (std::abs(sx - 1.0) < 1e-9 && std::abs(sy - 1.0) < 1e-9) {
            return;
        }
        const core::Transform scale_around =
            core::Transform::translation(bb.x, bb.y)
                .multiplied(core::Transform::scaling(sx, sy))
                .multiplied(core::Transform::translation(-bb.x, -bb.y));
        apply_transform(scale_around.multiplied(obj->transform));
        refresh();
    };
    connect(size_w_spin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this, apply_size_axis]() { apply_size_axis(true); });
    connect(size_h_spin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this, apply_size_axis]() { apply_size_axis(false); });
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
        refresh();
    };
    connect(rot_spin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, apply_rotation);
}

void PropertiesPanel::set_tokens(const DesignTokens& tokens) {
    tokens_ = tokens;
    if (props_desc_ != nullptr) {
        props_desc_->setStyleSheet(muted_label_qss(tokens_));
    }
    if (eye_btn_ != nullptr) {
        eye_btn_->setStyleSheet(flat_icon_button_qss(tokens_));
    }
    if (lock_btn_ != nullptr) {
        lock_btn_->setStyleSheet(flat_icon_button_qss(tokens_));
    }
    if (form_widget_ != nullptr) {
        for (QLabel* label : form_widget_->findChildren<QLabel*>()) {
            const QVariant kind = label->property("fieldIcon");
            if (kind.isValid()) {
                label->setPixmap(make_tool_icon(static_cast<ToolIcon>(kind.toInt()),
                                                tokens_.text_muted, 16)
                                     .pixmap(16, 16));
            }
        }
    }
    refresh();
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

    eye_btn_->setIcon(eye_icon(obj->visible, tokens_));
    eye_btn_->setToolTip(obj->visible ? tr("Hide this object") : tr("Show this object"));
    lock_btn_->setIcon(lock_icon(obj->locked, tokens_));
    lock_btn_->setToolTip(obj->locked ? tr("Unlock (allow selecting on the canvas)")
                                      : tr("Lock (prevent selecting on the canvas)"));

    int fill_type = 1;
    QString fill_bg = QStringLiteral("transparent");
    QColor fill_text_base(0, 0, 0);
    if (const auto* c = std::get_if<core::Color>(&obj->style.fill)) {
        fill_type = 0;
        const QString hex = QString::fromStdString(c->to_hex());
        fill_btn_->setText(hex);
        fill_bg = hex;
        fill_text_base = QColor(c->r, c->g, c->b);
        grad_start_color_ = *c;
    } else if (const auto* gref = std::get_if<core::GradientRef>(&obj->style.fill)) {
        const core::GradientVariant* grad = doc_->find_gradient(gref->gradient_id);
        const auto* lin = grad != nullptr ? std::get_if<core::LinearGradient>(grad) : nullptr;
        const auto* rad = grad != nullptr ? std::get_if<core::RadialGradient>(grad) : nullptr;
        fill_type = rad != nullptr ? 3 : 2;
        const std::vector<core::GradientStop>* stops =
            lin != nullptr ? &lin->stops : (rad != nullptr ? &rad->stops : nullptr);
        if (stops != nullptr && !stops->empty()) {
            grad_start_color_ = stops->front().color;
            grad_end_color_ = stops->back().color;
            const QColor sc(grad_start_color_.r, grad_start_color_.g, grad_start_color_.b);
            const QColor ec(grad_end_color_.r, grad_end_color_.g, grad_end_color_.b);
            fill_bg = rad != nullptr
                ? QStringLiteral("qradialgradient(cx:0.5, cy:0.5, radius:0.5, stop:0 %1, stop:1 %2)")
                      .arg(sc.name(), ec.name())
                : QStringLiteral("qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 %1, stop:1 %2)")
                      .arg(sc.name(), ec.name());
            fill_text_base = sc;
            fill_btn_->setText(tr("Gradient"));
            if (lin != nullptr) {
                double ang = std::atan2(lin->y2 - lin->y1, lin->x2 - lin->x1) * 180.0 / std::numbers::pi;
                if (ang < 0.0) ang += 360.0;
                grad_angle_spin_->setValue(ang);
            }
        } else {
            fill_btn_->setText(tr("Gradient (missing)"));
        }
    } else {
        fill_btn_->setText(tr("None"));
        fill_text_base = QColor(255, 255, 255);
    }
    fill_type_combo_->setCurrentIndex(fill_type);
    paint_swatch(fill_btn_, fill_bg, fill_text_base, tokens_);
    fill_btn_->setEnabled(fill_type == 0);
    grad_row_->setVisible(fill_type >= 2);
    if (auto* fl = qobject_cast<QFormLayout*>(form_widget_->layout())) {
        fl->setRowVisible(grad_row_index_, fill_type >= 2);
    }
    grad_angle_spin_->setEnabled(fill_type == 2);
    {
        const QColor sc(grad_start_color_.r, grad_start_color_.g, grad_start_color_.b);
        const QColor ec(grad_end_color_.r, grad_end_color_.g, grad_end_color_.b);
        paint_swatch(grad_start_btn_, sc.name(), sc, tokens_);
        paint_swatch(grad_end_btn_, ec.name(), ec, tokens_);
        grad_start_btn_->setText(QString::fromStdString(grad_start_color_.to_hex()));
        grad_end_btn_->setText(QString::fromStdString(grad_end_color_.to_hex()));
    }

    if (const auto* c = std::get_if<core::Color>(&obj->style.stroke)) {
        const QString hex = QString::fromStdString(c->to_hex());
        stroke_btn_->setText(hex);
        paint_swatch(stroke_btn_, hex, QColor(c->r, c->g, c->b), tokens_);
    } else {
        stroke_btn_->setText(tr("None"));
        paint_swatch(stroke_btn_, QStringLiteral("transparent"), QColor(255, 255, 255), tokens_);
    }

    linecap_combo_->setCurrentIndex(static_cast<int>(obj->style.stroke_linecap));
    linejoin_combo_->setCurrentIndex(static_cast<int>(obj->style.stroke_linejoin));
    stroke_width_spin_->setValue(obj->style.stroke_width);
    opacity_spin_->setValue(obj->style.opacity);
    opacity_slider_->setValue(static_cast<int>(std::round(obj->style.opacity * 100.0)));
    fill_opacity_spin_->setValue(obj->style.fill_opacity);
    stroke_opacity_spin_->setValue(obj->style.stroke_opacity);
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
    rot_slider_->setValue(static_cast<int>(std::round(angle)) % 360);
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
    auto* catalog_btn = new QPushButton(tr("Catalog && Training..."), this);
    catalog_btn->setObjectName(QStringLiteral("catalogButton"));
    catalog_btn->setToolTip(
        tr("Free templates, starter exercises and guides — 100% offline (also F1 in Help)."));

    btn_row->addWidget(new_btn);
    btn_row->addWidget(open_btn);
    btn_row->addWidget(trace_btn);
    btn_row->addWidget(catalog_btn);

    auto* drop_hint = new QLabel(tr("Tip: Drag and drop any SVG, PNG, or JPG file anywhere."), this);
    drop_hint->setAlignment(Qt::AlignCenter);

    layout->addWidget(title);
    layout->addWidget(subtitle);
    layout->addLayout(btn_row);
    layout->addWidget(drop_hint);

    connect(new_btn, &QPushButton::clicked, this, &WelcomeWidget::new_document_requested);
    connect(open_btn, &QPushButton::clicked, this, &WelcomeWidget::open_file_requested);
    connect(trace_btn, &QPushButton::clicked, this, &WelcomeWidget::trace_image_requested);
    connect(catalog_btn, &QPushButton::clicked, this, &WelcomeWidget::catalog_requested);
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
    // Fuzzy fallback: the query's characters appear in order (e.g. "savdrw"
    // matches "Save D&rawing"). Substring hits win; fuzzy only when none match.
    const auto is_subsequence = [](const QString& label, const QString& needle) {
        qsizetype j = 0;
        for (const QChar c : label) {
            if (j < needle.size() && c == needle[j]) {
                ++j;
            }
        }
        return j == needle.size();
    };
    for (int pass = 0; pass < 2; ++pass) {
        for (std::size_t i = 0; i < actions_.size(); ++i) {
            QAction* act = actions_[i];
            if (act == nullptr || act->text().isEmpty()) {
                continue;
            }
            QString label = act->text().remove('&');
            if (!act->shortcut().isEmpty()) {
                label += "  (" + act->shortcut().toString(QKeySequence::NativeText) + ")";
            }
            const QString lower = label.toLower();
            const bool hit = q.isEmpty() ||
                             (pass == 0 ? lower.contains(q)
                                        : (!lower.contains(q) && is_subsequence(lower, q)));
            if (hit) {
                auto* item = new QListWidgetItem(label, list_);
                item->setData(Qt::UserRole, static_cast<qulonglong>(i));
            }
        }
        if (list_->count() > 0) {
            break;  // substring (or first-pass) matches found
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

    runtime_label_ = new QLabel(tr("Probing ONNX Runtime..."), this);
    runtime_label_->setObjectName(QStringLiteral("runtimeStatusLabel"));
    runtime_label_->setWordWrap(true);
    layout->addWidget(runtime_label_);
    probe_thread_ = std::thread([this]() {
        ai::AiEngine engine;
        const auto status = engine.probe_runtime();
        QMetaObject::invokeMethod(
            this,
            [this, status]() {
                if (runtime_label_ != nullptr) {
                    runtime_label_->setText(QString::fromStdString(status.status_message));
                }
            },
            Qt::QueuedConnection);
    });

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

ManageModelsDialog::~ManageModelsDialog() {
    // The queued result is dropped with this QObject, so the worker only needs
    // to finish before the dialog's storage goes away.
    if (probe_thread_.joinable()) {
        probe_thread_.join();
    }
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
