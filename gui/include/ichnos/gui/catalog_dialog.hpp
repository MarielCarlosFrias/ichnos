#pragma once

#include <QDialog>
#include <QString>
#include <QStringList>
#include <vector>

class QLabel;
class QListWidget;
class QPushButton;
class QTextBrowser;

namespace ichnos::gui {

/// One entry of the offline catalog: a training file, a free template or a guide.
struct CatalogEntry {
    QString id;
    QString kind;  ///< "training", "template" or "guide"
    QString title;
    QString summary;
    QStringList steps;
    QString file;  ///< path relative to the catalog directory
};

/// Browsable offline catalog of free templates, training files and guides.
/// Reads `catalog.json` from the catalog directory and renders previews using
/// the project's own SVG renderer (no QtSvg dependency, no network access).
class CatalogDialog final : public QDialog {
    Q_OBJECT

public:
    explicit CatalogDialog(QWidget* parent = nullptr, const QString& catalog_dir = {});

    [[nodiscard]] QString catalog_directory() const {
        return catalog_dir_;
    }
    [[nodiscard]] const std::vector<CatalogEntry>& entries() const noexcept {
        return entries_;
    }
    /// Absolute path of the currently selected entry's file (empty when none).
    [[nodiscard]] QString selected_file() const;
    /// Resolves a manifest-relative path inside the catalog directory. Rejects
    /// paths that escape the catalog root.
    [[nodiscard]] QString resolve_file(const QString& relative) const;

signals:
    /// Emitted right before accept() when the user chooses "Open in Editor" or
    /// "Trace Image" for an SVG or raster file.
    void open_file_requested(const QString& absolute_path);

private:
    void load_entries();
    void show_entry(int index);
    void show_missing_catalog();
    void on_open();
    void on_open_folder();

    QString catalog_dir_;
    std::vector<CatalogEntry> entries_;
    QListWidget* list_{nullptr};
    QLabel* kind_label_{nullptr};
    QLabel* title_label_{nullptr};
    QLabel* preview_label_{nullptr};
    QLabel* summary_label_{nullptr};
    QTextBrowser* details_{nullptr};
    QPushButton* open_btn_{nullptr};
    QPushButton* folder_btn_{nullptr};
    QPushButton* close_btn_{nullptr};
};

}  // namespace ichnos::gui
