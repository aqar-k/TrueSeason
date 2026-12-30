#!/usr/bin/env python3
"""Generate the 512x512 TrueSeason store icon (assets/icon.png)."""
import math
import os
import random
from PIL import Image

L = 64
S = 512 // L
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "icon.png")
rnd = random.Random(11)
BAYER = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]


def bth(x, y):
    return (BAYER[y & 3][x & 3] + 0.5) / 16.0


def mix(a, b, t):
    t = max(0.0, min(1.0, t))
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))


def dith(a, b, t, x, y):
    return b if bth(x, y) < t else a


NAVY = (8, 20, 82)
BG0 = (10, 30, 122)
BG1 = (17, 46, 166)
BG2 = (30, 78, 216)
BG3 = (66, 120, 242)
BG4 = (132, 174, 252)
WHITE = (255, 255, 255)
PALE = (208, 228, 255)

SPR_D, SPR, SPR_L = (188, 96, 150), (238, 142, 186), (255, 210, 228)
SUM_D, SUM, SUM_L = (24, 112, 58), (54, 160, 74), (126, 212, 106)
AUT_D, AUT, AUT_L = (118, 54, 32), (192, 90, 38), (240, 150, 44)
GOLD = (248, 196, 78)
WIN_D, WIN, SNOW = (150, 188, 232), (206, 226, 250), (246, 251, 255)
PINE = (66, 122, 116)
TRUNK, TRUNK_L = (92, 58, 36), (134, 88, 52)
SAND_D, SAND, SAND_L = (198, 152, 84), (244, 210, 132), (255, 236, 182)

img = Image.new("RGB", (L, L))
px = img.load()

# dithered blue night-sky background
stops = [(0.0, BG0), (0.35, BG1), (0.65, BG2), (0.88, BG3)]
for y in range(L):
    u = y / float(L)
    for x in range(L):
        for i in range(len(stops) - 1):
            p0, c0 = stops[i]
            p1, c1 = stops[i + 1]
            if u <= p1 or i == len(stops) - 2:
                t = (u - p0) / (p1 - p0)
                px[x, y] = dith(c0, c1, t, x, y)
                break

# stars
for _ in range(16):
    x, y = rnd.randint(1, L - 2), rnd.randint(1, 26)
    px[x, y] = WHITE if rnd.random() < 0.6 else BG4

# ground: seasonal strip across the bottom (spring grass | sand dune | snow)
for x in range(L):
    top = 55 + int(round(1.5 * math.sin(x * 0.35)))
    for y in range(top, L):
        d = y - top
        if x < 22:
            c = (112, 204, 112) if d == 0 else dith((54, 160, 74), (26, 104, 72), min(1, d / 8.0), x, y)
        elif x < 44:
            c = SAND_L if d == 0 else dith(SAND, SAND_D, min(1, d / 9.0), x, y)
        else:
            c = SNOW if d <= 1 else dith(WIN, WIN_D, min(1, (d - 1) / 8.0), x, y)
        px[x, y] = c

# trunk
for y in range(34, 57):
    for x in range(29, 35):
        px[x, y] = TRUNK_L if x <= 30 else TRUNK
# root flare
for x in range(27, 37):
    px[x, 56] = TRUNK
    px[x, 57] = TRUNK

# canopy: big rounded pixel blob centered (32, 25), split into 4 seasons
cx, cy = 32, 25
for y in range(4, 47):
    for x in range(6, 58):
        dx, dy = x - cx, y - cy
        # superellipse for chunky rounded crown
        d = (abs(dx) / 24.0) ** 2.6 + (abs(dy) / 21.0) ** 2.6
        if d > 1.0:
            continue
        # ragged blocky edge
        if d > 0.86 and bth(x, y) < 0.35:
            continue
        if x < cx and y < cy:
            # spring blossoms
            base = SPR
            if dith(SPR_L, SPR, 0.35 + 0.35 * (d), x, y) == SPR_L:
                c = SPR_L
            elif d > 0.75:
                c = SPR_D
            else:
                c = SPR
            if (x * 7 + y * 13) % 11 == 0 and d < 0.85:
                c = SPR_L
        elif x >= cx and y < cy:
            # summer green
            if d > 0.78:
                c = SUM_D
            elif (x + y) % 9 == 0 and d < 0.6:
                c = SUM_L
            else:
                c = dith(SUM_L, SUM, 0.45 + 0.25 * d, x, y)
        elif x < cx and y >= cy:
            # autumn
            if d > 0.78:
                c = AUT_D
            elif (x * 3 + y * 5) % 13 == 0:
                c = GOLD
            elif (x + y) % 7 == 0:
                c = AUT_L
            else:
                c = dith(AUT_L, AUT, 0.5 + 0.25 * d, x, y)
        else:
            # winter snow on pine green
            if d > 0.80:
                c = WIN_D if bth(x, y) < 0.5 else PINE
            elif (x * 5 + y * 3) % 16 == 0:
                c = PINE
            elif d > 0.55 and bth(x, y) < 0.35:
                c = WIN
            else:
                c = dith(SNOW, WIN, 0.25 + 0.3 * d, x, y)
        px[x, y] = c

# seasonal specks around the crown
for _ in range(8):
    x, y = rnd.randint(3, 26), rnd.randint(4, 30)
    px[x, y] = SPR_L if rnd.random() < 0.7 else SPR
for _ in range(8):
    x, y = rnd.randint(38, 61), rnd.randint(6, 34)
    px[x, y] = SNOW if rnd.random() < 0.75 else WIN
for _ in range(6):
    x, y = rnd.randint(4, 22), rnd.randint(30, 50)
    px[x, y] = GOLD if rnd.random() < 0.5 else AUT_L

# small drifting dune curl in sand zone
for i in range(10):
    px[26 + i, 52 - i // 4] = SAND_L if i % 3 else WHITE

out = img.resize((512, 512), Image.NEAREST)
os.makedirs(os.path.dirname(OUT), exist_ok=True)
out.save(OUT, "PNG", optimize=True)
print("wrote", os.path.abspath(OUT), out.size)
