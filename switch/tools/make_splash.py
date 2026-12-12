#!/usr/bin/env python3
"""Generate a razor-sharp 1920x1080 (2x supersampled) procedural boot splash
for GT4 Revisited on Nintendo Switch.

Matches the luxury dark-crimson / brushed-gold ArakiW dedication aesthetic
from pure vector geometry and native vector typography (zero raster inpainting
or ghosting artifacts).
"""
import argparse
import os
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

OUT_W, OUT_H = 1920, 1080
SS = 2  # Render at 3840x2160 and Lanczos-downsample to 1920x1080
W, H = OUT_W * SS, OUT_H * SS
# Scale factor from 1280x720 reference coordinate system -> 3840x2160 canvas (exact 3.0x!)
S = W / 1280.0

DEFAULT_FONT_DIR = os.environ.get('GT4R_FONT_DIR', '')
FONT_REGULAR = os.path.join(DEFAULT_FONT_DIR, 'AlibabaPuHuiTi-3-55-Regular', 'AlibabaPuHuiTi-3-55-Regular.ttf')
FONT_MEDIUM = os.path.join(DEFAULT_FONT_DIR, 'AlibabaPuHuiTi-3-65-Medium', 'AlibabaPuHuiTi-3-65-Medium.ttf')
FONT_SEMIBOLD = os.path.join(DEFAULT_FONT_DIR, 'AlibabaPuHuiTi-3-75-SemiBold', 'AlibabaPuHuiTi-3-75-SemiBold.ttf')

# Fallbacks if AlibabaPuHuiTi-3 is not present on another machine
FALLBACK_CJK = r'C:\Windows\Fonts\msyh.ttc'
FALLBACK_LATIN = r'C:\Windows\Fonts\segoeui.ttf'


def pick_font(path, fallback, size):
    p = path if os.path.exists(path) else fallback
    return ImageFont.truetype(p, int(round(size)))


def make_background():
    """Smooth 16-bit-accurate dark obsidian gradient with centered burgundy studio glow."""
    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
    ty = yy / float(H - 1)

    # Vertical obsidian gradient: top (13, 15, 20) -> mid (15, 17, 23) -> bottom (11, 13, 18)
    r = 13.0 + 3.0 * np.sin(ty * np.pi) - 2.0 * ty
    g = 15.0 + 3.0 * np.sin(ty * np.pi) - 2.0 * ty
    b = 20.0 + 4.0 * np.sin(ty * np.pi) - 2.0 * ty

    # Centered warm crimson-plum radial glow behind the hero text
    cx, cy = 640.0 * S, 354.0 * S
    sx, sy = 340.0 * S, 185.0 * S
    glow1 = np.exp(-0.5 * (((xx - cx) / sx) ** 2 + ((yy - cy) / sy) ** 2))
    # Subtle broader ambient halo
    glow2 = np.exp(-0.5 * (((xx - cx) / (600.0 * S)) ** 2 + ((yy - cy) / (320.0 * S)) ** 2))

    r += 42.0 * glow1 + 10.0 * glow2
    g += 17.0 * glow1 + 5.0 * glow2
    b += 25.0 * glow1 + 8.0 * glow2

    # Tiny deterministic triangular dither (<=0.5 LSB) to eliminate 8-bit banding completely
    rng = np.random.default_rng(20260404)
    dither = (rng.random((H, W, 3), dtype=np.float32) - rng.random((H, W, 3), dtype=np.float32)) * 0.6
    arr = np.stack([r, g, b], axis=-1) + dither
    arr = np.clip(np.rint(arr), 0, 255).astype(np.uint8)
    return Image.fromarray(arr, mode='RGB')


def tracked_width(draw, text, f, tracking):
    if not text:
        return 0.0
    total = 0.0
    for ch in text:
        total += draw.textlength(ch, font=f) + tracking
    return total - tracking


def draw_tracked_centered(img, cx, cy, text, f, fill, tracking, shadow=False):
    """Draw tracked text centered on (cx, cy) with optional subtle contrast shadow."""
    tmp_draw = ImageDraw.Draw(img)
    total_w = tracked_width(tmp_draw, text, f, tracking)
    bbox = f.getbbox(text)
    h = bbox[3] - bbox[1]
    x0 = cx - total_w / 2.0
    y0 = cy - h / 2.0 - bbox[1]

    if shadow:
        layer = Image.new('RGBA', img.size, (0, 0, 0, 0))
        sd = ImageDraw.Draw(layer)
        x = x0
        for ch in text:
            sd.text((x, y0 + 2.0 * S), ch, font=f, fill=(0, 0, 0, 145))
            x += sd.textlength(ch, font=f) + tracking
        layer = layer.filter(ImageFilter.GaussianBlur(radius=4.5 * S))
        img.paste(layer, (0, 0), layer)

    draw = ImageDraw.Draw(img)
    x = x0
    for ch in text:
        draw.text((x, y0), ch, font=f, fill=fill)
        x += draw.textlength(ch, font=f) + tracking


def build_splash(out_path):
    img = make_background().convert('RGBA')
    draw = ImageDraw.Draw(img)

    # 1. Corner diagonal racing wedges (top-left & bottom-right symmetric)
    maroon = (50, 19, 25, 255)
    brass = (118, 98, 62, 255)
    brass_edge = (152, 126, 78, 255)

    # Top-left wedge
    draw.polygon([(0, 0), (311 * S, 0), (141 * S, 261 * S), (0, 261 * S)], fill=maroon)
    draw.polygon([(318 * S, 0), (332 * S, 0), (162 * S, 261 * S), (148 * S, 261 * S)], fill=brass)
    draw.line([(318 * S, 0), (148 * S, 261 * S)], fill=brass_edge, width=max(1, int(round(1.0 * S))))

    # Bottom-right wedge (exact 180-deg rotational symmetry)
    draw.polygon([(W, H), ((1280 - 311) * S, H), ((1280 - 141) * S, (720 - 261) * S), (W, (720 - 261) * S)], fill=maroon)
    draw.polygon([((1280 - 318) * S, H), ((1280 - 332) * S, H), ((1280 - 162) * S, (720 - 261) * S), ((1280 - 148) * S, (720 - 261) * S)], fill=brass)
    draw.line([((1280 - 318) * S, H), ((1280 - 148) * S, (720 - 261) * S)], fill=brass_edge, width=max(1, int(round(1.0 * S))))

    # 2. Outer geometric hairline frame + warm gold corner L-brackets
    x1, y1 = int(round(38 * S)), int(round(34 * S))
    x2, y2 = int(round(1242 * S)), int(round(686 * S))
    fw = max(2, int(round(1.25 * S)))
    white_frame = (232, 236, 242, 235)
    gold_corner = (224, 178, 92, 255)
    clen = int(round(28 * S))

    draw.rectangle([x1, y1, x2, y2], outline=white_frame, width=fw)
    # Draw crisp gold L-brackets over the 4 corners
    cw = max(2, int(round(1.6 * S)))
    # Top-left
    draw.rectangle([x1, y1, x1 + clen, y1 + cw - 1], fill=gold_corner)
    draw.rectangle([x1, y1, x1 + cw - 1, y1 + clen], fill=gold_corner)
    # Top-right
    draw.rectangle([x2 - clen, y1, x2, y1 + cw - 1], fill=gold_corner)
    draw.rectangle([x2 - cw + 1, y1, x2, y1 + clen], fill=gold_corner)
    # Bottom-left
    draw.rectangle([x1, y2 - cw + 1, x1 + clen, y2], fill=gold_corner)
    draw.rectangle([x1, y2 - clen, x1 + cw - 1, y2], fill=gold_corner)
    # Bottom-right
    draw.rectangle([x2 - clen, y2 - cw + 1, x2, y2], fill=gold_corner)
    draw.rectangle([x2 - cw + 1, y2 - clen, x2, y2], fill=gold_corner)

    # 3. Upper & lower horizontal rules with racing-crimson center accents
    crimson = (222, 36, 50, 255)
    gold_rule = (218, 174, 92, 255)

    # Upper rule (y = 264)
    uy = int(round(264 * S))
    draw.rectangle([int(round(418 * S)), uy - int(round(0.6 * S)), int(round(862 * S)), uy + int(round(0.6 * S))], fill=(242, 245, 250, 235))
    draw.rectangle([int(round(570 * S)), uy - int(round(1.6 * S)), int(round(710 * S)), uy + int(round(1.6 * S))], fill=crimson)

    # Lower rule (y = 424)
    ly = int(round(424 * S))
    draw.rectangle([int(round(460 * S)), ly - int(round(0.8 * S)), int(round(820 * S)), ly + int(round(0.8 * S))], fill=gold_rule)
    draw.rectangle([int(round(612 * S)), ly - int(round(2.4 * S)), int(round(668 * S)), ly + int(round(2.4 * S))], fill=crimson)

    # 4. Razor-sharp vector typography
    cx = W / 2.0

    # Top title
    f_title = pick_font(FONT_MEDIUM, FALLBACK_LATIN, 24.5 * S)
    draw_tracked_centered(
        img, cx, 222 * S,
        'GT4 REVISITED  ·  NINTENDO SWITCH',
        f_title, (220, 226, 236, 255), tracking=3.2 * S, shadow=True
    )

    # Center dedication hero
    f_hero = pick_font(FONT_REGULAR, FALLBACK_CJK, 78.0 * S)
    draw_tracked_centered(
        img, cx, 344 * S,
        '由 ArakiW 敬献',
        f_hero, (252, 253, 255, 255), tracking=4.5 * S, shadow=True
    )

    # Status subtitle
    f_status = pick_font(FONT_REGULAR, FALLBACK_CJK, 21.0 * S)
    draw_tracked_centered(
        img, cx, 480 * S,
        '正在读取光盘与初始化渲染引擎，请稍候...',
        f_status, (186, 194, 208, 255), tracking=1.6 * S, shadow=False
    )

    # Bottom technical footer
    f_foot = pick_font(FONT_MEDIUM, FALLBACK_LATIN, 15.5 * S)
    draw_tracked_centered(
        img, cx, 649 * S,
        'HOMEBREW PORT  ·  SDL3 / MESA',
        f_foot, (132, 142, 158, 255), tracking=3.4 * S, shadow=False
    )

    # Downsample 3840x2160 -> 1920x1080 with Lanczos for razor-sharp anti-aliased edges
    out = img.convert('RGB').resize((OUT_W, OUT_H), Image.Resampling.LANCZOS)
    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    out.save(out_path, format='PNG', optimize=True)
    print(f'Wrote {out_path} ({OUT_W}x{OUT_H}, {os.path.getsize(out_path):,} bytes)')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', default='packaging/splash.png')
    args = ap.parse_args()
    build_splash(args.out)


if __name__ == '__main__':
    main()
