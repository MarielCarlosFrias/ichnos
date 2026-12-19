#include "ichnos/gui/catalog_dialog.hpp"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QHBoxLayout>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QPixmap>
#include <QPushButton>
#include <QTextBrowser>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <cstring>

#include "ichnos/gui/settings.hpp"
#include "ichnos/render/render.hpp"
#include "ichnos/svg/svg_io.hpp"
#include "ichnos/trace/image.hpp"

namespace ichnos::gui {

namespace {

constexpr const char* kManifestName = "catalog.json";

[[nodiscard]] bool is_catalog_dir(const QString& dir) {
    return !dir.isEmpty() &&
           QFileInfo::exists(QDir(dir).filePath(QString::fromLatin1(kManifestName)));
}

/// Finds the catalog directory: env override, build tree, relocatable install
/// layouts (prefix/bin + prefix/share/ichnos, macOS Contents/Resources), and
/// the system-wide share directory.
[[nodiscard]] QString discover_catalog_dir() {
    const QString env_dir = QString::fromLocal8Bit(qgetenv("ICHNOS_CATALOG_DIR"));
    if (is_catalog_dir(env_dir)) {
        return QDir(env_dir).absolutePath();
    }
    const QString app_dir = QCoreApplication::applicationDirPath();
    const QStringList candidates{
        app_dir + QStringLiteral("/catalog"),
        app_dir + QStringLiteral("/../share/ichnos/catalog"),
        app_dir + QStringLiteral("/../Resources/catalog"),
        app_dir + QStringLiteral("/../../../resources/catalog"),
        QDir::current().filePath(QStringLiteral("resources/catalog")),
        QStringLiteral("/usr/share/ichnos/catalog"),
    };
    for (const QString& candidate : candidates) {
        if (is_catalog_dir(candidate)) {
            return QDir::cleanPath(candidate);
        }
    }
    return {};
}

[[nodiscard]] QString ui_language() {
    const QString preferred = load_preferences().language;
    const QString lang = preferred.isEmpty() || preferred == QStringLiteral("system")
                             ? QLocale::system().name()
                             : preferred;
    return lang.startsWith(QStringLiteral("pt"), Qt::CaseInsensitive)
               ? QStringLiteral("pt_BR")
               : QStringLiteral("en");
}

[[nodiscard]] QString localized_string(const QJsonValue& value, const QString& lang) {
    if (value.isString()) {
        return value.toString();
    }
    if (!value.isObject()) {
        return {};
    }
    const QJsonObject obj = value.toObject();
    for (const QString& key : {lang, QStringLiteral("en"), QStringLiteral("pt_BR")}) {
        const QJsonValue candidate = obj.value(key);
        if (candidate.isString()) {
            return candidate.toString();
        }
    }
    return {};
}

[[nodiscard]] QStringList localized_list(const QJsonValue& value, const QString& lang) {
    const auto from_array = [](const QJsonArray& array) {
        QStringList out;
        for (const QJsonValue& item : array) {
            if (item.isString()) {
                out.append(item.toString());
            }
        }
        return out;
    };
    if (value.isArray()) {
        return from_array(value.toArray());
    }
    if (!value.isObject()) {
        return {};
    }
    const QJsonObject obj = value.toObject();
    for (const QString& key : {lang, QStringLiteral("en"), QStringLiteral("pt_BR")}) {
        const QJsonValue candidate = obj.value(key);
        if (candidate.isArray()) {
            return from_array(candidate.toArray());
        }
    }
    return {};
}

[[nodiscard]] QPixmap pixmap_from_buffer(const trace::ImageBuffer& buf) {
    if (buf.empty()) {
        return {};
    }
    QImage image(static_cast<int>(buf.width()), static_cast<int>(buf.height()),
                 QImage::Format_RGBA8888);
    if (image.isNull()) {
        return {};
    }
    const std::size_t row_bytes = static_cast<std::size_t>(buf.width()) * 4U;
    for (std::uint32_t y = 0; y < buf.height(); ++y) {
        std::memcpy(image.scanLine(static_cast<int>(y)),
                    buf.data().data() + static_cast<std::size_t>(y) * row_bytes, row_bytes);
    }
    return QPixmap::fromImage(image);
}

[[nodiscard]] QPixmap svg_preview(const QString& path) {
    auto parsed = svg::load_svg_file(std::filesystem::path(path.toStdString()));
    if (!parsed) {
        return {};
    }
    const auto& doc = parsed->document;
    const double w = std::max(1.0, doc.width());
    const double h = std::max(1.0, doc.height());
    const double scale = std::min(1.0, 420.0 / std::max(w, h));
    const auto target_w = static_cast<std::uint32_t>(std::max(1.0, std::round(w * scale)));
    const auto target_h = static_cast<std::uint32_t>(std::max(1.0, std::round(h * scale)));
    auto rendered = render::render_document(doc, target_w, target_h);
    if (!rendered) {
        return {};
    }
    return pixmap_from_buffer(*rendered);
}

[[nodiscard]] bool is_raster_file(const QString& suffix) {
    return suffix == QStringLiteral("png") || suffix == QStringLiteral("jpg") ||
           suffix == QStringLiteral("jpeg") || suffix == QStringLiteral("bmp") ||
           suffix == QStringLiteral("webp");
}

}  // namespace

CatalogDialog::CatalogDialog(QWidget* parent, const QString& catalog_dir)
    : QDialog(parent),
      catalog_dir_(catalog_dir.isEmpty() ? discover_catalog_dir()
                                         : QDir(catalog_dir).absolutePath()) {
    setWindowTitle(tr("Catalog & Training"));
    resize(960, 640);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 14, 14, 14);
    root->setSpacing(10);

    auto* header = new QLabel(
        tr("Free templates, starter exercises and guides — 100% offline and free "
           "to use (CC0 1.0)."),
        this);
    header->setWordWrap(true);
    root->addWidget(header);

    auto* body = new QHBoxLayout();
    body->setSpacing(12);

    list_ = new QListWidget(this);
    list_->setObjectName(QStringLiteral("catalogList"));
    list_->setMinimumWidth(280);
    list_->setMaximumWidth(330);
    list_->setWordWrap(true);
    list_->setAlternatingRowColors(true);
    list_->setToolTip(tr("Pick a training exercise, a free template or a guide."));
    body->addWidget(list_);

    auto* right = new QVBoxLayout();
    right->setSpacing(8);

    kind_label_ = new QLabel(this);
    kind_label_->setObjectName(QStringLiteral("catalogKindLabel"));
    right->addWidget(kind_label_);

    title_label_ = new QLabel(this);
    title_label_->setObjectName(QStringLiteral("catalogTitle"));
    title_label_->setWordWrap(true);
    QFont title_font = title_label_->font();
    title_font.setBold(true);
    if (title_font.pointSize() > 0) {
        title_font.setPointSize(title_font.pointSize() + 4);
    }
    title_label_->setFont(title_font);
    right->addWidget(title_label_);

    preview_label_ = new QLabel(this);
    preview_label_->setObjectName(QStringLiteral("catalogPreview"));
    preview_label_->setAlignment(Qt::AlignCenter);
    preview_label_->setMinimumHeight(190);
    preview_label_->setMaximumHeight(210);
    preview_label_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    preview_label_->setStyleSheet(
        QStringLiteral("QLabel { background: rgba(127, 127, 127, 0.12); border-radius: 8px; }"));
    right->addWidget(preview_label_);

    summary_label_ = new QLabel(this);
    summary_label_->setObjectName(QStringLiteral("catalogSummary"));
    summary_label_->setWordWrap(true);
    right->addWidget(summary_label_);

    details_ = new QTextBrowser(this);
    details_->setObjectName(QStringLiteral("catalogDetails"));
    details_->setOpenExternalLinks(true);
    right->addWidget(details_, 1);

    body->addLayout(right, 1);
    root->addLayout(body, 1);

    auto* buttons = new QHBoxLayout();
    open_btn_ = new QPushButton(tr("Open in Editor"), this);
    open_btn_->setObjectName(QStringLiteral("catalogOpenButton"));
    open_btn_->setDefault(true);
    folder_btn_ = new QPushButton(tr("Open Catalog Folder"), this);
    folder_btn_->setObjectName(QStringLiteral("catalogFolderButton"));
    folder_btn_->setToolTip(tr("Open the catalog folder with the SVG, PNG and guide files."));
    close_btn_ = new QPushButton(tr("Close"), this);
    close_btn_->setObjectName(QStringLiteral("catalogCloseButton"));
    buttons->addWidget(open_btn_);
    buttons->addWidget(folder_btn_);
    buttons->addStretch();
    buttons->addWidget(close_btn_);
    root->addLayout(buttons);

    connect(list_, &QListWidget::currentRowChanged, this,
            [this](int row) { show_entry(row); });
    connect(list_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem*) {
        if (open_btn_ != nullptr && open_btn_->isEnabled() && !open_btn_->isHidden()) {
            on_open();
        }
    });
    connect(open_btn_, &QPushButton::clicked, this, &CatalogDialog::on_open);
    connect(folder_btn_, &QPushButton::clicked, this, &CatalogDialog::on_open_folder);
    connect(close_btn_, &QPushButton::clicked, this, &QDialog::reject);

    load_entries();
}

QString CatalogDialog::resolve_file(const QString& relative) const {
    if (catalog_dir_.isEmpty() || relative.isEmpty()) {
        return {};
    }
    const QString base = QDir(catalog_dir_).absolutePath();
    const QString absolute = QDir::cleanPath(base + QLatin1Char('/') + relative);
    if (absolute != base && !absolute.startsWith(base + QLatin1Char('/'))) {
        return {};  // never escape the catalog directory
    }
    return absolute;
}

QString CatalogDialog::selected_file() const {
    if (list_ == nullptr) {
        return {};
    }
    const int row = list_->currentRow();
    if (row < 0 || static_cast<std::size_t>(row) >= entries_.size()) {
        return {};
    }
    return resolve_file(entries_[static_cast<std::size_t>(row)].file);
}

void CatalogDialog::load_entries() {
    entries_.clear();
    if (list_ != nullptr) {
        list_->clear();
    }
    if (catalog_dir_.isEmpty()) {
        show_missing_catalog();
        return;
    }
    QFile manifest(QDir(catalog_dir_).filePath(QString::fromLatin1(kManifestName)));
    if (!manifest.open(QIODevice::ReadOnly)) {
        show_missing_catalog();
        return;
    }
    QJsonParseError parse_error{};
    const QJsonDocument json = QJsonDocument::fromJson(manifest.readAll(), &parse_error);
    if (parse_error.error != QJsonParseError::NoError || !json.isObject()) {
        show_missing_catalog();
        return;
    }
    const QJsonArray array = json.object().value(QStringLiteral("entries")).toArray();
    const QString lang = ui_language();
    for (const QJsonValue& value : array) {
        if (!value.isObject()) {
            continue;
        }
        const QJsonObject obj = value.toObject();
        CatalogEntry entry;
        entry.id = obj.value(QStringLiteral("id")).toString();
        entry.kind = obj.value(QStringLiteral("kind")).toString();
        entry.title = localized_string(obj.value(QStringLiteral("title")), lang);
        entry.summary = localized_string(obj.value(QStringLiteral("summary")), lang);
        entry.steps = localized_list(obj.value(QStringLiteral("steps")), lang);
        entry.file = localized_string(obj.value(QStringLiteral("file")), lang);
        if (entry.title.isEmpty() || entry.file.isEmpty()) {
            continue;
        }
        entries_.push_back(std::move(entry));
    }
    if (entries_.empty()) {
        show_missing_catalog();
        return;
    }
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        const CatalogEntry& entry = entries_[i];
        auto* item = new QListWidgetItem(entry.title, list_);
        item->setData(Qt::UserRole, static_cast<int>(i));
        item->setToolTip(entry.summary);
    }
    if (folder_btn_ != nullptr) {
        folder_btn_->setEnabled(true);
    }
    list_->setCurrentRow(0);
}

void CatalogDialog::show_missing_catalog() {
    if (kind_label_ != nullptr) {
        kind_label_->clear();
    }
    if (title_label_ != nullptr) {
        title_label_->setText(tr("Catalog not found"));
    }
    if (preview_label_ != nullptr) {
        preview_label_->clear();
        preview_label_->setVisible(false);
    }
    if (summary_label_ != nullptr) {
        summary_label_->setText(
            tr("The offline catalog files could not be found. Reinstall Ichnos or set "
               "ICHNOS_CATALOG_DIR to a folder containing catalog.json."));
    }
    if (details_ != nullptr) {
        details_->clear();
    }
    if (open_btn_ != nullptr) {
        open_btn_->setEnabled(false);
        open_btn_->setVisible(false);
    }
    if (folder_btn_ != nullptr) {
        folder_btn_->setEnabled(false);
    }
}

void CatalogDialog::show_entry(int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= entries_.size()) {
        if (open_btn_ != nullptr) {
            open_btn_->setEnabled(false);
        }
        return;
    }
    const CatalogEntry& entry = entries_[static_cast<std::size_t>(index)];
    const QString path = resolve_file(entry.file);
    const bool file_exists = !path.isEmpty() && QFileInfo::exists(path);
    const QString suffix = QFileInfo(path).suffix().toLower();
    const bool is_guide = entry.kind == QStringLiteral("guide");

    QString kind_text;
    if (entry.kind == QStringLiteral("training")) {
        kind_text = tr("TRAINING");
    } else if (entry.kind == QStringLiteral("template")) {
        kind_text = tr("FREE TEMPLATE");
    } else if (is_guide) {
        kind_text = tr("GUIDE");
    } else {
        kind_text = tr("CATALOG");
    }
    if (kind_label_ != nullptr) {
        kind_label_->setText(kind_text);
    }
    if (title_label_ != nullptr) {
        title_label_->setText(entry.title);
    }
    if (summary_label_ != nullptr) {
        summary_label_->setText(entry.summary);
    }

    if (is_guide) {
        if (preview_label_ != nullptr) {
            preview_label_->clear();
            preview_label_->setVisible(false);
        }
        if (open_btn_ != nullptr) {
            open_btn_->setEnabled(false);
            open_btn_->setVisible(false);
        }
        QString markdown;
        if (file_exists) {
            QFile file(path);
            if (file.open(QIODevice::ReadOnly)) {
                markdown = QString::fromUtf8(file.readAll());
            }
        }
        if (details_ != nullptr) {
            if (markdown.isEmpty()) {
                details_->setPlainText(tr("Guide file not found: %1").arg(entry.file));
            } else {
                details_->setMarkdown(markdown);
            }
        }
        return;
    }

    if (preview_label_ != nullptr) {
        preview_label_->setVisible(true);
        preview_label_->clear();
        QPixmap preview;
        if (file_exists) {
            if (suffix == QStringLiteral("svg")) {
                preview = svg_preview(path);
            } else if (is_raster_file(suffix)) {
                const QImage image(path);
                if (!image.isNull()) {
                    preview = QPixmap::fromImage(image);
                }
            }
        }
        if (preview.isNull()) {
            preview_label_->setText(tr("No preview available"));
        } else {
            preview_label_->setPixmap(
                preview.scaled(QSize(420, 200), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }
    }

    if (open_btn_ != nullptr) {
        open_btn_->setVisible(true);
        open_btn_->setEnabled(file_exists);
        const bool raster = is_raster_file(suffix);
        open_btn_->setText(raster ? tr("Trace Image") : tr("Open in Editor"));
    }

    if (details_ != nullptr) {
        QString markdown;
        if (!entry.steps.isEmpty()) {
            markdown += QStringLiteral("### %1\n\n").arg(tr("How to practice"));
            for (qsizetype i = 0; i < entry.steps.size(); ++i) {
                markdown += QStringLiteral("%1. %2\n").arg(i + 1).arg(entry.steps[i]);
            }
        } else {
            markdown += tr("Open this file in the editor and customize it.");
        }
        details_->setMarkdown(markdown);
    }
}

void CatalogDialog::on_open() {
    const QString path = selected_file();
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        return;
    }
    emit open_file_requested(path);
    accept();
}

void CatalogDialog::on_open_folder() {
    if (!catalog_dir_.isEmpty()) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(catalog_dir_));
    }
}

}  // namespace ichnos::gui
