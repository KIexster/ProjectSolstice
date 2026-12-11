"""Project Solstice animated logo sheet (2026-12-11) for the HUD card and the menu header.

Sunrise's logo component (src/core/ui/components/logo) plays a 1408x1408 sheet of 128x128 frames,
11 per row, the first 112 cells, 33 ms each (3.696 s a loop). This draws those 112 frames from the
Project Solstice logo (solstice_logo.png, the user's design) in its own gold and cream: the logo
stays still, a soft gold glow behind it breathes once a loop and the small star above twinkles
twice. The component draws the sheet untinted (white vertex colour), so these are the colours shown.

Usage: py -3 -I make_logo_sheet.py <solstice_logo.png> <output logo_sheet.png> [preview.png]
"""
import math
import sys

import numpy as np
from PIL import Image, ImageFilter

GOLD = (228, 183, 100)
CREAM = (248, 236, 208)
SHEET, CELL, COLUMNS, FRAMES = 1408, 128, 11, 112
ART = 118                       # logo height in a cell, leaving room for the glow


def premultiplied_resize(rgba, size):
    a = rgba.astype(np.float32) / 255.0
    pm = np.concatenate([a[..., :3] * a[..., 3:], a[..., 3:]], -1)
    chans = [np.asarray(Image.fromarray(np.ascontiguousarray(pm[..., c], np.float32), 'F')
                        .resize(size, Image.LANCZOS)) for c in range(4)]
    return np.clip(np.stack(chans, -1), 0, 1)


def logo_layers(path):
    """The logo at ART rows as premultiplied float RGBA on the palette, split into body and top star."""
    src = np.asarray(Image.open(path).convert('RGBA'))
    alpha = src[..., 3]
    ys, xs = np.nonzero(alpha > 40)
    top, bottom = ys.min(), ys.max()
    rows = (alpha[top:bottom + 1] > 40).any(1)
    star_end = top + int(np.argmin(rows))          # first empty row under the star
    side = max(xs.max() - xs.min(), bottom - top) + 8
    cx, cy = (xs.min() + xs.max()) / 2.0, (top + bottom) / 2.0
    box = (int(cx - side / 2), int(cy - side / 2), int(cx + side / 2), int(cy + side / 2))
    crop = np.asarray(Image.fromarray(src).crop(box))
    pm = premultiplied_resize(crop, (ART, ART))
    al = pm[..., 3]
    clean = np.clip((al - 0.10) / 0.90, 0, 1)
    rgb = pm[..., :3] / np.maximum(al[..., None], 1e-6)
    sat = (rgb[..., 0] - rgb[..., 2]) / np.maximum(rgb[..., 0], 1e-6)
    t = np.clip((sat - 0.12) / (0.45 - 0.12), 0, 1)[..., None]
    col = np.array(CREAM, np.float32) / 255.0 * (1 - t) + np.array(GOLD, np.float32) / 255.0 * t
    layer = np.concatenate([col * clean[..., None], clean[..., None]], -1)
    split = int(round((star_end - box[1]) * ART / side))
    star = layer.copy()
    star[split:] = 0
    body = layer.copy()
    body[:split] = 0
    ys2, xs2 = np.nonzero(star[..., 3] > 0.05)
    centre = ((xs2.min() + xs2.max()) / 2.0, (ys2.min() + ys2.max()) / 2.0)
    return body, star, centre


def over(dst, src):
    return src + dst * (1 - src[..., 3:])


def scaled_about(layer, scale, centre):
    out = np.zeros_like(layer)
    for c in range(4):
        ch = Image.fromarray(np.ascontiguousarray(layer[..., c], np.float32), 'F')
        cx, cy = centre
        # Affine map from output to input: scale about the star's centre.
        ch = ch.transform(ch.size, Image.AFFINE, (1 / scale, 0, cx - cx / scale, 0, 1 / scale, cy - cy / scale),
                          resample=Image.BICUBIC)
        out[..., c] = np.asarray(ch)
    return np.clip(out, 0, 1)


def frame(body, star, centre, i):
    phase = 2 * math.pi * i / FRAMES
    breath = 0.5 - 0.5 * math.cos(phase)                    # 0 -> 1 -> 0 once a loop
    twinkle = 1.0 + 0.18 * math.sin(2 * phase)              # twice a loop
    star_now = scaled_about(star, twinkle, centre)
    art = over(body, star_now)
    pad = (CELL - ART) // 2
    cell = np.zeros((CELL, CELL, 4), np.float32)
    cell[pad:pad + ART, pad:pad + ART] = art
    glow_a = np.asarray(Image.fromarray((cell[..., 3] * 255).astype(np.uint8))
                        .filter(ImageFilter.GaussianBlur(6))).astype(np.float32) / 255.0
    glow_a = np.clip(glow_a * (0.15 + 0.25 * breath), 0, 1)[..., None]
    glow = np.concatenate([np.array(GOLD, np.float32) / 255.0 * glow_a, glow_a], -1)
    return over(glow, cell)


def main():
    body, star, centre = logo_layers(sys.argv[1])
    sheet = np.zeros((SHEET, SHEET, 4), np.float32)
    for i in range(FRAMES):
        r, c = divmod(i, COLUMNS)
        sheet[r * CELL:(r + 1) * CELL, c * CELL:(c + 1) * CELL] = frame(body, star, centre, i)
    a = sheet[..., 3:]
    rgb = sheet[..., :3] / np.maximum(a, 1e-6)
    out = (np.concatenate([rgb, a], -1) * 255).round().clip(0, 255).astype(np.uint8)
    Image.fromarray(out, 'RGBA').save(sys.argv[2], optimize=True)
    print('wrote', sys.argv[2], FRAMES, 'frames')
    if len(sys.argv) > 3:
        strip = Image.new('RGBA', (CELL * 6, CELL), (12, 14, 30, 255))
        for k, i in enumerate(range(0, FRAMES, FRAMES // 6)):
            r, c = divmod(i, COLUMNS)
            strip.alpha_composite(Image.fromarray(out[r * CELL:(r + 1) * CELL, c * CELL:(c + 1) * CELL]),
                                  (k * CELL, 0))
        strip.save(sys.argv[3])
        print('preview', sys.argv[3])


if __name__ == '__main__':
    main()
