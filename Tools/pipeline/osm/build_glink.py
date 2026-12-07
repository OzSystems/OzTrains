"""Turns the G:link OpenStreetMap extract into Data/Processed/glink.

    python Tools/pipeline/osm/build_glink.py

Reads Data/Raw/glink/osm/burleigh_heads.json (see fetch_glink.py) and writes:

- route.json: the route's origin, and where its data came from.
- track_graph.json: nodes and edges with centreline points.
- stops.json: platforms, as outlines and as positions on the track graph.

Coordinates are metres from the origin (Burleigh Heads station) in MGA zone 56
(EPSG:7856): X east, Y north, Z up, which is also the sim's frame. Heights
are all zero until elevation is added.

Points are not modelled in the sim yet, so crossovers are left out of the
graph and each track is a plain line. Their ways are listed in route.json as
skipped, and their shapes are kept in track_graph.json under "visual_only" so
the game can still draw them.

OpenStreetMap draws a curve as straight lines between nodes, some of them
tens of metres apart. Each corner is rounded off here with a circular curve,
as track is laid: straights stay straight, and a run of closely spaced nodes
becomes one smooth curve. Curves are drawn with points at most 2 m apart.
"""

import json
import math
import os
import sys
from collections import defaultdict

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
    tracks, skipped, visual = [], [], []
    for e in elements:
        tags = e.get("tags", {})
        if e["type"] != "way" or tags.get("railway") not in ("light_rail", "tram"):
            continue
        points = [local(g["lat"], g["lon"]) for g in e["geometry"]]
        points = _clip_north(points, north_limit_y)
        if tags.get("service") in ("crossover", "siding", "yard", "spur"):
            skipped.append({"osm_way": e["id"], "service": tags["service"]})
            if len(points) >= 2:
                visual.append({"osm_way": e["id"], "service": tags["service"],
                               "points": [[x, y, 0.0] for x, y in fillet(points)[0]]})
            continue
        if len(points) >= 2:
            tracks.append({"osm_way": e["id"], "points": points, "maxspeed": _maxspeed(tags.get("maxspeed"))})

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
            **({"maxspeed_kmh": track["maxspeed"]} if track["maxspeed"] else {}),
        })

    smooth_graph(nodes, edges)

    # Line ends that are not where this extract cuts the line off: buffer stops.
    degree = defaultdict(int)
    for edge in edges:
        degree[edge["start"]] += 1
        degree[edge["end"]] += 1
    buffer_stops = [n["id"] for n in nodes if degree[n["id"]] == 1 and n["position"][1] < north_limit_y - 1.0]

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
    _write("track_graph.json", {"nodes": nodes, "edges": edges, "buffer_stops": buffer_stops, "visual_only": visual})
    _write("stops.json", {"stops": sorted(stops, key=lambda s: (s["name"], s["platform"] or ""))})

    length = sum(_length([nodes[e["start"]]["position"]] + e["points"] + [nodes[e["end"]]["position"]]) for e in edges)
    print(f"{len(nodes)} nodes, {len(edges)} edges, {length:.0f} m of track, {len(stops)} platforms, "
          f"{len(skipped)} ways skipped -> {os.path.relpath(OUT, ROOT)}")


def fillet(points, spacing=2.0, max_radius=3000.0, min_turn_degrees=0.2, keep=()):
    """Rounds each corner of a polyline with a circular curve tangent to both of its sides.

    Each curve may use up to half of each neighbouring straight, so curves
    never overlap. Returns the new points, and for each index in keep, where
    that corner landed in them (the middle of its curve).
    """
    pts = [tuple(p[:2]) for p in points]
    out = [pts[0]]
    landed = {0: 0}
    for i in range(1, len(pts) - 1):
        a, b, c = pts[i - 1], pts[i], pts[i + 1]
        ab, bc = math.dist(a, b), math.dist(b, c)
        if ab < 1e-6 or bc < 1e-6:
            continue
        u = ((b[0] - a[0]) / ab, (b[1] - a[1]) / ab)
        v = ((c[0] - b[0]) / bc, (c[1] - b[1]) / bc)
        turn = math.atan2(u[0] * v[1] - u[1] * v[0], u[0] * v[0] + u[1] * v[1])
        if abs(turn) < math.radians(min_turn_degrees):
            out.append(b)
            landed[i] = len(out) - 1
            continue
        half = math.tan(abs(turn) / 2.0)
        tangent = min(0.5 * ab, 0.5 * bc, max_radius * half)
        radius = tangent / half
        p1 = (b[0] - u[0] * tangent, b[1] - u[1] * tangent)
        side = 1.0 if turn > 0 else -1.0
        centre = (p1[0] - u[1] * radius * side, p1[1] + u[0] * radius * side)
        start = math.atan2(p1[1] - centre[1], p1[0] - centre[0])
        steps = max(2, math.ceil(radius * abs(turn) / spacing), math.ceil(math.degrees(abs(turn)) / 2.0))
        first = len(out)
        for k in range(steps + 1):
            angle = start + turn * k / steps
            q = (centre[0] + radius * math.cos(angle), centre[1] + radius * math.sin(angle))
            if math.dist(q, out[-1]) > 1e-4:
                out.append(q)
        landed[i] = first + (len(out) - first) // 2
    if math.dist(pts[-1], out[-1]) > 1e-4:
        out.append(pts[-1])
    landed[len(pts) - 1] = len(out) - 1
    out = [(round(x, 3), round(y, 3)) for x, y in out]
    return out, {i: landed[i] for i in keep if i in landed}


def smooth_graph(nodes, edges):
    """Fillets the track, edge to edge through nodes where it simply continues.

    Ways joined end to end are smoothed as one line, so a corner at a join is
    rounded too; the node then moves onto the curve."""
    position = {n["id"]: tuple(n["position"][:2]) for n in nodes}
    touching = defaultdict(list)
    for k, edge in enumerate(edges):
        touching[edge["start"]].append(k)
        touching[edge["end"]].append(k)

    def ends(k, forward):
        edge = edges[k]
        return (edge["start"], edge["end"]) if forward else (edge["end"], edge["start"])

    done = set()
    for first in range(len(edges)):
        if first in done:
            continue
        chain = [(first, True)]
        done.add(first)
        # Grow both ways through nodes with exactly two edges.
        for at_end in (True, False):
            while True:
                k, forward = chain[-1] if at_end else chain[0]
                node = ends(k, forward)[1] if at_end else ends(k, forward)[0]
                others = [o for o in touching[node] if o != k]
                if len(touching[node]) != 2 or not others or others[0] in done:
                    break
                nxt = others[0]
                done.add(nxt)
                if at_end:
                    chain.append((nxt, edges[nxt]["start"] == node))
                else:
                    chain.insert(0, (nxt, edges[nxt]["end"] == node))

        line, joins = [], []
        for k, forward in chain:
            start, end = ends(k, forward)
            pts = [position[start]] + [tuple(p[:2]) for p in edges[k]["points"]] + [position[end]]
            if not forward:
                pts = [position[start]] + [tuple(p[:2]) for p in reversed(edges[k]["points"])] + [position[end]]
            if line:
                pts = pts[1:]
            joins.append(len(line) if line else 0)
            line += pts
        joins.append(len(line) - 1)

        smooth, landed = fillet(line, keep=joins)
        for j, (k, forward) in enumerate(chain):
            a, b = landed[joins[j]], landed[joins[j + 1]]
            middle = [[x, y, 0.0] for x, y in smooth[a + 1:b]]
            edges[k]["points"] = middle if forward else list(reversed(middle))
            start, end = ends(k, forward)
            for node, index in ((start, a), (end, b)):
                nodes[node]["position"] = [smooth[index][0], smooth[index][1], 0.0]
                position[node] = smooth[index]


def _maxspeed(text):
    try:
        return int(str(text).split()[0])
    except (TypeError, ValueError):
        return None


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
