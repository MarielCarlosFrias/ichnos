# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added
- **Phase 1 (Core & SVG I/O):**
  - `ichnos-core`: C++20 `Expected<T, Error>`, `Document` model (Rect, Ellipse, Path with Bézier segments, Group, linear/radial gradients, transforms, stable `ObjectId`s), and undo/redo `CommandHistory`.
  - `ichnos-svg`: Safe, zero-network SVG parser (strips `<script>`, `on*` attributes, `foreignObject`, external `href`, XXE/DOCTYPE; enforces file size, dimension, nesting depth, and node count limits), deterministic SVG writer with configurable precision, and atomic file write + autosave/recovery helpers.
  - Unit, round-trip, and security tests under CTest with ASan/UBSan.
  - Project scaffolding: `CMakePresets.json`, `.clang-format`, `.clang-tidy`, CI workflow, ADRs.
