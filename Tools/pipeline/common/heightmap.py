"""Reads the route's heightmap (elevation/build_glink_heightmap.py) and samples it."""

import json
import os

import numpy as np


class Heightmap:
    """Heights in the sim frame (metres, 0 at the station's ground) on a regular grid."""

    def __init__(self, folder):
        meta = json.load(open(os.path.join(folder, "heightmap.json"), encoding="utf-8"))
        raw = np.fromfile(os.path.join(folder, "heightmap.r16"), dtype="<u2").reshape(meta["height"], meta["width"])
        self.heights = raw.astype(np.float64) / 100.0 - meta["offset_m"]
        self.x0, self.y0 = meta["origin"]
        self.spacing = meta["spacing"]

    @staticmethod
    def load(folder):
        return Heightmap(folder) if os.path.exists(os.path.join(folder, "heightmap.json")) else None

    def at(self, x, y):
        """Bilinear height at (x, y); clamped to the grid's edge outside it."""
        h = self.heights
        col = min(max((x - self.x0) / self.spacing, 0.0), h.shape[1] - 1.001)
        row = min(max((y - self.y0) / self.spacing, 0.0), h.shape[0] - 1.001)
        c, r = int(col), int(row)
        fc, fr = col - c, row - r
        return float(h[r, c] * (1 - fc) * (1 - fr) + h[r, c + 1] * fc * (1 - fr)
                     + h[r + 1, c] * (1 - fc) * fr + h[r + 1, c + 1] * fc * fr)
