# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [1.4.0] - 2026-12-19

### Added
- **Free offline catalog & training:** in-app `Catalog & Training...` dialog (Welcome button, `Help → Catalog & Training...`, `F1`) with self-rendered SVG/PNG previews and one-click **Open in Editor** / **Trace Image**; ships 5 free templates, 6 training files (including a PNG trace exercise and reference result) and bilingual pt-BR/en guides covering how to build a figure and every tool, menu, panel and button. Assets are CC0-1.0 and are bundled in builds, `cmake --install`, the Linux AppImage/`.deb`, Windows zip/installer and macOS `.app`.

### Fixed
- **Windows build:** define `NOMINMAX` before `<windows.h>` in the AI runtime loader so `std::min`/`std::max` compile under MSVC, explicitly enable the `RC` language for the GUI icon/version resource, drop an unused Windows-path variable in file I/O, and include `<numbers>` in the tools panel (`std::numbers::pi`).
- **macOS build:** replace floating-point `std::from_chars` (not implemented by libc++) with a portable `ichnos::core::parse_double`/`scan_number_token` helper in path data, SVG attribute lists and CLI argument parsing; grammar and error behaviour are unchanged.
- **Builds without a working Qt Linguist:** verify at configure time that `lrelease` actually runs and fall back to the checked-in `.qm` files otherwise (some Ubuntu images ship a broken `lrelease`).
- **Linux release packaging:** the app needs Qt >= 6.4 (`QMenu::addAction` shortcut overloads, `QFormLayout::setRowVisible`), which Ubuntu 22.04's system Qt (6.2) lacks. The release workflow now builds the AppImage on Ubuntu 22.04 against Qt 6.8.2 (aqtinstall, same as Windows/macOS; `build_appimage.sh` honours `QT_ROOT_DIR`) to keep the glibc 2.35 baseline, and the `.deb` on Ubuntu 24.04 against the system Qt so `dpkg-shlibdeps` generates correct Qt dependencies. The minimum Qt version is documented in the README.
- **Linux release build:** install `libgl1-mesa-dev` on the Ubuntu 22.04 release runner so Qt 6 Gui/OpenGL configures, and upload AppImage/Windows build logs as workflow artifacts on failure.
- **CI runners:** replace the retired `macos-13`/`macos-14` runner labels with `macos-15-intel` and `macos-15`.

## [1.3.0] - 2026-12-19

### Added
- **Cross-platform releases:** GitHub Actions CI (`debug`, `asan-ubsan`, `release` on Linux; build/smoke on Windows and macOS) and a tag-driven release workflow publishing a self-contained Linux `.AppImage`, `.deb`, Windows portable `.zip` + NSIS `setup.exe`, macOS x86_64/arm64 `.dmg`, and `SHA256SUMS.txt`.
- **Packaging scripts:** `packaging/build_appimage.sh`, `build_windows.ps1` (windeployqt + optional NSIS) and `build_macos.sh` (`.app` + `.dmg`), plus Windows version resource and app icons (`.ico`, `.icns`, `.png`).
- **Relocatable installs:** icon/i18n lookup also resolves `prefix/share/ichnos` and macOS `Contents/Resources`; `cmake --install` works with `GNUInstallDirs` before subdirectories and installs licenses and the 512 px icon.
- **MCP filesystem sandbox (opt-in):** set `ICHNOS_MCP_ROOT` to confine `validate`, `export_svg` and `trace_image` paths (symlinks resolved).
- **Command palette:** fuzzy subsequence fallback when no command contains the query as a substring.
- **Unsaved-change protection:** prompts before new/open/paste-SVG/trace-apply/close; draft recovery is deferred to window show; modal prompts now have offscreen regression tests.
- **Async AI runtime probe:** the Manage Models dialog renders its catalog immediately while ONNX Runtime is probed off the UI thread.

### Changed
- **Undo for continuous edits:** Properties panel opacity/stroke-angle/position spinners coalesce a drag into one undo step; no-op renames no longer push a command.
- **Themes:** all panels follow `DesignTokens` across all five themes (no hardcoded colours), with the `warning` token and shared contrast-ink selection; Paper/Light muted contrast raised to ≥3:1.
- **CLI:** `validate`/`render` reject unrelated trace flags; non-finite metrics emit valid JSON; `batch` produces unique output names, reports failures and refuses to overwrite inputs.
- **MCP:** `auto:true` respects the analysis-suggested trace mode; `group` is atomic and preserves nested subtrees; `edit_object` visibility is undoable; stdin lines are capped at 16 MiB.
- **SVG:** group `opacity` is no longer inherited and is emitted by the writer for round-trips; negative dimensions are clamped; percentage geometry resolves against the viewport.
- **GUI:** group/ungroup/boolean/reorder are atomic, copy/duplicate keep subtrees, canvas supports right-click zoom, middle-button pan and viewBox mapping, batch tracing has progress/cancel, and a palette-chip layout-item leak was fixed.
- **AI:** model import reports `hash_verified` only after a real digest check, probes ONNX Runtime before hashing, and handles UTF-8 paths safely.

### Fixed
- Command history hardening and subtree-preserving reparenting; RDP simplification is iterative (no stack overflow on 250k-segment paths).
- Atomic/safe file I/O for SVG and PNG (size limits, non-regular file rejection, unique temp files, input-overwrite guard) and SVG parser/trace robustness fixes against malformed input.
- Marching-squares saddle convention confirmed with a ground-truth diagonal test; centerline edge visitation no longer quadratic.
- Renderer OOM guard; trace quantization/determinism/coverage fixes; AI dynamic loading checks.

### Performance
- Centerline visited-edge lookup uses hashing instead of a linear scan: 256×256 mask 144 ms → 8.4 ms (~17×), scaling linearly to 180 ms at 1024×1024.

## [1.2.0] - 2026-12-17

### Added
- **Audit, benchmark and design documentation (Stages A-C):**
  - `docs/audit/AUDIT.md` - full pre-change audit with measurements, evidence and a
    prioritized problem table (impact x effort).
  - `docs/audit/BENCHMARK.md` and `bench/compare/` - reproducible benchmark against
    Potrace 1.16, VTracer 1.0 and Inkscape 1.4 (headless) over the Stage-A test bank,
    with side-by-side comparison sheets.
  - `docs/PLAN.md`, `docs/decisions/0003..0012` (ADRs), `docs/design/DESIGN.md` and
    `docs/design/prototypes/` (Inicio, Workspace de Vetorizacao, Editor).
- **Automatic image-type analysis (`ichnos-trace`):** `analyze_image()` classifies an
  image by statistics only (colour histogram + entropy, effective colours through the
  pipeline quantizer, anti-aliasing ratio, pixel-grid period, edge sharpness; analysed
  at <= 256 px in a few milliseconds) and `suggested_options()` maps it to mode+preset.
  Wired into the CLI (`--auto`/`--analyze`, also per file in `batch --auto`), the MCP
  `trace_image` tool (`"auto": true`) and the GUI `TracePanel` (pre-selects mode and
  preset when an image is dropped).

### Added (cont.)
- **Editor flow features (phase 7):** `core::SetFlagsCommand` (undoable
  visibility/lock); layers panel with a state column (visibility checkbox, lock
  marker), context menu (rename, duplicate, show/hide, lock/unlock, delete) and
  double-click rename; system clipboard (copy SVG, paste SVG validated by the
  parser, paste image straight into vectorization); difference mode in the
  vectorization panel (amplified |original - traced|); palette chips read back
  from the emitted colour groups.
- **Preferences dialog (Edit → Preferences…, Ctrl+,):** snap-to-grid toggle +
  grid size, snap-to-objects toggle + pixel tolerance, dark/light theme and
  interface language (system / English / Português (BR)). Everything is
  persisted via QSettings and applies immediately (language on next launch);
  the View → Snap to Grid check state is persisted too.
- **Smart guides (object snapping):** while dragging an object, the canvas now
  snaps its edges and center to the edges and centers of other visible
  objects, drawing dashed guide lines at the aligned coordinate (illustrator
  style). Object snap wins over grid snap per axis; grid snap remains the
  fallback. Toggle in View → Snap to Objects (Ctrl+Shift+G) or Preferences.
- **New themes:** Midnight (OLED black), Paper (warm sepia) and Nord now sit
  alongside the built-in Dark and Light themes; pick one in Edit → Preferences.
- **New icon set:** the 58 toolbar/panel glyphs are now AI-generated PNGs
  (source prompt in `docs/icon-generation-prompt.md`), tinted at runtime to the
  active theme's icon color; the app falls back to the previous hand-drawn
  glyphs if a file is missing. Icons ship in `resources/icons/` and install
  with the package.
- **Translations actually load now:** the .qm files were never found on
  machines without Qt Linguist, so the interface stayed in English even with
  pt_BR selected. The build now also accepts `pyside6-lrelease`, the Portuguese
  catalogue covers the new Preferences/Snap strings, and the app was verified
  rendering menus in pt_BR.

### Changed

- **Vectorization engine rewritten (Stage D, phases 0-4):**
  - Perceptual CIELAB palette quantization (ADR 0003) replaces RGB median-cut:
    largest-gap seeding, delta-E agglomerative merge, phantom-AA merge and
    minimum-share cut. The mascot regression (orange face fused into the
    background, IoU 0.414) is fixed: IoU 0.986.
  - Sub-pixel contours (ADR 0004): marching squares with linear interpolation at
    the 0.5 level over continuous per-color coverage fields; pixel-frontier
    walking and the `relax_pixel_contour` heuristic are gone. Boundary
    Hausdorff on the cursor dropped from 7.6 px to 1.41 px (measurement floor).
  - Automatic tolerance search (ADR 0005): the largest simplification tolerance
    whose MEASURED deviation stays inside the error budget.
  - Background detection from the image corners (all near-duplicate clusters),
    discarded by default - the color trace of the cursor no longer emits a
    full-canvas white object.
  - Useful object names ("Preenchimento #rrggbb", "Contorno", "Traco") and
    deterministic layer order.
  - Stroke preservation infrastructure (D1 item 10) behind
    `TraceOptions.preserve_strokes` / `--preserve-strokes` (opt-in, calibration
    documented in `docs/audit/phases/fase-4`).
  - Per-stage timings and a canonical quality report (`trace::QualityReport`,
    ADR 0008) exposed in GUI, CLI (`--report`, `--json`) and MCP; the GUI metrics
    strip now shows IoU and SSIM.

### Performance
- **Peak memory halved (phase 5):** canonical SSIM runs on float planes with
  scoped intermediates and coverage fields are released as soon as their contours
  exist. Measured on `cursor_ai.jpg` (1408x768): 132 MB -> 62 MB (trace) /
  77 MB (trace + render + SSIM); mono 210 ms -> 141 ms, color 223 ms -> 159 ms,
  with identical quality numbers.

### Fixed
- **CLI flags are now order independent** (ADR 0009): `--preset` no longer wipes
  flags parsed before it (regression test: two orders produce byte-identical SVGs).
- **`ichnos-cli --version`** now reports the CMake project version (1.0.0) instead
  of a stale literal.
- **GUI translations actually load** (`.ts` are compiled to `.qm` at build time and
  installed next to the binary).
- **Autosave** now also covers unsaved documents (per-user draft slot) with
  recovery on startup.
- **The SVG parser fuzzer is wired into the build and CTest** (deterministic
  driver + seed corpus, 20k mutations per run, clean under ASan/UBSan).
- **Layers-panel edits refresh the row and repaint the canvas:** the panel's
  `document_modified` signal was never connected, so the eye/lock buttons kept
  their stale pixmap (no visibility/lock feedback) and a hidden object stayed on
  screen until the next unrelated paint.
- **Vectorize panel palette strip no longer clipped:** the panel now lives in a
  vertical scroll area (as the Properties panel does), and the chip host is
  re-sized when chips are (re)populated - a short Inspector dock used to crush
  the strip to a few pixels, cutting the "Palette:" label and the colour chips.
- **`--ignore-white-bg` / `--keep-background` (and the GUI checkbox) now take
  effect:** the flag was parsed into `TraceOptions::ignore_white_bg` but never
  read; it now gates the border-background drop in Color mode.
- **Vectorization quality: one visual ink is one colour layer again.** The
  perceptual palette left several near-black shades (#0b0b0b / #161616 /
  #1f1f1f, up to 9 plain delta-E apart) as separate clusters, so no layer held a
  complete shape: holes vanished, edges were drawn 2-3 times and thin lines came
  out fat (measured IoU 0.63 -> 0.81 on a B&W icon sheet, Hausdorff max
  85 px -> 16 px). The phantom merge now uses a shadow-aware distance that
  discounts the Lab L difference in deep shadows while keeping the chromatic
  distance strict (dark navy next to black still separates).
- **Vectorization quality: coverage fields blend anti-aliased pixels between
  their two nearest colours** so the 0.5 iso-contour sits on the perceptual
  boundary instead of snapping to the nearest-label pixel grid. Pixels whose two
  nearest colours are the same visual colour (fringe noise) keep the nearest
  cluster whole, so regions stay solid instead of fragmenting.

### Measurements (tests/data/audit_baseline.py, before -> after)

| case | IoU | Hausdorff max (px) | nodes |
|---|---|---|---|
| cursor_ai mono | 0.964 -> 0.980 | 7.6 -> 1.41 | 28 -> 55 |
| cursor_ai color | 0.934 -> 0.983 | 10.6 -> 1.41 | 65 -> 59 |
| mascot_cartoon | 0.414 -> 0.986 | 200.8 -> 107.9 | 262 -> 358 |
| logo_color | 0.988 -> 0.995 | 130.9 -> 64.8 | 185 -> 96 |
| photo_surrogate | 0.984 -> 0.986 | 147.0 -> 144.1 | 4266 -> 656 |
| pixel_sprite / spritesheet | 1.000 (unchanged) | 0 | - |

Known debts (documented per phase): node counts rose in exchange for boundary
accuracy (minimizer in phase 5), centerline mode for thin sketches still weak,
icon_64 metric artifact at 64 px, gradient-logo Hausdorff, and the remaining
phases (stage cache, GUI batch/palette/clipboard, full design implementation).

## [1.1.0] - 2026-12-14

### Added
- **Centerline Vectorization (`TraceMode::Centerline`):** Zhang-Suen skeletonization, branch-preserving polyline extraction, RDP + Schneider Bézier stroke fitting (`ichnos-trace`, `ichnos-cli --mode centerline`, `ichnos-mcp`, and `TracePanel`).
- **GUI Editor Enhancements:** bottom-right resize handle dragging on selected objects and `Object -> Group Selected` / `Object -> Ungroup` actions.
- **TSan Verification:** all 3 test suites (`ichnos_unit_tests`, `ichnos_gui_tests`, `ichnos_mcp_tests`) verified race-free under ThreadSanitizer (`tsan`) and ASan/UBSan (`asan-ubsan`).

## [1.0.0] - 2026-12-13

### Added
- **Phase 11 (Polish, i18n, Packaging & Documentation — v1.0.0):**
  - Internationalization (`pt-BR` and `en`) via Qt Linguist `.ts` files and `QTranslator` auto-loading.
  - CMake `install()` rules, `.desktop` entry, CPack `.deb` package generation, and `packaging/build_appimage.sh`.
  - Sample SVG files in `resources/examples/` and finalized `README.md`.
- **Phase 10 (Logo Post-Processing, Primitives & GUI Booleans):**
  - `ichnos-geom`: automatic primitive detection (`detect_primitive` for axis-aligned rectangles, circles, and ellipses) and near-axis corner alignment (`snap_near_axis_corners`).
  - `ichnos-trace`: integrated primitive replacement and corner alignment into color logo tracing (`detect_primitives`).
  - `ichnos-gui`: added `Shift+Click` secondary selection and **Object** menu with Boolean operations (`Union`, `Subtract`, `Intersect`, `XOR`), `Align Center`, and `Mirror Horizontal/Vertical`.
  - Unit tests for primitive detection and corner alignment passing under ASan/UBSan.
- **Phase 9 (Optional Offline AI Module):**
  - `ichnos-ai`: Optional, disabled-by-default AI engine with dynamic ONNX Runtime probing (`dlopen`/`LoadLibrary`, zero build-time ORT dependency), SHA-256 model integrity verification before loading, 1024 px input dimension cap, memory usage estimation, and atomic offline `.onnx` import.
  - `ManageModelsDialog` in `ichnos-gui` ("AI (Optional) -> Manage Offline Models...").
  - Documented recommended model licenses (U²-Netp `Apache-2.0`, Real-ESRGAN `BSD-3-Clause`, ONNX Runtime `MIT`) in `THIRD_PARTY_LICENSES.md`.
  - Unit tests (`test_ai.cpp`) verifying SHA-256 rejection, import, memory estimate, and 1024 px limit under ASan/UBSan.
- **Phase 8 (MCP Server & Agent Tooling):**
  - `ichnos-mcp`: 100% offline JSON-RPC 2.0 stdio server exposing 23 tools (`new_document`, `add_shape`, `add_path`, `add_text`, `add_component`, `edit_object`, `delete_object`, `group`, `move`, `scale`, `rotate`, `align`, `mirror`, `set_style`, `boolean_op`, `trace_image`, `get_document`, `render_preview`, `validate`, `undo`, `redo`, `export_svg`, `get_palette_presets`).
  - Ready-made vector components (`star`, `shield`, `eye`, `leaf`, `arrow`) and curated palette presets.
  - Documented schemas in `docs/MCP.md` and verified protocol/preview/error tests (`ichnos_mcp_tests`) under ASan/UBSan.
- **Phase 7 (Live Vectorization Preview & Async Worker Integration):**
  - `BeforeAfterPreview`: interactive split-view widget comparing original raster vs traced vector output.
  - `TracePanel`: background worker thread with cooperative cancellation (`cancel_flag_`), progress bar, low-resolution live preview during slider drag, full-resolution render on release, live metrics (node count, colors, SVG size), and one-click "Apply to Editor" (grouped by color).
  - Integrated into `MainWindow` ("Vectorize" tab) and verified via async GUI tests under `QT_QPA_PLATFORM=offscreen` and ASan/UBSan.
- **Phase 6 (GUI Base & SVG Editor):**
  - `ichnos-gui`: Qt 6 Widgets desktop application with centralized `DesignTokens`, dark (default) and light QSS themes, and custom theme-aware vector icons (`resources/icons/ichnos.svg` + `make_tool_icon`).
  - `CanvasWidget`: fluid zoom/pan, optional snap-to-grid, selection & drag move, Rectangle, Ellipse, Line, Pen, Node Edit, and Eyedropper tools wired to `CommandHistory`.
  - `LayersPanel`, `PropertiesPanel`, `WelcomeWidget`, `CommandPalette` (`Ctrl+K`), drag-and-drop import, atomic SVG/PNG export, and periodic autosave + crash recovery prompt.
  - Headless GUI widget test (`ichnos_gui_tests`) passing under `QT_QPA_PLATFORM=offscreen` and ASan/UBSan.

## [0.1.0] - 2026-12-13

### Added
- **Phase 5 (Render, CLI, Metrics & Benchmarks — v0.1 Milestone):**
  - `ichnos-render`: Headless `QImage`/`QPainter` document rasterizer (no display required), bounded PNG/JPG/BMP loader, atomic PNG writer, and 8x8 windowed `compute_ssim` quality metric.
  - `ichnos-cli`: Headless CLI supporting `trace`, `batch`, `validate`, and `render` commands, all tracing modes/presets, spritesheet splitting, and `--metrics` / `--json` reporting.
  - `/bench`: Reproducible `ichnos_bench` suite (1024 px logo mono/color < 70 ms, 64x64 sprite < 0.1 ms in Release).
  - End-to-end render, SSIM, PNG round-trip, and CLI integration tests passing under ASan/UBSan and Release.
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
