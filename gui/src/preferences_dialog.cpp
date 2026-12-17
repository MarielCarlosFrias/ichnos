#include "ichnos/gui/preferences_dialog.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QSpinBox>
#include <QVBoxLayout>

#include "ichnos/gui/settings.hpp"

namespace ichnos::gui {

PreferencesDialog::PreferencesDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle(tr("Preferences"));
    setModal(true);
    setMinimumWidth(360);

    auto* root = new QVBoxLayout(this);

    // --- Snap ---------------------------------------------------------------
    auto* snap_group = new QGroupBox(tr("Snap"), this);
    auto* snap_form = new QFormLayout(snap_group);
    grid_enabled_ = new QCheckBox(tr("Snap to grid"), snap_group);
    grid_enabled_->setToolTip(tr("Draw and drag in steps of the grid size (Ctrl+G in the View menu)."));
    grid_size_ = new QDoubleSpinBox(snap_group);
    grid_size_->setRange(1.0, 256.0);
    grid_size_->setDecimals(1);
    grid_size_->setSingleStep(1.0);
    grid_size_->setSuffix(QStringLiteral(" u"));
    grid_size_->setToolTip(tr("Grid spacing in document units."));
    objects_enabled_ = new QCheckBox(tr("Snap to objects"), snap_group);
    objects_enabled_->setToolTip(
        tr("While dragging an object, snap its edges and center to the edges and centers of other "
           "objects and show smart guides."));
    object_tolerance_ = new QSpinBox(snap_group);
    object_tolerance_->setRange(1, 64);
    object_tolerance_->setSuffix(tr(" px"));
    object_tolerance_->setToolTip(tr("Magnet radius for object snapping, in screen pixels."));
    snap_form->addRow(grid_enabled_);
    snap_form->addRow(tr("Grid size:"), grid_size_);
    snap_form->addRow(objects_enabled_);
    snap_form->addRow(tr("Snap tolerance:"), object_tolerance_);
    root->addWidget(snap_group);

    // --- Appearance ----------------------------------------------------------
    auto* appearance_group = new QGroupBox(tr("Appearance"), this);
    auto* appearance_form = new QFormLayout(appearance_group);
    theme_ = new QComboBox(appearance_group);
    theme_->addItem(tr("Dark"), QStringLiteral("dark"));
    theme_->addItem(tr("Light"), QStringLiteral("light"));
    theme_->addItem(QStringLiteral("Midnight (OLED)"), QStringLiteral("midnight"));
    theme_->addItem(QStringLiteral("Paper"), QStringLiteral("paper"));
    theme_->addItem(QStringLiteral("Nord"), QStringLiteral("nord"));
    appearance_form->addRow(tr("Theme:"), theme_);
    root->addWidget(appearance_group);

    // --- Language --------------------------------------------------------------
    auto* language_group = new QGroupBox(tr("Language"), this);
    auto* language_form = new QFormLayout(language_group);
    language_ = new QComboBox(language_group);
    language_->addItem(tr("System default"), QStringLiteral("system"));
    language_->addItem(QStringLiteral("English"), QStringLiteral("en"));
    language_->addItem(QStringLiteral("Português (BR)"), QStringLiteral("pt_BR"));
    language_form->addRow(tr("Interface language:"), language_);
    auto* restart_note = new QLabel(tr("Language changes take effect after restarting Ichnos."),
                                    language_group);
    restart_note->setWordWrap(true);
    restart_note->setEnabled(false);
    language_form->addRow(restart_note);
    root->addWidget(language_group);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::accept);
    root->addWidget(buttons);

    load_into_controls();
    connect(grid_enabled_, &QCheckBox::toggled, this, &PreferencesDialog::commit);
    connect(grid_size_, &QDoubleSpinBox::valueChanged, this, [this](double) { commit(); });
    connect(objects_enabled_, &QCheckBox::toggled, this, &PreferencesDialog::commit);
    connect(object_tolerance_, &QSpinBox::valueChanged, this, [this](int) { commit(); });
    connect(theme_, &QComboBox::currentIndexChanged, this, [this](int) { commit(); });
    connect(language_, &QComboBox::currentIndexChanged, this, [this](int) { commit(); });
}

void PreferencesDialog::load_into_controls() {
    const Preferences p = load_preferences();
    grid_enabled_->setChecked(p.grid_enabled);
    grid_size_->setValue(p.grid_size);
    objects_enabled_->setChecked(p.objects_enabled);
    object_tolerance_->setValue(p.object_tolerance_px);
    const int theme_idx = theme_->findData(p.theme);
    theme_->setCurrentIndex(theme_idx >= 0 ? theme_idx : 0);
    const int lang_idx = language_->findData(p.language);
    language_->setCurrentIndex(lang_idx >= 0 ? lang_idx : 0);
}

void PreferencesDialog::commit() {
    Preferences p;
    p.grid_enabled = grid_enabled_->isChecked();
    p.grid_size = grid_size_->value();
    p.objects_enabled = objects_enabled_->isChecked();
    p.object_tolerance_px = object_tolerance_->value();
    p.theme = theme_->currentData().toString();
    p.language = language_->currentData().toString();
    save_preferences(p);
    emit settings_changed();
}

}  // namespace ichnos::gui
