"""Turns the G:link OpenStreetMap extract into Data/Processed/glink.

    python Tools/pipeline/osm/build_glink.py

Reads Data/Raw/glink/osm/burleigh_heads.json (see fetch_glink.py) and writes:

- route.json: the route's origin, and where its data came from.
- track_graph.json: nodes and edges with centreline points.
- stops.json: platforms, as outlines and as positions on the track graph.

Coordinates are metres from the origin (Burleigh Heads station) in MGA zone 56
(EPSG:7856): X east, Y north, Z up, which is also the sim's frame. Heights
are all zero until elevation is added.

Points are not modelled in the sim yet, so crossovers are left out and each
track is a plain line. Their ways are listed in route.json as skipped.
"""

import json
import math
import os
import sys

HERE = os.path.dirname(__file__)
sys.path.insert(0, os.path.join(HERE, "..", "common"))
from mga import to_mga56  # noqa: E402

ROOT = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
RAW = os.path.join(ROOT, "Data", "Raw", "glink", "osm", "burleigh_heads.json")
OUT = os.path.join(ROOT, "Data", "Processed", "glink")

ORIGIN_STATION = "Burleigh Heads"

# Keep track south of this latitude, so both tracks start level with each other.
NORTH_LIMIT = -28.0745


def main():
    raw = json.load(open(RAW, encoding="utf-8"))
    elements = raw["elements"]

    station = next(e for e in elements if e["type"] == "node" and e.get("tags", {}).get("railway") == "station"
                   and e["tags"].get("name") == ORIGIN_STATION)
    origin_e, origin_n = to_mga56(station["lat"], station["lon"])

    def local(lat, lon):
        e, n = to_mga56(lat, lon)
        return (round(e - origin_e, 3), round(n - origin_n, 3), 0.0)

    north_limit_y = to_mga56(NORTH_LIMIT, station["lon"])[1] - origin_n

    # Track: light rail ways, without crossovers.
    tracks, skipped = [], []
    for e in elements:
        tags = e.get("tags", {})
        if e["type"] != "way" or tags.get("railway") not in ("light_rail", "tram"):
            continue
        if tags.get("service") in ("crossover", "siding", "yard", "spur"):
            skipped.append({"osm_way": e["id"], "service": tags["service"]})
            continue
        points = [local(g["lat"], g["lon"]) for g in e["geometry"]]
        points = _clip_north(points, north_limit_y)
        if len(points) >= 2:
            tracks.append({"osm_way": e["id"], "points": points})

    # Join ways end to end into a graph: shared end points are nodes.
    nodes, node_at = [], {}

    def node_for(p):
        key = (round(p[0], 2), round(p[1], 2))
        if key not in node_at:
            node_at[key] = len(nodes)
            nodes.append({"id": len(nodes), "position": list(p)})
        return node_at[key]

    edges = []
    for track in sorted(tracks, key=lambda t: t["osm_way"]):
        points = track["points"]
        edges.append({
            "id": len(edges),
            "start": node_for(points[0]),
            "end": node_for(points[-1]),
            "points": [list(p) for p in points[1:-1]],
            "osm_way": track["osm_way"],
        })

    # Platforms: outlines, and where trams stop beside them.
    stops = []
    for e in elements:
        tags = e.get("tags", {})
        if e["type"] == "way" and (tags.get("railway") == "platform" or tags.get("public_transport") == "platform"):
            stops.append({
                "name": tags.get("name", ""),
                "platform": tags.get("local_ref") or _platform_number(tags.get("name", "")),
                "translink_stop": tags.get("ref"),
                # Closed ways repeat their first point at the end; drop it.
                "outline": [list(local(g["lat"], g["lon"])[:2]) for g in (e["geometry"][:-1] if e["geometry"][0] == e["geometry"][-1] else e["geometry"])],
                "osm_way": e["id"],
            })
    stop_positions = [e for e in elements if e["type"] == "node" and (
        e.get("tags", {}).get("railway") == "stop" or e.get("tags", {}).get("public_transport") == "stop_position")]
    for stop in stops:
        match = next((s for s in stop_positions if _platform_number(s.get("tags", {}).get("name", "")) == stop["platform"]), None)
        if match is None:
            continue
        x, y, _z = local(match["lat"], match["lon"])
        edge, distance, offset = _nearest_on_graph(nodes, edges, (x, y))
        stop["stop"] = {"edge": edge, "distance": round(distance, 3), "off_track": round(offset, 3), "osm_node": match["id"]}

    os.makedirs(OUT, exist_ok=True)
    _write("route.json", {
        "name": "G:link, Burleigh Heads",
        "origin": {"station": ORIGIN_STATION, "lat": station["lat"], "lon": station["lon"],
                   "easting": round(origin_e, 3), "northing": round(origin_n, 3), "crs": "EPSG:7856"},
        "frame": "metres from origin: X east, Y north, Z up",
        "sources": [{"dataset": "OpenStreetMap", "licence": "ODbL", "attribution": "(c) OpenStreetMap contributors",
                     "downloaded": raw.get("oztrains", {}).get("downloaded"), "osm_base": raw.get("osm3s", {}).get("timestamp_osm_base")}],
        "skipped_ways": skipped,
    })
    _write("track_graph.json", {"nodes": nodes, "edges": edges})
    _write("stops.json", {"stops": sorted(stops, key=lambda s: (s["name"], s["platform"] or ""))})

    length = sum(_length([nodes[e["start"]]["position"]] + e["points"] + [nodes[e["end"]]["position"]]) for e in edges)
    print(f"{len(nodes)} nodes, {len(edges)} edges, {length:.0f} m of track, {len(stops)} platforms, "
          f"{len(skipped)} ways skipped -> {os.path.relpath(OUT, ROOT)}")


def _platform_number(name):
    digits = name.rsplit(" ", 1)[-1]
    return digits if digits.isdigit() else None


def _clip_north(points, limit_y):
    """Keeps the part of a polyline south of limit_y, cutting at the boundary."""
    out = []
    for a, b in zip(points, points[1:] + [None]):
        if a[1] <= limit_y:
            out.append(a)
        if b is not None and (a[1] <= limit_y) != (b[1] <= limit_y):
            t = (limit_y - a[1]) / (b[1] - a[1])
            out.append((round(a[0] + (b[0] - a[0]) * t, 3), round(limit_y, 3), 0.0))
    return out


def _length(points):
    return sum(math.dist(a[:2], b[:2]) for a, b in zip(points, points[1:]))


def _nearest_on_graph(nodes, edges, p):
    best = None
    for edge in edges:
        points = [nodes[edge["start"]]["position"]] + edge["points"] + [nodes[edge["end"]]["position"]]
        along = 0.0
        for a, b in zip(points, points[1:]):
            seg = math.dist(a[:2], b[:2])
            t = 0.0 if seg == 0 else max(0.0, min(1.0, ((p[0] - a[0]) * (b[0] - a[0]) + (p[1] - a[1]) * (b[1] - a[1])) / seg ** 2))
            q = (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t)
            d = math.dist(q, p)
            if best is None or d < best[2]:
                best = (edge["id"], along + seg * t, d)
            along += seg
    return best


def _write(name, data):
    with open(os.path.join(OUT, name), "w", encoding="utf-8", newline="\n") as f:
        json.dump(data, f, indent=1)
        f.write("\n")


if __name__ == "__main__":
    main()
