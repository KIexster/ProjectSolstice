"""Project Rising title screen art (Claude, 2026-11-14), on Dawn 1.7.3's title screen layout.

Dawn's title (Dawn/docs/TITLE-SCREEN.md) shows the right half of the background pair 80A145FF /
80A14607 (1920x1200, rows 60..1139 visible) on the left half of the screen, mirrored for the right,
and the wordmark strip 80A1461F..36 (12 language copies, 1110x61) at screen y 542..602. Its
filigree layer keys the animated medallions on the logo's brand blue, so the Project Rising emblem
keeps that blue and Dawn's footprint: a sun on the horizon with two rising chevrons above it and a
rising notch cut into the disc, the horizon line and three reflection lines framing the wordmark.

Kept from Dawn (GPL-3.0, credited in Project Rising): the flat navy base 80A145FF, the field and
the faint corner V of 80A14607, and the fully transparent placeholders. Every embedded file keeps
the stock size and format, an RGBA8 legacy DDS with straight alpha and no mips.

Usage: py -3 -I make_title_textures.py <Dawn resources/bootflow> <output bootflow folder> [preview.png]
"""
import shutil
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

BLUE = (8, 80, 232)            # the logo blue the filigree's wall detects (Dawn: #0859F2 family)
FIELD = (4, 24, 62, 102)       # Dawn's field over the base
CORE = (190, 217, 255)         # wordmark glyphs (Dawn's core colour)
GLOW = (18, 97, 243)           # wordmark glow
AXIS = 1920                    # mirror axis of the background pair (texture right edge)
HORIZON = 604                  # horizon line top row, as Dawn's
SS = 4                         # supersampling
PLACEHOLDERS = ['80A14601', '80A14604', '80A1460E', '80A14610', '80A14613', '80A14617', '80A14619',
                '80A1461D', '80A146D3']
WORDMARKS = ['80A1461F', '80A14621', '80A14624', '80A14625', '80A14628', '80A14629', '80A1462B',
             '80A1462E', '80A1462F', '80A14631', '80A14633', '80A14636']


def read_dds(path):
    b = Path(path).read_bytes()
    h, w = struct.unpack_from('<II', b, 12)
    return np.frombuffer(b[128:128 + w * h * 4], dtype=np.uint8).reshape(h, w, 4).copy(), b[:128]


def write_dds(path, pixels, header):
    Path(path).write_bytes(header + np.ascontiguousarray(pixels, dtype=np.uint8).tobytes())


def emblem_mask():
    """Coverage of the emblem in texture rows 180..740, x 1480..1920, drawn mirrored about AXIS."""
    x0, y0, x1, y1 = 1480, 180, 2 * AXIS - 1480, 740
    w, h = (x1 - x0) * SS, (y1 - y0) * SS
    img = Image.new('L', (w, h), 0)
    d = ImageDraw.Draw(img)
    P = lambda x, y: ((x - x0) * SS, (y - y0) * SS)
    radius = 150
    # Sun disc, above the horizon with Dawn's two-pixel gap.
    d.pieslice([P(AXIS - radius, HORIZON - radius - 2), P(AXIS + radius, HORIZON + radius - 2)], 180, 360, fill=255)
    d.rectangle([P(AXIS - radius - 2, HORIZON - 2), P(AXIS + radius + 2, HORIZON + 40)], fill=0)
    # Rising notch cut into the disc.
    d.polygon([P(AXIS, HORIZON - 112), P(AXIS + 62, HORIZON - 24), P(AXIS + 26, HORIZON - 24), P(AXIS, HORIZON - 62),
               P(AXIS - 26, HORIZON - 24), P(AXIS - 62, HORIZON - 24)], fill=0)

    def chevron(apex, half, drop, thick):
        # Two arms from the apex, `thick` rows deep at the apex, narrowing to points at
        # (AXIS +- half, apex + drop): rising wings rather than a roof.
        d.polygon([P(AXIS, apex), P(AXIS + half, apex + drop), P(AXIS, apex + thick),
                   P(AXIS - half, apex + drop)], fill=255)

    chevron(326, 210, 200, 44)     # inner chevron, clear of the disc
    chevron(246, 300, 282, 34)     # outer chevron
    # Four-point star above the outer chevron.
    sx, sy, r1, r2 = AXIS, 206, 30, 7
    d.polygon([P(sx, sy - r1), P(sx + r2, sy - r2), P(sx + r1, sy), P(sx + r2, sy + r2), P(sx, sy + r1),
               P(sx - r2, sy + r2), P(sx - r1, sy), P(sx - r2, sy - r2)], fill=255)

    def line(y, half, height, taper=60):
        # A horizontal bar of `height` rows, pointed at both ends over `taper` pixels.
        d.polygon([P(AXIS - half, y + height / 2), P(AXIS - half + taper, y), P(AXIS + half - taper, y),
                   P(AXIS + half, y + height / 2), P(AXIS + half - taper, y + height),
                   P(AXIS - half + taper, y + height)], fill=255)

    line(HORIZON, 382, 6, 90)      # horizon, wider than Dawn's for the longer wordmark
    line(655, 230, 8, 70)
    line(685, 140, 6, 50)
    line(711, 72, 5, 30)
    img = img.resize((x1 - x0, y1 - y0), Image.LANCZOS)
    return np.asarray(img).astype(np.float32) / 255.0, (x0, y0)


def background(dawn_14607):
    tex, header = read_dds(dawn_14607)
    # Clear Dawn's emblem: the box holds only the field and the emblem.
    tex[180:741, 1480:1920] = FIELD
    cover, (x0, y0) = emblem_mask()
    half = cover[:, :AXIS - x0]                     # left of the axis: the texture's own pixels
    region = tex[y0:y0 + half.shape[0], x0:AXIS].astype(np.float32)
    a = half[..., None]
    rgb = region[..., :3] * (1 - a) + np.array(BLUE, np.float32) * a
    alpha = region[..., 3:] * (1 - a) + 255.0 * a
    tex[y0:y0 + half.shape[0], x0:AXIS] = np.concatenate([rgb, alpha], -1).round().clip(0, 255).astype(np.uint8)
    return tex, header


def wordmark(size=(1110, 61), text='PROJECT RISING'):
    w, h = size
    font = ImageFont.truetype('C:/Windows/Fonts/bahnschrift.ttf', 34 * SS)
    try:
        font.set_variation_by_name('Bold')
    except (OSError, ValueError):
        pass
    tracking = 9 * SS
    widths = [font.getlength(ch) for ch in text]
    total = sum(widths) + tracking * (len(text) - 1)
    mask = Image.new('L', (w * SS, h * SS), 0)
    d = ImageDraw.Draw(mask)
    x = (w * SS - total) / 2
    top = font.getbbox('PRJ')
    y = (h * SS - (top[3] - top[1])) / 2 - top[1]
    for ch, cw in zip(text, widths):
        d.text((x, y), ch, font=font, fill=255)
        x += cw + tracking
    core = np.asarray(mask.resize((w, h), Image.LANCZOS)).astype(np.float32) / 255.0
    glow = np.asarray(mask.resize((w, h), Image.LANCZOS).filter(ImageFilter.GaussianBlur(3.0))).astype(np.float32) / 255.0
    glow = np.clip(glow * 1.2, 0, 1) * 0.55
    # Core over glow, straight alpha.
    a = core + glow * (1 - core)
    rgb = (np.array(CORE, np.float32) * core[..., None] + np.array(GLOW, np.float32) * (glow * (1 - core))[..., None])
    rgb = rgb / np.maximum(a[..., None], 1e-6)
    out = np.concatenate([rgb, (a * 255)[..., None]], -1).round().clip(0, 255).astype(np.uint8)
    ys, xs = np.nonzero(core > 0.1)
    return out, (xs.min(), xs.max(), ys.min(), ys.max())


def preview(base, back, strip, path):
    def screen(t):
        r = Image.fromarray(t).crop((960, 60, 1920, 1140))
        s = Image.new('RGBA', (1920, 1080))
        s.paste(r, (0, 0))
        s.paste(r.transpose(Image.FLIP_LEFT_RIGHT), (960, 0))
        return s
    comp = Image.alpha_composite(screen(base), screen(back))
    comp.alpha_composite(Image.fromarray(strip), ((1920 - 1110) // 2, 542))
    comp.convert('RGB').save(path)


def main():
    dawn, out = Path(sys.argv[1]), Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    base, _ = read_dds(dawn / 'texture_80A145FF.dds')
    shutil.copyfile(dawn / 'texture_80A145FF.dds', out / 'texture_80A145FF.dds')
    for tag in PLACEHOLDERS:
        shutil.copyfile(dawn / f'texture_{tag}.dds', out / f'texture_{tag}.dds')
    back, header = background(dawn / 'texture_80A14607.dds')
    write_dds(out / 'texture_80A14607.dds', back, header)
    _, strip_header = read_dds(dawn / 'texture_80A1461F.dds')
    strip, box = wordmark()
    for tag in WORDMARKS:
        write_dds(out / f'texture_{tag}.dds', strip, strip_header)
    print('wordmark glyphs x', box[0], '..', box[1], 'y', box[2], '..', box[3], '(strip 1110x61)')
    if len(sys.argv) > 3:
        preview(base, back, strip, sys.argv[3])
        print('preview', sys.argv[3])
    print('wrote', len(list(out.glob('*.dds'))), 'textures to', out)


if __name__ == '__main__':
    main()
