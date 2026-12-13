# Ichnos (*ἴχνος* — "trace, track, footprint")

**Ichnos** is an open-source, 100% offline desktop application, CLI, and MCP server for **creating, editing, and vectorizing SVG** — built in C++20 and Qt 6 under GPL-3.0.

> *Vetorizar é traçar o rastro de uma imagem.* (Vectorizing is tracing the footprint of an image.)

## Status
Currently in **Phase 1** (`v0.1.0-dev`):
- `ichnos-core`: Document model, Bézier paths, gradients, transforms, stable `ObjectId`s, and command history (undo/redo).
- `ichnos-svg`: Safe, zero-network SVG parser & deterministic writer with atomic file I/O and autosave/recovery.

## Build & Test

```bash
cmake --preset asan-ubsan
cmake --build --preset asan-ubsan
ctest --preset asan-ubsan
```

## Architecture
- `core/` (`ichnos-core`): Pure C++20 document model and undo/redo commands (no widget dependencies).
- `svg/` (`ichnos-svg`): Safe SVG parser, deterministic writer, and atomic file I/O.
- `geom/`, `trace/`, `render/`, `ai/`, `cli/`, `mcp/`, `gui/`: Upcoming phases (F2–F11).
- `docs/decisions/`: Architecture Decision Records (ADRs).
