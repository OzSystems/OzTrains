"""Draws the OzTrains splash art and writes the startup splash and loading screen.

The picture is an SVG built here in code: dusk on a double light rail track,
with overhead wire, palms, a distant skyline and a tram's headlights far down
the line. Microsoft Edge (headless) renders it, so the type can use
Bahnschrift, which ships with Windows.

Writes:
  Content/Splash/Splash.bmp         the Windows startup splash (shown while the engine starts)
  Content/OzTrains/UI/Loading/LoadingScreen.jpg
                                    the loading screen (OzTrainsLoadingScreen module); its
                                    folder is staged as a loose file in packaged builds

Run:  python Tools/scripts/make_splash.py [--preview out.png]
"""

import argparse
import math
import os
import random
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
OUT_DIR = ROOT / "Content" / "Splash"
LOADING = ROOT / "Content" / "OzTrains" / "UI" / "Loading" / "LoadingScreen.jpg"
EDGE_CANDIDATES = [
    r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
    r"C:\Program Files\Microsoft\Edge\Application\msedge.exe",
]

# Canvas and camera. World units are metres: x across (right +), y up, z ahead.
W, H = 1920, 1080
VX, HY = 1000.0, 700.0  # where the straight-ahead line meets the horizon
F = 1150.0  # focal length, pixels
EYE = 2.4  # camera height above the ground
CURVE = 0.00020  # the line bends right: x shifts by CURVE * z^2

TRACKS = (-0.4, 3.0)  # track centres
GAUGE = 1.435
RAIL_TOP = 0.15

SUN = 1135.0  # x of the setting sun
GOLD = "#ffb347"
INK = "#0c0913"


def lat(base, z):
    return base + CURVE * z * z


def proj(x, y, z):
    return (VX + F * x / z, HY + F * (EYE - y) / z)


def pts(points):
    return " ".join(f"{x:.2f},{y:.2f}" for x, y in points)


def zsamples(z0, z1, n):
    return [z0 * (z1 / z0) ** (i / (n - 1)) for i in range(n)]


def mix(a, b, t):
    a = [int(a[i:i + 2], 16) for i in (1, 3, 5)]
    b = [int(b[i:i + 2], 16) for i in (1, 3, 5)]
    return "#" + "".join(f"{round(a[i] + (b[i] - a[i]) * t):02x}" for i in range(3))


def haze(z):
    """0 near, approaching 1 far: how much of the horizon colour an object takes."""
    return 1.0 - math.exp(-z / 260.0)


HORIZON = "#e0907a"


def sky(svg, rng):
    svg.append(f'''
<defs>
  <linearGradient id="sky" x1="0" y1="0" x2="0" y2="{HY}" gradientUnits="userSpaceOnUse">
    <stop offset="0" stop-color="#060a1c"/>
    <stop offset="0.32" stop-color="#121a42"/>
    <stop offset="0.58" stop-color="#3a2d62"/>
    <stop offset="0.76" stop-color="#9a4f72"/>
    <stop offset="0.89" stop-color="#ec8a62"/>
    <stop offset="1" stop-color="#ffd08c"/>
  </linearGradient>
  <radialGradient id="sunglow" cx="{SUN}" cy="{HY}" r="620" gradientUnits="userSpaceOnUse">
    <stop offset="0" stop-color="#fff2cf" stop-opacity="0.95"/>
    <stop offset="0.12" stop-color="#ffd08a" stop-opacity="0.65"/>
    <stop offset="0.45" stop-color="#f0906a" stop-opacity="0.22"/>
    <stop offset="1" stop-color="#f0906a" stop-opacity="0"/>
  </radialGradient>
  <filter id="soft" x="-20%" y="-200%" width="140%" height="500%"><feGaussianBlur stdDeviation="7"/></filter>
  <filter id="bloom" x="-100%" y="-100%" width="300%" height="300%"><feGaussianBlur stdDeviation="5"/></filter>
</defs>
<rect width="{W}" height="{HY + 2}" fill="url(#sky)"/>
<rect width="{W}" height="{HY + 2}" fill="url(#sunglow)"/>''')
    # Stars, thinning towards the glow.
    for _ in range(170):
        x, y = rng.uniform(0, W), rng.uniform(0, 400) ** 1.0
        fade = max(0.0, 1.0 - y / 420.0) * max(0.25, min(1.0, abs(x - SUN) / 700))
        r = rng.choice((0.6, 0.8, 0.8, 1.0, 1.3, 1.7))
        svg.append(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="{r}" fill="#ffffff" opacity="{fade * rng.uniform(0.25, 0.85):.2f}"/>')
    # Long thin clouds lit from below.
    for cx, cy, w, h, col, op in (
        (560, 560, 760, 9, "#ff9f7c", 0.40), (1500, 590, 900, 11, "#ffb08a", 0.45),
        (900, 625, 620, 7, "#ffc39a", 0.50), (220, 610, 420, 6, "#f59a86", 0.35),
        (1750, 520, 520, 7, "#d77a86", 0.30), (1260, 505, 380, 5, "#c06e88", 0.30),
    ):
        svg.append(f'<ellipse cx="{cx}" cy="{cy}" rx="{w / 2}" ry="{h}" fill="{col}" opacity="{op}" filter="url(#soft)"/>')
    # The sun, sitting on the horizon.
    svg.append(f'<circle cx="{SUN}" cy="{HY - 6}" r="44" fill="#fff4d8" opacity="0.95" filter="url(#bloom)"/>')
    svg.append(f'<circle cx="{SUN}" cy="{HY - 6}" r="38" fill="#fffaf0"/>')


def hills(svg):
    # Hinterland ranges, far then near.
    for base, amp, col, op, seed in ((HY, 46, "#6a4568", 0.85, 0.0), (HY, 26, "#3e2a4c", 1.0, 2.1)):
        p = [(0, HY + 2)]
        for x in range(0, W + 20, 20):
            t = x / W
            env = max(0.0, 1.0 - max(0.0, t - 0.55) * 2.6)  # fall away to the coast on the right
            y = base - env * (amp * (0.6 + 0.4 * math.sin(x / 210 + seed))
                              + amp * 0.35 * math.sin(x / 71 + seed * 3)
                              + amp * 0.15 * math.sin(x / 23 + seed))
            p.append((x, y))
        p.append((W, HY + 2))
        svg.append(f'<polygon points="{pts(p)}" fill="{col}" opacity="{op}"/>')


def skyline(svg, rng):
    # A distant coastal skyline of towers, to the right of the sun.
    far = "#4a3358"
    win = "#ffd9a0"
    towers = []
    x = 1265
    while x < 1880:
        w = rng.uniform(14, 34)
        centre = 1560
        h = max(14, rng.gauss(95, 35) * math.exp(-((x - centre) / 260) ** 2) + rng.uniform(8, 30))
        towers.append((x, w, h))
        x += w * rng.uniform(0.55, 1.05)
    rng2 = random.Random(7)
    for x, w, h in towers:
        svg.append(f'<rect x="{x:.1f}" y="{HY - h:.1f}" width="{w:.1f}" height="{h + 2:.1f}" fill="{far}"/>')
        for wy in range(int(HY - h + 6), int(HY - 4), 6):
            for wx in range(int(x + 3), int(x + w - 3), 5):
                if rng2.random() < 0.13:
                    svg.append(f'<rect x="{wx}" y="{wy}" width="2" height="2.4" fill="{win}" opacity="{rng2.uniform(0.35, 0.9):.2f}"/>')
    # The tall one, with its spire.
    tx, tw, th = 1488, 30, 248
    svg.append(f'<polygon points="{pts([(tx, HY + 2), (tx, HY - th + 26), (tx + 5, HY - th), (tx + tw - 5, HY - th), (tx + tw, HY - th + 26), (tx + tw, HY + 2)])}" fill="{far}"/>')
    svg.append(f'<polygon points="{pts([(tx + tw / 2 - 2.5, HY - th), (tx + tw / 2, HY - th - 64), (tx + tw / 2 + 2.5, HY - th)])}" fill="{far}"/>')
    svg.append(f'<circle cx="{tx + tw / 2}" cy="{HY - th - 64}" r="2.2" fill="#ff5a4a" opacity="0.9"/>')
    for wy in range(int(HY - th + 10), int(HY - 4), 6):
        for wx in range(int(tx + 4), int(tx + tw - 3), 5):
            if rng2.random() < 0.16:
                svg.append(f'<rect x="{wx}" y="{wy}" width="2" height="2.4" fill="{win}" opacity="{rng2.uniform(0.35, 0.9):.2f}"/>')
    # Low-rise along the left horizon.
    x = 40
    while x < 1120:
        w = rng.uniform(18, 60)
        h = rng.uniform(5, 22)
        svg.append(f'<rect x="{x:.1f}" y="{HY - h:.1f}" width="{w:.1f}" height="{h + 2:.1f}" fill="#33233f"/>')
        x += w + rng.uniform(4, 40)


def ground(svg):
    svg.append(f'''
<defs>
  <linearGradient id="ground" x1="0" y1="{HY}" x2="0" y2="{H}" gradientUnits="userSpaceOnUse">
    <stop offset="0" stop-color="#4a3048"/>
    <stop offset="0.08" stop-color="#22172c"/>
    <stop offset="1" stop-color="#08060c"/>
  </linearGradient>
  <linearGradient id="railhead" x1="0" y1="{H}" x2="0" y2="{HY}" gradientUnits="userSpaceOnUse">
    <stop offset="0" stop-color="#5a4766"/>
    <stop offset="0.55" stop-color="#9c6c88"/>
    <stop offset="0.86" stop-color="#ffc898"/>
    <stop offset="1" stop-color="#fff3d6"/>
  </linearGradient>
  <linearGradient id="ballast" x1="0" y1="{H}" x2="0" y2="{HY}" gradientUnits="userSpaceOnUse">
    <stop offset="0" stop-color="#211a29"/>
    <stop offset="0.7" stop-color="#2e2236"/>
    <stop offset="1" stop-color="#7a4f62"/>
  </linearGradient>
</defs>
<rect y="{HY}" width="{W}" height="{H - HY}" fill="url(#ground)"/>''')


def track(svg):
    zs = zsamples(3.5, 1400, 260)
    for tc in TRACKS:
        bed = [proj(lat(tc, z) - 1.9, 0.05, z) for z in zs] + [proj(lat(tc, z) + 1.9, 0.05, z) for z in reversed(zs)]
        svg.append(f'<polygon points="{pts(bed)}" fill="url(#ballast)"/>')
    # Sleepers, nearest last so they overlap properly.
    near, far = "#544a60", "#33263b"
    for tc in TRACKS:
        z = 170.0
        while z > 3.2:
            c = mix(near, far, min(1.0, z / 170.0) ** 0.6)
            d = 0.24
            q = [proj(lat(tc, z) - 1.3, 0.14, z), proj(lat(tc, z) + 1.3, 0.14, z),
                 proj(lat(tc, z + d) + 1.3, 0.14, z + d), proj(lat(tc, z + d) - 1.3, 0.14, z + d)]
            svg.append(f'<polygon points="{pts(q)}" fill="{c}"/>')
            z -= 0.62
    for tc in TRACKS:
        for side in (-1, 1):
            o = side * GAUGE / 2
            for face in (-0.036, 0.036):
                body = [proj(lat(tc, z) + o + face, RAIL_TOP, z) for z in zs] + \
                       [proj(lat(tc, z) + o + face, 0.0, z) for z in reversed(zs)]
                svg.append(f'<polygon points="{pts(body)}" fill="{INK}"/>')
            head = [proj(lat(tc, z) + o - 0.036, RAIL_TOP, z) for z in zs] + \
                   [proj(lat(tc, z) + o + 0.036, RAIL_TOP, z) for z in reversed(zs)]
            svg.append(f'<polygon points="{pts(head)}" fill="url(#railhead)"/>')


def line(svg, a, b, width, colour, opacity=1.0):
    svg.append(f'<line x1="{a[0]:.2f}" y1="{a[1]:.2f}" x2="{b[0]:.2f}" y2="{b[1]:.2f}" '
               f'stroke="{colour}" stroke-width="{max(0.7, width):.2f}" stroke-linecap="round" opacity="{opacity:.2f}"/>')


def overhead(svg):
    # Side poles with a cantilever out over each track, and the wires.
    spans = []
    for side, x0, reach, z0 in ((-1, -3.4, TRACKS[0], 22.0), (1, 6.4, TRACKS[1], 30.0)):
        z = z0
        while z < 900:
            spans.append((z, side, x0, reach))
            z += 42.0
    for z, side, x0, reach in sorted(spans, reverse=True):
        col = mix(INK, HORIZON, haze(z) * 0.85)
        px = lat(x0, z)
        wire = lat(reach, z)
        s = F / z
        line(svg, proj(px, 0, z), proj(px, 7.3, z), 0.28 * s, col)
        line(svg, proj(px, 6.7, z), proj(wire - side * 0.4, 6.7, z), 0.11 * s, col)
        line(svg, proj(px, 5.6, z), proj(wire, 5.75, z), 0.07 * s, col)
        line(svg, proj(wire, 6.7, z), proj(wire, 5.62, z), 0.05 * s, col)
        line(svg, proj(px, 7.3, z), proj(px + side * -0.6, 7.3, z), 0.2 * s, col)
    zs = zsamples(3.5, 1400, 300)
    for tc in TRACKS:
        contact = [proj(lat(tc, z), 5.6, z) for z in zs]
        svg.append(f'<polyline points="{pts(contact)}" fill="none" stroke="#130d1c" stroke-width="1.7"/>')
        messenger = []
        for z in zs:
            phase = ((z - 13.0) % 42.0) / 42.0
            messenger.append(proj(lat(tc, z), 6.7 - 0.45 * math.sin(math.pi * phase), z))
        svg.append(f'<polyline points="{pts(messenger)}" fill="none" stroke="#130d1c" stroke-width="1.2"/>')


def palm(svg, xb, yb, s, lean, rng, colour, fronds=12):
    """A palm silhouette with its foot at (xb, yb), s pixels per metre."""
    height = 9.5
    trunk_l, trunk_r = [], []
    top = None
    for i in range(25):
        t = i / 24
        x = xb + lean * s * height * t * t
        y = yb - s * height * t
        w = s * (0.24 - 0.09 * t)
        trunk_l.append((x - w, y))
        trunk_r.append((x + w, y))
        top = (x, y)
    svg.append(f'<polygon points="{pts(trunk_l + list(reversed(trunk_r)))}" fill="{colour}"/>')
    # Fronds arch up and out, then droop; leaflets hang from them in a feathery fringe.
    angles = sorted(-195 + 210 * (k + rng.uniform(-0.35, 0.35)) / (fronds - 1) for k in range(fronds))
    for k, deg in enumerate(angles):
        a = math.radians(deg)
        upright = 1.0 - abs(math.cos(a))  # fronds pointing up are shorter and droop less
        length = s * rng.uniform(3.4, 4.3) * (1.0 - 0.3 * upright)
        droop = rng.uniform(0.55, 0.95) * (1.0 - 0.5 * upright)
        spine = []
        for i in range(25):
            u = i / 24
            spine.append((top[0] + length * math.cos(a) * u,
                          top[1] + length * (math.sin(a) * u + droop * u * u)))
        widths = [max(0.8, s * 0.1 * (1.0 - 0.7 * i / 24)) for i in range(25)]
        for i in range(24):
            svg.append(f'<line x1="{spine[i][0]:.1f}" y1="{spine[i][1]:.1f}" x2="{spine[i + 1][0]:.1f}" y2="{spine[i + 1][1]:.1f}" '
                       f'stroke="{colour}" stroke-width="{widths[i]:.2f}" stroke-linecap="round"/>')
        for i in range(2, 24, 1):
            u = i / 24
            (x0, y0), (x1, y1) = spine[i], spine[i + 1]
            dx, dy = x1 - x0, y1 - y0
            n = math.hypot(dx, dy) or 1.0
            dx, dy = dx / n, dy / n
            leaf = s * rng.uniform(0.8, 1.0) * math.sin(math.pi * (0.12 + 0.88 * u)) ** 0.6
            for sgn in (-1, 1):
                nx, ny = -dy * sgn, dx * sgn
                ex = x0 + (nx * 0.7 + dx * 0.45) * leaf
                ey = y0 + (ny * 0.7 + dy * 0.45) * leaf + leaf * 0.5
                cx = x0 + (nx * 0.5 + dx * 0.15) * leaf
                cy = y0 + (ny * 0.5 + dy * 0.15) * leaf - leaf * 0.08
                svg.append(f'<path d="M{x0:.1f},{y0:.1f} Q{cx:.1f},{cy:.1f} {ex:.1f},{ey:.1f}" fill="none" stroke="{colour}" '
                           f'stroke-width="{max(0.7, s * 0.05):.2f}" stroke-linecap="round"/>')
    svg.append(f'<ellipse cx="{top[0]:.1f}" cy="{top[1] + s * 0.15:.1f}" rx="{s * 0.45:.1f}" ry="{s * 0.4:.1f}" fill="{colour}"/>')


def palms(svg, rng):
    placed = [(-9.5, 34), (-11.0, 58), (-12.5, 95), (-14.0, 150), (11.0, 36), (15.0, 60)]
    for base, z in sorted(placed, key=lambda p: -p[1]):
        x, y = proj(lat(base, z), 0, z)
        palm(svg, x, y, F / z, rng.uniform(-0.08, 0.08), rng, mix(INK, HORIZON, haze(z) * 0.8))
    # The big one framing the right.
    palm(svg, 1860, 1110, 78, 0.03, rng, "#07050b", fronds=15)


def tram(svg):
    """A tram coming the other way on the far track, headlights on."""
    z = 110.0
    c = lat(TRACKS[1], z)
    s = F / z
    left, right = c - 1.32, c + 1.32
    (x0, y0), (x1, y1) = proj(left, 3.55, z), proj(right, 0.35, z)
    svg.append(f'<rect x="{x0:.1f}" y="{y0:.1f}" width="{x1 - x0:.1f}" height="{y1 - y0:.1f}" rx="{0.45 * s:.1f}" fill="#2b1f33"/>')
    wx0, wy0 = proj(left + 0.18, 3.1, z)
    wx1, wy1 = proj(right - 0.18, 1.6, z)
    svg.append(f'<rect x="{wx0:.1f}" y="{wy0:.1f}" width="{wx1 - wx0:.1f}" height="{wy1 - wy0:.1f}" rx="{0.25 * s:.1f}" fill="#6d5677"/>')
    sx0, sy0 = proj(left + 0.55, 3.42, z)
    sx1, sy1 = proj(right - 0.55, 3.18, z)
    svg.append(f'<rect x="{sx0:.1f}" y="{sy0:.1f}" width="{sx1 - sx0:.1f}" height="{sy1 - sy0:.1f}" fill="#ffb347"/>')
    svg.append('<g>')
    for lx in (left + 0.42, right - 0.42):
        x, y = proj(lx, 0.95, z)
        svg.append(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="{s * 0.9:.1f}" fill="#fff6e0" opacity="0.55" filter="url(#bloom)"/>')
        svg.append(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="{max(1.6, s * 0.16):.1f}" fill="#ffffff"/>')
    svg.append('</g>')
    # The headlights catch the railheads in front of the tram.
    for side in (-1, 1):
        x, y = proj(lat(TRACKS[1], z - 25) + side * GAUGE / 2, RAIL_TOP, z - 25)
        svg.append(f'<ellipse cx="{x:.1f}" cy="{y:.1f}" rx="2" ry="9" fill="#fff0d0" opacity="0.35" filter="url(#bloom)"/>')


def finish(svg):
    svg.append(f'''
<defs>
  <linearGradient id="hazeband" x1="0" y1="{HY - 70}" x2="0" y2="{HY + 60}" gradientUnits="userSpaceOnUse">
    <stop offset="0" stop-color="{HORIZON}" stop-opacity="0"/>
    <stop offset="0.55" stop-color="#ffbf92" stop-opacity="0.2"/>
    <stop offset="1" stop-color="{HORIZON}" stop-opacity="0"/>
  </linearGradient>
  <radialGradient id="vignette" cx="{W / 2}" cy="{H * 0.55}" r="{W * 0.66}" gradientUnits="userSpaceOnUse">
    <stop offset="0.55" stop-color="#000000" stop-opacity="0"/>
    <stop offset="1" stop-color="#000000" stop-opacity="0.62"/>
  </radialGradient>
  <linearGradient id="titleshade" x1="0" y1="{H}" x2="0" y2="{H * 0.62}" gradientUnits="userSpaceOnUse">
    <stop offset="0" stop-color="#05030a" stop-opacity="0.78"/>
    <stop offset="1" stop-color="#05030a" stop-opacity="0"/>
  </linearGradient>
  <filter id="grain" x="0" y="0" width="100%" height="100%">
    <feTurbulence type="fractalNoise" baseFrequency="0.85" numOctaves="2" seed="4"/>
    <feColorMatrix type="saturate" values="0"/>
    <feComponentTransfer><feFuncA type="table" tableValues="0 0.07"/></feComponentTransfer>
  </filter>
</defs>
<rect y="{HY - 70}" width="{W}" height="130" fill="url(#hazeband)"/>
<rect width="{W}" height="{H}" fill="url(#vignette)"/>
<rect y="{H * 0.62}" width="{W}" height="{H * 0.38}" fill="url(#titleshade)"/>
<rect width="{W}" height="{H}" filter="url(#grain)" style="mix-blend-mode:overlay"/>''')


def title(svg, splash):
    font = "font-family:Bahnschrift,'Segoe UI',sans-serif"
    svg.append(f'''
<defs>
  <linearGradient id="oz" x1="0" y1="830" x2="0" y2="960" gradientUnits="userSpaceOnUse">
    <stop offset="0" stop-color="#ffd98a"/>
    <stop offset="1" stop-color="#ff9446"/>
  </linearGradient>
  <filter id="lift" x="-10%" y="-30%" width="120%" height="160%">
    <feDropShadow dx="0" dy="4" stdDeviation="10" flood-color="#000000" flood-opacity="0.55"/>
  </filter>
</defs>
<g filter="url(#lift)">
  <rect x="112" y="788" width="54" height="4" fill="{GOLD}"/>
  <text x="182" y="798" style="{font};font-size:24px;font-weight:600;font-stretch:87.5%;letter-spacing:8px" fill="#f4e7da" opacity="0.8">AUSTRALIAN TRAIN &amp; TRAM SIMULATOR</text>
  <text x="104" y="958" style="{font};font-size:172px;font-weight:700;font-stretch:100%;letter-spacing:4px"><tspan fill="url(#oz)">OZ</tspan><tspan fill="#ffffff">TRAINS</tspan></text>
  <text x="112" y="1010" style="{font};font-size:29px;font-weight:350;font-stretch:100%;letter-spacing:7px" fill="#f4e7da" opacity="0.88">GOLD COAST LIGHT RAIL <tspan fill="{GOLD}">·</tspan> BURLEIGH HEADS</text>
</g>''')
    if splash:
        svg.append(f'''
<g style="{font}" fill="#f4e7da">
  <text x="{W - 112}" y="1010" text-anchor="end" style="font-size:24px;font-weight:600;letter-spacing:9px" opacity="0.75">STARTING UP</text>
  <circle cx="{W - 98}" cy="1001" r="3.5" fill="{GOLD}"/>
</g>''')


def build_svg(splash):
    rng = random.Random(20261206)
    svg = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" preserveAspectRatio="xMidYMid slice" width="100%" height="100%">']
    sky(svg, rng)
    hills(svg)
    skyline(svg, rng)
    ground(svg)
    track(svg)
    tram(svg)
    overhead(svg)
    palms(svg, rng)
    finish(svg)
    title(svg, splash)
    svg.append("</svg>")
    return "\n".join(svg)


def render(svg, width, height, out_png, workdir):
    edge = next((p for p in EDGE_CANDIDATES if os.path.exists(p)), None)
    if not edge:
        sys.exit("Microsoft Edge not found: it renders the SVG.")
    html = Path(workdir) / f"splash_{width}x{height}.html"
    html.write_text(
        "<!DOCTYPE html><html><head><meta charset='utf-8'><style>"
        "html,body{margin:0;padding:0;overflow:hidden;background:#000}svg{display:block;width:100vw;height:100vh}"
        f"</style></head><body>{svg}</body></html>", encoding="utf-8")
    subprocess.run([
        edge, "--headless=new", "--disable-gpu", "--hide-scrollbars", "--no-first-run",
        f"--user-data-dir={Path(workdir) / 'edge'}", f"--window-size={width},{height}",
        "--virtual-time-budget=3000", f"--screenshot={out_png}", html.as_uri(),
    ], check=True, capture_output=True, timeout=120)
    # msedge.exe can hand the work to another process and return before the file exists.
    for _ in range(240):
        if os.path.exists(out_png) and os.path.getsize(out_png) > 0:
            break
        time.sleep(0.5)
    time.sleep(1.0)
    image = Image.open(out_png).convert("RGB")
    if image.size != (width, height):
        sys.exit(f"Edge rendered {image.size}, wanted {(width, height)}")
    return image


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--preview", help="Also save the loading screen at full size as this PNG")
    args = parser.parse_args()
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    LOADING.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as work:
        loading = render(build_svg(splash=False), 2560, 1440, str(Path(work) / "loading.png"), work)
        loading.save(LOADING, quality=93, subsampling=0, optimize=True)
        if args.preview:
            loading.save(args.preview)
        # Rendered big then shrunk, which smooths the thin wires better than rendering small.
        splash = render(build_svg(splash=True), 1920, 1080, str(Path(work) / "splash.png"), work)
        splash.resize((1024, 576), Image.LANCZOS).save(OUT_DIR / "Splash.bmp")
    for path in (OUT_DIR / "Splash.bmp", LOADING):
        print(f"{path.relative_to(ROOT)}  {path.stat().st_size // 1024} KB")


if __name__ == "__main__":
    main()
