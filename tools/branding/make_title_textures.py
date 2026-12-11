"""Project Solstice title screen art (2026-12-11), on Dawn 1.7.3's title screen layout.

Derived from Project Rising's generator (Claude, 2026-11-14). The emblem is the Project Solstice
logo (solstice_logo.png, the user's design): a gold sun on the horizon inside a cream four-point star
and a broken gold ring, with a small star above. The palette follows it: a deep midnight navy
background, gold and cream art, a cream wordmark with a gold glow.

Dawn's title (Dawn/docs/TITLE-SCREEN.md) shows the right half of the background pair 80A145FF /
80A14607 (1920x1200, rows 60..1139 visible) on the left half of the screen, mirrored for the right,
and the wordmark strip 80A1461F..36 (12 language copies, 1110x61) at screen y 542..602. So the
emblem is the left half of the logo, mirrored by the game about the screen centre. The game draws its
own DESTINY 2 logo across screen y ~418..500 (seen in game, 2026-12-11), so the emblem sits above it
and the wordmark below it.

The filigree layer (graphics_title_filigree.cpp) finds the logo on the frame by its warm, bright
colour (red high, red well above blue), so the cream is kept warm enough to pass that test.

Kept from Dawn (GPL-3.0, credited in Project Solstice): the layout and the fully transparent placeholders. Every embedded file keeps the stock size and
format, an RGBA8 legacy DDS with straight alpha and no mips.

Usage: py -3 -I make_title_textures.py <Dawn resources/bootflow> <output bootflow folder> <solstice_logo.png> [preview.png]
"""
import shutil
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

GOLD = (228, 183, 100)         # the logo's gold
CREAM = (248, 236, 208)        # the logo's cream, warmed so the filigree's wall test sees it
BASE = (5, 7, 18, 255)         # flat midnight base 80A145FF (Dawn: 3, 9, 24)
FIELD = (20, 22, 48, 102)      # field over the base (Dawn: 4, 24, 62, 102)
CORE = CREAM                   # wordmark glyphs
GLOW = (214, 160, 72)          # wordmark glow
AXIS = 1920                    # mirror axis of the background pair (texture right edge)
LOGO_TOP = 96                  # texture rows of the emblem: screen y 36..386 at 1080p, above the game's
LOGO_HEIGHT = 350              # own DESTINY 2 logo (screen y ~418..500), which covered its lower point
UNDERLINE = 676                # texture row of the gold line under the wordmark (screen 616)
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


def logo_axis(alpha):
    """Column of the logo's mirror axis: the reflection that best matches the coverage."""
    m = (alpha > 40).astype(np.float32)
    xs = np.nonzero(m.any(0))[0]
    centre2 = xs.min() + xs.max()
    w = m.shape[1]
    x = np.arange(w)
    best = None
    for c2 in range(centre2 - 20, centre2 + 21):
        xr = c2 - x
        ok = (xr >= 0) & (xr < w)
        diff = np.abs(m[:, ok] - m[:, xr[ok]]).sum()
        if best is None or diff < best[0]:
            best = (diff, c2)
    return best[1] / 2.0


def load_logo(path, height):
    """The logo as straight-alpha float RGBA, `height` rows tall, its axis on the centre column,
    recoloured onto the two-colour palette, and made exactly symmetric from its left half."""
    img = Image.open(path).convert('RGBA')
    src = np.asarray(img).astype(np.float32)
    alpha = src[..., 3]
    ys, xs = np.nonzero(alpha > 40)
    axis = logo_axis(alpha)
    half = max(axis - xs.min(), xs.max() - axis) + 4
    box = (int(round(axis - half)), int(ys.min()) - 4, int(round(axis + half)), int(ys.max()) + 5)
    crop = img.crop(box)
    scale = height / crop.size[1]
    w = int(round(crop.size[0] * scale))
    w += w % 2 == 0                       # odd width: the centre column is the axis
    # Premultiply before resampling so the transparent fringe does not bleed white.
    a = np.asarray(crop).astype(np.float32) / 255.0
    pm = np.concatenate([a[..., :3] * a[..., 3:], a[..., 3:]], -1)
    chans = [np.asarray(Image.fromarray(np.ascontiguousarray(pm[..., c], np.float32), 'F')
                        .resize((w, height), Image.LANCZOS)) for c in range(4)]
    pm = np.clip(np.stack(chans, -1), 0, 1)
    al = pm[..., 3]
    # The source's faint background haze (alpha below ~10 %) is dropped.
    al_clean = np.clip((al - 0.10) / 0.90, 0, 1)
    rgb = pm[..., :3] / np.maximum(al[..., None], 1e-6)
    # Gold or cream by saturation: cream sits near (r - b) / r = 0.09, gold near 0.55.
    sat = (rgb[..., 0] - rgb[..., 2]) / np.maximum(rgb[..., 0], 1e-6)
    t = np.clip((sat - 0.12) / (0.45 - 0.12), 0, 1)[..., None]
    col = np.array(CREAM, np.float32) / 255.0 * (1 - t) + np.array(GOLD, np.float32) / 255.0 * t
    out = np.concatenate([col, al_clean[..., None]], -1)
    c = w // 2
    out[:, c + 1:] = out[:, :c][:, ::-1]  # mirror the left half, as the game will
    return out


def place(tex, art, x0, y0):
    """Straight-alpha `art` (float RGBA 0..1) over the texture at (x0, y0), clipped to the texture."""
    h, w = art.shape[:2]
    H, W = tex.shape[:2]
    xa, ya, xb, yb = max(x0, 0), max(y0, 0), min(x0 + w, W), min(y0 + h, H)
    if xa >= xb or ya >= yb:
        return
    a = art[ya - y0:yb - y0, xa - x0:xb - x0]
    dst = tex[ya:yb, xa:xb].astype(np.float32) / 255.0
    sa = a[..., 3:]
    da = dst[..., 3:]
    oa = sa + da * (1 - sa)
    rgb = (a[..., :3] * sa + dst[..., :3] * da * (1 - sa)) / np.maximum(oa, 1e-6)
    tex[ya:yb, xa:xb] = (np.concatenate([rgb, oa], -1) * 255).round().clip(0, 255).astype(np.uint8)


def underline(half=200, height=3.0, taper=120):
    """A gold horizontal line, pointed at both ends, as float RGBA centred on AXIS."""
    w, h = 2 * half, 8
    img = Image.new('L', (w * SS, h * SS), 0)
    d = ImageDraw.Draw(img)
    y = (h - height) / 2
    P = lambda x, yy: (x * SS, yy * SS)
    d.polygon([P(0, y + height / 2), P(taper, y), P(w - taper, y), P(w, y + height / 2),
               P(w - taper, y + height), P(taper, y + height)], fill=255)
    a = np.asarray(img.resize((w, h), Image.LANCZOS)).astype(np.float32) / 255.0 * 0.85
    col = np.broadcast_to(np.array(GOLD, np.float32) / 255.0, (h, w, 3))
    return np.concatenate([col, a[..., None]], -1), (AXIS - half, UNDERLINE - h // 2)


def background(dawn_14607, logo_path):
    tex, header = read_dds(dawn_14607)
    # A flat field: Dawn's emblem and its corner V of Julia medallions are gone (the sun rays drawn by the
    # DLL replace the medallions, 2026-12-11).
    tex[...] = FIELD
    logo = load_logo(logo_path, LOGO_HEIGHT)
    c = logo.shape[1] // 2
    place(tex, logo[:, :c + 1], AXIS - c, LOGO_TOP)          # the game mirrors the left half
    line, (lx, ly) = underline()
    place(tex, line[:, :line.shape[1] // 2], lx, ly)
    return tex, header, logo


def wordmark(size=(1110, 61), text='PROJECT SOLSTICE'):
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
    dawn, out, logo_path = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
    out.mkdir(parents=True, exist_ok=True)
    base_dawn, base_header = read_dds(dawn / 'texture_80A145FF.dds')
    base = np.empty_like(base_dawn)
    base[...] = BASE
    write_dds(out / 'texture_80A145FF.dds', base, base_header)
    for tag in PLACEHOLDERS:
        shutil.copyfile(dawn / f'texture_{tag}.dds', out / f'texture_{tag}.dds')
    back, header, _ = background(dawn / 'texture_80A14607.dds', logo_path)
    write_dds(out / 'texture_80A14607.dds', back, header)
    _, strip_header = read_dds(dawn / 'texture_80A1461F.dds')
    strip, box = wordmark()
    for tag in WORDMARKS:
        write_dds(out / f'texture_{tag}.dds', strip, strip_header)
    print('wordmark glyphs x', box[0], '..', box[1], 'y', box[2], '..', box[3], '(strip 1110x61)')
    if len(sys.argv) > 4:
        preview(base, back, strip, sys.argv[4])
        print('preview', sys.argv[4])
    print('wrote', len(list(out.glob('*.dds'))), 'textures to', out)


if __name__ == '__main__':
    main()
