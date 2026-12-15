#!/usr/bin/env python3
"""Run and measure the unmodified Ichnos Stage-A vectorization baseline.

The script adds no instrumentation to the program. It records process wall time,
peak RSS, core-reported trace time, deterministic repetition, SVG complexity,
foreground IoU, symmetric boundary Hausdorff distance, and conventional grayscale
SSIM (Gaussian 11x11, sigma 1.5). Per-stage core timings are unavailable in v1.0.0.
"""
from __future__ import annotations

import argparse
import csv
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import time
import xml.etree.ElementTree as ET

REPO = Path(__file__).resolve().parents[2]
LOCAL_PACKAGES = REPO / "build" / "audit-python"
if LOCAL_PACKAGES.is_dir():
    sys.path.insert(0, str(LOCAL_PACKAGES))

import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage

DATA = REPO / "tests" / "data"
CASES = [
    ("cursor_ai-color", "cursor_ai.jpg", ["--preset", "logo", "--mode", "color", "--auto-colors"]),
    ("cursor_ai-mono", "cursor_ai.jpg", ["--mode", "mono", "--preset", "logo"]),
    ("cursor_ai-mono-proper-order", "cursor_ai.jpg", ["--mode", "mono", "--preset", "logo"]),
    ("cursor_surrogate-mono", "cursor_surrogate.jpg", ["--mode", "mono", "--preset", "logo"]),
    ("cursor_surrogate-color", "cursor_surrogate.jpg", ["--preset", "logo", "--mode", "color", "--auto-colors"]),
    ("logo_color", "logo_color.png", ["--preset", "logo", "--mode", "color", "--auto-colors"]),
    ("logo_ai_gradient_text", "logo_ai_gradient_text.png", ["--preset", "logo", "--mode", "color", "--auto-colors"]),
    ("mascot_cartoon", "mascot_cartoon.png", ["--preset", "logo", "--mode", "color", "--auto-colors"]),
    ("icon_64", "icon_64.png", ["--preset", "icon", "--mode", "color", "--auto-colors"]),
    ("pixel_sprite_32", "pixel_sprite_32.png", ["--preset", "sprite", "--mode", "sprite"]),
    ("pixel_sprite_x4", "pixel_sprite_x4.png", ["--preset", "sprite", "--mode", "sprite"]),
    ("pixel_sprite_x8", "pixel_sprite_x8.png", ["--preset", "sprite", "--mode", "sprite"]),
    ("spritesheet", "spritesheet.png", ["--preset", "sprite", "--mode", "sprite"]),
    ("pencil_sketch", "pencil_sketch.png", ["--preset", "sketch", "--mode", "centerline"]),
    ("photo_surrogate", "photo_surrogate.jpg", ["--preset", "logo", "--mode", "color", "--auto-colors"]),
]


def parse_time(path: Path) -> dict[str, float | int | None]:
    text = path.read_text(encoding="utf-8", errors="replace") if path.exists() else ""
    patterns = {
        "wall_ms": (r"Elapsed \(wall clock\) time \(h:mm:ss or m:ss\):\s*([0-9:.]+)", "time"),
        "max_rss_kib": (r"Maximum resident set size \(kbytes\):\s*(\d+)", "int"),
        "cpu_percent": (r"Percent of CPU this job got:\s*(\d+)%", "int"),
        "major_faults": (r"Major \(requiring I/O\) page faults:\s*(\d+)", "int"),
        "minor_faults": (r"Minor \(reclaiming a frame\) page faults:\s*(\d+)", "int"),
        "voluntary_context_switches": (r"Voluntary context switches:\s*(\d+)", "int"),
        "involuntary_context_switches": (r"Involuntary context switches:\s*(\d+)", "int"),
    }
    result: dict[str, float | int | None] = {}
    for key, (pattern, kind) in patterns.items():
        match = re.search(pattern, text)
        if not match:
            result[key] = None
        elif kind == "int":
            result[key] = int(match.group(1))
        else:
            parts = [float(value) for value in match.group(1).split(":")]
            seconds = 0.0
            for part in parts:
                seconds = seconds * 60 + part
            result[key] = round(seconds * 1000, 3)
    result["time_log"] = text
    return result


def run_process(command: list[str], stem: Path, timeout: int = 240) -> dict:
    time_log = stem.with_suffix(".time.txt")
    timed = ["/usr/bin/time", "-v", "-o", str(time_log), *command]
    started = time.monotonic()
    try:
        completed = subprocess.run(timed, cwd=REPO, text=True, capture_output=True,
                                   timeout=timeout, check=False)
        result = {"command": command, "exit_code": completed.returncode,
                  "stdout": completed.stdout, "stderr": completed.stderr,
                  "python_wall_ms": round((time.monotonic() - started) * 1000, 3)}
    except subprocess.TimeoutExpired as exc:
        result = {"command": command, "exit_code": 124,
                  "stdout": exc.stdout or "", "stderr": str(exc),
                  "python_wall_ms": round((time.monotonic() - started) * 1000, 3)}
    result.update(parse_time(time_log))
    stem.with_suffix(".stdout.txt").write_text(str(result["stdout"]), encoding="utf-8")
    stem.with_suffix(".stderr.txt").write_text(str(result["stderr"]), encoding="utf-8")
    return result


def rgba(image: Image.Image, background: tuple[int, int, int] = (255, 255, 255)) -> np.ndarray:
    converted = image.convert("RGBA")
    base = Image.new("RGBA", converted.size, (*background, 255))
    return np.asarray(Image.alpha_composite(base, converted).convert("RGB"), dtype=np.float64)


def estimated_background(array: np.ndarray) -> np.ndarray:
    patches = [array[:5, :5], array[:5, -5:], array[-5:, :5], array[-5:, -5:]]
    pixels = np.concatenate([patch.reshape(-1, 3) for patch in patches], axis=0)
    return np.median(pixels, axis=0)


def masks(reference: Image.Image, candidate: Image.Image, monochrome: bool) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    ref_rgba = np.asarray(reference.convert("RGBA"), dtype=np.float64)
    background = estimated_background(rgba(reference))
    ref_composited = rgba(reference, tuple(int(v) for v in background))
    out_composited = rgba(candidate, tuple(int(v) for v in background))
    has_transparency = bool(np.any(ref_rgba[..., 3] < 128))
    if has_transparency:
        ref_mask = ref_rgba[..., 3] >= 128
        out_rgba = np.asarray(candidate.convert("RGBA"), dtype=np.float64)
        out_mask = out_rgba[..., 3] >= 128
    elif monochrome:
        ref_mask = np.mean(ref_composited, axis=2) < 128
        out_mask = np.mean(out_composited, axis=2) < 128
    else:
        ref_mask = np.linalg.norm(ref_composited - background, axis=2) > 32
        out_mask = np.linalg.norm(out_composited - background, axis=2) > 32
    return ref_mask, out_mask, background


def otsu_threshold(values: np.ndarray) -> float:
    vmax = float(values.max()) + 1e-9
    hist, _ = np.histogram(values.ravel(), bins=256, range=(0.0, vmax))
    total = hist.sum()
    centers = (np.arange(256, dtype=np.float64) + 0.5) * (vmax / 256)
    sum_all = float((hist * centers).sum())
    sum_b, weight_b, best, best_t = 0.0, 0, -1.0, 0.0
    for i in range(256):
        weight_b += int(hist[i])
        if weight_b == 0:
            continue
        weight_f = total - weight_b
        if weight_f == 0:
            break
        sum_b += hist[i] * centers[i]
        mean_b, mean_f = sum_b / weight_b, (sum_all - sum_b) / weight_f
        variance = weight_b * weight_f * (mean_b - mean_f) ** 2
        if variance > best:
            best, best_t = variance, centers[i]
    return best_t


def half_foreground_mask(distances: np.ndarray) -> np.ndarray:
    """50% contour of a distance-from-background field: foreground is split from
    background by Otsu; the threshold is half the median foreground distance, the
    50% coverage level for blends linear in distance (anti-aliased edges)."""
    if not np.any(distances):
        return distances > 0.0
    threshold = otsu_threshold(distances)
    foreground = distances[distances > threshold]
    if foreground.size == 0:
        return distances > threshold
    return distances > np.median(foreground) / 2.0


def background_distance_masks(reference: Image.Image, candidate: Image.Image) -> tuple[np.ndarray, np.ndarray]:
    background = estimated_background(rgba(reference))
    ref_composited = rgba(reference, tuple(int(v) for v in background))
    out_composited = rgba(candidate, tuple(int(v) for v in background))
    ref_dist = np.linalg.norm(ref_composited - background, axis=2)
    out_dist = np.linalg.norm(out_composited - background, axis=2)
    return half_foreground_mask(ref_dist), half_foreground_mask(out_dist)


def masks50(reference: Image.Image, candidate: Image.Image, monochrome: bool) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """The 50%-metric masks: for colour content the 50% coverage contour of the
    distance-to-background field (Otsu to separate classes, then half the median
    foreground distance); for monochrome content the mid-grey luminance contour,
    which is the same 50% coverage level for linear blends."""
    ref_rgba = np.asarray(reference.convert("RGBA"), dtype=np.float64)
    if np.any(ref_rgba[..., 3] < 128):
        ref_mask = ref_rgba[..., 3] >= 128
        out_rgba = np.asarray(candidate.convert("RGBA"), dtype=np.float64)
        out_mask = out_rgba[..., 3] >= 128
        background = estimated_background(rgba(reference))
        return ref_mask, out_mask, background
    if monochrome:
        return masks(reference, candidate, True)
    background = estimated_background(rgba(reference))
    ref_mask, out_mask = background_distance_masks(reference, candidate)
    return ref_mask, out_mask, background


def boundary(mask: np.ndarray) -> np.ndarray:
    return np.logical_xor(mask, ndimage.binary_erosion(mask, structure=np.ones((3, 3)),
                                                       border_value=0))


def directed_distances(source: np.ndarray, target: np.ndarray) -> np.ndarray:
    if not np.any(source):
        return np.array([], dtype=np.float64)
    if not np.any(target):
        return np.array([math_diagonal(source.shape)], dtype=np.float64)
    distance = ndimage.distance_transform_edt(~target)
    return distance[source]


def math_diagonal(shape: tuple[int, int]) -> float:
    return float(np.hypot(shape[0], shape[1]))


def ssim(reference: Image.Image, candidate: Image.Image) -> float:
    ref = rgba(reference)
    out = rgba(candidate)
    ref_gray = ref[..., 0] * 0.2126 + ref[..., 1] * 0.7152 + ref[..., 2] * 0.0722
    out_gray = out[..., 0] * 0.2126 + out[..., 1] * 0.7152 + out[..., 2] * 0.0722
    filter_args = {"sigma": 1.5, "radius": 5, "mode": "reflect"}
    mu_ref = ndimage.gaussian_filter(ref_gray, **filter_args)
    mu_out = ndimage.gaussian_filter(out_gray, **filter_args)
    mu_ref2 = mu_ref * mu_ref
    mu_out2 = mu_out * mu_out
    mu_cross = mu_ref * mu_out
    sigma_ref = ndimage.gaussian_filter(ref_gray * ref_gray, **filter_args) - mu_ref2
    sigma_out = ndimage.gaussian_filter(out_gray * out_gray, **filter_args) - mu_out2
    sigma_cross = ndimage.gaussian_filter(ref_gray * out_gray, **filter_args) - mu_cross
    c1 = (0.01 * 255) ** 2
    c2 = (0.03 * 255) ** 2
    score = ((2 * mu_cross + c1) * (2 * sigma_cross + c2)) / (
        (mu_ref2 + mu_out2 + c1) * (sigma_ref + sigma_out + c2))
    return float(np.mean(score))


def iou_and_hausdorff(ref_mask: np.ndarray, out_mask: np.ndarray) -> dict:
    intersection = np.logical_and(ref_mask, out_mask).sum()
    union = np.logical_or(ref_mask, out_mask).sum()
    ref_boundary = boundary(ref_mask)
    out_boundary = boundary(out_mask)
    forward = directed_distances(ref_boundary, out_boundary)
    backward = directed_distances(out_boundary, ref_boundary)
    distances = np.concatenate([forward, backward])
    return {
        "iou": float(intersection / union) if union else 1.0,
        "hausdorff_max_px": float(distances.max()) if distances.size else 0.0,
        "hausdorff_mean_px": float(distances.mean()) if distances.size else 0.0,
    }


def quality(reference: Image.Image, candidate: Image.Image, monochrome: bool) -> dict:
    ref_mask, out_mask, background = masks(reference, candidate, monochrome)
    legacy = iou_and_hausdorff(ref_mask, out_mask)
    ref_mask_50, out_mask_50, _ = masks50(reference, candidate, monochrome)
    fifty = iou_and_hausdorff(ref_mask_50, out_mask_50)
    labels, components = ndimage.label(out_mask, structure=np.ones((3, 3)))
    areas = np.bincount(labels.ravel())[1:] if components else np.array([], dtype=int)
    return {
        "iou_foreground": legacy["iou"],
        "ssim_gaussian_11x11": ssim(reference, candidate),
        "hausdorff_max_px": legacy["hausdorff_max_px"],
        "hausdorff_mean_px": legacy["hausdorff_mean_px"],
        "iou_foreground_50": fifty["iou"],
        "hausdorff_max_px_50": fifty["hausdorff_max_px"],
        "hausdorff_mean_px_50": fifty["hausdorff_mean_px"],
        "reference_foreground_pixels": int(ref_mask.sum()),
        "output_foreground_pixels": int(out_mask.sum()),
        "output_components_8_connected": int(components),
        "output_components_area_lt_6": int(np.count_nonzero(areas < 6)),
        "estimated_background_rgb": [round(float(value), 3) for value in background],
        "mask_definition": "alpha>=128" if np.any(np.asarray(reference.convert("RGBA"))[..., 3] < 128)
                           else ("luminance<128" if monochrome else "RGB distance from corner median>32"),
        "mask50_definition": "alpha>=128 (transparency) / luminance<128 (mono) / 50% of Otsu-split distance-to-background (colour)",
    }


def svg_counts(path: Path) -> dict:
    root = ET.parse(path).getroot()
    elements = list(root.iter())
    local = lambda tag: tag.rsplit("}", 1)[-1]
    fills = set()
    strokes = set()
    for element in elements:
        if "fill" in element.attrib:
            fills.add(element.attrib["fill"])
        if "stroke" in element.attrib:
            strokes.add(element.attrib["stroke"])
        style = element.attrib.get("style", "")
        for declaration in style.split(";"):
            key, _, value = declaration.partition(":")
            if key.strip() == "fill":
                fills.add(value.strip())
            if key.strip() == "stroke":
                strokes.add(value.strip())
    return {
        "actual_svg_bytes": path.stat().st_size,
        "path_elements": sum(local(element.tag) == "path" for element in elements),
        "group_elements": sum(local(element.tag) == "g" for element in elements),
        "rect_elements": sum(local(element.tag) == "rect" for element in elements),
        "ellipse_elements": sum(local(element.tag) in {"ellipse", "circle"} for element in elements),
        "unique_fill_values": sorted(fills),
        "unique_stroke_values": sorted(strokes),
        "sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
    }


def comparison(reference: Image.Image, candidate: Image.Image, path: Path, title: str) -> None:
    ref = reference.convert("RGB")
    out = candidate.convert("RGBA")
    white = Image.new("RGBA", out.size, (255, 255, 255, 255))
    out = Image.alpha_composite(white, out).convert("RGB")
    header = 30
    result = Image.new("RGB", (ref.width * 2, ref.height + header), (31, 34, 40))
    result.paste(ref, (0, header))
    result.paste(out, (ref.width, header))
    draw = ImageDraw.Draw(result)
    draw.text((10, 9), f"ORIGINAL — {title}", fill=(240, 240, 240))
    draw.text((ref.width + 10, 9), "ICHNOS BASELINE", fill=(240, 240, 240))
    result.save(path)


def last_json(stdout: str) -> dict:
    for line in reversed(stdout.splitlines()):
        try:
            value = json.loads(line)
            if isinstance(value, dict):
                return value
        except json.JSONDecodeError:
            continue
    return {}


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--cli", type=Path, default=REPO / "build/release/cli/ichnos-cli")
    parser.add_argument("--output", type=Path, default=REPO / "docs/audit/baseline")
    parser.add_argument("--only", nargs="*", default=[])
    args = parser.parse_args()
    cli = args.cli.resolve()
    output = args.output.resolve()
    logs = output / "logs"
    output.mkdir(parents=True, exist_ok=True)
    logs.mkdir(parents=True, exist_ok=True)
    if not cli.is_file():
        raise SystemExit(f"CLI not found: {cli}")
    if not Path("/usr/bin/time").is_file():
        raise SystemExit("/usr/bin/time is required for peak RSS")

    records = []
    for name, filename, options in CASES:
        if args.only and name not in args.only:
            continue
        print(f"[baseline] {name}", flush=True)
        source = DATA / filename
        svg = output / f"{name}.svg"
        repeat_svg = output / f"{name}.repeat.svg"
        rendered = output / f"{name}.png"
        trace = run_process([str(cli), "trace", str(source), "-o", str(svg), *options,
                             "--metrics", "--json"], logs / name)
        record = {"case": name, "source": filename, "options": options,
                  "trace": trace, "trace_json": last_json(str(trace["stdout"]))}
        if trace["exit_code"] == 0 and svg.is_file():
            repeat = run_process([str(cli), "trace", str(source), "-o", str(repeat_svg), *options,
                                  "--json"], logs / f"{name}-repeat")
            record["deterministic"] = (repeat["exit_code"] == 0 and repeat_svg.is_file()
                                       and svg.read_bytes() == repeat_svg.read_bytes())
            record["repeat_sha256"] = (hashlib.sha256(repeat_svg.read_bytes()).hexdigest()
                                       if repeat_svg.is_file() else None)
            repeat_svg.unlink(missing_ok=True)
            reference = Image.open(source)
            render = run_process([str(cli), "render", str(svg), "-o", str(rendered),
                                  "--width", str(reference.width), "--height", str(reference.height)],
                                 logs / f"{name}-render")
            record["render"] = render
            if render["exit_code"] == 0 and rendered.is_file():
                candidate = Image.open(rendered)
                started = time.monotonic()
                record["quality"] = quality(reference, candidate, name.endswith("-mono") or name.endswith("-mono-proper-order"))
                record["quality"]["metric_wall_ms"] = round((time.monotonic() - started) * 1000, 3)
                comparison(reference, candidate, output / f"{name}-comparison.png", name)
            record["svg"] = svg_counts(svg)
        records.append(record)
        (output / "baseline.json").write_text(json.dumps({
            "schema": 1,
            "program_revision": subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=REPO,
                                                         text=True).strip(),
            "python": sys.version,
            "platform": platform.platform(),
            "numpy": np.__version__,
            "pillow": Image.__version__,
            "scipy": __import__("scipy").__version__,
            "cursor_ai_original_available": True,
            "method": {
                "ssim": "grayscale Rec.709 luma, Gaussian 11x11 sigma=1.5, K1=.01 K2=.03, white composite",
                "hausdorff": "symmetric directed distances between 8-connected foreground boundaries; max and pooled mean",
                "time": "GNU time process wall and Ichnos core-reported trace elapsed; per-stage timings unavailable",
                "memory": "GNU time maximum resident set size of each CLI process",
            },
            "records": records,
        }, indent=2) + "\n", encoding="utf-8")

    fields = ["case", "nodes", "paths", "colors", "svg_bytes", "core_ms", "wall_ms", "max_rss_kib",
              "iou", "ssim", "hausdorff_max_px", "hausdorff_mean_px",
              "iou_50", "hausdorff_max_px_50", "hausdorff_mean_px_50",
              "components", "tiny_components",
              "deterministic", "exit_code"]
    with (output / "baseline.csv").open("w", newline="", encoding="utf-8") as handle:
        writer = csv.DictWriter(handle, fieldnames=fields)
        writer.writeheader()
        for record in records:
            stats = record.get("trace_json", {})
            metric = record.get("quality", {})
            writer.writerow({
                "case": record["case"], "nodes": stats.get("nodes"), "paths": stats.get("paths"),
                "colors": stats.get("colors"), "svg_bytes": stats.get("svg_bytes"),
                "core_ms": stats.get("elapsed_ms"), "wall_ms": record["trace"].get("wall_ms"),
                "max_rss_kib": record["trace"].get("max_rss_kib"),
                "iou": metric.get("iou_foreground"), "ssim": metric.get("ssim_gaussian_11x11"),
                "hausdorff_max_px": metric.get("hausdorff_max_px"),
                "hausdorff_mean_px": metric.get("hausdorff_mean_px"),
                "iou_50": metric.get("iou_foreground_50"),
                "hausdorff_max_px_50": metric.get("hausdorff_max_px_50"),
                "hausdorff_mean_px_50": metric.get("hausdorff_mean_px_50"),
                "components": metric.get("output_components_8_connected"),
                "tiny_components": metric.get("output_components_area_lt_6"),
                "deterministic": record.get("deterministic"), "exit_code": record["trace"]["exit_code"],
            })
    print(f"Wrote {len(records)} baseline records to {output}")


if __name__ == "__main__":
    main()
