#include "ichnos/gui/trace_panel.hpp"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QColorDialog>
#include <QMenu>
#include <QScrollArea>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

#include "ichnos/render/render.hpp"
#include "ichnos/trace/analyze.hpp"
#include "ichnos/trace/quality.hpp"
#include "ichnos/svg/svg_io.hpp"
#include "icons.hpp"

namespace ichnos::gui {

namespace {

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

[[nodiscard]] QImage buffer_to_qimage(const trace::ImageBuffer& buf) {
    QImage img(static_cast<int>(buf.width()), static_cast<int>(buf.height()),
               QImage::Format_RGBA8888);
    for (std::uint32_t y = 0; y < buf.height(); ++y) {
        std::memcpy(img.scanLine(static_cast<int>(y)),
                    buf.data().data() + static_cast<std::size_t>(y) * buf.width() * 4U,
                    static_cast<std::size_t>(buf.width()) * 4U);
    }
    return img.copy();
}

[[nodiscard]] trace::ImageBuffer downsample_preview(const trace::ImageBuffer& src,
                                                    std::uint32_t max_side) {
    const std::uint32_t w = src.width();
    const std::uint32_t h = src.height();
    const std::uint32_t longest = std::max(w, h);
    if (longest <= max_side) {
        return src;
    }
    const double scale = static_cast<double>(max_side) / static_cast<double>(longest);
    const auto nw = std::max(1U, static_cast<std::uint32_t>(std::round(w * scale)));
    const auto nh = std::max(1U, static_cast<std::uint32_t>(std::round(h * scale)));
    auto dst_res = trace::ImageBuffer::create(nw, nh, core::Color::transparent());
    if (!dst_res) {
        return src;
    }
    trace::ImageBuffer dst = std::move(*dst_res);
    for (std::uint32_t y = 0; y < nh; ++y) {
        const std::uint32_t sy = std::min((y * h) / nh, h - 1U);
        for (std::uint32_t x = 0; x < nw; ++x) {
            const std::uint32_t sx = std::min((x * w) / nw, w - 1U);
            dst.set_pixel(x, y, src.pixel(sx, sy));
        }
    }
    return dst;
}

// The rect the images are actually drawn into (letterboxed, centred): the
// split handle must be mapped through this rect, not the raw widget width.
[[nodiscard]] QRect preview_target_rect(const QSize& widget_size, const QSize& image_size) {
    if (image_size.isEmpty()) {
        return QRect();
    }
    const QSize target_sz = image_size.scaled(widget_size - QSize(8, 8), Qt::KeepAspectRatio);
    return QRect((widget_size.width() - target_sz.width()) / 2,
                 (widget_size.height() - target_sz.height()) / 2, target_sz.width(),
                 target_sz.height());
}

}  // namespace

BeforeAfterPreview::BeforeAfterPreview(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(220);
    setAccessibleName(tr("Before and After Vectorization Preview"));
}

void BeforeAfterPreview::set_tokens(const DesignTokens& tokens) {
    tokens_ = tokens;
    update();
}

void BeforeAfterPreview::set_images(const QImage& before_img, const QImage& after_img) {
    before_ = before_img;
    after_ = after_img;
    update();
}

void BeforeAfterPreview::set_split_ratio(double ratio) {
    split_ratio_ = std::clamp(ratio, 0.0, 1.0);
    update();
}

void BeforeAfterPreview::paintEvent(QPaintEvent* /*event*/) {
    QPainter p(this);
    p.fillRect(rect(), tokens_.bg_canvas_backdrop);

    if (before_.isNull()) {
        p.setPen(tokens_.text_secondary);
        p.drawText(rect(), Qt::AlignCenter, tr("Open or drop an image to vectorize"));
        return;
    }

    const QRect target = preview_target_rect(size(), before_.size());

    p.fillRect(target, Qt::white);

    const int split_x = target.left() + static_cast<int>(target.width() * split_ratio_);

    p.save();
    p.setClipRect(QRect(target.left(), target.top(), split_x - target.left(), target.height()));
    p.drawImage(target, before_);
    p.restore();

    p.save();
    p.setClipRect(QRect(split_x, target.top(), target.right() - split_x + 1, target.height()));
    if (!after_.isNull()) {
        p.drawImage(target, after_);
    } else {
        p.drawImage(target, before_);
    }
    p.restore();

    p.setPen(QPen(tokens_.accent_primary, 2.0));
    p.drawLine(split_x, target.top(), split_x, target.bottom());
    p.setBrush(tokens_.accent_primary);
    p.drawEllipse(QPoint(split_x, target.center().y()), 5, 5);
}

void BeforeAfterPreview::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && !before_.isNull()) {
        const QRect target = preview_target_rect(size(), before_.size());
        if (target.width() > 0) {
            set_split_ratio((event->position().x() - target.left()) /
                            static_cast<double>(target.width()));
        }
    }
}

void BeforeAfterPreview::mouseMoveEvent(QMouseEvent* event) {
    if ((event->buttons() & Qt::LeftButton) != 0 && !before_.isNull()) {
        const QRect target = preview_target_rect(size(), before_.size());
        if (target.width() > 0) {
            set_split_ratio((event->position().x() - target.left()) /
                            static_cast<double>(target.width()));
        }
    }
}

// ---------------------------------------------------------------------------
// Difference mode and palette chips for the vectorization panel.
// ---------------------------------------------------------------------------

namespace {

// Amplified absolute difference between the source raster and the traced
// render, as a grayscale image (4x amplification, clipped).
[[nodiscard]] QImage difference_image(const QImage& before, const QImage& after) {
    if (before.isNull() || after.isNull() || before.size() != after.size()) {
        return {};
    }
    const int w = before.width();
    const int h = before.height();
    QImage diff(w, h, QImage::Format_Grayscale8);
    for (int y = 0; y < h; ++y) {
        const auto* a = reinterpret_cast<const QRgb*>(before.constScanLine(y));
        const auto* b = reinterpret_cast<const QRgb*>(after.constScanLine(y));
        auto* out = diff.scanLine(y);
        for (int x = 0; x < w; ++x) {
            const int dr = std::abs(qRed(a[x]) - qRed(b[x]));
            const int dg = std::abs(qGreen(a[x]) - qGreen(b[x]));
            const int db = std::abs(qBlue(a[x]) - qBlue(b[x]));
            out[x] = static_cast<uchar>(std::min(255, std::max({dr, dg, db}) * 4));
        }
    }
    return diff;
}

// The palette actually emitted, read back from the traced document: one entry
// per colour group with its hex value.
[[nodiscard]] QVector<QPair<QColor, QString>> emitted_palette(const core::Document& doc) {
    QVector<QPair<QColor, QString>> palette;
    const auto* root = doc.find_object(doc.root_id());
    if (root == nullptr) {
        return palette;
    }
    const auto* grp = std::get_if<core::GroupGeometry>(&root->geometry);
    if (grp == nullptr) {
        return palette;
    }
    for (const core::ObjectId gid : grp->children) {
        const auto* group = doc.find_object(gid);
        if (group == nullptr || !group->is_group()) {
            continue;
        }
        const auto& children = std::get<core::GroupGeometry>(group->geometry).children;
        // First coloured child decides the chip: matches palette_entries(),
        // which edits every coloured child of the group.
        const core::Color* color = nullptr;
        for (const core::ObjectId cid : children) {
            const auto* child = doc.find_object(cid);
            if (child == nullptr) {
                continue;
            }
            if (const auto* fill = std::get_if<core::Color>(&child->style.fill)) {
                color = fill;
                break;
            }
        }
        if (color == nullptr) {
            continue;
        }
        palette.append({QColor(color->r, color->g, color->b),
                        QString::fromStdString(color->to_hex())});
    }
    return palette;
}

}  // namespace

TracePanel::TracePanel(QWidget* parent) : QWidget(parent) {
    qRegisterMetaType<std::uint64_t>("std::uint64_t");
    qRegisterMetaType<std::shared_ptr<ichnos::trace::TraceResult>>(
        "std::shared_ptr<ichnos::trace::TraceResult>");
    qRegisterMetaType<std::shared_ptr<ichnos::trace::ImageBuffer>>(
        "std::shared_ptr<ichnos::trace::ImageBuffer>");

    // The form is taller than a short Inspector dock, and a QDockWidget forced
    // below its content minimum makes the plain QVBoxLayout squeeze widgets
    // under their minimums: the palette strip (Maximum vertical policy) was
    // crushed to a few pixels, so the "Palette:" label and the colour chips
    // were cut to slivers above the buttons. A vertical-only scroll area keeps
    // every row reachable instead of ever clipping it (same pattern as the
    // Properties panel).
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* inner = new QWidget(scroll);
    scroll->setWidget(inner);
    root->addWidget(scroll);

    auto* layout = new QVBoxLayout(inner);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(6);

    preview_ = new BeforeAfterPreview(this);
    preview_->setToolTip(tr("Before/after preview. Drag sideways to wipe between the original (left) "
                            "and the traced result (right)."));
    layout->addWidget(preview_);

    trace_desc_ =
        new QLabel(tr("Drop a PNG/JPG into the preview above, or use File > Trace Image. "
                      "Options retrace automatically; drag the preview handle to compare."),
                   this);
    trace_desc_->setWordWrap(true);
    trace_desc_->setStyleSheet(muted_label_qss(tokens_));
    layout->addWidget(trace_desc_);

    auto* form = new QFormLayout();
    form->setSpacing(5);

    mode_combo_ = new QComboBox(this);
    mode_combo_->addItem(tr("Color (Logo / Illustration)"),
                         static_cast<int>(trace::TraceMode::Color));
    mode_combo_->addItem(tr("Monochrome (B&W)"),
                         static_cast<int>(trace::TraceMode::Monochrome));
    mode_combo_->addItem(tr("Pixel Art / Sprite"),
                         static_cast<int>(trace::TraceMode::PixelArt));
    mode_combo_->addItem(tr("Centerline (Thin Strokes)"),
                         static_cast<int>(trace::TraceMode::Centerline));
    mode_combo_->setToolTip(tr("Color: one filled layer per color (logos, illustrations). "
                               "Monochrome: a single-color silhouette with a B/W cutoff. "
                               "Pixel Art: crisp merged blocks for sprites. "
                               "Centerline: single-stroke paths for line drawings."));
    form->addRow(make_field_label(ToolIcon::Palette, tr("Mode:"), this, tokens_), mode_combo_);

    preset_combo_ = new QComboBox(this);
    preset_combo_->addItem(tr("Logo"), static_cast<int>(trace::TracePreset::Logo));
    preset_combo_->addItem(tr("Icon"), static_cast<int>(trace::TracePreset::Icon));
    preset_combo_->addItem(tr("Sprite"), static_cast<int>(trace::TracePreset::Sprite));
    preset_combo_->addItem(tr("Sketch"), static_cast<int>(trace::TracePreset::Sketch));
    preset_combo_->setToolTip(tr("Starting bundle tuned per image type (tolerances, speck removal). "
                                 "Changing the preset resets the sliders below."));
    form->addRow(make_field_label(ToolIcon::Sliders, tr("Preset:"), this, tokens_), preset_combo_);

    auto_colors_cb_ = new QCheckBox(tr("Auto-detect colors"), this);
    auto_colors_cb_->setToolTip(tr("Count the image's colors automatically instead of using the "
                                   "Colors slider (recommended for photos)."));
    auto_colors_cb_->setChecked(false);
    form->addRow(QString(), auto_colors_cb_);

    ignore_white_cb_ = new QCheckBox(tr("Ignore white background"), this);
    ignore_white_cb_->setToolTip(tr("Drop the white page-background layer. White areas INSIDE the "
                                    "artwork (eye whites, letter counters) are kept."));
    ignore_white_cb_->setChecked(true);
    form->addRow(QString(), ignore_white_cb_);

    auto* colors_row = new QHBoxLayout();
    colors_slider_ = new QSlider(Qt::Horizontal, this);
    colors_slider_->setRange(2, 32);
    colors_slider_->setValue(8);
    colors_val_ = new QLabel("8", this);
    colors_row->addWidget(colors_slider_);
    colors_row->addWidget(colors_val_);
    colors_slider_->setToolTip(tr("Maximum number of flat colors in the output. Fewer colors = "
                                  "simpler SVG, more merging of similar shades."));
    form->addRow(make_field_label(ToolIcon::Palette, tr("Colors:"), this, tokens_), colors_row);

    auto* detail_row = new QHBoxLayout();
    detail_slider_ = new QSlider(Qt::Horizontal, this);
    detail_slider_->setRange(1, 20);
    detail_slider_->setValue(6);
    detail_val_ = new QLabel("1.2", this);
    detail_row->addWidget(detail_slider_);
    detail_row->addWidget(detail_val_);
    detail_slider_->setToolTip(tr("How far contours may deviate from the original (px). "
                                  "Lower = more faithful, more nodes; higher = smoother and leaner."));
    form->addRow(make_field_label(ToolIcon::Wave, tr("Smoothness:"), this, tokens_), detail_row);

    auto* denoise_row = new QHBoxLayout();
    denoise_slider_ = new QSlider(Qt::Horizontal, this);
    denoise_slider_->setRange(0, 10);
    denoise_slider_->setValue(2);
    denoise_val_ = new QLabel("20%", this);
    denoise_row->addWidget(denoise_slider_);
    denoise_row->addWidget(denoise_val_);
    denoise_slider_->setToolTip(tr("Pre-blur to calm noise/JPEG artifacts before tracing. 0% = off."));
    form->addRow(make_field_label(ToolIcon::BlurDots, tr("Denoise:"), this, tokens_), denoise_row);

    auto* speckle_row = new QHBoxLayout();
    speckle_slider_ = new QSlider(Qt::Horizontal, this);
    speckle_slider_->setRange(0, 32);
    speckle_slider_->setValue(6);
    speckle_val_ = new QLabel("6 px", this);
    speckle_row->addWidget(speckle_slider_);
    speckle_row->addWidget(speckle_val_);
    speckle_slider_->setToolTip(tr("Remove contour specks smaller than this area (px). "
                                   "Higher cleans dirt but may erase fine details."));
    form->addRow(make_field_label(ToolIcon::Speckle, tr("Despeckle:"), this, tokens_), speckle_row);

    auto_thresh_cb_ = new QCheckBox(tr("Auto threshold (Otsu)"), this);
    auto_thresh_cb_->setToolTip(tr("Choose the black/white cutoff automatically (Otsu's method). "
                                   "Turn off to set it with the Threshold slider."));
    auto_thresh_cb_->setChecked(true);
    form->addRow(QString(), auto_thresh_cb_);

    thresh_slider_ = new QSlider(Qt::Horizontal, this);
    thresh_slider_->setRange(1, 254);
    thresh_slider_->setValue(128);
    thresh_slider_->setToolTip(tr("Manual luminance cutoff, 0 (all white) to 255 (all black). "
                                  "Only used when Auto threshold is off."));
    form->addRow(make_field_label(ToolIcon::Contrast, tr("Threshold:"), this, tokens_), thresh_slider_);

    invert_cb_ = new QCheckBox(tr("Invert B&W mask"), this);
    invert_cb_->setToolTip(tr("Swap foreground and background for the B&W modes."));
    form->addRow(QString(), invert_cb_);

    scale2x_cb_ = new QCheckBox(tr("Scale2x (EPX) smoothing"), this);
    scale2x_cb_->setToolTip(tr("Apply the Scale2x (EPX) algorithm to soften pixel-art stairs "
                               "before merging blocks into rectangles."));
    form->addRow(QString(), scale2x_cb_);

    separate_shapes_cb_ = new QCheckBox(tr("Separate shapes into objects"), this);
    separate_shapes_cb_->setToolTip(tr("Emit one object per connected shape, so each icon or "
                                       "element can be moved and edited on its own."));
    separate_shapes_cb_->setChecked(true);
    form->addRow(QString(), separate_shapes_cb_);

    fit_page_cb_ = new QCheckBox(tr("Fit page to content"), this);
    fit_page_cb_->setToolTip(tr("Crop the page to the traced shapes' bounding box with a 16 px "
                                "margin instead of keeping the source image size."));
    fit_page_cb_->setChecked(false);
    form->addRow(QString(), fit_page_cb_);

    layout->addLayout(form);

    progress_bar_ = new QProgressBar(this);
    progress_bar_->setRange(0, 100);
    progress_bar_->setValue(0);
    progress_bar_->hide();
    layout->addWidget(progress_bar_);

    metrics_label_ = new QLabel(tr("Nodes: — | Colors: — | Size: —"), this);
    metrics_label_->setWordWrap(true);
    metrics_label_->setToolTip(tr("Result of the traced preview: Nodes = anchor points in the output "
                                  "paths; Colors = flat layers; Size = SVG file size; IoU/SSIM compare "
                                  "the traced render against the original (1.000 = identical)."));
    layout->addWidget(metrics_label_);

    // Palette chips live in a horizontal scroll strip: a trace can emit hundreds
    // of colour groups (pixel art on a noisy image produced 252), and letting
    // that many fixed-size chips drive the panel width used to blow the whole
    // Inspector dock — and the window — far past the screen edge.
    chips_row_ = new QHBoxLayout();
    chips_row_->setContentsMargins(0, 0, 0, 0);
    chips_row_->setSpacing(4);
    chips_row_->addWidget(new QLabel(tr("Palette:"), this));
    chips_row_->addStretch();
    auto* chips_host = new QWidget(this);
    chips_host->setLayout(chips_row_);
    chips_host_ = chips_host;
    auto* chips_scroll = new QScrollArea(this);
    chips_scroll->setWidget(chips_host);
    chips_scroll->setWidgetResizable(false);
    chips_scroll->setFrameShape(QFrame::NoFrame);
    chips_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    chips_scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    chips_scroll->setMinimumHeight(26);
    chips_scroll->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
    layout->addWidget(chips_scroll);

    diff_check_ = new QCheckBox(tr("Show difference (x4)"), this);
    diff_check_->setToolTip(tr("Preview shows the difference between original and traced result "
                               "amplified 4x in grayscale (bright = bigger mismatch)."));
    form->addRow(QString(), diff_check_);

    auto* btn_row = new QHBoxLayout();
    cancel_btn_ = new QPushButton(tr("Cancel"), this);
    cancel_btn_->setToolTip(tr("Stop the current tracing job."));
    cancel_btn_->setEnabled(false);
    apply_btn_ = new QPushButton(tr("Apply to Editor"), this);
    apply_btn_->setToolTip(tr("Replace the current document with this traced result. "
                              "This import is not undoable with Ctrl+Z — save your work first if needed."));
    apply_btn_->setObjectName("primaryButton");
    apply_btn_->setEnabled(false);
    btn_row->addWidget(cancel_btn_);
    btn_row->addWidget(apply_btn_);
    layout->addLayout(btn_row);
    layout->addStretch();

    connect(this, &TracePanel::worker_progress, this,
            [this](std::uint64_t job_id, double p) {
                if (job_id == active_job_id_.load(std::memory_order_acquire)) {
                    progress_bar_->setValue(static_cast<int>(p * 100.0));
                }
            },
            Qt::QueuedConnection);

    connect(this, &TracePanel::worker_done, this, &TracePanel::on_worker_done,
            Qt::QueuedConnection);

    auto connect_slider = [this](QSlider* slider) {
        connect(slider, &QSlider::sliderPressed, this, [this]() { slider_dragging_ = true; });
        connect(slider, &QSlider::sliderReleased, this, [this]() {
            slider_dragging_ = false;
            schedule_trace(false);
        });
        connect(slider, &QSlider::valueChanged, this, [this]() {
            if (updating_ui_) {
                return;
            }
            if (slider_dragging_) {
                schedule_trace(true);
            } else {
                schedule_trace(false);
            }
        });
    };

    connect(colors_slider_, &QSlider::valueChanged, this, [this](int v) {
        colors_val_->setText(QString::number(v));
        if (!updating_ui_ && auto_colors_cb_->isChecked()) {
            updating_ui_ = true;
            auto_colors_cb_->setChecked(false);
            updating_ui_ = false;
        }
    });
    connect(detail_slider_, &QSlider::valueChanged, this,
            [this](int v) { detail_val_->setText(QString::number(v * 0.2, 'f', 1)); });
    connect(denoise_slider_, &QSlider::valueChanged, this,
            [this](int v) { denoise_val_->setText(QString::number(v * 10) + "%"); });
    connect(speckle_slider_, &QSlider::valueChanged, this,
            [this](int v) { speckle_val_->setText(QString::number(v) + " px"); });
    connect(thresh_slider_, &QSlider::valueChanged, this, [this](int) {
        if (!updating_ui_ && auto_thresh_cb_->isChecked()) {
            updating_ui_ = true;
            auto_thresh_cb_->setChecked(false);
            updating_ui_ = false;
        }
    });

    connect_slider(colors_slider_);
    connect_slider(detail_slider_);
    connect_slider(denoise_slider_);
    connect_slider(speckle_slider_);
    connect_slider(thresh_slider_);

    connect(mode_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this]() {
        update_mode_controls();
        if (!updating_ui_) {
            schedule_trace(false);
        }
    });
    connect(preset_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this]() {
        const auto preset = static_cast<trace::TracePreset>(preset_combo_->currentData().toInt());
        const auto opts = trace::TraceOptions::from_preset(preset);
        updating_ui_ = true;
        if (preset == trace::TracePreset::Sprite) {
            mode_combo_->setCurrentIndex(2);
        } else if (preset == trace::TracePreset::Sketch) {
            mode_combo_->setCurrentIndex(3);
        } else {
            mode_combo_->setCurrentIndex(0);
        }
        // The tooltip promises the preset resets the sliders below: apply
        // every slider the preset tunes, not just two of them.
        colors_slider_->setValue(
            std::clamp(static_cast<int>(opts.max_colors), 2, 32));
        detail_slider_->setValue(std::clamp(static_cast<int>(std::round(opts.bezier_max_error / 0.2)),
                                            1, 20));
        denoise_slider_->setValue(
            std::clamp(static_cast<int>(std::round(opts.denoise_strength * 10.0)), 0, 10));
        speckle_slider_->setValue(static_cast<int>(std::min<std::size_t>(opts.min_speckle_area, 32)));
        updating_ui_ = false;
        update_mode_controls();
        schedule_trace(false);
    });
    connect(auto_colors_cb_, &QCheckBox::toggled, this, [this]() {
        if (!updating_ui_) {
            schedule_trace(false);
        }
    });
    connect(ignore_white_cb_, &QCheckBox::toggled, this, [this]() {
        if (!updating_ui_) {
            schedule_trace(false);
        }
    });
    connect(auto_thresh_cb_, &QCheckBox::toggled, this, [this]() {
        if (!updating_ui_) {
            schedule_trace(false);
        }
    });
    connect(invert_cb_, &QCheckBox::toggled, this, [this]() { schedule_trace(false); });
    connect(scale2x_cb_, &QCheckBox::toggled, this, [this]() { schedule_trace(false); });
    connect(diff_check_, &QCheckBox::toggled, this, [this]() { update_preview_mode(); });

    connect(cancel_btn_, &QPushButton::clicked, this, &TracePanel::cancel_worker);
    connect(apply_btn_, &QPushButton::clicked, this, [this]() {
        if (latest_doc_.has_value()) {
            emit trace_applied(*latest_doc_);
        }
    });

    update_mode_controls();
}

TracePanel::~TracePanel() {
    cancel_worker();
}

void TracePanel::set_tokens(const DesignTokens& tokens) {
    tokens_ = tokens;
    if (preview_ != nullptr) {
        preview_->set_tokens(tokens_);
    }
    if (trace_desc_ != nullptr) {
        trace_desc_->setStyleSheet(muted_label_qss(tokens_));
    }
    for (QLabel* label : findChildren<QLabel*>()) {
        const QVariant kind = label->property("fieldIcon");
        if (kind.isValid()) {
            label->setPixmap(
                make_tool_icon(static_cast<ToolIcon>(kind.toInt()), tokens_.text_muted, 16)
                    .pixmap(16, 16));
        }
    }
}

void TracePanel::update_mode_controls() {
    const auto mode = static_cast<trace::TraceMode>(mode_combo_->currentData().toInt());
    const bool is_color = (mode == trace::TraceMode::Color);
    const bool is_bw =
        (mode == trace::TraceMode::Monochrome || mode == trace::TraceMode::Centerline);
    const bool is_sprite = (mode == trace::TraceMode::PixelArt);

    auto_colors_cb_->setEnabled(is_color);
    ignore_white_cb_->setEnabled(is_color);
    colors_slider_->setEnabled(is_color);
    denoise_slider_->setEnabled(is_color);
    detail_slider_->setEnabled(!is_sprite);
    speckle_slider_->setEnabled(!is_sprite);

    auto_thresh_cb_->setEnabled(is_bw);
    thresh_slider_->setEnabled(is_bw);
    invert_cb_->setEnabled(is_bw);
    scale2x_cb_->setEnabled(is_sprite);

    // Separation and page crop make sense only for the fill-based modes;
    // PixelArt emits per-block rectangles and Centerline per-stroke paths.
    const bool fill_modes = is_color || (mode == trace::TraceMode::Monochrome);
    separate_shapes_cb_->setEnabled(fill_modes);
    fit_page_cb_->setEnabled(fill_modes);
}

void TracePanel::set_source_image(trace::ImageBuffer image) {
    cancel_worker();
    full_image_ = std::move(image);
    preview_image_ = downsample_preview(*full_image_, 256U);
    source_qimage_ = buffer_to_qimage(*full_image_);
    latest_doc_.reset();
    apply_btn_->setEnabled(false);
    preview_->set_images(source_qimage_, {});

    // One-step flow: analyse the image and pre-select the pipeline, so dropping
    // an image yields a good result without touching a single control.
    const auto analysis = trace::analyze_image(*full_image_);
    updating_ui_ = true;
    switch (analysis.type) {
        case trace::ImageType::PixelArt:
            preset_combo_->setCurrentIndex(2);  // Sprite
            mode_combo_->setCurrentIndex(2);    // Pixel art
            break;
        case trace::ImageType::LineArt:
            preset_combo_->setCurrentIndex(3);  // Sketch
            mode_combo_->setCurrentIndex(3);    // Centerline
            break;
        case trace::ImageType::Photo:
            preset_combo_->setCurrentIndex(0);  // Logo
            mode_combo_->setCurrentIndex(0);    // Color
            break;
        case trace::ImageType::Logo:
        case trace::ImageType::Unknown:
        default:
            preset_combo_->setCurrentIndex(0);  // Logo
            mode_combo_->setCurrentIndex(analysis.effective_colors <= 2U ? 1 : 0);
            break;
    }
    updating_ui_ = false;
    metrics_label_->setText(tr("Detected: %1 (%2) - %3")
                                .arg(QString::fromStdString(
                                    std::string(trace::to_string(analysis.type))))
                                .arg(analysis.confidence, 0, 'f', 2)
                                .arg(QString::fromStdString(analysis.detail)));
    schedule_trace(false);
}

trace::TraceOptions TracePanel::current_options() const noexcept {
    const auto preset = static_cast<trace::TracePreset>(preset_combo_->currentData().toInt());
    trace::TraceOptions opts = trace::TraceOptions::from_preset(preset);
    opts.mode = static_cast<trace::TraceMode>(mode_combo_->currentData().toInt());
    opts.auto_colors = auto_colors_cb_->isChecked();
    opts.ignore_white_bg = ignore_white_cb_->isChecked();
    opts.max_colors = static_cast<std::size_t>(colors_slider_->value());
    opts.bezier_max_error = static_cast<double>(detail_slider_->value()) * 0.2;
    opts.rdp_epsilon = std::max(0.25, opts.bezier_max_error * 0.6);
    opts.denoise_strength = static_cast<double>(denoise_slider_->value()) * 0.1;
    opts.min_speckle_area = static_cast<std::size_t>(speckle_slider_->value());
    opts.auto_threshold = auto_thresh_cb_->isChecked();
    opts.threshold = static_cast<std::uint8_t>(thresh_slider_->value());
    opts.invert = invert_cb_->isChecked();
    opts.pixel_scale2x = scale2x_cb_->isChecked();
    // Disabled controls must not take effect: separation and page crop only
    // mean anything in the fill-based modes.
    const auto mode = static_cast<trace::TraceMode>(mode_combo_->currentData().toInt());
    const bool fill_modes =
        (mode == trace::TraceMode::Color || mode == trace::TraceMode::Monochrome);
    opts.separate_shapes = fill_modes && separate_shapes_cb_->isChecked();
    opts.fit_page_to_content = fill_modes && fit_page_cb_->isChecked();
    return opts;
}

// ---------------------------------------------------------------------------
// Interactive palette editing: merge, recolour and hide a colour group of the
// traced document. Operations are document-level (fill reassignment), so they
// compose with the existing undo/redo once the document reaches the editor.
// ---------------------------------------------------------------------------

namespace {

// All colour groups of a traced document: (group id, colour, every child path
// id in the group). A group can hold several shapes (separate-shapes mode), so
// recolour/merge must touch all of them, not just the first.
struct PaletteEntry {
    core::ObjectId group_id;
    std::vector<core::ObjectId> child_ids;
    core::Color color;
};

[[nodiscard]] std::vector<PaletteEntry> palette_entries(const core::Document& doc) {
    std::vector<PaletteEntry> entries;
    const auto* root = doc.find_object(doc.root_id());
    if (root == nullptr) {
        return entries;
    }
    const auto* grp = std::get_if<core::GroupGeometry>(&root->geometry);
    if (grp == nullptr) {
        return entries;
    }
    for (const core::ObjectId gid : grp->children) {
        const auto* group = doc.find_object(gid);
        if (group == nullptr || !group->is_group()) {
            continue;
        }
        const auto& children = std::get<core::GroupGeometry>(group->geometry).children;
        std::vector<core::ObjectId> coloured;
        core::Color first{};
        bool have_first = false;
        for (const core::ObjectId cid : children) {
            const auto* child = doc.find_object(cid);
            if (child == nullptr) {
                continue;
            }
            if (const auto* fill = std::get_if<core::Color>(&child->style.fill)) {
                coloured.push_back(cid);
                if (!have_first) {
                    first = *fill;
                    have_first = true;
                }
            }
        }
        if (!have_first) {
            continue;
        }
        entries.push_back({gid, std::move(coloured), first});
    }
    return entries;
}

}  // namespace

void TracePanel::resize_chips_host() {
    // The chip strip lives in a QScrollArea with widgetResizable(false): the
    // scroll area sizes the hosted widget to its sizeHint exactly once, when
    // the widget is set. Chips added later would therefore be laid out past
    // the widget's edge and clipped (the "Palette:" label itself squeezed to a
    // few pixels wide). Re-apply the content size after every repopulate.
    // The width is summed from the row's items directly: a freshly created
    // QToolButton reports an empty sizeHint through the layout until it is
    // polished, so the layout's own sizeHint under-reports the new chips and
    // the host would stay at its construction-time width.
    if (chips_host_ == nullptr || chips_row_ == nullptr) {
        return;
    }
    int width = 0;
    int height = 0;
    int widgets = 0;
    for (int i = 0; i < chips_row_->count(); ++i) {
        QLayoutItem* item = chips_row_->itemAt(i);
        QWidget* w = item != nullptr ? item->widget() : nullptr;
        if (w == nullptr) {
            continue;  // stretches and spacers contribute nothing to the minimum
        }
        // A fixed-size widget (the 24x24 chips) contributes exactly its size;
        // everything else (the "Palette:" label) uses its size hint.
        const int ww = (w->minimumWidth() == w->maximumWidth())
                           ? w->width()
                           : std::max(w->sizeHint().width(), w->width());
        const int wh = (w->minimumHeight() == w->maximumHeight())
                           ? w->height()
                           : std::max(w->sizeHint().height(), w->height());
        width += ww;
        height = std::max(height, wh);
        ++widgets;
    }
    if (widgets > 1) {
        width += chips_row_->spacing() * (widgets - 1);
    }
    const QMargins m = chips_host_->layout()->contentsMargins();
    width += m.left() + m.right();
    height += m.top() + m.bottom();
    chips_host_->setMinimumSize(width, height);
    chips_host_->resize(width, height);
}

void TracePanel::populate_palette_chips(const QVector<QPair<QColor, QString>>& palette) {
    // Drop only the chips, keeping the leading label and the trailing stretch.
    // (The old loop removed from index 2 upwards, which never removed the chip
    // at index 1 and eventually ate the stretch, leaving stale swatches.)
    for (int i = chips_row_->count() - 1; i >= 1; --i) {
        QLayoutItem* item = chips_row_->itemAt(i);
        // Keep index 0 (the "Palette:" label) and the trailing stretch/spacer
        // (widget() == nullptr); only the colour chips are removed.
        if (item == nullptr || item->widget() == nullptr) {
            continue;
        }
        chips_row_->takeAt(i);
        item->widget()->deleteLater();
        // takeAt() transfers ownership of the layout item to us: the widget is
        // scheduled via deleteLater(), but the item wrapper must be deleted too
        // or it leaks (ASan: createWidgetItem allocations).
        delete item;
    }
    if (palette.isEmpty()) {
        resize_chips_host();
        return;
    }
    for (const auto& [color, hex] : palette) {
        auto* chip = new QToolButton(this);
        chip->setFixedSize(24, 24);
        chip->setProperty("paletteHex", hex);
        chip->setToolTip(hex);
        chip->setAccessibleName(tr("Palette colour %1").arg(hex));
        QPixmap px(16, 16);
        px.fill(color);
        chip->setIcon(QIcon(px));
        chip->setIconSize(QSize(16, 16));
        chip->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(chip, &QToolButton::customContextMenuRequested, this,
                [this, chip](const QPoint& pos) { show_palette_menu(chip, chip->mapToGlobal(pos)); });
        chips_row_->insertWidget(chips_row_->count() - 1, chip);
    }
    resize_chips_host();
}

void TracePanel::show_palette_menu(QToolButton* chip, const QPoint& global_pos) {
    if (chip == nullptr || !latest_doc_.has_value()) {
        return;
    }
    const QString hex = chip->property("paletteHex").toString();
    QMenu menu(this);
    QAction* recolour = menu.addAction(tr("Change colour..."));
    QAction* merge = menu.addAction(tr("Merge into..."));
    QAction* hide = menu.addAction(tr("Hide this colour"));
    QAction* chosen = menu.exec(global_pos);
    if (chosen == nullptr) {
        return;
    }
    const auto entries = palette_entries(*latest_doc_);
    auto find_entry = [&](const QString& hex_value) -> const PaletteEntry* {
        for (const auto& e : entries) {
            if (QString::fromStdString(e.color.to_hex()) == hex_value) {
                return &e;
            }
        }
        return nullptr;
    };
    const PaletteEntry* target = find_entry(hex);
    if (target == nullptr) {
        return;
    }
    if (chosen == recolour) {
        const QColor initial(target->color.r, target->color.g, target->color.b);
        const QColor chosen_color = QColorDialog::getColor(initial, this, tr("Change Colour"));
        if (!chosen_color.isValid()) {
            return;
        }
        const core::Color new_fill{static_cast<std::uint8_t>(chosen_color.red()),
                                   static_cast<std::uint8_t>(chosen_color.green()),
                                   static_cast<std::uint8_t>(chosen_color.blue()), 255};
        // Every shape of the group carries the colour: recolour all of them.
        for (const core::ObjectId cid : target->child_ids) {
            auto* obj = latest_doc_->find_object_mut(cid);
            if (obj == nullptr) {
                continue;
            }
            obj->style.fill = new_fill;
        }
        refresh_after_palette_edit(tr("Colour changed to %1").arg(chosen_color.name()));
    } else if (chosen == hide) {
        auto* obj = latest_doc_->find_object_mut(target->group_id);
        if (obj != nullptr) {
            obj->visible = false;
        }
        refresh_after_palette_edit(tr("Colour %1 hidden").arg(hex));
    } else if (chosen == merge) {
        QMenu merge_menu(this);
        // Parallel vector: the action list skips the target group, so the
        // clicked action's index must map through this list, not `entries`.
        QVector<const PaletteEntry*> destinations;
        QVector<QAction*> actions;
        for (const auto& e : entries) {
            if (e.group_id == target->group_id) {
                continue;
            }
            actions.append(merge_menu.addAction(QString::fromStdString(e.color.to_hex())));
            destinations.append(&e);
        }
        if (actions.isEmpty()) {
            return;
        }
        QAction* chosen_colour = merge_menu.exec(global_pos);
        if (chosen_colour == nullptr) {
            return;
        }
        const qsizetype index_qs = actions.indexOf(chosen_colour);
        if (index_qs < 0 || index_qs >= static_cast<qsizetype>(destinations.size())) {
            return;
        }
        const PaletteEntry& destination = *destinations.at(static_cast<int>(index_qs));
        for (const core::ObjectId cid : target->child_ids) {
            auto* obj = latest_doc_->find_object_mut(cid);
            if (obj == nullptr) {
                continue;
            }
            obj->style.fill = destination.color;
        }
        refresh_after_palette_edit(tr("Merged %1 into %2").arg(hex)
                                       .arg(QString::fromStdString(destination.color.to_hex())));
        // The emptied group keeps no visual weight: hide it so the SVG stays lean.
        if (auto* emptied = latest_doc_->find_object_mut(target->group_id)) {
            emptied->visible = false;
        }
    }
}

void TracePanel::refresh_after_palette_edit(const QString& message) {
    if (!latest_doc_.has_value()) {
        return;
    }
    // Re-render the edited document and refresh the chips and the metrics.
    auto ren_res = render::render_document(*latest_doc_, 0, 0, core::Color::white());
    if (ren_res) {
        preview_->set_images(source_qimage_, buffer_to_qimage(*ren_res));
        after_image_ = buffer_to_qimage(*ren_res);
        if (diff_check_ != nullptr && diff_check_->isChecked()) {
            diff_image_ = difference_image(source_qimage_, after_image_);
            preview_->set_images(source_qimage_, diff_image_);
        }
    }
    populate_palette_chips(emitted_palette(*latest_doc_));
    // Palette feedback goes to the host's status bar: overwriting the metrics
    // label here used to destroy the Nodes/Colors/IoU readout.
    emit panel_message(message);
    // The editor takes the edited document when Apply is pressed.
    apply_btn_->setEnabled(true);
}

void TracePanel::update_preview_mode() {
    if (diff_check_ != nullptr && diff_check_->isChecked() && !diff_image_.isNull()) {
        preview_->set_images(source_qimage_, diff_image_);
    } else {
        preview_->set_images(source_qimage_, after_image_);
    }
}

void TracePanel::cancel_worker() {
    cancel_flag_.store(true, std::memory_order_release);
    std::lock_guard<std::mutex> lock(thread_mutex_);
    if (worker_thread_.joinable()) {
        worker_thread_.join();
    }
    running_.store(false, std::memory_order_release);
}

void TracePanel::schedule_trace(bool low_res) {
    if (!full_image_.has_value()) {
        return;
    }
    cancel_worker();

    const std::uint64_t job_id = active_job_id_.fetch_add(1, std::memory_order_acq_rel) + 1;
    cancel_flag_.store(false, std::memory_order_release);
    running_.store(true, std::memory_order_release);

    progress_bar_->setValue(0);
    progress_bar_->show();
    cancel_btn_->setEnabled(true);

    const trace::ImageBuffer img_copy =
        (low_res && preview_image_.has_value()) ? *preview_image_ : *full_image_;
    const trace::TraceOptions opts = current_options();

    std::lock_guard<std::mutex> lock(thread_mutex_);
    worker_thread_ = std::thread([this, job_id, img_copy, opts]() {
        auto trace_res = trace::trace_image(
            img_copy, opts, &cancel_flag_,
            [this, job_id](double p) { emit worker_progress(job_id, p); });
        if (!trace_res) {
            emit worker_done(job_id, false, QString::fromStdString(trace_res.error().message),
                             nullptr, nullptr, 0, nullptr);
            return;
        }

        auto svg_res = svg::write_svg(trace_res->document);
        const std::size_t svg_bytes = svg_res ? svg_res->size() : 0U;
        auto ren_res = render::render_document(trace_res->document, 0, 0, core::Color::white());
        if (!ren_res) {
            emit worker_done(job_id, false, QString::fromStdString(ren_res.error().message),
                             nullptr, nullptr, 0, nullptr);
            return;
        }

        auto res_ptr = std::make_shared<trace::TraceResult>(std::move(*trace_res));
        auto ren_ptr = std::make_shared<trace::ImageBuffer>(std::move(*ren_res));
        // Quality report (IoU / SSIM / Hausdorff) so the panel can show numbers.
        trace::QualityReport quality;
        if (img_copy.width() == ren_ptr->width() && img_copy.height() == ren_ptr->height()) {
            quality = trace::evaluate_quality(img_copy, *ren_ptr);
        }
        quality.node_count = res_ptr->stats.node_count;
        quality.path_count = res_ptr->stats.path_count;
        quality.color_count = res_ptr->stats.color_count;
        quality.svg_bytes = svg_bytes;
        quality.total_ms = res_ptr->stats.elapsed_ms;
        quality.stage_ms = res_ptr->stats.stage_ms;
        auto qual_ptr = std::make_shared<trace::QualityReport>(std::move(quality));
        emit worker_done(job_id, true, {}, std::move(res_ptr), std::move(ren_ptr), svg_bytes,
                         qual_ptr);
    });
}

void TracePanel::on_worker_done(std::uint64_t job_id, bool ok, const QString& error_msg,
                                std::shared_ptr<trace::TraceResult> result,
                                std::shared_ptr<trace::ImageBuffer> rendered,
                                std::size_t svg_bytes,
                                std::shared_ptr<trace::QualityReport> quality) {
    if (job_id != active_job_id_.load(std::memory_order_acquire)) {
        return;
    }
    running_.store(false, std::memory_order_release);
    progress_bar_->hide();
    cancel_btn_->setEnabled(false);

    if (!ok || !result || !rendered) {
        if (!cancel_flag_.load(std::memory_order_acquire)) {
            emit trace_error(error_msg);
        }
        return;
    }

    latest_doc_ = std::move(result->document);
    preview_->set_images(source_qimage_, buffer_to_qimage(*rendered));
    diff_image_ = difference_image(source_qimage_, buffer_to_qimage(*rendered));
    after_image_ = buffer_to_qimage(*rendered);
    if (latest_doc_.has_value()) {
        populate_palette_chips(emitted_palette(*latest_doc_));
    }
    apply_btn_->setEnabled(true);

    const double kb = static_cast<double>(svg_bytes) / 1024.0;
    if (quality) {
        metrics_label_->setText(tr("Nodes: %1 | Colors: %2 | Size: %3 KB | IoU: %4 | SSIM: %5")
                                    .arg(result->stats.node_count)
                                    .arg(result->stats.color_count)
                                    .arg(kb, 0, 'f', 1)
                                    .arg(quality->iou, 0, 'f', 3)
                                    .arg(quality->ssim, 0, 'f', 3));
    } else {
        metrics_label_->setText(tr("Nodes: %1 | Colors: %2 | Size: %3 KB")
                                    .arg(result->stats.node_count)
                                    .arg(result->stats.color_count)
                                    .arg(kb, 0, 'f', 1));
    }
    emit trace_finished(result->stats.node_count, result->stats.color_count, svg_bytes);
}

}  // namespace ichnos::gui
