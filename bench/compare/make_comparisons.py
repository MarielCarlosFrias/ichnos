#!/usr/bin/env python3
"""Build side-by-side comparison sheets from the benchmark outputs."""
from __future__ import annotations

import csv
from pathlib import Path
from PIL import Image, ImageDraw

REPO = Path(__file__).resolve().parents[2]
BENCH = REPO / "docs" / "audit" / "benchmark"
SVG = BENCH / "svg"
TOOLS = ["ichnos", "potrace", "vtracer", "inkscape"]


def main() -> None:
    import json
    data = json.loads((BENCH / "results.json").read_text())
    rows = data["records"]
    cases = []
    for row in rows:
        if row["case"] not in cases:
            cases.append(row["case"])
    sheets = []
    for case in cases:
        tiles = []
        # original first
        src = REPO / "tests" / "data" / next(
            r["source"] for r in rows if r["case"] == case)
        orig = Image.open(src).convert("RGB")
        tiles.append((f"{case} — ORIGINAL", orig))
        for tool in TOOLS:
            png = SVG / f"{case}--{tool}.png"
            rec = next((r for r in rows if r["case"] == case and r["tool"] == tool), None)
            if png.is_file():
                label = tool
                if rec:
                    q = rec.get("quality") or {}
                    iou = q.get("iou_foreground")
                    if iou is not None:
                        label += "  IoU=%.3f  cmds=%s  %.1fKB  %sms" % (
                            iou, rec.get("path_commands"),
                            rec.get("svg_bytes", 0) / 1024.0, rec.get("wall_ms"))
                    else:
                        label += "  " + str(rec.get("error", ""))[:40]
                tiles.append((label, Image.open(png).convert("RGB")))
        w, h = tiles[0][1].size
        scale = min(1.0, 420 / max(w, h))
        tw, th = int(w * scale), int(h * scale)
        header = 22
        cols = 3
        rows_n = (len(tiles) + cols - 1) // cols
        sheet = Image.new("RGB", (cols * tw + (cols + 1) * 8,
                                  rows_n * (th + header) + (rows_n + 1) * 8),
                          (24, 26, 30))
        draw = ImageDraw.Draw(sheet)
        for i, (label, img) in enumerate(tiles):
            r, c = divmod(i, cols)
            x = 8 + c * (tw + 8)
            y = 8 + r * (th + header + 8)
            draw.rectangle([x, y, x + tw, y + th], fill=(255, 255, 255))
            sheet.paste(img.resize((tw, th)), (x, y))
            draw.text((x + 2, y + th + 4), label[:78], fill=(235, 235, 235))
        out = BENCH / f"compare-{case}.png"
        sheet.save(out)
        sheets.append(out)
    print(f"wrote {len(sheets)} comparison sheets")


if __name__ == "__main__":
    main()
