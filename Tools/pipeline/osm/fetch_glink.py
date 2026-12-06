"""Downloads the G:link OpenStreetMap extract this route is built from.

    python Tools/pipeline/osm/fetch_glink.py

Writes Data/Raw/glink/osm/burleigh_heads.json: the light rail tracks, the
platforms and the stop positions around Burleigh Heads, as Overpass returned
them. Record the download in Data/SOURCES.md. OpenStreetMap data is under the
ODbL: "(c) OpenStreetMap contributors".
"""

import json
import os
import sys
import urllib.parse
import urllib.request
from datetime import datetime, timezone

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
OUTPUT = os.path.join(ROOT, "Data", "Raw", "glink", "osm", "burleigh_heads.json")

# South, west, north, east. From the southern end of the line at Burleigh
# Heads to about 1.7 km north of it.
BBOX = (-28.100, 153.440, -28.074, 153.460)

QUERY = """
[out:json][timeout:60];
(
  way["railway"~"^(light_rail|tram)$"]({b});
  way["railway"="platform"]({b});
  way["public_transport"="platform"]["railway"]({b});
  node["railway"="stop"]({b});
  node["public_transport"="stop_position"]["light_rail"]({b});
  node["railway"="station"]({b});
);
out geom tags;
"""

ENDPOINTS = ("https://overpass-api.de/api/interpreter", "https://overpass.kumi.systems/api/interpreter")


def main():
    query = QUERY.format(b=",".join(str(v) for v in BBOX))
    body = urllib.parse.urlencode({"data": query}).encode()
    last_error = None
    for endpoint in ENDPOINTS:
        try:
            request = urllib.request.Request(endpoint, data=body, headers={"User-Agent": "OzTrains-pipeline/0.1"})
            with urllib.request.urlopen(request, timeout=120) as response:
                data = json.load(response)
            break
        except Exception as error:  # Try the next mirror.
            last_error = error
    else:
        sys.exit(f"Overpass failed: {last_error}")

    data["oztrains"] = {"bbox": BBOX, "query": query.strip(), "downloaded": datetime.now(timezone.utc).isoformat(timespec="seconds")}
    os.makedirs(os.path.dirname(OUTPUT), exist_ok=True)
    with open(OUTPUT, "w", encoding="utf-8") as f:
        json.dump(data, f, indent=1)
    print(f"{len(data['elements'])} elements -> {os.path.relpath(OUTPUT, ROOT)}")


if __name__ == "__main__":
    main()
