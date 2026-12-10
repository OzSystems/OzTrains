"""Turns the G:link OpenStreetMap extract into Data/Processed/glink.

    python Tools/pipeline/osm/build_glink.py

Reads Data/Raw/glink/osm/burleigh_heads.json (see fetch_glink.py) and writes:

- route.json: the route's origin, and where its data came from.
- track_graph.json: nodes and edges with centreline points.
- stops.json: platforms, as outlines and as positions on the track graph.

Coordinates are metres from the origin (Burleigh Heads station) on the local
east-north tangent plane there (common/enu.py): X east, Y north, Z up, which
is also the sim's frame, and the frame a Cesium georeference at the same
origin uses. Heights come from the route's heightmap if there is one
(elevation/build_glink_heightmap.py, which needs this script's output first,
so run this again after it): the ground at the station is 0.

Every light rail way is in the graph, crossovers included. Ways are split
wherever another way meets them, so points (one track dividing in two) and
diamonds (two tracks crossing) are nodes; the sim works out which is which
from the track's shape.

OpenStreetMap draws a curve as straight lines between nodes, some of them
tens of metres apart. Each corner is rounded off here with a circular curve,
as track is laid: straights stay straight, and a run of closely spaced nodes
becomes one smooth curve. Curves are drawn with points at most 2 m apart.
Smoothing runs straight through points along the main line, and a diverging
track leaves along it before curving away, as a turnout does. Diamonds are
left exactly where OSM puts them, since two tracks share them.
"""

import json
import math
import os
import sys
from collections import defaultdict

HERE = os.path.dirname(__file__)
sys.path.insert(0, os.path.join(HERE, "..", "common"))
from enu import make_local  # noqa: E402
from heightmap import Heightmap  # noqa: E402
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
    enu = make_local(station["lat"], station["lon"])

    def local(lat, lon):
        east, north, _up = enu(lat, lon)
        return (round(east, 3), round(north, 3), 0.0)

    north_limit_y = enu(NORTH_LIMIT, station["lon"])[1]

    # Track: every light rail way, crossovers included.
    ways, skipped = [], []
    for e in elements:
        tags = e.get("tags", {})
        if e["type"] != "way" or tags.get("railway") not in ("light_rail", "tram"):
            continue
        points = _clip_north([local(g["lat"], g["lon"]) for g in e["geometry"]], north_limit_y)
        if len(points) >= 2:
            ways.append({"osm_way": e["id"], "points": points, "maxspeed": _maxspeed(tags.get("maxspeed")), "service": tags.get("service")})

    # Nodes: way ends, and any point two ways share (where a crossover meets a track, or two cross).
    def key(p):
        return (round(p[0], 2), round(p[1], 2))

    uses = defaultdict(int)
    for way in ways:
        for p in {key(p) for p in way["points"]}:
            uses[p] += 1
    junctions = {key(w["points"][0]) for w in ways} | {key(w["points"][-1]) for w in ways} | {k for k, n in uses.items() if n >= 2}

    nodes, node_at = [], {}

    def node_for(p):
        k = key(p)
        if k not in node_at:
            node_at[k] = len(nodes)
            nodes.append({"id": len(nodes), "position": list(p)})
        return node_at[k]

    # Edges: each way cut at its junctions.
    edges = []
    for way in sorted(ways, key=lambda w: w["osm_way"]):
        points = way["points"]
        cuts = [0] + [i for i in range(1, len(points) - 1) if key(points[i]) in junctions] + [len(points) - 1]
        for a, b in zip(cuts, cuts[1:]):
            edges.append({
                "id": len(edges),
                "start": node_for(points[a]),
                "end": node_for(points[b]),
                "points": [list(p) for p in points[a + 1:b]],
                "osm_way": way["osm_way"],
                **({"service": way["service"]} if way["service"] else {}),
                **({"maxspeed_kmh": way["maxspeed"]} if way["maxspeed"] else {}),
            })

    smooth_graph(nodes, edges)
    heightmap = Heightmap.load(OUT)
    if heightmap is not None:
        densify(nodes, edges, 5.0)  # so the rails can follow the ground between points
    ease_curves(nodes, edges)
    apply_heights(nodes, edges, heightmap)
    smooth_heights(nodes, edges)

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
                   "mga56_easting": round(origin_e, 3), "mga56_northing": round(origin_n, 3)},
        "frame": "metres from origin on the local east-north-up tangent plane (WGS84): X east, Y north, Z up",
        "sources": [{"dataset": "OpenStreetMap", "licence": "ODbL", "attribution": "(c) OpenStreetMap contributors",
                     "downloaded": raw.get("oztrains", {}).get("downloaded"), "osm_base": raw.get("osm3s", {}).get("timestamp_osm_base")}],
        "skipped_ways": skipped,
    })
    _write("track_graph.json", {"nodes": nodes, "edges": edges, "buffer_stops": buffer_stops})
    _write("stops.json", {"stops": sorted(stops, key=lambda s: (s["name"], s["platform"] or ""))})

    length = sum(_length([nodes[e["start"]]["position"]] + e["points"] + [nodes[e["end"]]["position"]]) for e in edges)
    kinds = defaultdict(int)
    for node in nodes:
        kinds[_junction(node["id"], nodes, edges)[0]] += 1
    print(f"{len(nodes)} nodes ({kinds['points']} points, {kinds['diamond']} diamonds, {len(buffer_stops)} buffer stops), "
          f"{len(edges)} edges, {length:.0f} m of track, {len(stops)} platforms -> {os.path.relpath(OUT, ROOT)}")


def fillet(points, spacing=0.5, max_radius=3000.0, min_turn_degrees=0.2, keep=(), pinned=()):
    """Rounds each corner of a polyline with a circular curve tangent to both of its sides.

    Each curve may use up to half of each neighbouring straight, so curves
    never overlap. Returns the new points, and for each index in keep, where
    that corner landed in them (the middle of its curve). Corners in pinned
    stay exactly where they are.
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
        if abs(turn) < math.radians(min_turn_degrees) or i in pinned:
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
    # Kept to a micrometre, not a millimetre: with curve points half a metre apart, millimetre
    # rounding kinks the line by up to a fifth of a degree at each.
    out = [(round(x, 6), round(y, 6)) for x, y in out]
    return out, {i: landed[i] for i in keep if i in landed}


def _departure(edge, node, nodes, reach=10.0):
    """Unit direction in which edge leaves node, towards the point reach metres along it (as the sim works it out)."""
    pts = [nodes[edge["start"]]["position"][:2]] + [p[:2] for p in edge["points"]] + [nodes[edge["end"]]["position"][:2]]
    if edge["start"] != node:
        pts = list(reversed(pts))
    along, target = 0.0, pts[-1]
    for a, b in zip(pts, pts[1:]):
        seg = math.dist(a, b)
        if along + seg >= reach and seg > 0:
            t = (reach - along) / seg
            target = (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t)
            break
        along += seg
    d = (target[0] - pts[0][0], target[1] - pts[0][1])
    n = math.hypot(*d) or 1.0
    return (d[0] / n, d[1] / n)


def _junction(node, nodes, edges):
    """What a node is, as the sim sees it, and which edges run straight through it.

    Returns (kind, through pairs, diverging edges): kind is "joint", "end",
    "points" or "diamond". At points the common leg pairs with the straighter
    leg; the other leg diverges. At a diamond each edge pairs with the one
    running opposite it.
    """
    here = [e for e in edges if node in (e["start"], e["end"])]
    if len(here) <= 1:
        return "end", [], []
    if len(here) == 2:
        return "joint", [(here[0]["id"], here[1]["id"])], []
    out = {e["id"]: _departure(e, node, nodes) for e in here}
    dot = lambda a, b: a[0] * b[0] + a[1] * b[1]
    if len(here) == 3:
        ids = [e["id"] for e in here]
        scores = {i: sum(dot(out[i], out[j]) for j in ids if j != i) for i in ids}
        common = min(ids, key=lambda i: scores[i])
        if scores[common] < 0:
            through = (-out[common][0], -out[common][1])
            legs = sorted((i for i in ids if i != common), key=lambda i: -dot(out[i], through))
            return "points", [(common, legs[0])], [legs[1]]
    if len(here) == 4:
        pairs, left = [], [e["id"] for e in here]
        while left:
            a = left.pop(0)
            b = min(left, key=lambda j: dot(out[a], out[j]))
            left.remove(b)
            pairs.append((a, b))
        return "diamond", pairs, []
    return "other", [], []


def smooth_graph(nodes, edges):
    """Fillets the track as continuous lines through the graph.

    A line runs on through plain joints, straight through points along the
    main track, and straight across diamonds. A diverging track is smoothed
    after the main track it leaves, starting along it, so the turnout curves
    away rather than kinking off. Diamonds stay put: two lines share them.
    """
    junction = {n["id"]: _junction(n["id"], nodes, edges) for n in nodes}
    partner = {}
    for node, (kind, pairs, _diverging) in junction.items():
        for a, b in pairs:
            partner[(node, a)] = b
            partner[(node, b)] = a
    diverges_at = {(node, e) for node, (_k, _p, diverging) in junction.items() for e in diverging}

    def ends(k, forward):
        edge = edges[k]
        return (edge["start"], edge["end"]) if forward else (edge["end"], edge["start"])

    # Lines: edges chained through their partners.
    lines, done = [], set()
    for first in range(len(edges)):
        if first in done:
            continue
        chain = [(first, True)]
        done.add(first)
        for at_end in (True, False):
            while True:
                k, forward = chain[-1] if at_end else chain[0]
                node = ends(k, forward)[1] if at_end else ends(k, forward)[0]
                nxt = partner.get((node, k))
                if nxt is None or nxt in done:
                    break
                done.add(nxt)
                if at_end:
                    chain.append((nxt, edges[nxt]["start"] == node))
                else:
                    chain.insert(0, (nxt, edges[nxt]["end"] == node))
        first_node = ends(*chain[0])[0]
        last_node = ends(*chain[-1])[1]
        constrained = ((first_node, chain[0][0]) in diverges_at) or ((last_node, chain[-1][0]) in diverges_at)
        lines.append((constrained, chain))

    def polyline(k, forward):
        start, end = ends(k, forward)
        inner = [tuple(p[:2]) for p in edges[k]["points"]]
        return [tuple(nodes[start]["position"][:2])] + (inner if forward else list(reversed(inner))) + [tuple(nodes[end]["position"][:2])]

    def along_main(node, leg):
        """Which way the main track runs at node, out towards the side the diverging leg leaves on."""
        kind, pairs, _ = junction[node]
        common, normal = pairs[0]
        e = edges[normal]
        pts = polyline(normal, e["start"] == node)
        a, b = pts[0], pts[1] if math.dist(pts[0], pts[1]) > 0.5 or len(pts) < 3 else pts[2]
        d = (b[0] - a[0], b[1] - a[1])
        n = math.hypot(*d) or 1.0
        return (d[0] / n, d[1] / n)

    # Main lines first, then the tracks that diverge from them.
    for constrained, chain in sorted(lines, key=lambda item: item[0]):
        # The line, and the index in it of each node: chain[j] runs from joins[j] to joins[j + 1].
        line, joins = [], []
        for k, forward in chain:
            pts = polyline(k, forward)
            if line:
                joins.append(len(line) - 1)
                line += pts[1:]
            else:
                joins.append(0)
                line += pts
        joins.append(len(line) - 1)

        # A diverging end starts along the main track for a few metres.
        first_node, last_node = ends(*chain[0])[0], ends(*chain[-1])[1]
        if (first_node, chain[0][0]) in diverges_at:
            d = along_main(first_node, chain[0][0])
            reach = min(6.0, 0.45 * math.dist(line[0], line[1]))
            line.insert(1, (line[0][0] + d[0] * reach, line[0][1] + d[1] * reach))
            joins = [0] + [j + 1 for j in joins[1:]]
        if (last_node, chain[-1][0]) in diverges_at:
            d = along_main(last_node, chain[-1][0])
            reach = min(6.0, 0.45 * math.dist(line[-1], line[-2]))
            line.insert(len(line) - 1, (line[-1][0] + d[0] * reach, line[-1][1] + d[1] * reach))
            joins[-1] += 1

        pinned = {j for (k, forward), j in zip(chain, joins) if junction[ends(k, forward)[0]][0] == "diamond"}
        smooth, landed = fillet(line, keep=joins, pinned=pinned)
        for j, (k, forward) in enumerate(chain):
            a, b = landed[joins[j]], landed[joins[j + 1]]
            # Points closer than 5 cm to their neighbour (a node landing beside a curve point) add nothing.
            middle = []
            for x, y in smooth[a + 1:b]:
                if math.dist((x, y), smooth[a] if not middle else middle[-1][:2]) > 0.05 and math.dist((x, y), smooth[b]) > 0.05:
                    middle.append([x, y, 0.0])
            edges[k]["points"] = middle if forward else list(reversed(middle))
            start, end = ends(k, forward)
            for node, index in ((start, a), (end, b)):
                nodes[node]["position"] = [smooth[index][0], smooth[index][1], 0.0]


def densify(nodes, edges, spacing):
    """Splits straight runs into pieces at most spacing metres long."""
    for edge in edges:
        line = [nodes[edge["start"]]["position"]] + edge["points"] + [nodes[edge["end"]]["position"]]
        out = []
        for a, b in zip(line, line[1:]):
            pieces = max(1, math.ceil(math.dist(a[:2], b[:2]) / spacing))
            for k in range(1, pieces):
                t = k / pieces
                out.append([round(a[0] + (b[0] - a[0]) * t, 6), round(a[1] + (b[1] - a[1]) * t, 6), 0.0])
            out.append(list(b))
        edge["points"] = [list(p) for p in out[:-1]]


def apply_heights(nodes, edges, heightmap, reach=8.0):
    """Gives every track point the ground's height there, averaged over reach metres either
    side along the ground (bare-earth LiDAR: the road the rails are set in), so the rails
    follow grades without picking up every bump."""
    if heightmap is None:
        return

    def ground(x, y, direction):
        dx, dy = direction
        samples = [heightmap.at(x + dx * t, y + dy * t) for t in (-reach, -reach / 2, 0.0, reach / 2, reach)]
        return round(sum(samples) / len(samples), 3)

    def direction_at(points, i):
        a = points[max(i - 1, 0)]
        b = points[min(i + 1, len(points) - 1)]
        d = (b[0] - a[0], b[1] - a[1])
        n = math.hypot(*d) or 1.0
        return (d[0] / n, d[1] / n)

    node_set = set()
    for edge in edges:
        line = [nodes[edge["start"]]["position"]] + edge["points"] + [nodes[edge["end"]]["position"]]
        for i, point in enumerate(line[1:-1], start=1):
            point[2] = ground(point[0], point[1], direction_at(line, i))
        for node_id, i in ((edge["start"], 0), (edge["end"], len(line) - 1)):
            if node_id not in node_set:
                position = nodes[node_id]["position"]
                position[2] = ground(position[0], position[1], direction_at(line, i))
                node_set.add(node_id)


def ease_curves(nodes, edges, sigma=4.0, hold=15.0):
    """Eases each curve in and out, as transition curves do on real track.

    The fillets go straight from a straight into a circular curve, so anything
    running on them turns at once at full rate on entry and stops at once on
    exit. Smoothing each line's plan along its length (a Gaussian sigma metres
    wide, weighted by spacing, as the points are closer on curves) spreads
    that change over a few metres; on a curve the line moves only centimetres.
    Within hold metres of either end (points, crossings, buffer stops) the line
    stays exactly where it was, easing back into it, so junctions keep their
    geometry. Crossover lines are left alone.
    """
    for edge in edges:
        if edge.get("service") == "crossover":
            continue
        line = [nodes[edge["start"]]["position"]] + edge["points"] + [nodes[edge["end"]]["position"]]
        if len(line) < 5:
            continue
        distance = [0.0]
        for a, b in zip(line, line[1:]):
            distance.append(distance[-1] + math.hypot(b[0] - a[0], b[1] - a[1]))
        length = distance[-1]
        if length < 2 * hold + 6 * sigma:
            continue
        # Each point stands for half the gaps either side of it.
        spacing = [0.5 * ((distance[min(i + 1, len(line) - 1)] - distance[i]) + (distance[i] - distance[max(i - 1, 0)])) for i in range(len(line))]
        eased = []
        for i in range(len(line)):
            total_x = total_y = weight = 0.0
            for j in range(len(line)):
                d = distance[j] - distance[i]
                if abs(d) > 3 * sigma:
                    continue
                w = math.exp(-0.5 * (d / sigma) ** 2) * spacing[j]
                total_x += w * line[j][0]
                total_y += w * line[j][1]
                weight += w
            eased.append((total_x / weight, total_y / weight))
        for i in range(1, len(line) - 1):
            from_end = min(distance[i], length - distance[i])
            keep = 0.5 * (1.0 + math.cos(math.pi * min(from_end / hold, 1.0)))  # 1 at the ends, 0 past hold
            # Not rounded to the millimetre: with points half a metre apart that alone
            # would kink the line by up to a fifth of a degree at each.
            line[i][0] = round(keep * line[i][0] + (1.0 - keep) * eased[i][0], 6)
            line[i][1] = round(keep * line[i][1] + (1.0 - keep) * eased[i][1], 6)


def smooth_heights(nodes, edges, sigma=12.0, passes=3):
    """Eases the track's height profile into long, gentle vertical curves.

    The ground under the rails, even averaged over 8 m, still bends every few
    metres, and a 45 m tram riding it pitches at every bend. Each line's heights
    are smoothed along its length (a Gaussian sigma metres wide); junctions and
    ends stay where they are, with the points either side easing into them, so
    lines meeting at a junction still meet. Node heights are first set to the
    mean of what their lines' points around them say, so no line kinks into one.
    """
    def line_of(edge):
        return [nodes[edge["start"]]["position"]] + edge["points"] + [nodes[edge["end"]]["position"]]

    # Junction heights: the mean of the heights of the points within 10 m on every line meeting there.
    near = {}
    for edge in edges:
        line = line_of(edge)
        for node_id, start in ((edge["start"], 0), (edge["end"], len(line) - 1)):
            step = 1 if start == 0 else -1
            along, i = 0.0, start
            while 0 <= i < len(line) and along <= 10.0:
                near.setdefault(node_id, []).append(line[i][2])
                if 0 <= i + step < len(line):
                    along += math.hypot(line[i + step][0] - line[i][0], line[i + step][1] - line[i][1])
                i += step
    for node_id, heights in near.items():
        nodes[node_id]["position"][2] = round(sum(heights) / len(heights), 3)

    for edge in edges:
        line = line_of(edge)
        if len(line) < 3:
            continue
        distance = [0.0]
        for a, b in zip(line, line[1:]):
            distance.append(distance[-1] + math.hypot(b[0] - a[0], b[1] - a[1]))
        ends = (line[0][2], line[-1][2])
        heights = [p[2] for p in line]
        for _ in range(passes):
            heights = [sum(math.exp(-0.5 * ((distance[j] - distance[i]) / sigma) ** 2) * heights[j]
                           for j in range(len(line)) if abs(distance[j] - distance[i]) <= 3 * sigma)
                       / sum(math.exp(-0.5 * ((distance[j] - distance[i]) / sigma) ** 2)
                             for j in range(len(line)) if abs(distance[j] - distance[i]) <= 3 * sigma)
                       for i in range(len(line))]
        # Then ease each end into its junction's height over ease metres (a cosine blend), so the
        # line meets the junction without a kink in the last piece.
        length = distance[-1]
        ease = min(25.0, 0.5 * length)
        start_offset = ends[0] - heights[0]
        end_offset = ends[1] - heights[-1]
        for i in range(1, len(line) - 1):
            blend = lambda d: 0.5 * (1.0 + math.cos(math.pi * min(d / ease, 1.0)))
            line[i][2] = round(heights[i] + start_offset * blend(distance[i]) + end_offset * blend(length - distance[i]), 5)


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
