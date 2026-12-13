# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added
- **Phase 4 (Pixel Art & Spritesheet Tracing):**
  - Automatic upscaled sprite grid detection (`detect_pixel_scale`) and downsampling to native pixel grid.
  - Greedy maximal-rectangle merging per color (`extract_merged_rects`) emitting crisp `<rect>` elements with `shape-rendering="crispEdges"`.
  - Optional Scale2x (EPX) edge-directed pixel-art smoothing (`pixel_scale2x`).
  - Automatic spritesheet frame detection and splitting (`trace_spritesheet`) into one SVG `Document` per frame.
  - Unit tests for Pixel Art grid detection, rectangle merging, Scale2x, and spritesheet splitting under ASan/UBSan.
- **Phase 3 (Color Tracing):**
  - Deterministic 15-bit histogram Median Cut + Lloyd k-means color quantization (`quantize_colors`) with automatic color count detection (`auto_colors`) and transparency preservation.
  - Light edge-preserving 3x3 denoise (`denoise_rgba`) and gapless color-grouped layering (`color_#rrggbb` groups ordered largest-first).
  - Color trace unit & determinism tests passing under ASan/UBSan.
- **Phase 2 (Geometry & Monochrome Tracing):**
  - `ichnos-geom`: Ramer-Douglas-Peucker (`simplify_rdp`) for open/closed polylines and Schneider's cubic Bézier curve fitting (`fit_bezier`) with corner preservation.
  - `ichnos-trace`: `ImageBuffer` (RGBA8, bounded dimensions), Otsu auto-thresholding, iterative connected-component despeckle, non-intersecting boundary contour extraction (outer + holes), deterministic monochrome tracing with presets (`Logo`, `Icon`, `Sprite`, `Sketch`), `max_nodes` cap, progress callback, and cooperative cancellation.
  - Unit and regression tests for RDP, Schneider Bézier fitting, hole-preserving tracing, determinism, and cancellation under ASan/UBSan.
- **Phase 1 (Core & SVG I/O):**
  - `ichnos-core`: C++20 `Expected<T, Error>`, `Document` model (Rect, Ellipse, Path with Bézier segments, Group, linear/radial gradients, transforms, stable `ObjectId`s), and undo/redo `CommandHistory`.
  - `ichnos-svg`: Safe, zero-network SVG parser (strips `<script>`, `on*` attributes, `foreignObject`, external `href`, XXE/DOCTYPE; enforces file size, dimension, nesting depth, and node count limits), deterministic SVG writer with configurable precision, and atomic file write + autosave/recovery helpers.
  - Unit, round-trip, and security tests under CTest with ASan/UBSan.
  - Project scaffolding: `CMakePresets.json`, `.clang-format`, `.clang-tidy`, CI workflow, ADRs.
