#pragma once

#include <QAction>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QTreeWidget>
#include <QWidget>
#include <vector>

#include "ichnos/core/command.hpp"
#include "ichnos/core/document.hpp"
#include "ichnos/core/types.hpp"

namespace ichnos::gui {

/// Hierarchical tree panel for Document layers, groups, and objects.
class LayersPanel final : public QWidget {
    Q_OBJECT

public:
    explicit LayersPanel(QWidget* parent = nullptr);

    void set_document(core::Document* doc, core::CommandHistory* history);
    void refresh();
    void select_object(core::ObjectId id);

signals:
    void object_selected(ichnos::core::ObjectId id);
    void document_modified();

private:
    core::Document* doc_{nullptr};
    core::CommandHistory* history_{nullptr};
    QTreeWidget* tree_{nullptr};
    bool updating_{false};

    void populate_node(core::ObjectId id, QTreeWidgetItem* parent_item);
    void show_context_menu(const QPoint& pos);
};

/// Inspector panel for editing fill, stroke, opacity, and position of the selected object.
class PropertiesPanel final : public QWidget {
    Q_OBJECT

public:
    explicit PropertiesPanel(QWidget* parent = nullptr);

    void set_document(core::Document* doc, core::CommandHistory* history);
    void set_selected_id(core::ObjectId id);
    void refresh();

signals:
    void document_modified();
    void active_fill_changed(ichnos::core::Color color);

private:
    core::Document* doc_{nullptr};
    core::CommandHistory* history_{nullptr};
    core::ObjectId selected_id_{};
    bool updating_{false};

    QLabel* empty_label_{nullptr};
    QWidget* form_widget_{nullptr};
    QLineEdit* name_edit_{nullptr};
    QPushButton* fill_btn_{nullptr};
    QPushButton* stroke_btn_{nullptr};
    QPushButton* no_stroke_btn_{nullptr};
    QDoubleSpinBox* stroke_width_spin_{nullptr};
    QDoubleSpinBox* opacity_spin_{nullptr};
    QDoubleSpinBox* pos_x_spin_{nullptr};
    QDoubleSpinBox* pos_y_spin_{nullptr};
    QDoubleSpinBox* size_w_spin_{nullptr};
    QDoubleSpinBox* size_h_spin_{nullptr};
    QDoubleSpinBox* rot_spin_{nullptr};
    QPushButton* no_fill_btn_{nullptr};
};

/// Welcoming start screen with drag-and-drop prompt and quick actions.
class WelcomeWidget final : public QWidget {
    Q_OBJECT

public:
    explicit WelcomeWidget(QWidget* parent = nullptr);

signals:
    void new_document_requested();
    void open_file_requested();
    void trace_image_requested();
};

/// Ctrl+K searchable command palette executing registered actions.
class CommandPalette final : public QDialog {
    Q_OBJECT

public:
    CommandPalette(const std::vector<QAction*>& actions, QWidget* parent = nullptr);

private:
    QLineEdit* search_{nullptr};
    QListWidget* list_{nullptr};
    std::vector<QAction*> actions_;

    void filter_list(const QString& query);
    void trigger_selected();
};

/// Offline AI model manager dialog (ONNX Runtime status, catalog, SHA-256, manual import).
class ManageModelsDialog final : public QDialog {
    Q_OBJECT

public:
    explicit ManageModelsDialog(QWidget* parent = nullptr);

private:
    QLabel* runtime_label_{nullptr};
    QListWidget* catalog_list_{nullptr};
    QListWidget* models_list_{nullptr};
    QLabel* catalog_detail_{nullptr};

    void refresh_models();
    void on_import_model();
    void on_copy_url();
    void on_open_folder();
};

}  // namespace ichnos::gui
