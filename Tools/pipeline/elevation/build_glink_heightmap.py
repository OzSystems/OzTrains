"""Turns the LiDAR DEM into the route's heightmap and ground-cover map.

    python Tools/pipeline/elevation/build_glink_heightmap.py

Reads Data/Raw/glink/elevation (fetch_glink_dem.py) and, from
Data/Processed/glink, route.json (the origin) and scenery.json (the area to
cover and its ground cover). Writes to Data/Processed/glink:

- heightmap.r16: a grid of heights over scenery.json's bounds, 2 m apart,
  rows from south to north, each sample a little-endian unsigned 16-bit
  height in centimetres above (route origin height - 100 m). So 10000 is the
  height of the ground at the station.
- landcover.r8: one byte per heightmap cell saying what covers the ground
  there (see COVER), from the scenery's areas and sea.
- heightmap.json: the grid's origin, spacing, size and encoding, the
  station's height (metres AHD), and the source.

Heights are relative to the ground at the station, so the sim's Z = 0 there,
as before; real heights elsewhere follow. The track's heights come from this
grid too (build_glink.py, run again after this).
"""

import json
import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(__file__)
sys.path.insert(0, os.path.join(HERE, "..", "common"))
from enu import make_inverse  # noqa: E402
from mga import to_mga56  # noqa: E402

ROOT = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
RAW = os.path.join(ROOT, "Data", "Raw", "glink", "elevation")
OUT = os.path.join(ROOT, "Data", "Processed", "glink")

SPACING = 2.0
SEA_LEVEL_AHD = 0.0
OFFSET_M = 100.0   # stored heights are centimetres above (origin height - OFFSET_M)

# Ground cover classes, as the game reads them (OzRailScenery.cpp).
COVER = {"ground": 0, "grass": 1, "sand": 2, "wood": 3, "paved": 4, "water": 5}
AREA_COVER = {"grass": "grass", "park": "grass", "pitch": "grass", "scrub": "wood", "wood": "wood", "sand": "sand",
              "playground": "sand", "rock": "paved", "parking": "paved", "plaza": "paved", "water": "water", "pool": "water"}


def load_dem():
    meta = json.load(open(os.path.join(RAW, "dem_2014.json"), encoding="utf-8"))
    north = meta["halves"]["north"]
    south = meta["halves"]["south"]
    top = np.array(Image.open(os.path.join(RAW, "dem_2014_north.tif")), dtype=np.float64)
    bottom = np.array(Image.open(os.path.join(RAW, "dem_2014_south.tif")), dtype=np.float64)
    dem = np.vstack([top, bottom])  # row 0 is the northern edge
    # Where there is no data (out to sea) the service returns random garbage rather than a
    # clean marker, and some of it lands in a believable range. Real ground is smooth, so a
    # pixel counts only if it is in range and agrees with at least three of its four neighbours.
    bad = ~np.isfinite(dem) | (dem > 150.0) | (dem < -20.0)
    dem[bad] = np.nan
    for _ in range(2):
        agree = np.zeros(dem.shape, dtype=np.int32)
        for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1)):
            neighbour = np.roll(dem, (dy, dx), axis=(0, 1))
            with np.errstate(invalid="ignore"):
                agree += (np.abs(neighbour - dem) < 1.5).astype(np.int32)
        bad |= agree < 3
        dem[bad] = np.nan
    dem[bad] = SEA_LEVEL_AHD  # no data: the sea, mostly
    return dem, north["west"], north["north"], south["south"], bad.mean()


def main():
    route = json.load(open(os.path.join(OUT, "route.json"), encoding="utf-8"))
    scenery = json.load(open(os.path.join(OUT, "scenery.json"), encoding="utf-8"))
    lat0, lon0 = route["origin"]["lat"], route["origin"]["lon"]
    x0, y0, x1, y1 = scenery["bounds"]
    width = int(math.floor((x1 - x0) / SPACING)) + 1
    height = int(math.floor((y1 - y0) / SPACING)) + 1

    dem, west, north_edge, south_edge, bad = load_dem()

    # Route frame -> MGA56 is smooth over a few kilometres: fit it exactly at control points
    # and evaluate the fit for every sample (a quadratic leaves well under a millimetre).
    geodetic = make_inverse(lat0, lon0)
    xs, ys = np.linspace(x0, x1, 25), np.linspace(y0, y1, 25)
    cx, cy, ce, cn = [], [], [], []
    for x in xs:
        for y in ys:
            e, n = to_mga56(*geodetic(x, y))
            cx.append(x); cy.append(y); ce.append(e); cn.append(n)
    cx, cy, ce, cn = map(np.array, (cx, cy, ce, cn))
    basis = lambda x, y: np.stack([np.ones_like(x), x, y, x * x, x * y, y * y], axis=-1)
    coef_e, *_ = np.linalg.lstsq(basis(cx, cy), ce, rcond=None)
    coef_n, *_ = np.linalg.lstsq(basis(cx, cy), cn, rcond=None)
    fit_error = max(np.abs(basis(cx, cy) @ coef_e - ce).max(), np.abs(basis(cx, cy) @ coef_n - cn).max())

    gx, gy = np.meshgrid(x0 + SPACING * np.arange(width), y0 + SPACING * np.arange(height))
    b = basis(gx, gy)
    e = b @ coef_e
    n = b @ coef_n

    # Bilinear sample: DEM pixel centres at (west + 0.5 + col, north - 0.5 - row).
    col = np.clip(e - west - 0.5, 0, dem.shape[1] - 1.001)
    row = np.clip(north_edge - 0.5 - n, 0, dem.shape[0] - 1.001)
    c0, r0 = np.floor(col).astype(int), np.floor(row).astype(int)
    fc, fr = col - c0, row - r0
    h = (dem[r0, c0] * (1 - fc) * (1 - fr) + dem[r0, c0 + 1] * fc * (1 - fr)
         + dem[r0 + 1, c0] * (1 - fc) * fr + dem[r0 + 1, c0 + 1] * fc * fr)

    # The station's ground: the median within 6 m of the origin.
    near = (gx ** 2 + gy ** 2) < 36.0
    origin_ahd = float(np.median(h[near]))

    stored = np.clip(np.round((h - origin_ahd + OFFSET_M) * 100.0), 0, 65535).astype("<u2")
    stored.tofile(os.path.join(OUT, "heightmap.r16"))

    # Ground cover: rasterise the scenery's areas onto the same grid (sea first, then land on top).
    cover = Image.new("L", (width, height), COVER["ground"])
    draw = ImageDraw.Draw(cover)
    to_pixel = lambda p: ((p[0] - x0) / SPACING, (p[1] - y0) / SPACING)
    if scenery.get("sea"):
        draw.polygon([to_pixel(p) for p in scenery["sea"]["outline"]], fill=COVER["water"])
    order = ["wood", "grass", "sand", "paved", "water"]
    for kind in order:
        for area in scenery["areas"]:
            if AREA_COVER.get(area["kind"]) == kind and len(area["outline"]) >= 3:
                draw.polygon([to_pixel(p) for p in area["outline"]], fill=COVER[kind])
    np.array(cover, dtype=np.uint8).tofile(os.path.join(OUT, "landcover.r8"))

    with open(os.path.join(OUT, "heightmap.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump({
            "origin": [x0, y0], "spacing": SPACING, "width": width, "height": height,
            "rows": "south to north", "encoding": "uint16 little-endian, centimetres above (origin_ahd - offset_m)",
            "offset_m": OFFSET_M, "origin_ahd": round(origin_ahd, 3),
            "landcover": {"file": "landcover.r8", "classes": COVER},
            "source": "SE Queensland 2014 LiDAR 1 m DEM, (c) The State of Queensland (CC BY 4.0; served CC BY-NC). See Data/SOURCES.md.",
        }, f, indent=1)
        f.write("\n")
    rel = h - origin_ahd
    print(f"{width} x {height} samples at {SPACING} m; station ground {origin_ahd:.2f} m AHD; "
          f"relative heights {rel.min():.1f} to {rel.max():.1f} m; {bad * 100:.1f}% of DEM had no data; fit error {fit_error * 1000:.2f} mm")


if __name__ == "__main__":
    main()
