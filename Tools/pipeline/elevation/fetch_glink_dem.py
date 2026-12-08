"""Downloads the 1 m LiDAR ground model (DEM) around the Burleigh Heads line.

    python Tools/pipeline/elevation/fetch_glink_dem.py

From the Queensland Government's elevation image service: the SE Queensland
2014 LiDAR project's 1 m bare-earth DEM (heights in metres AHD), cut to the
same box as the OpenStreetMap scenery, in GDA94 / MGA zone 56 (EPSG:28356).
The service serves at most 4096 x 2048 pixels a request, so the box comes as
a south and a north half.

Writes Data/Raw/glink/elevation/dem_2014_<half>.tif and dem_2014.json (the
boxes, in MGA56 metres). build_glink_heightmap.py turns them into the route's
heightmap.

Licence: the data is CC BY 4.0 ("(c) The State of Queensland"); the web
service it is served through is marked CC BY-NC. Settle which applies before
any commercial release. Record the download in Data/SOURCES.md.
"""

import json
import os
import sys
import urllib.parse
import urllib.request
from datetime import datetime, timezone

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
OUT = os.path.join(ROOT, "Data", "Raw", "glink", "elevation")
SERVICE = "https://spatial-img.information.qld.gov.au/arcgis/rest/services/Elevation/DEM_TimeSeries_AllUsers/ImageServer/exportImage"
RASTER_2014 = 217  # the SE Queensland 2014 project in the service's time series

# MGA56 metres, the OSM scenery box (fetch_glink_surroundings.py) rounded out to whole metres.
WEST, EAST = 543300, 545220
SOUTH, NORTH = 6892050, 6894910
HALVES = {"south": (SOUTH, (SOUTH + NORTH) // 2), "north": ((SOUTH + NORTH) // 2, NORTH)}


def main():
    os.makedirs(OUT, exist_ok=True)
    boxes = {}
    for name, (south, north) in HALVES.items():
        params = {
            "bbox": f"{WEST},{south},{EAST},{north}",
            "bboxSR": 28356,
            "imageSR": 28356,
            "size": f"{EAST - WEST},{north - south}",
            "format": "tiff",
            "pixelType": "F32",
            "noData": -9999,
            "interpolation": "RSP_BilinearInterpolation",
            "mosaicRule": json.dumps({"mosaicMethod": "esriMosaicLockRaster", "lockRasterIds": [RASTER_2014]}),
            "f": "image",
        }
        url = SERVICE + "?" + urllib.parse.urlencode(params)
        request = urllib.request.Request(url, headers={"User-Agent": "OzTrains-pipeline/0.1"})
        with urllib.request.urlopen(request, timeout=300) as response:
            data = response.read()
            kind = response.headers.get("Content-Type", "")
        if not data.startswith((b"II*\x00", b"MM\x00*")):
            sys.exit(f"{name}: expected a GeoTIFF, got {kind}: {data[:200]!r}")
        path = os.path.join(OUT, f"dem_2014_{name}.tif")
        with open(path, "wb") as f:
            f.write(data)
        boxes[name] = {"west": WEST, "east": EAST, "south": south, "north": north, "pixel_metres": 1.0}
        print(f"{os.path.relpath(path, ROOT)}  {len(data) / 1e6:.1f} MB")

    with open(os.path.join(OUT, "dem_2014.json"), "w", encoding="utf-8") as f:
        json.dump({"crs": "EPSG:28356", "heights": "metres AHD", "source": SERVICE, "raster": RASTER_2014,
                   "downloaded": datetime.now(timezone.utc).isoformat(timespec="seconds"), "halves": boxes}, f, indent=1)


if __name__ == "__main__":
    main()
