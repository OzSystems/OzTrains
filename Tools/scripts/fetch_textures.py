"""Downloads the CC0 surface textures the scenery uses, from Poly Haven.

    python Tools/scripts/fetch_textures.py

Writes SourceArt/Textures/PolyHaven/<asset>/<asset>_<map>_2k.jpg (git-ignored:
anyone can fetch them again). Tools/scripts/import_textures.py then imports
them and builds the materials, which are what is committed.

Poly Haven assets are CC0 (public domain): https://polyhaven.com/license
"""

import json
import os
import sys
import urllib.request

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "SourceArt", "Textures", "PolyHaven")
AGENT = {"User-Agent": "OzTrains-pipeline/0.1"}

# Asset, and what it surfaces. Each comes as colour (Diffuse), OpenGL normal
# (nor_gl) and ambient occlusion / roughness / metal packed (arm).
ASSETS = {
    "asphalt_02": "roads",
    "concrete_floor_worn_001": "track slab",
    "brushed_concrete_2": "platform, footpaths, kerbs",
    "leafy_grass": "lawns and parks",
    "coast_sand_04": "beach",
    "weathered_planks": "timber screens and benches",
    "metal_plate_02": "poles, columns and frames",
    "painted_plaster_wall": "building walls",
    "rough_concrete": "parking, plazas and roofs",
}
MAPS = ("Diffuse", "nor_gl", "arm")
RESOLUTION = "2k"


def main():
    for asset in ASSETS:
        request = urllib.request.Request(f"https://api.polyhaven.com/files/{asset}", headers=AGENT)
        files = json.load(urllib.request.urlopen(request, timeout=30))
        folder = os.path.join(OUT, asset)
        os.makedirs(folder, exist_ok=True)
        for kind in MAPS:
            entry = files[kind][RESOLUTION]["jpg"]
            url = entry["url"]
            if not url.startswith("https://dl.polyhaven.org/"):
                sys.exit(f"Unexpected download host for {asset} {kind}: {url}")
            path = os.path.join(folder, os.path.basename(url))
            if os.path.exists(path) and os.path.getsize(path) == entry["size"]:
                continue
            with urllib.request.urlopen(urllib.request.Request(url, headers=AGENT), timeout=120) as response, open(path, "wb") as out:
                out.write(response.read())
            if os.path.getsize(path) != entry["size"]:
                sys.exit(f"{path}: size {os.path.getsize(path)} does not match {entry['size']}")
            print(f"{os.path.relpath(path, ROOT)}  {entry['size'] / 1e6:.1f} MB")
    print("done")


if __name__ == "__main__":
    main()
