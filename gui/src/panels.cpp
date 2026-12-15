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

    empty_label_ = new QLabel(tr("Select an object on the canvas to inspect its properties."), this);
    empty_label_->setWordWrap(true);
    empty_label_->setAlignment(Qt::AlignCenter);
    root_layout->addWidget(empty_label_);

    form_widget_ = new QWidget(this);
    auto* form = new QFormLayout(form_widget_);
    form->setContentsMargins(0, 0, 0, 0);
    form->setSpacing(8);

    name_edit_ = new QLineEdit(form_widget_);
    name_edit_->setAccessibleName(tr("Object Name"));
    form->addRow(tr("Name:"), name_edit_);

    fill_btn_ = new QPushButton(tr("Choose..."), form_widget_);
    fill_btn_->setAccessibleName(tr("Fill Color"));
    form->addRow(tr("Fill:"), fill_btn_);

    auto* stroke_row = new QHBoxLayout();
    stroke_btn_ = new QPushButton(tr("Choose..."), form_widget_);
    no_stroke_btn_ = new QPushButton(tr("None"), form_widget_);
    stroke_row->addWidget(stroke_btn_);
    stroke_row->addWidget(no_stroke_btn_);
    form->addRow(tr("Stroke:"), stroke_row);

    stroke_width_spin_ = new QDoubleSpinBox(form_widget_);
    stroke_width_spin_->setRange(0.0, 100.0);
    stroke_width_spin_->setSingleStep(0.5);
    form->addRow(tr("Stroke Width:"), stroke_width_spin_);

    opacity_spin_ = new QDoubleSpinBox(form_widget_);
    opacity_spin_->setRange(0.0, 1.0);
    opacity_spin_->setSingleStep(0.05);
    form->addRow(tr("Opacity:"), opacity_spin_);

    pos_x_spin_ = new QDoubleSpinBox(form_widget_);
    pos_x_spin_->setRange(-10000.0, 10000.0);
    form->addRow(tr("Offset X:"), pos_x_spin_);

    pos_y_spin_ = new QDoubleSpinBox(form_widget_);
    pos_y_spin_->setRange(-10000.0, 10000.0);
    form->addRow(tr("Offset Y:"), pos_y_spin_);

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

    auto apply_pos = [this]() {
        if (updating_ || doc_ == nullptr || history_ == nullptr || !selected_id_.is_valid()) {
            return;
        }
        const auto* obj = doc_->find_object(selected_id_);
        if (obj == nullptr) {
            return;
        }
        core::Transform t = obj->transform;
        t.e = pos_x_spin_->value();
        t.f = pos_y_spin_->value();
        if (history_->execute(*doc_,
                              std::make_unique<core::ModifyTransformCommand>(selected_id_, t))) {
            emit document_modified();
        }
    };
    connect(pos_x_spin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, apply_pos);
    connect(pos_y_spin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, apply_pos);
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
    pos_x_spin_->setValue(obj->transform.e);
    pos_y_spin_->setValue(obj->transform.f);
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
