#pragma once

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QImage>
#include <QToolButton>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QSlider>
#include <QWidget>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>

#include "ichnos/core/document.hpp"
#include "ichnos/gui/design_tokens.hpp"
#include "ichnos/trace/image.hpp"
#include "ichnos/trace/quality.hpp"
#include "ichnos/trace/trace.hpp"

namespace ichnos::gui {

/// Interactive split-view widget comparing original raster (left) vs traced vector (right).
class BeforeAfterPreview final : public QWidget {
    Q_OBJECT

public:
    explicit BeforeAfterPreview(QWidget* parent = nullptr);

    void set_tokens(const DesignTokens& tokens);
    void set_images(const QImage& before_img, const QImage& after_img);
    void set_split_ratio(double ratio);
    [[nodiscard]] double split_ratio() const noexcept {
        return split_ratio_;
    }

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;

private:
    DesignTokens tokens_{DesignTokens::for_theme(ThemeMode::Dark)};
    QImage before_;
    QImage after_;
    double split_ratio_{0.5};
};

/// Live vectorization panel with async worker thread, low-res drag preview, and metrics.
class TracePanel final : public QWidget {
    Q_OBJECT

public:
    explicit TracePanel(QWidget* parent = nullptr);
    ~TracePanel() override;

    void set_tokens(const DesignTokens& tokens);
    void set_source_image(trace::ImageBuffer image);
    [[nodiscard]] bool has_source_image() const noexcept {
        return full_image_.has_value();
    }
    [[nodiscard]] bool is_running() const noexcept {
        return running_.load(std::memory_order_acquire);
    }
    [[nodiscard]] const std::optional<core::Document>& latest_document() const noexcept {
        return latest_doc_;
    }

signals:
    void trace_applied(const ichnos::core::Document& traced_doc);
    void trace_finished(std::size_t nodes, std::size_t colors, std::size_t svg_bytes);
    void trace_error(const QString& message);
    /// Transient status (e.g. a palette edit) for the host's status bar; it
    /// must not overwrite the trace metrics label.
    void panel_message(const QString& message);

    // Internal cross-thread signals
    void worker_progress(std::uint64_t job_id, double progress);
    void worker_done(std::uint64_t job_id, bool ok, QString error_msg,
                     std::shared_ptr<ichnos::trace::TraceResult> result,
                     std::shared_ptr<ichnos::trace::ImageBuffer> rendered,
                     std::size_t svg_bytes,
                     std::shared_ptr<ichnos::trace::QualityReport> quality);

private:
    DesignTokens tokens_{DesignTokens::for_theme(ThemeMode::Dark)};
    std::optional<trace::ImageBuffer> full_image_;
    std::optional<trace::ImageBuffer> preview_image_;
    QImage source_qimage_;
    std::optional<core::Document> latest_doc_;

    BeforeAfterPreview* preview_{nullptr};
    QComboBox* mode_combo_{nullptr};
    QComboBox* preset_combo_{nullptr};
    QCheckBox* auto_colors_cb_{nullptr};
    QCheckBox* ignore_white_cb_{nullptr};
    QSlider* colors_slider_{nullptr};
    QLabel* colors_val_{nullptr};
    QSlider* detail_slider_{nullptr};
    QLabel* detail_val_{nullptr};
    QSlider* denoise_slider_{nullptr};
    QLabel* denoise_val_{nullptr};
    QSlider* speckle_slider_{nullptr};
    QLabel* speckle_val_{nullptr};
    QCheckBox* auto_thresh_cb_{nullptr};
    QCheckBox* separate_shapes_cb_{nullptr};
    QCheckBox* fit_page_cb_{nullptr};
    QSlider* thresh_slider_{nullptr};
    QCheckBox* invert_cb_{nullptr};
    QCheckBox* scale2x_cb_{nullptr};
    QProgressBar* progress_bar_{nullptr};
    QHBoxLayout* chips_row_{nullptr};
    QWidget* chips_host_{nullptr};  ///< Scroll-area widget holding the chip strip.
    QCheckBox* diff_check_{nullptr};
    QImage diff_image_;
    QImage after_image_;
    QLabel* trace_desc_{nullptr};
    QLabel* metrics_label_{nullptr};
    QPushButton* cancel_btn_{nullptr};
    QPushButton* apply_btn_{nullptr};

    bool slider_dragging_{false};
    bool updating_ui_{false};
    std::atomic<bool> cancel_flag_{false};
    std::atomic<bool> running_{false};
    std::atomic<std::uint64_t> active_job_id_{0};
    std::mutex thread_mutex_;
    std::thread worker_thread_;

    [[nodiscard]] trace::TraceOptions current_options() const noexcept;
    void update_mode_controls();
    void resize_chips_host();
    void populate_palette_chips(const QVector<QPair<QColor, QString>>& palette);
    void show_palette_menu(QToolButton* chip, const QPoint& global_pos);
    void refresh_after_palette_edit(const QString& message);
    void update_preview_mode();
    void schedule_trace(bool low_res);
    void cancel_worker();
    void on_worker_done(std::uint64_t job_id, bool ok, const QString& error_msg,
                        std::shared_ptr<trace::TraceResult> result,
                        std::shared_ptr<trace::ImageBuffer> rendered, std::size_t svg_bytes,
                        std::shared_ptr<trace::QualityReport> quality);
};

}  // namespace ichnos::gui
