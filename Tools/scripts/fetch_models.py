"""Downloads the CC0 tree and plant models the scenery uses, from Poly Haven.

    python Tools/scripts/fetch_models.py

Writes SourceArt/Models/PolyHaven/<asset>/ (a glTF, its .bin and textures;
git-ignored: anyone can fetch them again). Tools/scripts/import_models.py then
imports them as Nanite meshes for the scenery to place.

Poly Haven assets are CC0 (public domain): https://polyhaven.com/license
"""

import json
import os
import sys
import urllib.request

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "SourceArt", "Models", "PolyHaven")
AGENT = {"User-Agent": "OzTrains-pipeline/0.1"}

# Asset, and what it stands in for around Burleigh Heads.
ASSETS = {
    "jacaranda_tree": "jacarandas, a common Gold Coast street tree",
    "island_tree_01": "broadleaf street and park trees",
    "island_tree_02": "broadleaf street and park trees",
    "island_tree_03": "broadleaf street and park trees",
    "shrub_01": "garden and verge shrubs",
    "shrub_02": "garden and verge shrubs",
    "shrub_04": "garden and verge shrubs",
    "grass_bermuda_01": "lawn grass (couch) near the line",
}
RESOLUTION = "2k"


def fetch(url, path, size):
    if not url.startswith("https://dl.polyhaven.org/"):
        sys.exit(f"Unexpected download host: {url}")
    if os.path.exists(path) and os.path.getsize(path) == size:
        return
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with urllib.request.urlopen(urllib.request.Request(url, headers=AGENT), timeout=300) as response, open(path, "wb") as out:
        while chunk := response.read(1 << 20):
            out.write(chunk)
    if os.path.getsize(path) != size:
        sys.exit(f"{path}: size {os.path.getsize(path)} does not match {size}")
    print(f"{os.path.relpath(path, ROOT)}  {size / 1e6:.1f} MB", flush=True)


def main():
    for asset in ASSETS:
        request = urllib.request.Request(f"https://api.polyhaven.com/files/{asset}", headers=AGENT)
        files = json.load(urllib.request.urlopen(request, timeout=30))
        gltf = files["gltf"][RESOLUTION]["gltf"]
        folder = os.path.join(OUT, asset)
        fetch(gltf["url"], os.path.join(folder, os.path.basename(gltf["url"])), gltf["size"])
        # The glTF names its buffer and textures by relative path; keep them where it expects.
        for relative, entry in gltf.get("include", {}).items():
            if ".." in relative.replace("\\", "/").split("/") or os.path.isabs(relative):
                sys.exit(f"{asset}: refusing path {relative}")
            fetch(entry["url"], os.path.join(folder, relative), entry["size"])
    print("done")


if __name__ == "__main__":
    main()
