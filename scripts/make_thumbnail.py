#!/usr/bin/env python3
"""Generate the 1920x1080 TrueSeason store thumbnail (assets/thumbnail.png)."""
import math
import random
import os
from PIL import Image, ImageDraw, ImageFont, ImageFilter

S = 2  # supersample factor
W, H = 1920 * S, 1080 * S
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "thumbnail.png")
FONT_BOLD = "/usr/share/fonts/noto/NotoSans-Bold.ttf"
if not os.path.exists(FONT_BOLD):
    FONT_BOLD = "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf"

rnd = random.Random(7)

img = Image.new("RGB", (W, H))
d = ImageDraw.Draw(img)


def lerp(a, b, t):
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))


def vgradient(top, bottom, y0=0, y1=H):
    for y in range(y0, y1):
        c = lerp(top, bottom, (y - y0) / max(1, y1 - y0 - 1))
        d.line([(0, y), (W, y)], fill=c)


# season palette across x: spring, summer, autumn, winter
def season_at(x):
    t = x / W * 4.0
    if t < 1: return 0, t
    if t < 2: return 1, t - 1
    if t < 3: return 2, t - 2
    return 3, t - 3


SKY = [(110, 190, 255), (64, 146, 240), (238, 176, 110), (176, 214, 245)]
SKY_TXT = [(238, 246, 255), (238, 248, 255), (250, 226, 190), (236, 246, 255)]


def smoothstep(t):
    t = max(0.0, min(1.0, t))
    return t * t * (3 - 2 * t)


def sky_cols(x):
    u = x / W * 4.0 - 0.5
    u = max(0.0, min(3.0, u))
    i = min(3, int(u))
    j = min(3, i + 1)
    f = smoothstep(u - i)
    return lerp(SKY[i], SKY[j], f), lerp(SKY_TXT[i], SKY_TXT[j], f)


# sky vertical gradient with blended per-column season tones
for y in range(H):
    sky_t = min(1.0, y / (H * 0.82))
    row = Image.new("RGB", (W, 1))
    px = row.load()
    for x in range(0, W, 2):
        top, bot = sky_cols(x)
        c = lerp(top, bot, sky_t)
        px[x, 0] = c
        if x + 1 < W: px[x + 1, 0] = c
    img.paste(row, (0, y))

# soften sky washes
wash = Image.new("RGBA", (W, H), (0, 0, 0, 0))
wd = ImageDraw.Draw(wash)
# sun in summer quadrant
sx, sy = int(W * 0.36), int(H * 0.20)
for r, a in [(260 * S, 40), (170 * S, 80), (110 * S, 255)]:
    wd.ellipse([sx - r, sy - r, sx + r, sy + r], fill=(255, 236, 150, a))
img = Image.alpha_composite(img.convert("RGBA"), wash).convert("RGB")
d = ImageDraw.Draw(img)

# clouds
def cloud(cx, cy, w):
    bw = w
    bh = int(bw * 0.24)
    boxes = [
        (cx - bw // 2, cy, bw, bh),
        (cx - bw // 3, cy - bh // 2, int(bw * 0.45), bh),
        (cx + bw // 10, cy - int(bh * 0.7), int(bw * 0.32), bh),
    ]
    for bx, by, bww, bhh in boxes:
        wd2 = ImageDraw.Draw(img)
        wd2.rounded_rectangle([bx, by, bx + bww, by + bhh], radius=bhh // 2, fill=(255, 255, 255))

for cx, cy, cw in [(260, 360, 300), (1050, 250, 260), (1650, 400, 340), (3050, 300, 320), (2380, 470, 240)]:
    cloud(cx * S // 2, cy * S // 2, cw * S // 2)


def block(x, y, s, col, shade=0.86):
    """One voxel cube face."""
    x, y, s = int(x), int(y), int(s)
    d.rectangle([x, y, x + s, y + s], fill=col)
    d.rectangle([x + int(s * 0.12), y + int(s * 0.12), x + int(s * 0.72), y + int(s * 0.72)],
                fill=tuple(min(255, int(c * 1.06)) for c in col))
    d.rectangle([x, y + int(s * 0.8), x + s, y + s],
                fill=tuple(int(c * shade) for c in col))


def tree(x, base_y, scale, leaf_cols, snow=False, trunk_col=(97, 62, 38)):
    b = int(26 * scale * S)
    bh = int(6.5 * scale * S)
    # trunk
    for i in range(6):
        block(x, base_y - (i + 1) * b, b, trunk_col, 0.78)
    # crown: voxel blob
    layers = [2, 4, 4, 3, 2]
    cw = b
    for ly, cnt in enumerate(layers):
        y = base_y - bh - (5 - ly) * b
        start = x - (cnt // 2) * cw
        for cxi in range(cnt):
            col = leaf_cols[(ly + cxi) % len(leaf_cols)]
            block(start + cxi * cw, y, cw, col)
            if snow and ly <= 1:
                d.rectangle([start + cxi * cw + 2, y + 2, start + cxi * cw + cw - 2, y + int(cw * 0.3)],
                            fill=(245, 251, 255))


# terrain grid
BS = int(24 * S)  # voxel block size for ground
GROUND_Y = int(H * 0.72)


def ground_top(x):
    si, _ = season_at(x)
    t = x / W * math.tau
    h = 40 * S + 26 * S * math.sin(t * 1.3 + 0.4) + 14 * S * math.sin(t * 3.1 + 1.7)
    return int(GROUND_Y + h)


cols = W // BS + 2
tops = []
for ci in range(cols):
    x = ci * BS + BS // 2
    tops.append(ground_top(x))

for ci in range(cols):
    x = ci * BS
    si, _ = season_at(x + BS // 2)
    top = tops[ci] // BS * BS
    for y in range(top, H, BS):
        depth = (y - top) // BS
        if si == 3:  # winter
            col = (238, 247, 255) if depth == 0 else ((196, 220, 243) if depth < 2 else (128, 160, 194))
        elif si == 0:  # spring
            col = (96, 196, 76) if depth == 0 else ((118, 82, 50) if depth < 3 else (96, 96, 100))
        elif si == 1:  # summer
            col = (88, 176, 62) if depth == 0 else ((205, 178, 86) if depth == 1 else (118, 84, 54))
        else:  # autumn
            col = (168, 148, 66) if depth == 0 else ((124, 88, 46) if depth < 3 else (98, 96, 96))
        jitter = int(rnd.uniform(-8, 8))
        col = tuple(max(0, min(255, c + jitter)) for c in col)
        block(x, y, BS, col)

# depth haze at horizon
haze = Image.new("RGBA", (W, H), (0, 0, 0, 0))
hd = ImageDraw.Draw(haze)
for y in range(GROUND_Y - 40 * S, GROUND_Y + 110 * S):
    a = int(70 * (1 - abs(y - GROUND_Y) / (110.0 * S)))
    hd.line([(0, y), (W, y)], fill=(210, 235, 255, max(0, a)))
img = Image.alpha_composite(img.convert("RGBA"), haze).convert("RGB")
d = ImageDraw.Draw(img)

# trees per season
SPRING_LEAVES = [(242, 156, 196), (248, 186, 214), (214, 236, 122), (236, 142, 186)]
SUMMER_LEAVES = [(62, 150, 46), (78, 172, 58), (96, 190, 72)]
AUTUMN_LEAVES = [(226, 112, 38), (240, 150, 42), (196, 76, 34), (236, 186, 62)]
WINTER_LEAVES = [(96, 140, 120), (112, 156, 134), (78, 118, 104)]

tree_specs = [
    (120, 1.9, SPRING_LEAVES, False),
    (330, 2.4, SPRING_LEAVES, False),
    (560, 2.0, SUMMER_LEAVES, False),
    (760, 2.6, SUMMER_LEAVES, False),
    (1060, 2.2, AUTUMN_LEAVES, False),
    (1300, 2.7, AUTUMN_LEAVES, False),
    (1460, 1.9, WINTER_LEAVES, True),
    (1650, 2.5, WINTER_LEAVES, True),
    (1830, 2.0, WINTER_LEAVES, True),
]
for tx, sc, cols_pal, snow in tree_specs:
    x = int(tx * S)
    base = ground_top(x) + 4 * S
    tree(x - int(13 * sc * S), base, sc, cols_pal, snow=snow)

# foreground dune / windswept sand band across center
dune = Image.new("RGBA", (W, H), (0, 0, 0, 0))
dd = ImageDraw.Draw(dune)
pts_top = []
for x in range(0, W + 8, 8):
    t = x / W
    y = int(H * (0.80 + 0.05 * math.sin(t * math.tau * 1.5 + 0.6)))
    pts_top.append((x, y))
poly = pts_top + [(W, H), (0, H)]
dd.polygon(poly, fill=(226, 196, 124, 235))
# shaded lee sides
for x in range(0, W, 4):
    t = x / W
    y = int(H * (0.80 + 0.05 * math.sin(t * math.tau * 1.5 + 0.6)))
    if math.cos(t * math.tau * 1.5 + 0.6) < -0.3:
        dd.rectangle([x, y, x + 4, y + 30 * S], fill=(196, 160, 92, 235))
img = Image.alpha_composite(img.convert("RGBA"), dune).convert("RGB")
d = ImageDraw.Draw(img)

# wind streaks
for i in range(14):
    x = rnd.randint(0, W - 300 * S)
    y = rnd.randint(int(H * 0.45), int(H * 0.72))
    ln = rnd.randint(90, 220) * S
    d.arc([x, y, x + ln, y + 40 * S], 195, 345, fill=(255, 255, 255), width=3 * S)

# falling leaves (autumn quadrant) and snow (winter quadrant)
for i in range(90):
    x = rnd.randint(int(W * 0.50), int(W * 0.75))
    y = rnd.randint(int(H * 0.18), int(H * 0.78))
    r = rnd.randint(4, 9) * S
    c = AUTUMN_LEAVES[i % len(AUTUMN_LEAVES)]
    d.ellipse([x, y, x + r, y + r], fill=c)
for i in range(160):
    x = rnd.randint(int(W * 0.75), W - 4)
    y = rnd.randint(int(H * 0.08), int(H * 0.80))
    r = rnd.randint(2, 6) * S
    d.ellipse([x, y, x + r, y + r], fill=(255, 255, 255))

# title with shadow (auto-fit to a safe width)
title = "TrueSeason"
sub = "Seasons, wind and dunes for Calcite"
fs = 320 * S
while fs > 100 * S:
    font_title = ImageFont.truetype(FONT_BOLD, fs)
    tb = d.textbbox((0, 0), title, font=font_title)
    if tb[2] - tb[0] <= 1500 * S:
        break
    fs -= 6 * S
font_sub = ImageFont.truetype(FONT_BOLD, 72 * S)
tx, ty = 90 * S, 30 * S
for off in [(12, 14), (8, 10), (5, 7)]:
    d.text((tx + off[0] * S // 2, ty + off[1] * S // 2), title, font=font_title, fill=(14, 44, 96))
d.text((tx, ty), title, font=font_title, fill=(255, 255, 255))
# subtitle pill (below the title glyphs)
bbox = d.textbbox((0, 0), sub, font=font_sub)
pad_x, pad_y = 26 * S, 14 * S
bx, by = tx + 4 * S, ty + tb[3] + 40 * S
d.rounded_rectangle([bx + bbox[0] - pad_x, by + bbox[1] - pad_y,
                     bx + bbox[2] + pad_x, by + bbox[3] + pad_y],
                    radius=18 * S, fill=(10, 40, 90))
d.text((bx, by), sub, font=font_sub, fill=(235, 248, 255))

img = img.resize((1920, 1080), Image.LANCZOS)
os.makedirs(os.path.dirname(OUT), exist_ok=True)
img.save(OUT, "PNG", optimize=True)
print("wrote", os.path.abspath(OUT), img.size)
