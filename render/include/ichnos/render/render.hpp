#pragma once

#include <cstdint>
#include <filesystem>

#include "ichnos/core/document.hpp"
#include "ichnos/core/error.hpp"
#include "ichnos/trace/image.hpp"

class QPainter;

namespace ichnos::render {

/// Renders a core::Document onto an existing QPainter in document coordinates.
void render_to_painter(QPainter& painter, const core::Document& doc);

/// Loads a raster image (PNG, JPG, BMP, etc.) into an RGBA8 ImageBuffer without a display.
[[nodiscard]] core::Expected<trace::ImageBuffer> load_raster_image(
    const std::filesystem::path& path,
    std::uint32_t max_dimension = trace::ImageBuffer::kMaxDimension);

/// Atomically saves an RGBA8 ImageBuffer as a PNG file.
[[nodiscard]] core::Expected<void> save_png(const trace::ImageBuffer& image,
                                            const std::filesystem::path& path);

/// Renders a core::Document into an RGBA8 ImageBuffer headless (no X11/Wayland required).
/// If width or height is 0, uses the document's dimensions.
[[nodiscard]] core::Expected<trace::ImageBuffer> render_document(
    const core::Document& doc, std::uint32_t width = 0, std::uint32_t height = 0,
    core::Color background = core::Color::transparent());

/// Computes Structural Similarity Index (SSIM) in [0.0, 1.0] between two same-sized images.
[[nodiscard]] core::Expected<double> compute_ssim(const trace::ImageBuffer& reference,
                                                  const trace::ImageBuffer& candidate);

}  // namespace ichnos::render
