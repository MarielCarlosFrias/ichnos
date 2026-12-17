#pragma once

#include <QDialog>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QSpinBox;

namespace ichnos::gui {

/// Edit → Preferences… dialog. Reads/writes QSettings on every change and
/// emits `settings_changed()` so the host can re-apply them live (theme,
/// snap state, grid size). Language only takes effect after a restart —
/// the dialog says so instead of pretending otherwise.
class PreferencesDialog final : public QDialog {
    Q_OBJECT

public:
    explicit PreferencesDialog(QWidget* parent = nullptr);

signals:
    void settings_changed();

private slots:
    void commit();

private:
    QCheckBox* grid_enabled_{nullptr};
    QDoubleSpinBox* grid_size_{nullptr};
    QCheckBox* objects_enabled_{nullptr};
    QSpinBox* object_tolerance_{nullptr};
    QComboBox* theme_{nullptr};
    QComboBox* language_{nullptr};

    void load_into_controls();
};

}  // namespace ichnos::gui
