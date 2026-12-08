"""Downloads the OpenStreetMap features around Burleigh Heads station.

    python Tools/pipeline/osm/fetch_glink_surroundings.py

Writes Data/Raw/glink/osm/burleigh_heads_surroundings.json: roads and paths,
buildings, parks and other ground cover, trees, the coastline, and street and
platform furniture, along the whole line this route covers (from the
terminus south of Burleigh Heads to where the extract stops, about 2 km
north) with a few hundred metres either side, as Overpass returned them.
build_glink_scenery.py turns it into Data/Processed/glink/scenery.json. Record
the download in Data/SOURCES.md. OpenStreetMap data is under the ODbL:
"(c) OpenStreetMap contributors".
"""

import json
import os
import sys
import urllib.parse
import urllib.request
from datetime import datetime, timezone

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
OUTPUT = os.path.join(ROOT, "Data", "Raw", "glink", "osm", "burleigh_heads_surroundings.json")

# South, west, north, east: the line from the terminus to 300 m past the north end
# of the route's track (build_glink.py's NORTH_LIMIT), with 300 m or more each side.
BBOX = (-28.0962, 153.4410, -28.0705, 153.4602)

QUERY = """
[out:json][timeout:180];
(
  way["highway"]["highway"!~"^(proposed|construction|abandoned)$"]({b});
  way["building"]({b});
  way["building:part"]({b});
  way["landuse"]({b});
  way["leisure"]({b});
  way["natural"]({b});
  way["amenity"~"^(parking|shelter)$"]({b});
  way["barrier"~"^(fence|railing|wall|kerb|hedge)$"]({b});
  way["man_made"~"^(pier|breakwater|groyne)$"]({b});
  node["natural"="tree"]({b});
  node["amenity"~"^(bench|waste_basket|vending_machine|drinking_water|shelter|ticket_validator|telephone|bicycle_parking)$"]({b});
  node["highway"~"^(street_lamp|traffic_signals|crossing)$"]({b});
  node["public_transport"="platform"]({b});
  node["passenger_information_display"]({b});
  node["departures_board"]({b});
  node["man_made"~"^(surveillance|flagpole)$"]({b});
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
            with urllib.request.urlopen(request, timeout=180) as response:
                data = json.load(response)
            break
        except Exception as error:  # Try the next mirror (Overpass answers busy with an HTML page).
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
