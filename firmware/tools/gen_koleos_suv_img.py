#!/usr/bin/env python3
"""Build the P2 SUV image from the supplied photo, not a redraw.

Source: tools/koleos_suv_source.jpg
The generator crops the car, turns the dark ambient surround into alpha, and
writes an LVGL TRUE_COLOR_ALPHA map for 16-bit swapped, 16-bit native, and
32-bit color.

Requires: Pillow.
"""

from __future__ import annotations

import argparse
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageEnhance, ImageFilter

ROOT = Path(__file__).resolve().parents[1]
SRC_PATH = ROOT / "tools" / "koleos_suv_source.jpg"
OUT_C = ROOT / "components" / "koleos_ui" / "koleos_suv_img.c"
OUT_H = ROOT / "components" / "koleos_ui" / "include" / "koleos_suv_img.h"

TARGET_W = 100
CROP_PAD = 14


def car_mask(im: Image.Image) -> Image.Image:
    """Opaque over the vehicle, transparent over the circular ambient glow."""
    px = im.load()
    w, h = im.size
    lines = Image.new("L", (w, h), 0)
    lp = lines.load()
    for y in range(h):
        for x in range(w):
            r, g, b = px[x, y]
            cyan = b >= 48 and g >= 36 and (b - r) >= 12
            red = r >= 40 and (r - g) >= 8 and (r - b) >= 4
            bright = max(r, g, b) >= 55
            if cyan or red or bright:
                lp[x, y] = 255

    sealed = lines.filter(ImageFilter.MaxFilter(9))
    flood = ImageChops.invert(sealed)
    for x in range(w):
        if flood.getpixel((x, 0)) == 255:
            ImageDraw.floodfill(flood, (x, 0), 128)
        if flood.getpixel((x, h - 1)) == 255:
            ImageDraw.floodfill(flood, (x, h - 1), 128)
    for y in range(h):
        if flood.getpixel((0, y)) == 255:
            ImageDraw.floodfill(flood, (0, y), 128)
        if flood.getpixel((w - 1, y)) == 255:
            ImageDraw.floodfill(flood, (w - 1, y), 128)

    car = Image.new("L", (w, h), 0)
    cp = car.load()
    fp = flood.load()
    for y in range(h):
        for x in range(w):
            if fp[x, y] != 128:
                cp[x, y] = 255
    return car.filter(ImageFilter.MaxFilter(5)).filter(ImageFilter.GaussianBlur(1.4))


def extract_rgba(im: Image.Image) -> Image.Image:
    mask = car_mask(im)
    px = im.load()
    mp = mask.load()
    w, h = im.size
    out = Image.new("RGBA", (w, h))
    op = out.load()
    for y in range(h):
        for x in range(w):
            r, g, b = px[x, y]
            m = mp[x, y]
            if m == 0:
                op[x, y] = (0, 0, 0, 0)
                continue
            lum = max(r, g, b)
            if lum <= 6:
                alpha = 0
            else:
                alpha = min(255, int((lum - 6) * 255 / 28))
                if lum >= 10:
                    alpha = max(alpha, int(m * 0.92))
            alpha = (alpha * m) // 255
            op[x, y] = (r, g, b, alpha)

    # Crop to the opaque car, then keep a transparent margin so Lanczos
    # does not leave a rectangular edge on the black dial.
    ap = out.getchannel("A")
    bbox = ap.point(lambda a: 255 if a > 8 else 0).getbbox()
    if bbox is None:
        raise SystemExit("car alpha mask is empty")
    w, h = out.size
    box = (
        max(0, bbox[0] - CROP_PAD),
        max(0, bbox[1] - CROP_PAD),
        min(w, bbox[2] + CROP_PAD),
        min(h, bbox[3] + CROP_PAD),
    )
    return out.crop(box)


def prepare() -> Image.Image:
    src = Image.open(SRC_PATH).convert("RGB")
    crop = extract_rgba(src)
    target_h = max(1, round(crop.size[1] * TARGET_W / crop.size[0]))
    small = crop.resize((TARGET_W, target_h), Image.Resampling.LANCZOS)
    alpha = small.getchannel("A")
    rgb = small.convert("RGB")
    rgb = ImageEnhance.Brightness(rgb).enhance(1.10)
    rgb = ImageEnhance.Contrast(rgb).enhance(1.18)
    rgb = rgb.filter(ImageFilter.UnsharpMask(radius=1.1, percent=90, threshold=2))
    small = rgb.convert("RGBA")
    small.putalpha(alpha)
    px = small.load()
    src_px = crop.resize((TARGET_W, target_h), Image.Resampling.LANCZOS).load()
    w, h = small.size
    for y in range(h):
        for x in range(w):
            r, g, b, a = px[x, y]
            sr, sg, sb, sa = src_px[x, y]
            # Keep the downscaled taillights red instead of letting sharpen wash them out.
            if sa > 20 and sr > sg + 6 and sr > sb + 2:
                r, g, b = sr, sg, sb
            if a < 12:
                px[x, y] = (0, 0, 0, 0)
            else:
                px[x, y] = (r, g, b, a)
    return small


def rgb565(r: int, g: int, b: int) -> int:
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)


def emit_bytes(values: list[int], per_line: int = 12) -> str:
    lines = []
    for i in range(0, len(values), per_line):
        chunk = ", ".join(f"0x{v:02X}" for v in values[i : i + per_line])
        lines.append(f"    {chunk},")
    return "\n".join(lines)


def write_header() -> None:
    OUT_H.write_text(
        """#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const lv_img_dsc_t koleos_suv_img;

#ifdef __cplusplus
}
#endif
""",
        encoding="utf-8",
    )


def write_source(img: Image.Image) -> None:
    width, height = img.size
    px = img.load()
    swap_bytes: list[int] = []
    native_bytes: list[int] = []
    bgra_bytes: list[int] = []

    for y in range(height):
        for x in range(width):
            r, g, b, a = px[x, y]
            if a < 8:
                r = g = b = a = 0
            c = rgb565(r, g, b)
            swap_bytes.extend(((c >> 8) & 0xFF, c & 0xFF, a))
            native_bytes.extend((c & 0xFF, (c >> 8) & 0xFF, a))
            bgra_bytes.extend((b, g, r, a))

    body = f"""/* Generated by tools/gen_koleos_suv_img.py from tools/koleos_suv_source.jpg. Do not edit. */
#include "koleos_suv_img.h"

#if LV_COLOR_DEPTH == 16 && LV_COLOR_16_SWAP
/* RGB565 big-endian + alpha, matching CONFIG_LV_COLOR_16_SWAP=y. */
static const uint8_t koleos_suv_img_map[] = {{
{emit_bytes(swap_bytes)}
}};
#elif LV_COLOR_DEPTH == 16
static const uint8_t koleos_suv_img_map[] = {{
{emit_bytes(native_bytes)}
}};
#elif LV_COLOR_DEPTH == 32
/* LVGL 32-bit TRUE_COLOR_ALPHA stores B, G, R, A. */
static const uint8_t koleos_suv_img_map[] = {{
{emit_bytes(bgra_bytes)}
}};
#else
#error "koleos_suv_img requires LV_COLOR_DEPTH 16 or 32"
#endif

const lv_img_dsc_t koleos_suv_img = {{
    .header.cf = LV_IMG_CF_TRUE_COLOR_ALPHA,
    .header.always_zero = 0,
    .header.reserved = 0,
    .header.w = {width},
    .header.h = {height},
    .data_size = sizeof(koleos_suv_img_map),
    .data = koleos_suv_img_map,
}};
"""
    OUT_C.write_text(body, encoding="utf-8")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--preview", type=Path, help="Optional PNG preview path")
    args = parser.parse_args()

    img = prepare()
    write_header()
    write_source(img)
    if args.preview:
        args.preview.parent.mkdir(parents=True, exist_ok=True)
        preview = Image.new("RGBA", img.size, (0, 0, 0, 255))
        preview.alpha_composite(img)
        preview.convert("RGB").save(args.preview)
    print(f"wrote {OUT_C} and {OUT_H} ({img.size[0]}x{img.size[1]})")


if __name__ == "__main__":
    main()
