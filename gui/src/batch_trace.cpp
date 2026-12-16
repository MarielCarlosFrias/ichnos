#include "ichnos/gui/batch_trace.hpp"

#include <cmath>
#include <filesystem>
#include <string>

#include "ichnos/svg/svg_io.hpp"
#include "ichnos/trace/analyze.hpp"
#include "ichnos/trace/quality.hpp"
#include "ichnos/render/render.hpp"
#include "ichnos/trace/trace.hpp"

namespace ichnos::gui {

namespace {

}  // namespace

std::vector<BatchRow> run_batch_trace(const std::vector<std::string>& files,
                                      const std::atomic<bool>& cancel,
                                      const std::function<void(int, int)>& progress) {
    std::vector<BatchRow> rows;
    rows.reserve(files.size());
    const int total = static_cast<int>(files.size());
    for (int i = 0; i < total; ++i) {
        if (cancel.load(std::memory_order_relaxed)) {
            break;
        }
        const std::filesystem::path source(files[static_cast<std::size_t>(i)]);
        BatchRow row;
        row.file = source.filename().string();
        auto img_res = ichnos::render::load_raster_image(source);
        if (!img_res) {
            row.error = img_res.error().message;
            rows.push_back(row);
            if (progress) {
                progress(i + 1, total);
            }
            continue;
        }
        const auto analysis = ichnos::trace::analyze_image(*img_res);
        const auto opts = ichnos::trace::suggested_options(analysis);
        auto traced = ichnos::trace::trace_image(*img_res, opts);
        if (!traced) {
            row.error = traced.error().message;
            rows.push_back(row);
            if (progress) {
                progress(i + 1, total);
            }
            continue;
        }
        const std::filesystem::path out =
            source.parent_path() / (source.stem().string() + ".svg");
        auto svg_res = ichnos::svg::write_svg(traced->document);
        if (!svg_res) {
            row.error = svg_res.error().message;
            rows.push_back(row);
            if (progress) {
                progress(i + 1, total);
            }
            continue;
        }
        auto write_res = ichnos::svg::write_file_atomic(
            out, std::string_view(svg_res->data(), svg_res->size()));
        if (!write_res) {
            row.error = write_res.error().message;
            rows.push_back(row);
            if (progress) {
                progress(i + 1, total);
            }
            continue;
        }
        // Metrics compare against the source raster at source size; a page
        // crop breaks the 1:1 alignment, so skip like the GUI preview does.
        if (traced->document.width() == static_cast<double>(img_res->width()) &&
            traced->document.height() == static_cast<double>(img_res->height())) {
            auto ren_res = ichnos::render::render_document(traced->document, img_res->width(),
                                                           img_res->height(),
                                                           ichnos::core::Color::white());
            if (ren_res) {
                const auto quality = ichnos::trace::evaluate_quality(*img_res, *ren_res);
                row.iou = quality.iou;
                row.ssim = quality.ssim;
            }
        }
        row.ok = true;
        row.type = std::string(ichnos::trace::to_string(analysis.type));
        row.nodes = traced->stats.node_count;
        row.colors = traced->stats.color_count;
        row.bytes = svg_res->size();
        rows.push_back(row);
        if (progress) {
            progress(i + 1, total);
        }
    }
    return rows;
}

}  // namespace ichnos::gui
