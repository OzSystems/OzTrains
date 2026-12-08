"""Turns the OpenStreetMap surroundings of Burleigh Heads into Data/Processed/glink/scenery.json.

    python Tools/pipeline/osm/build_glink_scenery.py

Reads Data/Raw/glink/osm/burleigh_heads_surroundings.json (see
fetch_glink_surroundings.py) and the route's origin from route.json, and
writes what the game draws around the track:

- roads: centrelines with a width and lane count; paths likewise.
- areas: ground cover (parks, grass, sand, parking...) as outlines with
  triangles.
- buildings: footprints with triangles, heights and colours.
- shelters: roofed shelters, the station's canopy among them.
- trees, furniture (benches, bins, ticket validators...) and barriers.
- sea: the water east of the coastline, as an outline with triangles.
- bounds: [west, south, east, north], the area the scenery covers (the
  download's box, 20 m in from its edges). With photo tiles in the map the
  tiles are cut away inside it and the ground plane fills it.

Coordinates are metres from the origin on the local east-north plane, as
everywhere else in the route (common/enu.py). Outlines run anticlockwise seen from above; triangles index them.
OpenStreetMap data is under the ODbL: "(c) OpenStreetMap contributors".
"""

import json
import math
import os
import sys
import zlib

HERE = os.path.dirname(__file__)
sys.path.insert(0, os.path.join(HERE, "..", "common"))
from enu import make_local  # noqa: E402

ROOT = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
RAW = os.path.join(ROOT, "Data", "Raw", "glink", "osm", "burleigh_heads_surroundings.json")
OUT = os.path.join(ROOT, "Data", "Processed", "glink")

# Road widths when OSM gives no lane count: metres for the whole way.
ROAD_WIDTH = {
    "motorway": 10.5, "trunk": 7.0, "primary": 7.0, "secondary": 6.6, "tertiary": 6.6,
    "unclassified": 5.5, "residential": 6.0, "living_street": 5.0, "service": 4.0, "track": 3.0,
    "motorway_link": 4.5, "trunk_link": 4.5, "primary_link": 4.5, "secondary_link": 4.5, "tertiary_link": 4.5,
}
LANE_WIDTH = 3.3
PATH_KINDS = {"footway", "path", "cycleway", "pedestrian", "steps", "corridor", "bridleway"}

# Ground cover, by the tag that names it.
AREA_KINDS = {
    ("leisure", "park"): "park", ("leisure", "garden"): "park", ("landuse", "grass"): "grass",
    ("landuse", "recreation_ground"): "grass", ("natural", "grassland"): "grass", ("leisure", "pitch"): "pitch",
    ("leisure", "playground"): "playground", ("leisure", "swimming_pool"): "pool", ("natural", "beach"): "sand",
    ("natural", "sand"): "sand", ("natural", "wood"): "wood", ("natural", "scrub"): "scrub",
    ("natural", "bare_rock"): "rock", ("amenity", "parking"): "parking", ("natural", "water"): "water",
    ("leisure", "outdoor_seating"): "plaza", ("highway", "pedestrian"): "plaza",
}

FURNITURE = {
    ("amenity", "bench"): "bench", ("amenity", "waste_basket"): "bin", ("amenity", "ticket_validator"): "validator",
    ("amenity", "vending_machine"): "ticket_machine", ("amenity", "drinking_water"): "fountain",
    ("amenity", "telephone"): "help_phone", ("amenity", "bicycle_parking"): "bike_rack",
    ("highway", "street_lamp"): "lamp", ("highway", "traffic_signals"): "signals", ("highway", "bus_stop"): "bus_stop",
    ("man_made", "surveillance"): "camera", ("man_made", "flagpole"): "flagpole",
}

# Facade colours for buildings that do not give one: whites, creams and sandstones.
FACADES = ["#ece7df", "#e3dccf", "#d8cdb9", "#cfc6b8", "#efe9e2", "#c9bba5", "#dcd6cc", "#bfb3a3"]


def main():
    raw = json.load(open(RAW, encoding="utf-8"))
    route = json.load(open(os.path.join(OUT, "route.json"), encoding="utf-8"))
    stops = json.load(open(os.path.join(OUT, "stops.json"), encoding="utf-8"))
    enu = make_local(route["origin"]["lat"], route["origin"]["lon"])

    def local(lat, lon):
        east, north, _up = enu(lat, lon)
        return (round(east, 2), round(north, 2))

    def way_points(element):
        return [local(p["lat"], p["lon"]) for p in element.get("geometry", [])]

    platforms = [[tuple(p[:2]) for p in s["outline"]] for s in stops["stops"]]

    roads, paths, areas, buildings, shelters, barriers, trees, furniture = [], [], [], [], [], [], [], []
    coastline = []
    sidewalks = []

    for e in raw["elements"]:
        tags = e.get("tags", {})
        if e["type"] == "node":
            p = local(e["lat"], e["lon"])
            if tags.get("natural") == "tree":
                trees.append(_tree(p, tags))
                continue
            kind = next((v for (k, val), v in FURNITURE.items() if tags.get(k) == val), None)
            if kind is None and ("passenger_information_display" in tags or "departures_board" in tags):
                kind = "display"
            if kind is None and tags.get("amenity") == "shelter":
                kind = "shelter_post"
            if kind:
                item = {"kind": kind, "position": list(p), "on": "platform" if any(_inside(p, o) for o in platforms) else "ground"}
                if kind == "validator" and tags.get("payment:contactless") == "yes":
                    item["contactless"] = True
                furniture.append(item)
            continue

        points = way_points(e)
        if len(points) < 2:
            continue
        closed = len(points) > 3 and points[0] == points[-1]
        highway = tags.get("highway")

        if tags.get("natural") == "coastline":
            coastline.append(points)
            continue
        if tags.get("natural") == "tree_row":
            for p in _resample(points, 8.0):
                trees.append(_tree(p, tags))
            continue
        if "building" in tags or "building:part" in tags:
            if closed:
                buildings.append(_building(e["id"], points, tags))
            continue
        if tags.get("amenity") == "shelter" and closed:
            outline = _ccw(points[:-1])
            shelters.append({
                "outline": outline,
                "triangles": _triangulate(outline),
                "on": "platform" if any(_inside(_centroid(outline), o) for o in platforms) else "ground",
                "osm_way": e["id"],
            })
            continue
        area = next((v for (k, val), v in AREA_KINDS.items() if tags.get(k) == val), None)
        if area and closed:
            outline = _ccw(points[:-1])
            areas.append({"kind": area, "outline": outline, "triangles": _triangulate(outline)})
            continue
        if tags.get("barrier") in ("fence", "railing", "wall", "hedge"):
            barriers.append({"kind": tags["barrier"], "points": points})
            continue
        if highway in ROAD_WIDTH:
            oneway = tags.get("oneway") in ("yes", "1", "true") or tags.get("junction") == "roundabout"
            lanes = _int(tags.get("lanes"))
            width = _float(tags.get("width")) or (lanes * LANE_WIDTH if lanes else ROAD_WIDTH[highway])
            roads.append({"kind": highway, "width": round(width, 2), "lanes": lanes or (1 if oneway or highway in ("service", "track") else 2),
                          "oneway": oneway, "points": points, "layer": _int(tags.get("layer")) or 0})
            continue
        if highway in PATH_KINDS:
            footway = tags.get("footway")
            kind = "crossing" if footway == "crossing" else ("sidewalk" if footway == "sidewalk" else ("steps" if highway == "steps" else "path"))
            width = _float(tags.get("width")) or (3.0 if kind == "crossing" else 2.0)
            paths.append({"kind": kind, "width": round(width, 2), "points": points})
            if kind == "sidewalk":
                sidewalks.append(points)

    # Furniture beside a sidewalk stands on it, a kerb's height up.
    for item in furniture:
        if item["on"] == "ground" and any(_distance_to_line(tuple(item["position"]), s) < 1.6 for s in sidewalks):
            item["on"] = "sidewalk"

    sea = _sea(coastline, raw["oztrains"]["bbox"], local)
    south, west, north, east = raw["oztrains"]["bbox"]
    x0, y0 = local(south, west)
    x1, y1 = local(north, east)
    bounds = [round(x0 + 20.0, 1), round(y0 + 20.0, 1), round(x1 - 20.0, 1), round(y1 - 20.0, 1)]

    scenery = {
        "source": "OpenStreetMap, (c) OpenStreetMap contributors, ODbL. See route.json and Data/SOURCES.md.",
        "downloaded": raw["oztrains"]["downloaded"],
        "frame": route["frame"],
        "roads": roads, "paths": paths, "areas": areas, "buildings": buildings, "shelters": shelters,
        "barriers": barriers, "trees": trees, "furniture": furniture, "sea": sea, "bounds": bounds,
    }
    with open(os.path.join(OUT, "scenery.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(scenery, f, separators=(",", ":"))
        f.write("\n")
    if FANNED:
        print(f"{len(FANNED)} outlines were not simple and were fanned (sizes {FANNED[:10]})")
    print(f"roads {len(roads)}, paths {len(paths)}, areas {len(areas)}, buildings {len(buildings)}, shelters {len(shelters)}, "
          f"barriers {len(barriers)}, trees {len(trees)}, furniture {len(furniture)}, sea {'yes' if sea else 'no'}")


def _tree(p, tags):
    text = " ".join(tags.get(k, "") for k in ("species", "genus", "taxon", "species:en", "name", "leaf_type")).lower()
    if "araucaria" in text or "pine" in text or "needleleaved" in text:
        kind = "pine"
    elif "palm" in text or "archontophoenix" in text or "cocos" in text or "syagrus" in text or "livistona" in text:
        kind = "palm"
    else:
        kind = "broadleaf"
    return [p[0], p[1], kind]


def _building(osm_id, points, tags):
    outline = _ccw(points[:-1])
    levels = _float(tags.get("building:levels"))
    height = _float((tags.get("height") or "").replace("m", "").strip())
    min_level = _float(tags.get("building:min_level"))
    min_height = _float((tags.get("min_height") or "").replace("m", "").strip())
    kind = tags.get("building") or tags.get("building:part") or "yes"
    if height is None:
        if levels is not None:
            height = levels * 3.1 + (1.0 if kind in ("apartments", "hotel", "commercial", "retail") else 0.5)
        elif kind in ("roof", "carport", "shelter"):
            height = 3.0
        elif kind in ("house", "residential", "garage", "garages", "shed", "hut"):
            height = 4.5
        else:
            height = 6.0
    if min_height is None:
        min_height = (min_level * 3.1) if min_level is not None else (2.4 if kind in ("roof", "carport") else 0.0)
    colour = _colour(tags.get("building:colour")) or FACADES[zlib.crc32(str(osm_id).encode()) % len(FACADES)]
    roof = _colour(tags.get("roof:colour"))
    return {
        "outline": outline,
        "triangles": _triangulate(outline),
        "height": round(height, 2),
        "min_height": round(min_height, 2),
        "levels": int(levels) if levels is not None else max(1, round(height / 3.1)),
        "kind": kind,
        "colour": colour,
        **({"roof_colour": roof} if roof else {}),
    }


def _sea(coastlines, bbox, local):
    """The water east of the coastline, closed along the box's east edge.

    Overpass returns whole coastline ways, often kilometres long, so the line
    is first cut to the stretch inside the box."""
    if not coastlines:
        return None
    south, west, north, east = bbox
    x0, y0 = local(south, west)
    x1, y1 = local(north, east)
    inside = lambda p: x0 <= p[0] <= x1 and y0 <= p[1] <= y1
    runs = []
    for line in coastlines:
        run = []
        for p in line:
            if inside(p):
                run.append(p)
            elif run:
                runs.append(run)
                run = []
        if run:
            runs.append(run)
    if not runs:
        return None
    line = max(runs, key=len)
    if line[0][1] > line[-1][1]:
        line = list(reversed(line))
    # South along the box's edge from the line's south end, round the east side, back to its north end.
    margin = 400.0
    outline = [(line[0][0], y0 - margin)] + line + [(line[-1][0], y1 + margin), (x1 + margin, y1 + margin), (x1 + margin, y0 - margin)]
    outline = _ccw(outline)
    return {"outline": outline, "triangles": _triangulate(outline)}


def _ccw(points):
    area = sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(points, points[1:] + points[:1]))
    pts = points if area > 0 else list(reversed(points))
    # Drop repeated points, which upset triangulation.
    out = []
    for p in pts:
        if not out or math.dist(out[-1], p) > 0.01:
            out.append(p)
    if len(out) > 1 and math.dist(out[0], out[-1]) <= 0.01:
        out.pop()
    return [[round(p[0], 2), round(p[1], 2)] for p in out]


FANNED = []


def _triangulate(outline):
    """Ear clipping of a simple anticlockwise polygon. Returns flat triangle indices."""
    n = len(outline)
    if n < 3:
        return []
    remaining = list(range(n))
    triangles = []
    guard = 0
    while len(remaining) > 3 and guard < 10 * n * n:
        guard += 1
        clipped = False
        for i in range(len(remaining)):
            a, b, c = remaining[i - 1], remaining[i], remaining[(i + 1) % len(remaining)]
            pa, pb, pc = outline[a], outline[b], outline[c]
            if _cross(pa, pb, pc) <= 1e-9:
                continue  # reflex or flat corner
            if any(_in_triangle(outline[j], pa, pb, pc) for j in remaining if j not in (a, b, c)):
                continue
            triangles += [a, b, c]
            remaining.pop(i)
            clipped = True
            break
        if not clipped:
            # Not simple (self-touching outline): fan the rest rather than lose it.
            FANNED.append(n)
            for i in range(1, len(remaining) - 1):
                triangles += [remaining[0], remaining[i], remaining[i + 1]]
            return triangles
    triangles += remaining
    return triangles


def _cross(a, b, c):
    return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])


def _in_triangle(p, a, b, c):
    # Strictly inside: a vertex lying on an ear's edge (collinear points, common in OSM) does not block it.
    if p in (a, b, c):
        return False
    return _cross(a, b, p) > 1e-9 and _cross(b, c, p) > 1e-9 and _cross(c, a, p) > 1e-9


def _inside(p, polygon):
    inside = False
    for a, b in zip(polygon, polygon[1:] + polygon[:1]):
        if (a[1] > p[1]) != (b[1] > p[1]) and p[0] < a[0] + (p[1] - a[1]) * (b[0] - a[0]) / (b[1] - a[1]):
            inside = not inside
    return inside


def _centroid(points):
    return (sum(p[0] for p in points) / len(points), sum(p[1] for p in points) / len(points))


def _distance_to_line(p, line):
    best = float("inf")
    for a, b in zip(line, line[1:]):
        seg = math.dist(a, b)
        t = 0.0 if seg == 0 else max(0.0, min(1.0, ((p[0] - a[0]) * (b[0] - a[0]) + (p[1] - a[1]) * (b[1] - a[1])) / seg ** 2))
        best = min(best, math.dist(p, (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t)))
    return best


def _resample(points, spacing):
    out, carry = [], 0.0
    for a, b in zip(points, points[1:]):
        seg = math.dist(a, b)
        d = carry
        while d <= seg:
            t = d / seg if seg else 0.0
            out.append((round(a[0] + (b[0] - a[0]) * t, 2), round(a[1] + (b[1] - a[1]) * t, 2)))
            d += spacing
        carry = d - seg
    return out


def _colour(text):
    if not text:
        return None
    text = text.strip().lower()
    named = {"white": "#efede8", "grey": "#9a9a9a", "gray": "#9a9a9a", "beige": "#d9c9a8", "cream": "#ece2c8",
             "brown": "#7a5a40", "red": "#9c4a3a", "yellow": "#e0c060", "black": "#2a2a2a", "blue": "#5a7aa0",
             "orange": "#d88040", "green": "#6a8a5a", "silver": "#b8b8b8"}
    if text in named:
        return named[text]
    if text.startswith("#") and len(text) in (4, 7):
        if len(text) == 4:
            text = "#" + "".join(c * 2 for c in text[1:])
        return text
    return None


def _int(text):
    try:
        return int(str(text).split(";")[0])
    except (TypeError, ValueError):
        return None


def _float(text):
    try:
        return float(str(text).split(";")[0])
    except (TypeError, ValueError):
        return None


if __name__ == "__main__":
    main()
