"""Preview of the title screen's sun-ray layer (graphics_title_filigree.cpp, rays mode), for tuning without a build.

A numpy port of the shader's ray pattern with the same constants: rays from the logo's sun, folded about the
screen's centre line, drifting slowly from the top towards the horizon on both sides, each with its own length,
strength and a glint that runs outwards along it. The logo and text mask comes from the frame's luma, as in the
shader; the outline round the logo is left out here.

Usage: py -3 -I preview_title_rays.py <title preview.png> <output.gif or .png> [seconds] [fps]
"""
import math
import sys

import numpy as np
from PIL import Image

# Keep in step with graphics_title_filigree.cpp.
CENTRE_Y = 0.214          # the sun's centre (the horizon line) as a fraction of the height
RAYS = 34.0               # rays on each half
DRIFT = 0.07              # ray spacings per second
START_LOW, START_HIGH = 0.13, 0.22      # rays fade in over this radius (fractions of the height)
LENGTH_MIN, LENGTH_SPAN = 0.42, 0.55    # each ray ends at LENGTH_MIN + LENGTH_SPAN * hash
TAIL = 0.18               # fade at the ray's end
GLINT_SPACING = 0.75      # radius between glints on a ray (fractions of the height)
GLINT_PERIOD = 7.0        # seconds for a glint to travel one spacing
GLINT_WIDTH = 0.035
GLINT_GAIN = 2.2
LINE_ALPHA = 0.50
LINE_PIXELS = 1.7
PACK_START, PACK_WIDTH = 0.5, 0.3
KEEP_LOW, KEEP_HIGH = 0.20, 0.30
COLOURS = [(236, 196, 120), (196, 140, 62), (250, 238, 210)]


def hash1(k, salt):
    return np.mod(np.sin(k * 12.9898 + salt * 78.233) * 43758.5453, 1.0)


def rays(w, h, t):
    y, x = np.mgrid[0:h, 0:w].astype(np.float32) + 0.5
    dx = np.abs(x - w * 0.5)
    dy = y - CENTRE_Y * h
    r = np.sqrt(dx * dx + dy * dy) / h
    a = np.arctan2(dx, -dy)                          # 0 straight up, pi straight down
    u = a * RAYS / math.pi - DRIFT * t
    fw = np.maximum(np.abs(np.gradient(u, axis=1)), np.abs(np.gradient(u, axis=0)))
    v = np.mod(u, 1.0)
    dv = np.minimum(v, 1.0 - v)
    width = np.maximum(fw * LINE_PIXELS, 0.0015)
    stroke = 1.0 - np.clip(dv / width, 0, 1) ** 2 * (3 - 2 * np.clip(dv / width, 0, 1))
    stroke *= np.clip((PACK_START - fw) / PACK_WIDTH, 0, 1)
    k = np.floor(u + 0.5)
    length = LENGTH_MIN + LENGTH_SPAN * hash1(k, 1.0)
    strength = 0.45 + 0.55 * hash1(k, 2.0)
    s = lambda e0, e1, z: np.clip((z - e0) / (e1 - e0), 0, 1) ** 2 * (3 - 2 * np.clip((z - e0) / (e1 - e0), 0, 1))
    fade = s(START_LOW, START_HIGH, r) * (1.0 - s(length - TAIL, length, r))
    g = np.mod(r / GLINT_SPACING - t / GLINT_PERIOD + hash1(k, 3.0), 1.0) - 0.5
    glint = np.exp(-(g * GLINT_SPACING / GLINT_WIDTH) ** 2)
    alpha = stroke * fade * strength * (1.0 + GLINT_GAIN * glint)
    idx = np.mod(k, 3).astype(int)
    col = np.array(COLOURS, np.float32)[idx] / 255.0
    return alpha, col


def frame(back, t):
    h, w = back.shape[:2]
    a, col = rays(w, h, t)
    luma = back @ np.array([0.299, 0.587, 0.114], np.float32)
    keep = 1.0 - np.clip((luma - KEEP_LOW) / (KEEP_HIGH - KEEP_LOW), 0, 1)
    a = np.clip(a * LINE_ALPHA * keep, 0, 1)[..., None]
    return back * (1 - a) + col * a


def main():
    back = np.asarray(Image.open(sys.argv[1]).convert('RGB').resize((960, 540), Image.LANCZOS)).astype(np.float32) / 255.0
    out = sys.argv[2]
    if out.lower().endswith('.png'):
        Image.fromarray((frame(back, 3.0) * 255).astype(np.uint8)).save(out)
        return
    seconds = float(sys.argv[3]) if len(sys.argv) > 3 else 6.0
    fps = float(sys.argv[4]) if len(sys.argv) > 4 else 12.0
    frames = [Image.fromarray((frame(back, i / fps) * 255).astype(np.uint8)).quantize(colors=128, method=Image.MEDIANCUT)
              for i in range(int(seconds * fps))]
    frames[0].save(out, save_all=True, append_images=frames[1:], duration=int(1000 / fps), loop=0, optimize=True)
    print('wrote', out, len(frames), 'frames')


if __name__ == '__main__':
    main()
