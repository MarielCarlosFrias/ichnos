# Ichnos (*ἴχνος* — "trace, track, footprint")

**Ichnos** is an open-source, 100% offline desktop application, CLI, and MCP server for **creating, editing, and vectorizing SVG** — built in C++20 and Qt 6 under GPL-3.0.

> *Vetorizar é traçar o rastro de uma imagem.* (Vectorizing is tracing the footprint of an image.)

## Status
**v0.1.0** (Phases F1–F5 complete):
- `ichnos-core`: Document model, Bézier paths, gradients, transforms, stable `ObjectId`s, and command history (undo/redo).
- `ichnos-svg`: Safe, zero-network SVG parser & deterministic writer with atomic file I/O and autosave/recovery.
- `ichnos-geom` & `ichnos-trace`: Monochrome (Otsu + contours + Schneider Bézier), Color (Median Cut + k-means + gapless layers), and Pixel Art (`crispEdges`, grid detection, Scale2x, spritesheet splitting).
- `ichnos-render` & `ichnos-cli`: Headless rasterizer, SSIM metric, PNG/JPG I/O, and batch CLI.

## Build & Test

```bash
cmake --preset asan-ubsan
cmake --build --preset asan-ubsan
ctest --preset asan-ubsan
```

## CLI Usage (`ichnos-cli`)

```bash
# Color logo vectorization with JSON metrics (including SSIM)
./build/release/cli/ichnos-cli trace logo.png -o logo.svg --mode color --preset logo --json

# Pixel-art sprite with automatic grid detection and crispEdges
./build/release/cli/ichnos-cli trace sprite.png -o sprite.svg --mode sprite

# Batch directory vectorization
./build/release/cli/ichnos-cli batch ./input_pngs -o ./output_svgs --mode color
```

## Architecture
- `core/` (`ichnos-core`): Pure C++20 document model and undo/redo commands (no widget dependencies).
- `svg/` (`ichnos-svg`): Safe SVG parser, deterministic writer, and atomic file I/O.
- `geom/` (`ichnos-geom`): Ramer-Douglas-Peucker simplification and Schneider cubic Bézier fitting.
- `trace/` (`ichnos-trace`): Monochrome, Color, and Pixel Art / Spritesheet vectorization.
- `render/` (`ichnos-render`): Headless Qt6Gui rasterizer and SSIM evaluation.
- `cli/` (`ichnos-cli`): Headless CLI and batch processor.
- `bench/`: Reproducible performance benchmarks (`ichnos_bench`).
- `ai/`, `mcp/`, `gui/`: Upcoming phases (F6–F11).
- `docs/decisions/`: Architecture Decision Records (ADRs).
