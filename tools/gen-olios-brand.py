#!/usr/bin/env python3
"""Generate OliOS launcher, loading loop, and Web File Transfer assets from res/brand/."""
import base64
import io
import math
import os
from PIL import Image, ImageDraw, ImageFilter

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
BRAND = os.path.join(REPO, "res", "brand")
WEB = os.path.join(REPO, "res", "web")
LOADING = os.path.join(REPO, "res", "loading")
LOADING_LIGHT = os.path.join(LOADING, "light")

VIOLET = (0x86, 0x46, 0xFF)
DARK_BG = (0x11, 0x13, 0x10)
LIGHT_INK = (0x1D, 0x1F, 0x1B)


def png_b64(img):
    buf = io.BytesIO()
    img.save(buf, format="PNG", optimize=True)
    return base64.b64encode(buf.getvalue()).decode("ascii")


def write_img_svg(path, img, label):
    w, h = img.size
    b64 = png_b64(img)
    svg = (
        f'<svg viewBox="0 0 {w} {h}" xmlns="http://www.w3.org/2000/svg" '
        f'role="img" aria-label="{label}">'
        f'<image width="{w}" height="{h}" href="data:image/png;base64,{b64}"/>'
        f'</svg>\n'
    )
    with open(path, "w", encoding="utf-8") as f:
        f.write(svg)


def tint_rgba(img, rgb, alpha_scale=1.0):
    _, _, _, a = img.split()
    if alpha_scale != 1.0:
        a = a.point(lambda p: int(round(p * alpha_scale)))
    solid = Image.new("RGB", img.size, rgb)
    return Image.merge("RGBA", (*solid.split(), a))


def build_web_assets():
    logo_main = Image.open(os.path.join(BRAND, "logo-main.png")).convert("RGBA")
    logo_violet = Image.open(os.path.join(BRAND, "logo-violet.png")).convert("RGBA")
    icon_violet = Image.open(os.path.join(BRAND, "icon-violet.png")).convert("RGBA")
    icon_crop = icon_violet.crop(icon_violet.getbbox())

    # 1. mark.svg (dark mode) & mark-light.svg (light mode)
    mw = 440
    mh = int(round(mw * logo_main.height / logo_main.width))
    write_img_svg(os.path.join(WEB, "mark.svg"), logo_main.resize((mw, mh), Image.LANCZOS), "OliOS")
    write_img_svg(os.path.join(WEB, "mark-light.svg"), logo_violet.resize((mw, mh), Image.LANCZOS), "OliOS")

    # 2. Favicon icon.svg (dark rounded square + violet emblem)
    fav = Image.new("RGBA", (128, 128), (0, 0, 0, 0))
    d = ImageDraw.Draw(fav)
    d.rounded_rectangle([0, 0, 127, 127], radius=28, fill=DARK_BG + (255,))
    ih = 86
    iw = int(round(ih * icon_crop.width / icon_crop.height))
    em = icon_crop.resize((iw, ih), Image.LANCZOS)
    fav.alpha_composite(em, ((128 - iw) // 2, (128 - ih) // 2))
    write_img_svg(os.path.join(WEB, "icon.svg"), fav, "OliOS")

    # 3. Gate / mobile icons (zyper.svg, zyper-shut.svg, zyper-wrong.svg, zyper-land.svg)
    gw, gh = 148, 156
    eh = 132
    ew = int(round(eh * icon_crop.width / icon_crop.height))
    base_icon = Image.new("RGBA", (gw, gh), (0, 0, 0, 0))
    base_icon.alpha_composite(icon_crop.resize((ew, eh), Image.LANCZOS), ((gw - ew) // 2, (gh - eh) // 2))
    write_img_svg(os.path.join(WEB, "zyper.svg"), base_icon, "OliOS")
    write_img_svg(os.path.join(WEB, "zyper-land.svg"), base_icon, "OliOS")
    write_img_svg(os.path.join(WEB, "zyper-shut.svg"), tint_rgba(base_icon, VIOLET, 0.55), "OliOS")
    write_img_svg(os.path.join(WEB, "zyper-wrong.svg"), tint_rgba(base_icon, (0xE0, 0x48, 0x58), 1.0), "OliOS")
    print("Generated Web UI SVG brand assets in res/web/")


def build_about_card():
    """300x400 rounded card for MENU > About OliOS page 3 (res/zyper.png)."""
    w, h = 300, 400
    card = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    # 4x supersampled rounded card mask for silky smooth corners
    mask_hi = Image.new("L", (w * 4, h * 4), 0)
    ImageDraw.Draw(mask_hi).rounded_rectangle([0, 0, w * 4 - 1, h * 4 - 1], radius=28 * 4, fill=255)
    mask = mask_hi.resize((w, h), Image.LANCZOS)
    bg = Image.new("RGBA", (w, h), VIOLET + (255,))
    card.paste(bg, (0, 0), mask)

    icon_w = Image.open(os.path.join(BRAND, "icon-white.png")).convert("RGBA")
    icon_w = icon_w.crop(icon_w.getbbox())
    ih = 176
    iw = int(round(ih * icon_w.width / icon_w.height))
    em = icon_w.resize((iw, ih), Image.LANCZOS)
    card.alpha_composite(em, ((w - iw) // 2, 74))

    logo_w = Image.open(os.path.join(BRAND, "logo-white.png")).convert("RGBA")
    lw = 172
    lh = int(round(lw * logo_w.height / logo_w.width))
    card.alpha_composite(logo_w.resize((lw, lh), Image.LANCZOS), ((w - lw) // 2, 286))

    out = os.path.join(REPO, "res", "zyper.png")
    card.save(out, format="PNG", optimize=True)
    print(f"Generated About brand card: {out} ({w}x{h})")


def build_loading_loop():
    """12 frames (120x116 RGBA, loop bounce) for dark and light themes."""
    os.makedirs(LOADING_LIGHT, exist_ok=True)
    icon_v = Image.open(os.path.join(BRAND, "icon-violet.png")).convert("RGBA")
    icon_crop = icon_v.crop(icon_v.getbbox())
    fw, fh = 120, 116
    nframes = 12

    for light in (False, True):
        out_dir = LOADING_LIGHT if light else LOADING
        for i in range(nframes):
            # Bounce curve 0..1 across 12 frames
            t = 0.5 - 0.5 * math.cos(math.pi * i / (nframes - 1))
            scale = 0.90 + 0.10 * t
            y_float = int(round((1.0 - t) * 7)) - 3
            eh = int(round(78 * scale))
            ew = int(round(eh * icon_crop.width / icon_crop.height))
            em = icon_crop.resize((ew, eh), Image.LANCZOS)

            frame = Image.new("RGBA", (fw, fh), (0, 0, 0, 0))
            cx = (fw - ew) // 2
            cy = (fh - eh) // 2 - 4 + y_float

            if light:
                # Subtle soft drop shadow blurred on full frame (no box clipping)
                sh_layer = Image.new("RGBA", (fw, fh), (0, 0, 0, 0))
                sh_layer.alpha_composite(tint_rgba(em, LIGHT_INK, 0.18 + 0.06 * t), (cx, cy + 5))
                frame.alpha_composite(sh_layer.filter(ImageFilter.GaussianBlur(5)), (0, 0))
            else:
                # Subtle violet outer glow blurred on full frame (no box clipping)
                glow_layer = Image.new("RGBA", (fw, fh), (0, 0, 0, 0))
                glow_layer.alpha_composite(tint_rgba(em, VIOLET, 0.25 + 0.20 * t), (cx, cy))
                frame.alpha_composite(glow_layer.filter(ImageFilter.GaussianBlur(7)), (0, 0))

            frame.alpha_composite(em, (cx, cy))
            frame.save(os.path.join(out_dir, f"zyper-{i:02d}.png"), format="PNG", optimize=True)
    print("Generated 12-frame dark + light loading loop in res/loading/")


if __name__ == "__main__":
    build_web_assets()
    build_about_card()
    build_loading_loop()
