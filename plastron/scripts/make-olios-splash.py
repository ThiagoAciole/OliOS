#!/usr/bin/env python3
"""Generate native 1024x768 OliOS boot splash frames (TSPY format) for R36H Pro Max
using the official OliOS brand assets in res/brand/.

Produces:
  plastron/buildroot/package/splash/r36h-promax/frames.bin        (Salt & Pepper dark, logo-main.png)
  plastron/buildroot/package/splash/r36h-promax/frames-light.bin  (Beard light, logo-violet.png)

Matches splash.c's exact TSPY header + Sub-filtered zlib bands + BGRA (XRGB8888 LE)
pixel layout and background colors (0xff111310 dark, 0xffe6e4da light) for a
seamless handoff to the launcher.
"""
import importlib.util
import math
import os
from PIL import Image, ImageDraw

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
BRAND_DIR = os.path.join(REPO, "res", "brand")
OUT_DIR = os.path.join(REPO, "plastron", "buildroot", "package", "splash", "r36h-promax")

spec = importlib.util.spec_from_file_location(
    "msf", os.path.join(REPO, "plastron", "scripts", "make-splash-frames.py")
)
msf = importlib.util.module_from_spec(spec)
spec.loader.exec_module(msf)

W, H = 1024, 768
FPS = 30
INTRO_FRAMES = 24
LOOP_FRAMES = 36
TOTAL_FRAMES = INTRO_FRAMES + LOOP_FRAMES

BRAND_VIOLET = (0x86, 0x46, 0xFF)


def lerp(a, b, t):
    return a + (b - a) * t


def blend_rgb(bg, fg, alpha):
    a = max(0.0, min(1.0, alpha))
    return tuple(int(round(lerp(bg[i], fg[i], a))) for i in range(3))


def ease_out_cubic(t):
    t = max(0.0, min(1.0, t))
    return 1.0 - (1.0 - t) ** 3


def render_frame(idx, logo_src, bg, accent, soft):
    canvas = Image.new("RGBA", (W, H), bg + (255,))

    if idx < INTRO_FRAMES:
        t = ease_out_cubic(idx / max(1, INTRO_FRAMES - 1))
        alpha_logo = t
        alpha_dots = ease_out_cubic(max(0.0, (idx - 10) / max(1, INTRO_FRAMES - 11)))
        scale = 0.90 + 0.10 * t
        y_off = int(round((1.0 - t) * 14))
    else:
        alpha_logo = 1.0
        alpha_dots = 1.0
        scale = 1.0
        y_off = 0

    # Target logo width ~520px at rest (50% of 1024px panel)
    base_w = 520
    lw = max(1, int(round(base_w * scale)))
    lh = max(1, int(round(lw * logo_src.height / logo_src.width)))
    logo = logo_src.resize((lw, lh), Image.LANCZOS)

    if alpha_logo < 0.999:
        r, g, b, a = logo.split()
        a = a.point(lambda p: int(round(p * alpha_logo)))
        logo = Image.merge("RGBA", (r, g, b, a))

    lx = (W - lw) // 2
    ly = (H - lh) // 2 - 22 + y_off
    canvas.alpha_composite(logo, (lx, ly))

    # Minimal 3-dot violet breathing indicator underneath (2x supersampled patch)
    dot_y = (H + lh) // 2 + 44
    draw = ImageDraw.Draw(canvas)
    dot_spacing = 24
    base_r = 4.5
    for i in range(3):
        if idx < INTRO_FRAMES:
            da = alpha_dots * 0.45
            dr = base_r
        else:
            phase = ((idx - INTRO_FRAMES) / float(LOOP_FRAMES) - i * 0.18) % 1.0
            wave = 0.5 - 0.5 * math.cos(2.0 * math.pi * phase)
            da = 0.25 + 0.75 * wave
            dr = base_r * (0.85 + 0.42 * wave)
        dx = W // 2 + (i - 1) * dot_spacing
        dc = blend_rgb(bg, accent if da > 0.55 else soft, da) + (255,)
        draw.ellipse([dx - dr, dot_y - dr, dx + dr, dot_y + dr], fill=dc)

    rgb = canvas.convert("RGB")
    r, g, b = rgb.split()
    a = Image.new("L", (W, H), 255)
    bgra = Image.merge("RGBA", (b, g, r, a))
    return bgra.tobytes(), rgb


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    preview_dir = os.environ.get("OLIOS_PREVIEW_DIR")
    if preview_dir:
        os.makedirs(preview_dir, exist_ok=True)

    themes = [
        ("frames.bin", "logo-main.png", (0x11, 0x13, 0x10), BRAND_VIOLET, (0x6D, 0x72, 0x6A)),
        ("frames-light.bin", "logo-violet.png", (0xE6, 0xE4, 0xDA), BRAND_VIOLET, (0x9C, 0x98, 0xA8)),
    ]
    for name, logo_file, bg, accent, soft in themes:
        logo_src = Image.open(os.path.join(BRAND_DIR, logo_file)).convert("RGBA")
        frames = []
        for i in range(TOTAL_FRAMES):
            raw, rgb = render_frame(i, logo_src, bg, accent, soft)
            frames.append(raw)
            if preview_dir and i == INTRO_FRAMES + 6:
                rgb.save(os.path.join(preview_dir, name.replace(".bin", ".png")))
        out_path = os.path.join(OUT_DIR, name)
        msf.write_bands(out_path, frames, W, H, FPS, loop=INTRO_FRAMES)
        rw, rh, rfps, rloop, rframes = msf.read_frames(out_path)
        assert (rw, rh, rfps, rloop, len(rframes)) == (W, H, FPS, INTRO_FRAMES, TOTAL_FRAMES)
        expected_corner = [bg[2], bg[1], bg[0], 255]
        got_corner = list(rframes[0][:4])
        assert got_corner == expected_corner, f"Corner mismatch: {got_corner} != {expected_corner}"
        print(f"Verified {name}: {rw}x{rh} @ {rfps}fps, {len(rframes)} frames, loop={rloop}, corner={got_corner}")


if __name__ == "__main__":
    main()
