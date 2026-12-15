#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ichnos::gui {

/// One row of a batch vectorization report.
struct BatchRow {
    std::string file;
    std::string type;
    bool ok{false};
    std::size_t nodes{0};
    std::size_t colors{0};
    std::size_t bytes{0};
    double iou{0.0};
    double ssim{0.0};
    std::string error;
};

/// Traces a list of images sequentially (each with its own automatic analysis),
/// writing one SVG next to each source. Progress is reported as (done, total)
/// and the operation is cooperatively cancellable. Pure logic: no widgets, so
/// it is unit-testable and reusable by the CLI or MCP later.
[[nodiscard]] std::vector<BatchRow> run_batch_trace(
    const std::vector<std::string>& files, const std::atomic<bool>& cancel,
    const std::function<void(int, int)>& progress);

}  // namespace ichnos::gui
