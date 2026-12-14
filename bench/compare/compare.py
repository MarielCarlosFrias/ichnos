#!/usr/bin/env python3
"""Reproducible vectorization benchmark: Ichnos vs Potrace vs VTracer vs Inkscape.

Runs every tool over the Stage-A test bank (tests/data), renders each resulting
SVG back to PNG at the source resolution, and computes the same metrics used by
the Stage-A baseline (IoU, Gaussian 11x11 SSIM, symmetric Hausdorff, node/path
counts, bytes, wall time). Writes results.csv / results.json and side-by-side
comparison images.

Usage:
    PYTHONPATH=build/audit-python python3 bench/compare/compare.py [--only case ...]

Tool invocations are fixed and documented; every output SVG is normalized
(raster <image> and <metadata> elements removed) before measuring.
"""
from __future__ import annotations

import argparse
import csv
import json
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
LOCAL_PACKAGES = REPO / "build" / "audit-python"
if LOCAL_PACKAGES.is_dir():
    sys.path.insert(0, str(LOCAL_PACKAGES))

import numpy as np
from PIL import Image, ImageDraw

sys.path.insert(0, str(REPO / "tests" / "data"))
import audit_baseline as ab  # reuse the Stage-A metric functions verbatim

DATA = REPO / "tests" / "data"
TOOLS = Path(os.environ.get("BENCH_TOOLS_DIR", "/tmp/bench-tools/root/usr/bin"))
INKSCAPE_LIB = Path(os.environ.get("BENCH_TOOLS_DIR", "/tmp/bench-tools/root/usr/lib/x86_64-linux-gnu"))

INITIALIZED = False

# ---------------------------------------------------------------- utilities

def env_for_inkscape() -> dict:
    env = dict(os.environ)
    env["LD_LIBRARY_PATH"] = str(INKSCAPE_LIB) + os.pathsep + str(TOOLS.parent / "lib")
    env["QT_QPA_PLATFORM"] = "offscreen"
    env["LC_ALL"] = "C"
    env["LANG"] = "C"
    return env


def run(cmd: list[str], env: dict | None = None, timeout: int = 300) -> tuple[int, float, str]:
    started = time.monotonic()
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True, env=env,
                              cwd=str(REPO), timeout=timeout, check=False)
        return proc.returncode, (time.monotonic() - started) * 1000.0, proc.stderr
    except subprocess.TimeoutExpired:
        return 124, (time.monotonic() - started) * 1000.0, "timeout"


def strip_svg_noise(svg_text: str) -> str:
    """Remove embedded raster images and metadata so metrics measure vectors."""
    text = re.sub(r"<image\b[^>]*/>", "", svg_text)
    text = re.sub(r"<image\b.*?</image>", "", text, flags=re.S)
    text = re.sub(r"<metadata\b.*?</metadata>", "", text, flags=re.S)
    text = re.sub(r"<metadata\b[^>]*/>", "", text)
    return text
    for parent in root.iter():
        for child in list(parent):
            tag = child.tag.rsplit("}", 1)[-1]
            if tag in ("image", "metadata"):
                parent.remove(child)
    return ET.tostring(root, encoding="unicode")


def count_svg_nodes(svg_text: str) -> dict:
    """Count vector complexity: path commands, path elements, fills."""
    paths = re.findall(r'<path\b[^>]*\bd="([^"]+)"', svg_text)
    commands = 0
    for d in paths:
        commands += len(re.findall(r"[MmLlHhVvCcSsQqTtAaZz]", d))
    fills = sorted(set(re.findall(r'fill\s*:\s*([^;"\s]+)', svg_text) +
                       re.findall(r'fill="([^"]+)"', svg_text)))
    groups = len(re.findall(r"<g\b", svg_text))
    rects = len(re.findall(r"<rect\b", svg_text))
    ellipses = len(re.findall(r"<(?:ellipse|circle)\b", svg_text))
    return {"path_elements": len(paths), "path_commands": commands,
            "group_elements": groups, "rect_elements": rects,
            "ellipse_elements": ellipses, "unique_fills": fills}


def render_png(svg_path: Path, png_path: Path, width: int, height: int) -> bool:
    import cairosvg
    try:
        cairosvg.svg2png(url=str(svg_path), write_to=str(png_path),
                         output_width=width, output_height=height,
                         background_color="white")
        return True
    except Exception as exc:  # noqa: BLE001 - report and continue
        print(f"    render failed: {exc}")
        return False


# ---------------------------------------------------------------- tools

def tool_ichnos(src: Path, out: Path, kind: str) -> tuple[bool, float, str]:
    cli = REPO / "build" / "release" / "cli" / "ichnos-cli"
    mode = {"color": "color", "mono": "mono", "sprite": "sprite"}[kind]
    cmd = [str(cli), "trace", str(src), "-o", str(out), "--preset",
           "sprite" if mode == "sprite" else "logo", "--mode", mode]
    if mode == "color":
        cmd.append("--auto-colors")
    code, ms, err = run(cmd)
    return code == 0, ms, err


def tool_potrace(src: Path, out: Path, kind: str, alphamax: str = "1.0",
                 turdsize: str = "10") -> tuple[bool, float, str]:
    """Potrace is B&W-only: binarize to PBM with PIL, then trace with Potrace."""
    from PIL import Image as PILImage
    pbm = out.with_suffix(".pbm")
    gray = PILImage.open(src).convert("L")
    gray = gray.point(lambda v: 0 if v < 128 else 255, mode="1")  # dark = black = foreground
    gray.save(pbm)
    ms0 = 0.0
    code, ms, err = run([str(TOOLS / "potrace"), "--svg", "--alphamax", alphamax,
                         "--turdsize", turdsize, "-o", str(out), str(pbm)])
    if code == 0:
        pbm.unlink(missing_ok=True)
    return code == 0, ms, err


def tool_vtracer(src: Path, out: Path, kind: str) -> tuple[bool, float, str]:
    """VTracer (defaults) via its Python bindings."""
    code = (
        "import sys;"
        "import vtracer;"
        "cfg = None;"
        "vtracer.convert_file(sys.argv[1], sys.argv[2], cfg);"
    )
    cmd = [sys.executable, "-c", code, str(src), str(out)]
    env = dict(os.environ)
    env["PYTHONPATH"] = str(LOCAL_PACKAGES)
    code_r, ms, err = run(cmd, env=env)
    return code_r == 0, ms, err


def tool_inkscape(src: Path, out: Path, kind: str, scans: int = 8) -> tuple[bool, float, str]:
    """Inkscape 1.4 headless Trace Bitmap (brightness scans) + delete raster."""
    tmp = out.with_suffix(".inkscape-raw.svg")
    scan_count = 2 if kind in ("mono", "sprite") else scans
    actions = (f"select-all;object-trace:{scan_count},0,1,1,4,1.0,1;"
               f"export-filename:{tmp};export-do")
    cmd = [str(TOOLS / "inkscape"), str(src), f"--actions={actions}"]
    code, ms, err = run(cmd, env=env_for_inkscape())
    if code != 0 or not tmp.is_file():
        return False, ms, err
    text = strip_svg_noise(tmp.read_text(encoding="utf-8", errors="replace"))
    out.write_text(text, encoding="utf-8")
    tmp.unlink(missing_ok=True)
    return True, ms, err


TOOLS_TABLE = [
    ("ichnos", tool_ichnos),
    ("potrace", tool_potrace),
    ("vtracer", tool_vtracer),
    ("inkscape", tool_inkscape),
]

CASES = [
    ("cursor_ai-color", "cursor_ai.jpg", "color"),
    ("cursor_ai-mono", "cursor_ai.jpg", "mono"),
    ("logo_color", "logo_color.png", "color"),
    ("logo_ai_gradient_text", "logo_ai_gradient_text.png", "color"),
    ("mascot_cartoon", "mascot_cartoon.png", "color"),
    ("icon_64", "icon_64.png", "color"),
    ("pixel_sprite_32", "pixel_sprite_32.png", "sprite"),
    ("pixel_sprite_x4", "pixel_sprite_x4.png", "sprite"),
    ("spritesheet", "spritesheet.png", "sprite"),
    ("pencil_sketch", "pencil_sketch.png", "mono"),
    ("photo_surrogate", "photo_surrogate.jpg", "color"),
]


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path,
                        default=REPO / "docs" / "audit" / "benchmark")
    parser.add_argument("--only", nargs="*", default=[])
    args = parser.parse_args()
    out_dir = args.output.resolve()
    svg_dir = out_dir / "svg"
    svg_dir.mkdir(parents=True, exist_ok=True)

    records = []
    for case, filename, kind in CASES:
        if args.only and case not in args.only:
            continue
        src = DATA / filename
        reference = Image.open(src)
        w, h = reference.size
        for tool_name, fn in TOOLS_TABLE:
            out_svg = svg_dir / f"{case}--{tool_name}.svg"
            print(f"[bench] {case} :: {tool_name}", flush=True)
            ok, ms, err = fn(src, out_svg, kind)
            rec = {"case": case, "tool": tool_name, "ok": ok, "wall_ms": round(ms, 1),
                   "source": filename}
            if not ok:
                rec["error"] = err[:400]
                records.append(rec)
                continue
            text = strip_svg_noise(out_svg.read_text(encoding="utf-8", errors="replace"))
            out_svg.write_text(text, encoding="utf-8")
            rec["svg_bytes"] = out_svg.stat().st_size
            rec.update(count_svg_nodes(text))
            png = svg_dir / f"{case}--{tool_name}.png"
            if render_png(out_svg, png, w, h):
                candidate = Image.open(png)
                rec["quality"] = ab.quality(reference, candidate,
                                           monochrome=(case.endswith("-mono")))
            records.append(rec)
            (out_dir / "results.json").write_text(json.dumps(
                {"program_revision": subprocess.check_output(
                    ["git", "rev-parse", "HEAD"], cwd=str(REPO), text=True).strip(),
                 "records": records}, indent=2) + "\n", encoding="utf-8")

    fields = ["case", "tool", "ok", "wall_ms", "svg_bytes", "path_elements",
              "path_commands", "group_elements", "rect_elements", "unique_fills",
              "iou", "ssim", "hausdorff_max_px", "hausdorff_mean_px", "error"]
    with (out_dir / "results.csv").open("w", newline="", encoding="utf-8") as handle:
        writer = csv.DictWriter(handle, fieldnames=fields, extrasaction="ignore")
        writer.writeheader()
        for rec in records:
            q = rec.get("quality", {})
            writer.writerow({
                "case": rec["case"], "tool": rec["tool"], "ok": rec["ok"],
                "wall_ms": rec["wall_ms"], "svg_bytes": rec.get("svg_bytes"),
                "path_elements": rec.get("path_elements"),
                "path_commands": rec.get("path_commands"),
                "group_elements": rec.get("group_elements"),
                "rect_elements": rec.get("rect_elements"),
                "unique_fills": ";".join(rec.get("unique_fills", [])),
                "iou": q.get("iou_foreground"), "ssim": q.get("ssim_gaussian_11x11"),
                "hausdorff_max_px": q.get("hausdorff_max_px"),
                "hausdorff_mean_px": q.get("hausdorff_mean_px"),
                "error": rec.get("error", ""),
            })

    print(f"Wrote {len(records)} benchmark records to {out_dir}")


if __name__ == "__main__":
    main()
