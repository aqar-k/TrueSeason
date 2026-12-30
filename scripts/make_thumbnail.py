#!/usr/bin/env python3
"""Generate the 1920x1080 TrueSeason store thumbnail (assets/thumbnail.png).

Pixel-art landscape at 480x270 scaled 4x, ordered dithering, Calcite-blue
palette with seasonal accents, matching the calcitemc.com plugin cards.
"""
import math
import os
import random
from PIL import Image, ImageDraw, ImageFont

LW, LH = 480, 270
SCALE = 4
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "thumbnail.png")
FONT_BOLD = "/usr/share/fonts/noto/NotoSans-Bold.ttf"
if not os.path.exists(FONT_BOLD):
    FONT_BOLD = "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf"

rnd = random.Random(23)
BAYER = [
    [0, 8, 2, 10],
    [12, 4, 14, 6],
    [3, 11, 1, 9],
    [15, 7, 13, 5],
]


def bth(x, y):
    return (BAYER[y & 3][x & 3] + 0.5) / 16.0


def mix(a, b, t):
    t = max(0.0, min(1.0, t))
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))


def dither(a, b, t, x, y):
    return b if bth(x, y) < t else a


# palette
NAVY = (8, 20, 82)
BG0 = (10, 30, 122)
BG1 = (17, 46, 166)
BG2 = (30, 78, 216)
BG3 = (66, 120, 242)
BG4 = (132, 174, 252)
PALE = (208, 228, 255)
WHITE = (255, 255, 255)

GRASS_D = (26, 104, 72)
GRASS = (52, 156, 82)
GRASS_L = (112, 204, 112)
SPR_D = (188, 96, 150)
SPR = (238, 142, 186)
SPR_L = (255, 202, 224)

SUM_D = (24, 112, 58)
SUM = (54, 160, 74)
SUM_L = (116, 208, 96)

AUT_D = (118, 54, 32)
AUT = (192, 90, 38)
AUT_L = (238, 134, 42)
GOLD = (246, 192, 74)
AUT_GREEN = (142, 146, 58)

SNOW_D = (164, 198, 238)
SNOW = (226, 240, 255)
ICE = (120, 172, 234)
PINE = (68, 120, 118)
PINE_D = (44, 90, 98)
PINE_L = (100, 154, 140)

TRUNK = (92, 58, 36)
TRUNK_L = (134, 88, 52)

SAND_D = (198, 152, 84)
SAND = (244, 210, 132)
SAND_L = (255, 236, 182)

img = Image.new("RGB", (LW, LH))
px = img.load()

# ---- sky: dithered vertical gradient ----
SKY_STOPS = [(0.00, BG0), (0.30, BG1), (0.58, BG2), (0.80, BG3), (0.94, BG4)]
for y in range(LH):
    u = y / float(LH)
    for x in range(LW):
        for i in range(len(SKY_STOPS) - 1):
            p0, c0 = SKY_STOPS[i]
            p1, c1 = SKY_STOPS[i + 1]
            if u <= p1 or i == len(SKY_STOPS) - 2:
                t = (u - p0) / (p1 - p0)
                px[x, y] = dither(c0, c1, t, x, y)
                break

# stars
for _ in range(90):
    x = rnd.randint(0, LW - 1)
    y = rnd.randint(0, int(LH * 0.62))
    c = WHITE if rnd.random() < 0.5 else PALE
    px[x, y] = c
    if rnd.random() < 0.18:
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            if 0 <= x + dx < LW and 0 <= y + dy < LH:
                px[x + dx, y + dy] = BG4

# moon (upper right)
MX, MY, MR = 412, 56, 21
for y in range(MY - MR - 2, MY + MR + 3):
    for x in range(MX - MR - 2, MX + MR + 3):
        if 0 <= x < LW and 0 <= y < LH:
            dx, dy = x - MX, y - MY
            dist = math.sqrt(dx * dx + dy * dy)
            if dist <= MR:
                # dithered shading toward bottom right
                sh = 0.25 + 0.55 * ((dx * 0.5 + dy) / (MR * 1.4))
                c = dither(WHITE, PALE, sh, x, y)
                px[x, y] = c
            elif dist <= MR + 6:
                px[x, y] = dither(BG3, BG4, 0.55 * (1 - (dist - MR) / 6.0), x, y)
# craters
for cx, cy, r in [(-6, -5, 4), (4, 3, 5), (-2, 8, 3), (8, -7, 2)]:
    for y in range(MY + cy - r, MY + cy + r + 1):
        for x in range(MX + cx - r, MX + cx + r + 1):
            if (x - MX - cx) ** 2 + (y - MY - cy) ** 2 <= r * r:
                if 0 <= x < LW and 0 <= y < LH:
                    px[x, y] = dither(PALE, BG4, 0.5, x, y)

# puffy blocky pixel clouds (right/mid, away from title area)
def cloud(cx, cy, w, blocks):
    for dx, dy, bw, bh in blocks:
        for yy in range(cy + dy, cy + dy + bh):
            for xx in range(cx + dx, cx + dx + bw):
                if 0 <= xx < LW and 0 <= yy < LH:
                    row = (yy - cy - dy) / max(1.0, bh - 1.0)
                    if row < 0.35:
                        c = WHITE if bth(xx, yy) < 0.45 else PALE
                    elif row < 0.75:
                        c = PALE if bth(xx, yy) < 0.55 else BG4
                    else:
                        c = BG4 if bth(xx, yy) < 0.6 else BG3
                    px[xx, yy] = c


def cloud_shape(w):
    w = max(20, w)
    a = int(w * 0.42)
    return [
        (-w // 2, 0, w, 4),
        (-w // 2 + int(w * 0.12), -3, a, 4),
        (-w // 2 + int(w * 0.42), -5, int(w * 0.30), 4),
        (-w // 2 + int(w * 0.55), -2, int(w * 0.34), 3),
    ]


for cx, cy, cw in [(300, 58, 46), (370, 118, 62), (262, 112, 38)]:
    cloud(cx, cy, cw, cloud_shape(cw))

# distant mountain ridges (two dithered layers)
for x in range(LW):
    h1 = int(158 + 20 * math.sin(x * 0.021 + 0.7) + 10 * math.sin(x * 0.053 + 2.1))
    for y in range(max(0, h1), LH):
        px[x, y] = dither(BG2, BG3, 0.35 + 0.25 * ((y - h1) / 60.0), x, y)
for x in range(LW):
    h2 = int(176 + 11 * math.sin(x * 0.031 + 2.4) + 5 * math.sin(x * 0.081 + 0.4))
    for y in range(max(0, h2), LH):
        px[x, y] = dither(BG1, BG2, 0.45 + 0.3 * ((y - h2) / 40.0), x, y)

# ---- ground with four seasonal bands ----
ZONE_X = [0, 120, 240, 360, 480]


def zone(x):
    for i in range(4):
        if x < ZONE_X[i + 1]:
            return i
    return 3


def ground_top(x):
    t = x / float(LW) * math.tau
    h = 196 + 9 * math.sin(t * 1.4 + 0.5) + 4 * math.sin(t * 3.3 + 1.2)
    return int(round(h / 2.0) * 2)  # 2px steps -> blocky terrain


GTOP = [ground_top(x) for x in range(LW)]


def ground_px(z, x, y, d):
    if z == 0:  # spring
        if d < 3: return GRASS_L
        if d < 6: return GRASS
        return dither(GRASS, GRASS_D, min(1.0, (d - 6) / 26.0), x, y)
    if z == 1:  # summer
        if d < 3: return SUM_L
        if d < 6: return SUM
        return dither(SUM, SUM_D, min(1.0, (d - 6) / 26.0), x, y)
    if z == 2:  # autumn
        if d < 3: return GOLD
        if d < 6: return AUT_GREEN
        return dither(AUT_GREEN, AUT_D, min(1.0, (d - 6) / 26.0), x, y)
    # winter
    if d < 5: return SNOW
    if d < 9: return dither(SNOW, SNOW_D, 0.5, x, y)
    return dither(SNOW_D, ICE, min(1.0, (d - 9) / 30.0), x, y)


BLEND = 8


def borders_at(y):
    return [ZONE_X[i + 1] + int(7 * math.sin(y * 0.17 + i * 1.9)
                                 + 3 * math.sin(y * 0.43 + i * 0.7))
            for i in range(3)]


for x in range(LW):
    top = GTOP[x]
    for y in range(top, LH):
        d = y - top
        bs = borders_at(y)
        z = 0
        while z < 3 and x >= bs[z]:
            z += 1
        c = ground_px(z, x, y, d)
        # dithered blend around the wavy border
        if z < 3:
            dist = bs[z] - x
            if 0 <= dist < BLEND:
                t = (BLEND - dist) / (BLEND + 1.0)
                if bth(x + (y // 3), y) < t * 0.85:
                    c = ground_px(z + 1, x, y, d)
        elif z > 0:
            dist = x - bs[z - 1]
            if 0 <= dist < BLEND:
                t = (BLEND - dist) / (BLEND + 1.0)
                if bth(x + (y // 3), y) < t * 0.85:
                    c = ground_px(z - 1, x, y, d)
        px[x, y] = c


def pfill(x0, y0, x1, y1, col):
    for yy in range(int(y0), int(y1)):
        for xx in range(int(x0), int(x1)):
            if 0 <= xx < LW and 0 <= yy < LH:
                px[xx, yy] = col


def pshade_rect(x0, y0, x1, y1, base, light, dark, mode="dither"):
    for yy in range(int(y0), int(y1)):
        for xx in range(int(x0), int(x1)):
            if 0 <= xx < LW and 0 <= yy < LH:
                fx = (xx - x0) / max(1, (x1 - x0 - 1))
                fy = (yy - y0) / max(1, (y1 - y0 - 1))
                if fy < 0.22 or fx < 0.16:
                    px[xx, yy] = dither(light, base, 0.35, xx, yy)
                elif fy > 0.68 or fx > 0.84:
                    px[xx, yy] = dither(dark, base, 0.45, xx, yy)
                else:
                    px[xx, yy] = base


def tree_clusters(x, base_y, size, lightc, basec, darkc, tw):
    th = int(18 * size)
    pshade_rect(x - tw, base_y - th, x + tw, base_y, TRUNK, TRUNK_L, TRUNK, )
    # canopy block clusters around top of trunk
    ty = base_y - th
    clusters = [
        (-int(16 * size), -int(20 * size), int(22 * size), int(17 * size)),
        (-int(3 * size), -int(27 * size), int(20 * size), int(18 * size)),
        (-int(12 * size), -int(9 * size), int(19 * size), int(15 * size)),
        (int(3 * size), -int(12 * size), int(16 * size), int(14 * size)),
    ]
    for cx, cy, cw, ch in clusters:
        pshade_rect(x + cx, ty + cy, x + cx + cw, ty + cy + ch, basec, lightc, darkc)


def pine_tree(x, base_y, size):
    th = int(10 * size)
    pshade_rect(x - 2, base_y - th, x + 3, base_y, TRUNK, TRUNK_L, TRUNK)
    y = base_y - th
    tiers = [(30, 9), (25, 9), (20, 8), (14, 8), (9, 7)]
    for i, (w, hh) in enumerate(tiers):
        ww = int(w * size)
        hh = int(hh * size)
        y -= hh - 2
        for yy in range(y, y + hh):
            for xx in range(x - ww // 2, x + ww // 2 + 1):
                if 0 <= xx < LW and 0 <= yy < LH:
                    hy = yy - y
                    if hy < 2 or (hy < 4 and bth(xx, yy) < 0.45):
                        px[xx, yy] = dither(WHITE, SNOW, 0.6, xx, yy)
                    elif hy > hh - 2:
                        px[xx, yy] = dither(PINE, PINE_D, 0.5, xx, yy)
                    else:
                        px[xx, yy] = dither(PINE_L, PINE, 0.35, xx, yy)
        y += 2


# trees per season
for x, sz in [(54, 0.95), (150, 1.0), (246, 0.95), (300, 1.05), (394, 1.05), (432, 0.9)]:
    z = zone(x)
    by = GTOP[x] + 2
    if z == 0:
        tree_clusters(x, by, sz, SPR_L, SPR, SPR_D, 3)
    elif z == 1:
        tree_clusters(x, by, sz, GRASS_L, SUM, SUM_D, 3)
    elif z == 2:
        tree_clusters(x, by, sz, GOLD, AUT, AUT_D, 3)
    else:
        pine_tree(x, by, sz)

# smaller background trees
for x, sz in [(98, 0.65), (200, 0.7), (342, 0.7), (454, 0.65)]:
    z = zone(x)
    by = GTOP[x] + 2
    if z == 0:
        tree_clusters(x, by, sz, SPR_L, SPR, SPR_D, 2)
    elif z == 1:
        tree_clusters(x, by, sz, GRASS_L, SUM, SUM_D, 2)
    elif z == 2:
        tree_clusters(x, by, sz, AUT_L, AUT, AUT_D, 2)
    else:
        pine_tree(x, by, sz)

# falling leaves / petals / snow specks
for _ in range(45):
    x = rnd.randint(0, 120); y = rnd.randint(105, 225)
    px[x, y] = SPR_L if rnd.random() < 0.6 else SPR
for _ in range(55):
    x = rnd.randint(240, 360); y = rnd.randint(95, 230)
    px[x, y] = rnd.choice([AUT_L, AUT, GOLD])
for _ in range(110):
    x = rnd.randint(360, LW - 1); y = rnd.randint(40, 250)
    px[x, y] = WHITE if rnd.random() < 0.7 else SNOW

# ---- foreground wind-swept dune ----
def dune_top(x):
    u = (x - 60) / 360.0
    if u < 0 or u > 1:
        return None
    ridge = (30 * math.sin(u * math.pi) ** 1.15
             + 12 * math.sin(u * math.pi * 2.1 + 0.4)
             + 8 * math.sin(u * math.pi * 3.7 + 1.3))
    return int(round((LH - 8 - ridge) / 2.0) * 2)


for x in range(60, 420):
    dt = dune_top(x)
    if dt is None:
        continue
    # windward vs lee side determined by local slope
    slope = (dune_top(x + 2) or dt) - (dune_top(x - 2) or dt)
    for y in range(dt, LH):
        d = y - dt
        if d < 3:
            c = dither(SAND_L, SAND, 0.25, x, y)
        elif slope > 0 and d < 26:
            # shaded lee face
            c = dither(SAND, SAND_D, min(1.0, 0.25 + d / 30.0), x, y)
        elif d < 12:
            c = dither(SAND, SAND_L, 0.3, x, y)
        else:
            c = dither(SAND, SAND_D, min(1.0, (d - 12) / 28.0), x, y)
        # ripple lines
        if d in (9, 17, 25) and bth(x, y) < 0.55:
            c = SAND_D if slope <= 0 else SAND
        px[x, y] = c

# wind streaks on the dune
for _ in range(10):
    x = rnd.randint(120, 360)
    y = rnd.randint(LH - 34, LH - 16)
    ln = rnd.randint(14, 34)
    for i in range(ln):
        if 0 <= x + i < LW and 0 <= y - i // 6 < LH:
            if (i % 3) != 0:
                px[x + i, y - i // 6] = SAND_L if bth(x + i, y) < 0.6 else WHITE

# upscale pixel art to 1920x1080
out = img.resize((1920, 1080), Image.NEAREST).convert("RGBA")
d = ImageDraw.Draw(out)

# ---- title + tagline (crisp, top-left like the other Calcite cards) ----
title = "TrueSeason"
sub = "Seasons, wind and dunes for Calcite"
font_title = ImageFont.truetype(FONT_BOLD, 150)
font_sub = ImageFont.truetype(FONT_BOLD, 46)
tx, ty = 64, 48
tb = d.textbbox((0, 0), title, font=font_title)
sb = d.textbbox((0, 0), sub, font=font_sub)

# soft dark band behind text for contrast
band = Image.new("RGBA", out.size, (0, 0, 0, 0))
bd = ImageDraw.Draw(band)
for i in range(150):
    a = int(120 * (1 - i / 150.0) ** 1.5)
    bd.rectangle([0, i, 1100, i + 1], fill=(8, 22, 78, a))
out = Image.alpha_composite(out, band).convert("RGBA")
d = ImageDraw.Draw(out)

for off, col in [((5, 6), (6, 16, 60)), ((3, 4), (6, 16, 60)), ((2, 2), (6, 16, 60))]:
    d.text((tx + off[0], ty + off[1]), title, font=font_title, fill=col)
d.text((tx, ty), title, font=font_title, fill=WHITE)

sy = ty + tb[3] + 26
for off in [(3, 4), (2, 2)]:
    d.text((tx + 2 + off[0], sy + off[1]), sub, font=font_sub, fill=(6, 16, 60))
d.text((tx + 2, sy), sub, font=font_sub, fill=PALE)

out = out.convert("RGB")
os.makedirs(os.path.dirname(OUT), exist_ok=True)
out.save(OUT, "PNG", optimize=True)
print("wrote", os.path.abspath(OUT), out.size)
