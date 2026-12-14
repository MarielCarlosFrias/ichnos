#!/usr/bin/env python3
"""Generate the deterministic, synthetic Stage-A audit corpus.

No source image is downloaded. In particular, cursor_ai.jpg is a surrogate for the
missing user-supplied original and must not be presented as that original.
Requires only Pillow and NumPy.
"""
from __future__ import annotations

import hashlib
import json
import math
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent
SCALE = 4
BLACK = (20, 22, 25, 255)
WHITE = (255, 255, 255, 255)


def scaled_points(points: list[tuple[float, float]]) -> list[tuple[int, int]]:
    return [(round(x * SCALE), round(y * SCALE)) for x, y in points]


def scaled_box(box: tuple[float, float, float, float]) -> tuple[int, int, int, int]:
    return tuple(round(value * SCALE) for value in box)  # type: ignore[return-value]


def canvas(size: tuple[int, int], color=WHITE) -> tuple[Image.Image, ImageDraw.ImageDraw]:
    image = Image.new("RGBA", (size[0] * SCALE, size[1] * SCALE), color)
    return image, ImageDraw.Draw(image)


def finish(image: Image.Image, size: tuple[int, int]) -> Image.Image:
    return image.resize(size, Image.Resampling.LANCZOS)


def font(size: int, bold: bool = False) -> ImageFont.FreeTypeFont | ImageFont.ImageFont:
    name = "DejaVuSans-Bold.ttf" if bold else "DejaVuSans.ttf"
    path = Path("/usr/share/fonts/truetype/dejavu") / name
    try:
        return ImageFont.truetype(str(path), size * SCALE)
    except OSError:
        return ImageFont.load_default()


def save(image: Image.Image, name: str, **kwargs) -> None:
    image.save(ROOT / name, **kwargs)


def make_cursor() -> None:
    size = (1408, 768)
    image, draw = canvas(size)
    points = [(500, 60), (500, 580), (620, 465), (710, 660),
              (785, 620), (695, 440), (880, 440)]
    scaled = scaled_points(points)
    draw.polygon(scaled, fill=WHITE)
    draw.line(scaled + [scaled[0]], fill=BLACK, width=30 * SCALE, joint="curve")
    # JPEG artifacts are intentional: this is the difficult, noisy P&B case.
    save(finish(image, size).convert("RGB"), "cursor_ai.jpg", quality=88,
         subsampling=0, optimize=False)


def make_color_logo() -> None:
    size = (512, 512)
    image, draw = canvas(size)
    draw.polygon(scaled_points([(256, 42), (438, 112), (410, 346), (256, 468),
                                (102, 346), (74, 112)]), fill=(29, 53, 102, 255))
    draw.ellipse(scaled_box((126, 112, 386, 372)), fill=(28, 181, 169, 255))
    draw.polygon(scaled_points([(256, 128), (286, 215), (380, 218), (307, 275),
                                (333, 366), (256, 314), (179, 366), (205, 275),
                                (132, 218), (226, 215)]), fill=(250, 193, 55, 255))
    draw.rounded_rectangle(scaled_box((188, 386, 324, 420)), radius=12 * SCALE,
                           fill=(231, 80, 74, 255))
    save(finish(image, size), "logo_color.png")


def make_gradient_logo() -> None:
    size = (768, 512)
    image, draw = canvas(size, WHITE)
    x0, y0, x1, y1 = scaled_box((54, 74, 714, 422))
    for x in range(x0, x1):
        t = (x - x0) / max(1, x1 - x0 - 1)
        color = (round(103 + 20 * t), round(67 + 130 * t), round(214 - 30 * t), 255)
        draw.line((x, y0, x, y1), fill=color)
    mask = Image.new("L", image.size, 0)
    ImageDraw.Draw(mask).rounded_rectangle(scaled_box((54, 74, 714, 422)),
                                           radius=54 * SCALE, fill=255)
    background = Image.new("RGBA", image.size, WHITE)
    image = Image.composite(image, background, mask)
    draw = ImageDraw.Draw(image)
    text = "ICHNOS"
    fnt = font(94, bold=True)
    bounds = draw.textbbox((0, 0), text, font=fnt)
    draw.text(((size[0] * SCALE - (bounds[2] - bounds[0])) / 2, 154 * SCALE),
              text, font=fnt, fill=WHITE)
    small = "TRACE  /  CREATE"
    small_font = font(24)
    bounds = draw.textbbox((0, 0), small, font=small_font)
    draw.text(((size[0] * SCALE - (bounds[2] - bounds[0])) / 2, 290 * SCALE),
              small, font=small_font, fill=(237, 245, 255, 255))
    save(finish(image, size), "logo_ai_gradient_text.png")


def make_mascot() -> None:
    size = (640, 640)
    image, draw = canvas(size)
    # Ears and head use a thick, genuinely black contour to expose corner defects.
    draw.polygon(scaled_points([(130, 242), (112, 66), (258, 154)]),
                 fill=(232, 129, 54, 255), outline=BLACK, width=12 * SCALE)
    draw.polygon(scaled_points([(510, 242), (528, 66), (382, 154)]),
                 fill=(232, 129, 54, 255), outline=BLACK, width=12 * SCALE)
    draw.ellipse(scaled_box((108, 126, 532, 554)), fill=(239, 143, 62, 255),
                 outline=BLACK, width=14 * SCALE)
    draw.ellipse(scaled_box((170, 250, 470, 516)), fill=(255, 225, 174, 255))
    for cx in (232, 408):
        draw.ellipse(scaled_box((cx - 48, 244, cx + 48, 348)), fill=WHITE,
                     outline=BLACK, width=9 * SCALE)
        draw.ellipse(scaled_box((cx - 13, 272, cx + 13, 324)), fill=BLACK)
    draw.polygon(scaled_points([(292, 352), (348, 352), (320, 390)]), fill=BLACK)
    draw.arc(scaled_box((254, 360, 320, 432)), 0, 105, fill=BLACK, width=7 * SCALE)
    draw.arc(scaled_box((320, 360, 386, 432)), 75, 180, fill=BLACK, width=7 * SCALE)
    draw.polygon(scaled_points([(160, 506), (480, 506), (438, 604), (206, 604)]),
                 fill=(39, 139, 180, 255), outline=BLACK, width=11 * SCALE)
    save(finish(image, size), "mascot_cartoon.png")


def make_icon() -> None:
    size = (64, 64)
    image, draw = canvas(size)
    draw.rounded_rectangle(scaled_box((4, 4, 60, 60)), radius=14 * SCALE,
                           fill=(27, 39, 61, 255))
    draw.polygon(scaled_points([(32, 9), (39, 25), (56, 27), (43, 38),
                                (47, 55), (32, 46), (17, 55), (21, 38),
                                (8, 27), (25, 25)]), fill=(70, 213, 190, 255))
    draw.ellipse(scaled_box((27, 27, 37, 37)), fill=(255, 205, 71, 255))
    save(finish(image, size), "icon_64.png")


PIXEL_ROWS = [
    "." * 16,
    "." * 5 + "K" * 6 + "." * 5,
    "." * 4 + "K" + "O" * 6 + "K" + "." * 4,
    "." * 3 + "K" + "O" * 8 + "K" + "." * 3,
    "." * 3 + "K" + "OOKOOKOO" + "K" + "." * 3,
    "." * 3 + "K" + "O" * 8 + "K" + "." * 3,
    "." * 3 + "K" + "OOCCCCOO" + "K" + "." * 3,
    "." * 4 + "K" + "O" * 6 + "K" + "." * 4,
    "." * 5 + "K" + "C" * 4 + "K" + "." * 5,
    "." * 4 + "K" + "C" * 6 + "K" + "." * 4,
    "." * 3 + "K" + "CCBCCBCC" + "K" + "." * 3,
    "." * 3 + "K" + "CCBCCBCC" + "K" + "." * 3,
    "." * 4 + "K" + "C" * 6 + "K" + "." * 4,
    "." * 4 + "K.K..K.K" + "." * 4,
    "." * 3 + "KK.K..K.KK" + "." * 3,
    "." * 16,
]
PALETTE = {".": (0, 0, 0, 0), "K": (24, 25, 32, 255),
           "O": (237, 144, 60, 255), "C": (42, 168, 157, 255),
           "B": (250, 210, 77, 255)}


def pixel_sprite(frame: int = 0) -> Image.Image:
    image = Image.new("RGBA", (16, 16), (0, 0, 0, 0))
    pixels = image.load()
    for y, row in enumerate(PIXEL_ROWS):
        if len(row) != 16:
            raise RuntimeError(f"Invalid pixel-art row {y}: {len(row)}")
        for x, key in enumerate(row):
            color = PALETTE[key]
            if frame and key == "C":
                color = (42 + frame * 20, 168 - frame * 12, 157 + frame * 10, 255)
            pixels[x, y] = color
    return image.resize((32, 32), Image.Resampling.NEAREST)


def make_pixels() -> None:
    sprite = pixel_sprite()
    save(sprite, "pixel_sprite_32.png")
    save(sprite.resize((128, 128), Image.Resampling.NEAREST), "pixel_sprite_x4.png")
    save(sprite.resize((256, 256), Image.Resampling.NEAREST), "pixel_sprite_x8.png")
    sheet = Image.new("RGBA", (176, 48), (0, 0, 0, 0))
    for index in range(4):
        sheet.alpha_composite(pixel_sprite(index), (index * 48, 8))
    save(sheet, "spritesheet.png")


def make_sketch() -> None:
    size = (800, 600)
    rng = np.random.default_rng(20261214)
    base = np.clip(rng.normal(244, 2.0, (size[1], size[0], 1)), 0, 255)
    rgb = np.repeat(base, 3, axis=2).astype(np.uint8)
    image = Image.fromarray(rgb, "RGB").convert("RGBA")
    draw = ImageDraw.Draw(image)
    # A deterministic pencil-like contour and construction/hatching lines.
    for offset in range(3):
        points = []
        for i in range(181):
            angle = math.radians(i * 2)
            x = 400 + (238 + offset) * math.cos(angle)
            y = 300 + (178 + offset) * math.sin(angle)
            points.append((x + rng.normal(0, 0.7), y + rng.normal(0, 0.7)))
        draw.line(points, fill=(74 + offset * 13, 72 + offset * 13, 70 + offset * 13, 255),
                  width=1)
    for i in range(23):
        x = 240 + i * 14
        draw.line((x, 390, x + 105, 490), fill=(132, 130, 124, 255), width=1)
    draw.line([(270, 290), (340, 260), (385, 292)], fill=(65, 64, 62, 255), width=2)
    draw.line([(415, 292), (462, 260), (530, 290)], fill=(65, 64, 62, 255), width=2)
    draw.arc((340, 315, 460, 410), 15, 165, fill=(76, 74, 70, 255), width=2)
    save(image.convert("RGB"), "pencil_sketch.png")


def make_photo() -> None:
    size = (640, 480)
    rng = np.random.default_rng(1408)
    yy, xx = np.mgrid[0:size[1], 0:size[0]]
    sky = np.zeros((size[1], size[0], 3), dtype=np.float64)
    t = (yy / size[1])[..., None]
    sky[:] = np.array([110, 166, 214]) * (1 - t) + np.array([225, 205, 164]) * t
    for grid_size, amplitude in ((8, 20), (24, 12), (80, 7), (240, 3)):
        grid = rng.normal(0, amplitude, (grid_size, grid_size))
        layer = Image.fromarray(np.clip(grid + 128, 0, 255).astype(np.uint8)).resize(
            size, Image.Resampling.BICUBIC)
        sky += (np.asarray(layer, dtype=np.float64) - 128)[..., None]
    image = Image.fromarray(np.clip(sky, 0, 255).astype(np.uint8), "RGB")
    draw = ImageDraw.Draw(image)
    draw.polygon([(0, 320), (85, 225), (145, 286), (248, 150), (360, 296),
                  (458, 195), (565, 284), (640, 225), (640, 480), (0, 480)],
                 fill=(57, 77, 83))
    draw.polygon([(0, 366), (115, 310), (224, 362), (335, 270), (458, 360),
                  (552, 302), (640, 346), (640, 480), (0, 480)], fill=(47, 84, 60))
    for _ in range(55):
        x = int(rng.integers(0, size[0]))
        y = int(rng.integers(330, 490))
        h = int(rng.integers(18, 75))
        draw.rectangle((x - 1, y - h // 3, x + 1, y), fill=(50, 47, 36))
        draw.polygon([(x, y - h), (x - h // 5, y), (x + h // 5, y)],
                     fill=(int(rng.integers(25, 52)), int(rng.integers(65, 96)), 50))
    arr = np.asarray(image, dtype=np.int16)
    arr += rng.normal(0, 1.8, arr.shape).astype(np.int16)
    save(Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8), "RGB"),
         "photo_surrogate.jpg", quality=94, subsampling=2)


def main() -> None:
    ROOT.mkdir(parents=True, exist_ok=True)
    make_cursor()
    make_color_logo()
    make_gradient_logo()
    make_mascot()
    make_icon()
    make_pixels()
    make_sketch()
    make_photo()
    files = sorted(path for path in ROOT.iterdir()
                   if path.suffix.lower() in {".png", ".jpg", ".jpeg"})
    manifest = {
        "generator": Path(__file__).name,
        "synthetic": True,
        "cursor_ai_original_available": False,
        "note": "cursor_ai.jpg is a synthetic surrogate, not the missing original user image.",
        "files": [{"name": path.name,
                   "width": Image.open(path).width,
                   "height": Image.open(path).height,
                   "sha256": hashlib.sha256(path.read_bytes()).hexdigest()}
                  for path in files],
    }
    (ROOT / "audit_manifest.json").write_text(json.dumps(manifest, indent=2) + "\n",
                                               encoding="utf-8")
    print(f"Generated {len(files)} deterministic images in {ROOT}")


if __name__ == "__main__":
    main()
