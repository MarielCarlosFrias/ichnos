# Ichnos MCP Server (`ichnos-mcp`)

`ichnos-mcp` is a 100% offline **Model Context Protocol (MCP)** server speaking **JSON-RPC 2.0** over `stdin`/`stdout`. It exposes the exact same `ichnos-core`, `ichnos-svg`, `ichnos-trace`, and `ichnos-render` operations used by the GUI and CLI.

## Running

```bash
./build/release/mcp/ichnos-mcp
```

In headless environments without a display server, `ichnos-mcp` automatically sets `QT_QPA_PLATFORM=offscreen`.

## Protocol Methods
- `initialize` — Returns protocol version `2024-11-05` and server capabilities.
- `ping` — Health check.
- `tools/list` — Returns the full JSON Schema for all 23 tools.
- `tools/call` — Executes a tool and returns structured JSON (or base64 PNG for `render_preview`).

## Tools Summary
| Tool | Purpose |
|------|---------|
| `new_document` | Reset to a blank canvas (`width`, `height`) |
| `add_shape` | Add `rect`, `ellipse`, or `circle` with fill/stroke |
| `add_path` | Add a path from SVG `d` command string |
| `add_text` | Convert text into vector `PathData` curves |
| `add_component` | Insert ready-made `star`, `shield`, `eye`, `leaf`, or `arrow` |
| `edit_object` | Rename or toggle visibility by `id` |
| `delete_object` | Remove an object or group by `id` |
| `group` | Group multiple object IDs |
| `move`, `scale`, `rotate` | Affine transformations by `id` |
| `align`, `mirror` | Canvas alignment and horizontal/vertical mirroring |
| `set_style` | Update `fill`, `stroke`, `stroke_width`, `opacity` |
| `boolean_op` | `union`, `subtract`, `intersect`, or `xor` on two objects |
| `trace_image` | Vectorize a local PNG/JPG into the active document |
| `get_document` | Return object tree with IDs and bounding boxes |
| `render_preview` | Return base64-encoded PNG (`image/png`) for visual inspection |
| `validate` | Validate an SVG string or file against security/geometry rules |
| `undo`, `redo` | Step backward/forward in `CommandHistory` |
| `export_svg` | Export deterministic SVG string or write atomically to `path` |
| `get_palette_presets` | Return curated color palettes (`ichnos_cyan`, `nordic_minimal`, etc.) |
