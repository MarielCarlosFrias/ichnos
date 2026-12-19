#pragma once

#include <QAction>
#include <QComboBox>
#include <QSlider>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QTreeWidget>
#include <QWidget>
#include <thread>
#include <vector>

#include "ichnos/core/command.hpp"
#include "ichnos/core/document.hpp"
#include "ichnos/core/types.hpp"
#include "ichnos/gui/design_tokens.hpp"

namespace ichnos::gui {

/// Hierarchical tree panel for Document layers, groups, and objects.
class LayersPanel final : public QWidget {
    Q_OBJECT

public:
    explicit LayersPanel(QWidget* parent = nullptr);

    void set_tokens(const DesignTokens& tokens);
    void set_document(core::Document* doc, core::CommandHistory* history);
    void refresh();
    void select_object(core::ObjectId id);

signals:
    void object_selected(ichnos::core::ObjectId id);
    void document_modified();

private:
    DesignTokens tokens_{DesignTokens::for_theme(ThemeMode::Dark)};
    core::Document* doc_{nullptr};
    core::CommandHistory* history_{nullptr};
    QTreeWidget* tree_{nullptr};
    QLabel* desc_label_{nullptr};
    QLabel* hint_label_{nullptr};
    bool updating_{false};

    void populate_node(core::ObjectId id, QTreeWidgetItem* parent_item);
    void show_context_menu(const QPoint& pos);
};

/// Inspector panel for editing fill, stroke, opacity, and position of the selected object.
class PropertiesPanel final : public QWidget {
    Q_OBJECT

public:
    explicit PropertiesPanel(QWidget* parent = nullptr);

    void set_tokens(const DesignTokens& tokens);
    void set_document(core::Document* doc, core::CommandHistory* history);
    void set_selected_id(core::ObjectId id);
    void refresh();

signals:
    void document_modified();
    void active_fill_changed(ichnos::core::Color color);

private:
    DesignTokens tokens_{DesignTokens::for_theme(ThemeMode::Dark)};
    core::Document* doc_{nullptr};
    core::CommandHistory* history_{nullptr};
    core::ObjectId selected_id_{};
    bool updating_{false};

    QLabel* empty_label_{nullptr};
    QLabel* props_desc_{nullptr};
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
    QComboBox* fill_type_combo_{nullptr};
    QPushButton* grad_start_btn_{nullptr};
    QPushButton* grad_end_btn_{nullptr};
    QDoubleSpinBox* grad_angle_spin_{nullptr};
    QWidget* grad_row_{nullptr};
    int grad_row_index_{-1};
    QComboBox* linecap_combo_{nullptr};
    QComboBox* linejoin_combo_{nullptr};
    QSlider* opacity_slider_{nullptr};
    QDoubleSpinBox* fill_opacity_spin_{nullptr};
    QDoubleSpinBox* stroke_opacity_spin_{nullptr};
    QSlider* rot_slider_{nullptr};
    QPushButton* aspect_btn_{nullptr};
    QPushButton* eye_btn_{nullptr};
    QPushButton* lock_btn_{nullptr};
    core::Color grad_start_color_{0, 0, 0, 255};
    core::Color grad_end_color_{255, 255, 255, 255};
    bool aspect_linked_{false};
    QPushButton* quick_dup_btn_{nullptr};
    QPushButton* quick_del_btn_{nullptr};
    QPushButton* quick_front_btn_{nullptr};
    QPushButton* quick_back_btn_{nullptr};
    QPushButton* quick_center_btn_{nullptr};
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
    void catalog_requested();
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
    ~ManageModelsDialog() override;

private:
    QLabel* runtime_label_{nullptr};
    QListWidget* catalog_list_{nullptr};
    QListWidget* models_list_{nullptr};
    QLabel* catalog_detail_{nullptr};
    // ONNX Runtime probing touches the loader/dlopen path; offload it so the
    // dialog renders its catalog immediately even on slow network filesystems.
    std::thread probe_thread_;

    void refresh_models();
    void on_import_model();
    void on_copy_url();
    void on_open_folder();
};

}  // namespace ichnos::gui
