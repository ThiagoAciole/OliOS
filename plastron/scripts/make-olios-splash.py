#!/usr/bin/env python3
"""Generate native 1024x768 OliOS boot splash frames (TSPY format) for R36H Pro Max.

Produces:
  plastron/buildroot/package/splash/r36h-promax/frames.bin        (Salt & Pepper dark)
  plastron/buildroot/package/splash/r36h-promax/frames-light.bin  (Beard light)

Matches splash.c's exact TSPY header + Sub-filtered zlib bands + BGRA (XRGB8888 LE)
pixel layout and background colors (0xff111310 dark, 0xffe6e4da light) for a
seamless handoff to the launcher.
"""
import importlib.util
import math
import os
import sys
from PIL import Image, ImageDraw, ImageFont

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT_DIR = os.path.join(REPO, "plastron", "buildroot", "package", "splash", "r36h-promax")
FONT_TITLE = os.path.join(REPO, "res", "fonts", "title.ttf")
FONT_MENU = os.path.join(REPO, "res", "fonts", "menu.ttf")

# Import band() and write_bands() from make-splash-frames.py so encoding is bit-exact
spec = importlib.util.spec_from_file_location(
    "msf", os.path.join(REPO, "plastron", "scripts", "make-splash-frames.py")
)
msf = importlib.util.module_from_spec(spec)
spec.loader.exec_module(msf)

W, H = 1024, 768
SS = 2  # 2x supersampling for clean anti-aliased rings & text
FPS = 30
INTRO_FRAMES = 24
LOOP_FRAMES = 36
TOTAL_FRAMES = INTRO_FRAMES + LOOP_FRAMES


def lerp(a, b, t):
    return a + (b - a) * t


def blend_rgb(bg, fg, alpha):
    a = max(0.0, min(1.0, alpha))
    return tuple(int(round(lerp(bg[i], fg[i], a))) for i in range(3))


def ease_out_cubic(t):
    t = max(0.0, min(1.0, t))
    return 1.0 - (1.0 - t) ** 3


def render_frame(idx, bg, ink, accent, soft):
    sw, sh = W * SS, H * SS
    img = Image.new("RGB", (sw, sh), bg)
    draw = ImageDraw.Draw(img)

    if idx < INTRO_FRAMES:
        t = ease_out_cubic(idx / max(1, INTRO_FRAMES - 1))
        alpha_logo = t
        alpha_sub = ease_out_cubic(max(0.0, (idx - 8) / max(1, INTRO_FRAMES - 9)))
        pulse = 0.0
        sweep = 360.0 * t
        y_off = int(round((1.0 - t) * 18 * SS))
    else:
        lt = (idx - INTRO_FRAMES) / float(LOOP_FRAMES)
        alpha_logo = 1.0
        alpha_sub = 1.0
        pulse = 0.5 - 0.5 * math.cos(2.0 * math.pi * lt)
        sweep = 360.0
        y_off = 0

    title_font = ImageFont.truetype(FONT_TITLE, 108 * SS)
    sub_font = ImageFont.truetype(FONT_MENU, 20 * SS)

    word = "OliOS"
    wb = draw.textbbox((0, 0), word, font=title_font)
    word_w = wb[2] - wb[0]
    word_h = wb[3] - wb[1]

    ring_r = 46 * SS
    ring_w = 13 * SS
    gap = 34 * SS
    group_w = (ring_r * 2) + gap + word_w

    cx = (sw - group_w) // 2 + ring_r
    cy = sh // 2 - 18 * SS + y_off

    # Outer geometric ring (accent)
    ring_col = blend_rgb(bg, accent, alpha_logo)
    bbox = [cx - ring_r, cy - ring_r, cx + ring_r, cy + ring_r]
    if sweep >= 359.5:
        draw.ellipse(bbox, outline=ring_col, width=ring_w)
    else:
        draw.arc(bbox, start=-90, end=-90 + sweep, fill=ring_col, width=ring_w)

    # Inner pulsing dot
    dot_r = int(round((12 + 3.5 * pulse) * SS * (0.4 + 0.6 * alpha_logo)))
    dot_col = blend_rgb(bg, accent, alpha_logo * (0.75 + 0.25 * pulse))
    if dot_r > 0:
        draw.ellipse([cx - dot_r, cy - dot_r, cx + dot_r, cy + dot_r], fill=dot_col)

    # Wordmark "OliOS"
    tx = cx + ring_r + gap - wb[0]
    ty = cy - word_h // 2 - wb[1] - 4 * SS
    draw.text((tx, ty), word, font=title_font, fill=blend_rgb(bg, ink, alpha_logo))

    # Minimal 3-dot breathing indicator underneath
    dot_y = sh // 2 + 88 * SS
    dot_spacing = 24 * SS
    base_r = 4.5 * SS
    for i in range(3):
        if idx < INTRO_FRAMES:
            da = alpha_sub * 0.45
            dr = base_r
        else:
            phase = ((idx - INTRO_FRAMES) / float(LOOP_FRAMES) - i * 0.18) % 1.0
            wave = 0.5 - 0.5 * math.cos(2.0 * math.pi * phase)
            da = 0.28 + 0.72 * wave
            dr = base_r * (0.85 + 0.45 * wave)
        dx = sw // 2 + (i - 1) * dot_spacing
        dc = blend_rgb(bg, accent if da > 0.65 else soft, da)
        draw.ellipse([dx - dr, dot_y - dr, dx + dr, dot_y + dr], fill=dc)

    out = img.resize((W, H), Image.LANCZOS)
    # Convert RGB -> BGRA (little-endian XRGB8888 expected by splash.c)
    r, g, b = out.split()
    a = Image.new("L", (W, H), 255)
    bgra = Image.merge("RGBA", (b, g, r, a))
    return bgra.tobytes()


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    themes = [
        ("frames.bin", (0x11, 0x13, 0x10), (0xE4, 0xE2, 0xD8), (0xBE, 0xF2, 0x3C), (0x6D, 0x72, 0x6A)),
        ("frames-light.bin", (0xE6, 0xE4, 0xDA), (0x1D, 0x1F, 0x1B), (0x68, 0x9F, 0x00), (0x8A, 0x89, 0x80)),
    ]
    for name, bg, ink, accent, soft in themes:
        frames = [render_frame(i, bg, ink, accent, soft) for i in range(TOTAL_FRAMES)]
        out_path = os.path.join(OUT_DIR, name)
        msf.write_bands(out_path, frames, W, H, FPS, loop=INTRO_FRAMES)
        # Round-trip decode verification using make-splash-frames.py
        rw, rh, rfps, rloop, rframes = msf.read_frames(out_path)
        assert (rw, rh, rfps, rloop, len(rframes)) == (W, H, FPS, INTRO_FRAMES, TOTAL_FRAMES), (
            f"Mismatch on {name}: {(rw, rh, rfps, rloop, len(rframes))}"
        )
        expected_corner = [bg[2], bg[1], bg[0], 255]
        got_corner = list(rframes[0][:4])
        assert got_corner == expected_corner, f"Corner mismatch: {got_corner} != {expected_corner}"
        print(f"Verified {name}: {rw}x{rh} @ {rfps}fps, {len(rframes)} frames, loop={rloop}, corner={got_corner}")


if __name__ == "__main__":
    main()
