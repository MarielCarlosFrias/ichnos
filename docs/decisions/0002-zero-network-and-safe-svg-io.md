# ADR 0002: Zero-Network Policy and Safe SVG I/O

- **Status:** Accepted
- **Date:** 2026-12-13

## Context
Ichnos treats all input files (SVG, raster images, project files, ONNX models) as untrusted and must never access the network at runtime.

## Decision
1. **Strict Resource Limits:** `SvgLimits` caps file size (default 16 MiB), canvas dimensions (default 32768 px), nesting depth (default 64), and total node count (default 100,000). Exceeding any limit fails immediately with a clear `Error`.
2. **Sanitization on Import:** The SVG parser rejects `<!DOCTYPE` / `<!ENTITY` (XXE prevention), strips `<script>`, `<foreignObject>`, `on*` event handler attributes, and any `href`/`xlink:href` pointing to non-local (`http:`, `https:`, `file:`, `data:` except safe inline if explicitly allowed, `javascript:`) targets.
3. **Path Traversal Guard:** File I/O validates paths and rejects `..` traversal when resolving relative paths within constrained directories.
4. **Atomic Writes & Autosave:** Writing files uses a temporary file in the same directory followed by atomic `rename`, preventing partial writes or user data corruption on crash.

## Consequences
- Malicious or malformed SVGs cannot trigger XXE, script injection, unbounded memory growth, or stack overflow.
- Deterministic output: identical `Document` + identical `SvgWriteOptions` always produce byte-for-byte identical SVG.
