<div align="center">

<img src="resources/icons/ichnos.svg" alt="Ichnos Logo" width="96" height="96" />

# Ichnos (*ἴχνος*)

**100% Offline Desktop SVG Editor, Image Vectorizer, CLI & MCP Server**

*Vectorization is tracing the footprint of an image.*

[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?style=flat-square&logo=cplusplus)](https://en.cppreference.com/w/cpp/20)
[![Qt 6](https://img.shields.io/badge/Qt-6%20Widgets-41CD52?style=flat-square&logo=qt)](https://www.qt.io/)
[![License: GPL-3.0](https://img.shields.io/badge/License-GPL--3.0-blue.svg?style=flat-square)](LICENSE)
[![Offline First](https://img.shields.io/badge/Network-Zero%20Runtime%20Access-38BDF8?style=flat-square)](#-security--determinism)
[![Sanitizers](https://img.shields.io/badge/Verified-ASan%20%7C%20UBSan%20%7C%20TSan-34D399?style=flat-square)](#-quality--testing)

[Features](#-core-capabilities) • [Benchmarks](#-performance-benchmarks) • [Installation](#-installation--build) • [CLI & MCP](#-cli-usage) • [Architecture](#-architecture) • [Contributing](#-contributing)

</div>

---

## Overview

**Ichnos** (from Ancient Greek *ἴχνος*: *"trace, track, footprint"*) is a free, open-source, **100% offline** vector graphics suite written in **C++20** and **Qt 6**. It combines a responsive vector editor, a deterministic multi-mode raster-to-SVG vectorizer, a batch CLI, and a lightweight **Model Context Protocol (MCP)** server in a single modular codebase.

### Designed For
- **AI-Generated Logos & Illustrations:** Turn blurry, compressed PNG/JPG outputs into crisp, editable, color-grouped SVGs with automatic primitive detection (circles, ellipses, rectangles) and straight-edge corner alignment.
- **Game Developers & Pixel Artists:** Trace upscaled sprites with **zero smoothing** (`shape-rendering="crispEdges"`), automatic integer grid detection, maximal rectangle merging, spritesheet frame splitting, and optional Scale2x (EPX) smoothing.
- **AI Agents & Automation:** Let coding/design agents create, inspect, transform, boolean-combine, and visually verify SVGs via `ichnos-mcp` (`JSON-RPC 2.0` over `stdio`) with built-in `render_preview` PNG feedback.
- **Privacy-First Vector Editing:** Zero telemetry, zero auto-updaters, zero network calls at runtime. Every operation is local and deterministic.

---

## Core Capabilities

### 1. Multi-Mode Image Vectorization (`ichnos-trace`)
| Mode | Pipeline | Best For |
| :--- | :--- | :--- |
| **Color (`--mode color`)** | Edge-preserving 3×3 denoise → deterministic 15-bit Median Cut + k-means quantization → gapless color-grouped layers → RDP + Schneider cubic Bézier → primitive detection & corner snapping | Logos, icons, illustrations |
| **Monochrome (`--mode mono`)** | Perceptual luminance → Otsu auto-threshold (or manual) → iterative despeckle → hole-preserving contour extraction (`evenodd`) → RDP + Schneider Bézier | High-contrast artwork, stamps, line art |
| **Pixel Art (`--mode sprite`)** | Automatic integer block-scale detection → optional Scale2x (EPX) → greedy maximal rectangle merging per color → `shape-rendering="crispEdges"` + spritesheet splitting | 8-bit/16-bit sprites, tilesets, spritesheets |
| **Centerline (`--mode centerline`)** | Zhang-Suen topological thinning → junction-aware skeleton graph → RDP + Schneider Bézier round-cap strokes | Sketches, signatures, technical line drawings |

All modes support built-in presets (`logo`, `icon`, `sprite`, `sketch`), configurable node budgets (`--max-nodes`), cooperative cancellation, and live progress reporting.

### 2. Desktop SVG Editor (`ichnos-gui`)
- **Custom Design System:** Centralized design tokens (`DesignTokens`), default **Dark Theme** (*Trace Cyan*) and optional **Light Theme**, with custom painter-rendered vector icons.
- **Interactive Canvas:** Smooth cursor-centered zoom, pan (`Middle-Click` or `Space + Drag`), optional snap-to-grid (`Ctrl+G`), and non-blocking background tracing.
- **Vector Tools:** Select / Move / Resize Handle (`V`), Rectangle (`R`), Ellipse (`E`), Line (`L`), Pen (`P`), Node Edit (`N`), and Eyedropper (`I`).
- **Object Operations:** `Shift+Click` multi-selection for **Boolean** operations (`Union`, `Subtract`, `Intersect`, `Exclude XOR`), `Align Center`, `Mirror H/V`, `Group` / `Ungroup`, and unlimited Undo/Redo (`CommandHistory`).
- **Live Vectorization Workflow:** Side-by-side **Before / After** split slider, fast low-res preview while dragging sliders, full-res render on release, live node/color/byte metrics, and one-click import as color-grouped layers.
- **Productivity & Resilience:** `Ctrl+K` Command Palette, drag-and-drop SVG/PNG/JPG anywhere, atomic file saves, periodic autosave + crash recovery, and i18n support (`en`, `pt-BR`).

### 3. Free Offline Catalog & Training (`Help → Catalog & Training...`, `F1`)
- **Ready-to-use files:** 5 free SVG templates (quality seal, price tag, avatar frame, app icon, social banner), 6 guided training files (`resources/catalog/training/`, including a PNG tracing exercise and its reference result), and 2 step-by-step guides in Portuguese and English covering how to build a figure and every tool, menu, panel and button.
- **In the app:** open **Catalog & Training...** from the Welcome screen or press **F1** (`Help → Catalog & Training...`). Previews are rendered by Ichnos itself, guides display in the dialog, and **Open in Editor** / **Trace Image** loads the selected SVG or raster straight into the editor.
- **Bundled everywhere:** the catalog is copied next to the GUI binary at build time and installed to `share/ichnos/catalog`; the AppImage, `.deb`, Windows zip/installer and macOS `.app` include it. Catalog files are public domain (**CC0 1.0**, see `resources/catalog/LICENSE.md`); the source code remains GPL-3.0.

### 4. AI Agent Interface (`ichnos-mcp`)
`ichnos-mcp` is a standalone, zero-network **JSON-RPC 2.0** MCP server over `stdin`/`stdout` exposing **23 tools** sharing the exact same core operations as the GUI and CLI:
- **Creation & Presets:** `new_document`, `add_shape`, `add_path`, `add_text` (converted to vector curves), `add_component` (`star`, `shield`, `eye`, `leaf`, `arrow`), `get_palette_presets`
- **Editing & Booleans:** `edit_object`, `delete_object`, `group`, `move`, `scale`, `rotate`, `align`, `mirror`, `set_style`, `boolean_op`, `undo`, `redo`
- **Vectorization, Inspection & Export:** `trace_image`, `get_document` (IDs + bounding boxes), `render_preview` (returns base64 `image/png`), `validate`, `export_svg`

See [docs/MCP.md](docs/MCP.md) for full protocol details and schemas.

### 5. Optional Offline AI (`ichnos-ai`)
- **Disabled by default** — Ichnos builds and runs completely without any AI runtime or model files.
- Dynamically probes for `libonnxruntime.so` / `onnxruntime.dll` at runtime (`dlopen` / `LoadLibrary`), enforces a **1024 px** input cap, estimates working memory, and verifies **SHA-256** integrity before loading any user-imported `.onnx` model.

---

## Quality: Before / After and Against the Best Tools

Every number below is produced by the reproducible harnesses in the repository
(`tests/data/audit_baseline.py` and `bench/compare/compare.py`; full reports in
`docs/audit/BENCHMARK.md` and `docs/audit/phases/`):

| Test image | Ichnos v1.0.0 IoU | Ichnos now (IoU) | Best rival (IoU) | Boundary error before -> now |
| :--- | :---: | :---: | :---: | :---: |
| `cursor_ai.jpg` (mono) | 0.964 | **0.980** | Potrace 0.993 | 7.6 px -> **1.41 px** (measurement floor) |
| `cursor_ai.jpg` (color) | 0.934 | **0.983** | Potrace 0.990 | 10.6 px -> **1.41 px** |
| `mascot_cartoon.png` | 0.414 | **0.986** | VTracer 0.994 | 200.8 px -> 107.9 px |
| `logo_color.png` | 0.988 | **0.995** | VTracer 0.995 | 130.9 px -> 64.8 px |
| `photo_surrogate.jpg` | 0.984 | **0.986** | VTracer 0.979 | 147.0 px -> 144.1 px |
| `pixel_sprite_*` / spritesheet | 1.000 | **1.000** | - (best in class) | 0 px |

What changed (see `CHANGELOG.md`): perceptual CIELAB palette quantization,
sub-pixel contours via marching squares over continuous coverage fields,
automatic tolerance search for curve fitting, corner-based background detection
(the background is no longer emitted as an object), useful object names,
per-stage timings and a canonical quality report (`--report`, `--json`, GUI and
MCP). Node counts now trade up for boundary accuracy in several cases (the
phase-5 minimizer closes that gap).

Reproduce with:

```bash
PYTHONPATH=build/audit-python python3 tests/data/audit_baseline.py
LD_LIBRARY_PATH=/tmp/bench-tools/root/usr/lib/x86_64-linux-gnu \
BENCH_TOOLS_DIR=/tmp/bench-tools/root/usr/bin \
PYTHONPATH=build/audit-python python3 bench/compare/compare.py
```

## Performance Benchmarks


Measured in `Release` mode using the reproducible benchmark suite (`./build/release/bench/ichnos_bench`):

| Benchmark Case | Input Size | Time (Release) | Output Nodes | Output Size |
| :--- | :---: | :---: | :---: | :---: |
| `logo_1024_mono` | 1024 × 1024 | **22.66 ms** | 1,047 | 13,981 bytes |
| `logo_1024_color` | 1024 × 1024 | **68.41 ms** | 2,083 | 28,213 bytes |
| `sprite_64_pixelart` | 64 × 64 | **0.064 ms** | 20 | 697 bytes |

---

## Security & Determinism

- **Zero Network Access:** No HTTP clients, no telemetry, no remote font/image fetching.
- **Untrusted Input Hardening:** Enforces file size, canvas dimension (`32768 px`), nesting depth (`64`), node count (`100,000`), and path segment (`250,000`) limits.
- **Safe SVG Parser:** Rejects `<!DOCTYPE` / `<!ENTITY` (XXE), strips `<script>`, `<foreignObject>`, `on*` event attributes, and external `href` / `xlink:href` targets; guards against path traversal (`..`).
- **Atomic File Writes:** Saves write to a temporary file in the target directory followed by atomic `rename`, paired with automatic `.ichnos-autosave.svg` recovery.
- **Byte-for-Byte Determinism:** Identical input + identical parameters always produce identical SVG output.

---

## Installation & Build

### Prerequisites (Ubuntu / Xubuntu / Debian)
```bash
sudo apt-get update
sudo apt-get install -y cmake ninja-build g++ qt6-base-dev qt6-l10n-tools
```

The app requires **Qt 6.4 or newer** (it uses `QMenu::addAction(text, shortcut,
receiver, slot)` and `QFormLayout::setRowVisible`, both introduced in 6.4).
Ubuntu 22.04's `qt6-base-dev` (Qt 6.2) is too old — build on Ubuntu 24.04+ or
install Qt from the official installer / [aqtinstall](https://github.com/miurahr/aqtinstall)
and point CMake at it (`CMAKE_PREFIX_PATH`). The released Linux AppImage is
built against Qt 6.8.2 on Ubuntu 22.04 and bundles its own Qt runtime.

`qt6-l10n-tools` provides `lrelease`, which recompiles the `resources/i18n/*.ts`
translation sources into `.qm` at build time. The build works without it (it
falls back to the checked-in `.qm` files, and a broken `lrelease` — as shipped
on some Ubuntu images — is detected and skipped automatically), but install it
if you edit the translation sources or want the latest strings bundled. On
Fedora/RHEL the package is `qt6-qttools-devel`; on macOS (Homebrew) `lrelease`
ships with `qt@6`.

### Build & Run Tests
```bash
# Release build
cmake --preset release
cmake --build --preset release
ctest --test-dir build/release --output-on-failure

# AddressSanitizer + UndefinedBehaviorSanitizer
cmake --preset asan-ubsan
cmake --build --preset asan-ubsan
ctest --preset asan-ubsan --verbose

# ThreadSanitizer
cmake --preset tsan
cmake --build --preset tsan
ctest --preset tsan --verbose
```

### Run the Application
```bash
# Linux / macOS — after the Release build above
./build/release/gui/ichnos-gui

# Windows (PowerShell, after building with the release preset)
.\build\release\gui\ichnos-gui.exe
```
`ichnos-cli` and `ichnos-mcp` are built alongside it in `build/release/cli/` and
`build/release/mcp/`. To install the binaries and resources system-wide (prefix
`/usr/local` by default), run `cmake --install build/release`.

### Downloads & Release Artifacts (Windows, Linux, macOS)
Every release tagged `v*` (or started manually from **Actions → Release → Run workflow**)
is built by `.github/workflows/release.yml` and published to GitHub Releases with a
`SHA256SUMS.txt`. Every artifact bundles the offline catalog (templates, training
files and guides):

| Platform | Artifact | How to run |
| :--- | :--- | :--- |
| Linux x86_64 | `Ichnos-<ver>-x86_64.AppImage` | `chmod +x` and run; self-contained Qt, no install needed |
| Linux x86_64 | `ichnos_<ver>_amd64.deb` | `sudo apt install ./ichnos_<ver>_amd64.deb`, then run `ichnos-gui` |
| Windows x64 | `Ichnos-<ver>-windows-x64.zip` | Extract and run `ichnos-gui.exe` (portable) |
| Windows x64 | `Ichnos-<ver>-windows-x64-setup.exe` | Run installer; creates Start Menu/Desktop shortcuts |
| macOS | `Ichnos-<ver>-macos-x86_64.dmg` / `-arm64.dmg` | Open the DMG, drag **Ichnos** into **Applications** |

To cut a release, push a version tag:
```bash
git tag v1.4.0
git push origin v1.4.0
```

### Packaging locally
```bash
# Debian package (.deb) — requires dpkg-dev for shared-library dependency scan
cpack --config build/release/CPackConfig.cmake -G DEB -B build/release/pkg

# Linux AppImage — requires linuxdeploy, linuxdeploy-plugin-qt and appimagetool
# on PATH (or LINUXDEPLOY / APPIMAGETOOL pointing to extracted binaries)
./packaging/build_appimage.sh

# macOS .app + .dmg — requires macdeployqt from Qt (or QT_ROOT_DIR/MACDEPLOYQT)
./packaging/build_macos.sh

# Windows portable zip (+ NSIS setup.exe when makensis is installed) — run from
# a Visual Studio developer shell with windeployqt on PATH or QT_ROOT_DIR set
pwsh ./packaging/build_windows.ps1
```
All three native scripts honor `SKIP_BUILD=1` (reuse `build/release`) and
`DIST_DIR` (default `dist/`). The Windows installer is defined in
`packaging/windows/ichnos.nsi`; app icons live in `resources/packaging/`
(`ichnos.ico` for Windows, `ichnos.icns` for macOS, `ichnos.png` for AppImage/Linux).

---

## CLI Usage

```bash
# Vectorize a color logo with JSON metrics (including SSIM score)
./build/release/cli/ichnos-cli trace logo.png -o logo.svg --mode color --preset logo --json

# Vectorize a pixel-art sprite (auto grid detection + crispEdges)
./build/release/cli/ichnos-cli trace sprite.png -o sprite.svg --mode sprite

# Split a spritesheet into one SVG per frame
./build/release/cli/ichnos-cli trace sheet.png -o frame.svg --mode sprite --spritesheet

# Trace thin line art using Centerline skeletonization
./build/release/cli/ichnos-cli trace sketch.png -o sketch.svg --mode centerline

# Batch-process an entire directory
./build/release/cli/ichnos-cli batch ./input_images -o ./output_svgs --mode color

# Validate an untrusted SVG and render a headless PNG preview
./build/release/cli/ichnos-cli validate drawing.svg --json
./build/release/cli/ichnos-cli render drawing.svg -o preview.png --width 512 --height 512
```

### MCP Client Configuration
Add `ichnos-mcp` to any MCP-compatible AI client (`stdio` transport):
```json
{
  "mcpServers": {
    "ichnos": {
      "command": "/path/to/ichnos-mcp",
      "args": []
    }
  }
}
```

---

## Architecture

Dependencies strictly point inward — `ichnos-core` has zero UI or Qt Widgets dependencies.

```text
├── core/        # ichnos-core: Document model, Bézier paths, gradients, transforms, CommandHistory
├── svg/         # ichnos-svg:  Safe SVG parser, deterministic writer, atomic I/O & autosave
├── geom/        # ichnos-geom: RDP simplification, Schneider Bézier fitting, primitive detection
├── trace/       # ichnos-trace: Color, Monochrome, Pixel Art / Spritesheet, and Centerline tracing
├── render/      # ichnos-render: Headless Qt6Gui rasterizer, PNG I/O, and SSIM quality metric
├── ai/          # ichnos-ai:   Optional dynamic ONNX Runtime module + SHA-256 verification
├── cli/         # ichnos-cli:  Headless CLI & batch processor
├── mcp/         # ichnos-mcp:  JSON-RPC 2.0 stdio MCP server (23 tools + render_preview)
├── gui/         # ichnos-gui:  Qt 6 Widgets desktop editor & live vectorization studio
├── resources/   # Icons, i18n (.ts), desktop entry, examples and the offline catalog (CC0)
├── tests/       # Unit, GUI (offscreen), MCP, and libFuzzer harnesses
├── bench/       # Reproducible performance benchmarks
└── docs/        # Architecture Decision Records (ADRs), MCP docs, and CI workflow template
```

---

## Quality & Testing

- Compiled cleanly with `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror`.
- Verified across **ASan + UBSan**, **TSan**, and **Release** (`19/19` unit tests, `2/2` offscreen GUI tests, `1/1` MCP protocol tests).
- Includes libFuzzer entry point in [tests/fuzz/fuzz_svg_parser.cpp](tests/fuzz/fuzz_svg_parser.cpp).

---

## Contributing & License

Contributions are welcome! Please read [CONTRIBUTING.md](CONTRIBUTING.md), [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md), and [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md).

Licensed under the **GNU General Public License v3.0** — see [LICENSE](LICENSE) for details.
