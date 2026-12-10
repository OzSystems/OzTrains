"""Imports a Flexity 2 tram model as /Game/ThirdParty/<Tram>/DA_<Tram>.

Which tram: OZ_TRAM (default Flexity2, the free model; GLinkTram is the G:link
model from CGTrader). Its download goes under SourceArt/ThirdParty/<Tram>/. A
.blend needs converting to glTF first, keeping its door animation (Blender:
File > Export > glTF 2.0, "glTF Separate", animations on), into a folder there.

The model is third-party and is not in the repo. Each developer downloads it
for themselves (see SourceArt/README.md), extracts it anywhere under
SourceArt/ThirdParty/Flexity2/, closes the editor, and runs:

    powershell -File Tools/scripts/import_flexity2.ps1

That runs this script twice, once per stage (OZ_IMPORT_STAGE=body, then
doors), because Interchange only imports once per scripted editor session.

What it makes, all under /Game/ThirdParty/Flexity2:

- SM_Flexity2: everything that does not move, with real openings where the
  doors are, and per-polygon collision so players can walk inside.
- Doors/: one mesh per door part (panel or window), modelled in place in the
  body's space.
- DA_Flexity2: a UOzRailVehicleModel naming the body and each door part with
  the path it follows as it opens.

The opening paths come from the model's own door animation, which only
animates one side; the other side's leaves mirror their opposite numbers.
Door support needs the glTF download; from another format only the body is
imported, doors shut. Running it again replaces the previous import.
AOzRailTrainActor fits the model to the track itself, so its scale and
orientation do not need fixing here.
"""

import base64
import copy
import itertools
import json
import math
import os
import struct

import unreal

TRAM = os.environ.get("OZ_TRAM", "Flexity2")
SOURCE_DIR = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "SourceArt", "ThirdParty", TRAM)
SPLIT_DIR = os.path.join(SOURCE_DIR, "_split")
DESTINATION = f"/Game/ThirdParty/{TRAM}"
DOOR_DESTINATION = f"{DESTINATION}/Doors"
MESH_NAME = f"SM_{TRAM}"
MODEL_NAME = f"DA_{TRAM}"

# In order of preference. glTF carries PBR materials most faithfully, and is
# the only one whose door animation this reads.
EXTENSIONS = (".gltf", ".glb", ".fbx", ".obj")

# Material slots whose geometry is not part of the tram. The Sketchfab model
# has a "Please read" note from its creator lying on the ground beside it;
# read it in the download, but keep it out of the game.
EXCLUDED_SLOTS = ("Please_Read",)

# Points sampled along each leaf's opening path.
PATH_SAMPLES = 16

# The free Flexity 2's cab back wall has no door, so one is cut out of the
# middle of it, at both ends (only for that model): this wide, from the floor up to this height
# above the rail (2.17 m is a line already in the wall). Metres.
CAB_DOOR_WIDTH = 0.70
CAB_DOOR_TOP = 2.167


# ---------------------------------------------------------------------------
# Reading the glTF: structure and numbers only.

def _qmul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz)


def _qrot(q, v):
    x, y, z, w = q
    vx, vy, vz = v
    tx, ty, tz = 2 * (y * vz - z * vy), 2 * (z * vx - x * vz), 2 * (x * vy - y * vx)
    return (vx + w * tx + (y * tz - z * ty), vy + w * ty + (z * tx - x * tz), vz + w * tz + (x * ty - y * tx))


def _decompose(m):
    """A column-major glTF matrix as (translation, rotation quaternion, scale). Assumes no shear."""
    columns = [m[0:3], m[4:7], m[8:11]]
    scale = [sum(c * c for c in col) ** 0.5 for col in columns]
    r = [[columns[j][i] / scale[j] for j in range(3)] for i in range(3)]  # r[row][col]
    trace = r[0][0] + r[1][1] + r[2][2]
    if trace > 0:
        k = 0.5 / (trace + 1.0) ** 0.5
        q = ((r[2][1] - r[1][2]) * k, (r[0][2] - r[2][0]) * k, (r[1][0] - r[0][1]) * k, 0.25 / k)
    elif r[0][0] > r[1][1] and r[0][0] > r[2][2]:
        k = 2.0 * (1.0 + r[0][0] - r[1][1] - r[2][2]) ** 0.5
        q = (0.25 * k, (r[0][1] + r[1][0]) / k, (r[0][2] + r[2][0]) / k, (r[2][1] - r[1][2]) / k)
    elif r[1][1] > r[2][2]:
        k = 2.0 * (1.0 + r[1][1] - r[0][0] - r[2][2]) ** 0.5
        q = ((r[0][1] + r[1][0]) / k, 0.25 * k, (r[1][2] + r[2][1]) / k, (r[0][2] - r[2][0]) / k)
    else:
        k = 2.0 * (1.0 + r[2][2] - r[0][0] - r[1][1]) ** 0.5
        q = ((r[0][2] + r[2][0]) / k, (r[1][2] + r[2][1]) / k, 0.25 * k, (r[1][0] - r[0][1]) / k)
    return (tuple(m[12:15]), q, tuple(scale))


class Gltf:
    def __init__(self, path):
        self.path = path
        self.json = json.load(open(path, encoding="utf-8"))
        buffer = self.json["buffers"][0]
        self.bin = open(os.path.join(os.path.dirname(path), buffer["uri"]), "rb").read()
        self.nodes = self.json["nodes"]
        self.parent = {c: i for i, n in enumerate(self.nodes) for c in n.get("children", [])}
        self._world = {}
        self.extra = {}

    def world(self, i):
        """(translation, rotation, scale) of node i in the scene."""
        if i not in self._world:
            n = self.nodes[i]
            if "matrix" in n:
                t, r, s = _decompose(n["matrix"])
            else:
                t, r, s = tuple(n.get("translation", (0, 0, 0))), tuple(n.get("rotation", (0, 0, 0, 1))), tuple(n.get("scale", (1, 1, 1)))
            if i in self.parent:
                pt, pr, ps = self.world(self.parent[i])
                rt = _qrot(pr, (t[0] * ps[0], t[1] * ps[1], t[2] * ps[2]))
                self._world[i] = ((pt[0] + rt[0], pt[1] + rt[1], pt[2] + rt[2]), _qmul(pr, r), (ps[0] * s[0], ps[1] * s[1], ps[2] * s[2]))
            else:
                self._world[i] = (t, r, s)
        return self._world[i]

    def to_world(self, i, p):
        t, r, s = self.world(i)
        v = _qrot(r, (p[0] * s[0], p[1] * s[1], p[2] * s[2]))
        return (v[0] + t[0], v[1] + t[1], v[2] + t[2])

    def parent_delta_to_world(self, i, d):
        """A change in node i's local translation, as a change in the scene."""
        if i not in self.parent:
            return d
        _t, r, s = self.world(self.parent[i])
        return _qrot(r, (d[0] * s[0], d[1] * s[1], d[2] * s[2]))

    def descendants_with_mesh(self, i):
        found = [i] if "mesh" in self.nodes[i] else []
        for c in self.nodes[i].get("children", []):
            found += self.descendants_with_mesh(c)
        return found

    def bounds(self, node_indices):
        points = []
        for i in node_indices:
            for primitive in self.json["meshes"][self.nodes[i]["mesh"]]["primitives"]:
                accessor = self.json["accessors"][primitive["attributes"]["POSITION"]]
                lo, hi = accessor["min"], accessor["max"]
                points += [self.to_world(i, (x, y, z)) for x in (lo[0], hi[0]) for y in (lo[1], hi[1]) for z in (lo[2], hi[2])]
        lo = [min(p[k] for p in points) for k in range(3)]
        hi = [max(p[k] for p in points) for k in range(3)]
        return lo, hi

    def _read(self, accessor_index, index, components):
        accessor = self.json["accessors"][accessor_index]
        if accessor["componentType"] != 5126:
            raise RuntimeError("Only float animation data is supported.")
        view = self.json["bufferViews"][accessor["bufferView"]]
        stride = view.get("byteStride", 4 * components)
        offset = view.get("byteOffset", 0) + accessor.get("byteOffset", 0) + index * stride
        return struct.unpack_from(f"<{components}f", self.bin, offset)

    def read_accessor(self, accessor_index):
        accessor = self.json["accessors"][accessor_index]
        components = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[accessor["type"]]
        fmt = {5126: "f", 5125: "I", 5123: "H", 5121: "B"}[accessor["componentType"]]
        view = self.json["bufferViews"][accessor["bufferView"]]
        size = struct.calcsize(fmt)
        stride = view.get("byteStride", size * components)
        base = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
        buffer = self.bin if view.get("buffer", 0) == 0 else self.extra[view["buffer"]]
        return [struct.unpack_from(f"<{components}{fmt}", buffer, base + k * stride) for k in range(accessor["count"])]

    def add_accessor(self, values, accessor_type, component_type, target):
        """Appends values to this file's extra buffer; returns the new accessor's index."""
        fmt = {5126: "f", 5125: "I"}[component_type]
        data = b"".join(struct.pack(f"<{len(v)}{fmt}", *v) for v in values)
        if not hasattr(self, "extra_data"):
            self.extra_data = bytearray()
        while len(self.extra_data) % 4:
            self.extra_data.append(0)
        view = {"buffer": len(self.json["buffers"]), "byteOffset": len(self.extra_data), "byteLength": len(data), "target": target}
        self.extra_data += data
        self.json["bufferViews"].append(view)
        accessor = {"bufferView": len(self.json["bufferViews"]) - 1, "componentType": component_type,
                    "count": len(values), "type": accessor_type}
        if accessor_type == "VEC3" and target == 34962:
            accessor["min"] = [min(v[k] for v in values) for k in range(3)]
            accessor["max"] = [max(v[k] for v in values) for k in range(3)]
        self.json["accessors"].append(accessor)
        return len(self.json["accessors"]) - 1

    def finish_extra_buffer(self):
        if getattr(self, "extra_data", None):
            self.json["buffers"].append({
                "byteLength": len(self.extra_data),
                "uri": "data:application/octet-stream;base64," + base64.b64encode(bytes(self.extra_data)).decode("ascii")})
            self.extra_data = None

    def translation_track(self, node):
        """[(time, local translation)] for node from the animation that moves it, or None.

        The free model has one animation for every door; Blender exports one per door."""
        for animation in self.json.get("animations", []):
            for channel in animation["channels"]:
                if channel["target"].get("node") == node and channel["target"]["path"] == "translation":
                    sampler = animation["samplers"][channel["sampler"]]
                    count = self.json["accessors"][sampler["input"]]["count"]
                    cubic = sampler.get("interpolation", "LINEAR") == "CUBICSPLINE"
                    return [(self._read(sampler["input"], k, 1)[0],
                             self._read(sampler["output"], 3 * k + 1 if cubic else k, 3)) for k in range(count)]
        return None


def _sample(track, time):
    if time <= track[0][0]:
        return track[0][1]
    for (t0, v0), (t1, v1) in zip(track, track[1:]):
        if t0 <= time <= t1:
            a = 0.0 if t1 == t0 else (time - t0) / (t1 - t0)
            return tuple(v0[k] + (v1[k] - v0[k]) * a for k in range(3))
    return track[-1][1]


def _lerp_vertex(a, b, t):
    return {k: tuple(a[k][i] + (b[k][i] - a[k][i]) * t for i in range(len(a[k]))) for k in a}


def _clip(polygon, f):
    """Sutherland-Hodgman: the part of a convex polygon where f(vertex) >= 0."""
    out = []
    for i, current in enumerate(polygon):
        previous = polygon[i - 1]
        fc, fp = f(current), f(previous)
        if fc >= 0:
            if fp < 0:
                out.append(_lerp_vertex(previous, current, fp / (fp - fc)))
            out.append(current)
        elif fp >= 0:
            out.append(_lerp_vertex(previous, current, fp / (fp - fc)))
    return out


def cut_cab_doors(gltf):
    """Cuts a door out of the middle of each cab's back wall.

    Each cab end's interior mesh gets the wall rebuilt around a door-sized
    gap, and the door becomes a new node of its own. Texture coordinates and
    normals are carried across the cut, so the wall looks as it did. Returns
    cab door leaves for find_door_leaves' list.
    """
    leaves = []
    for node_index, node in list(enumerate(gltf.nodes)):
        parent = gltf.parent.get(node_index)
        if "mesh" not in node or parent is None or "seg1_interior_lod0" not in gltf.nodes[parent].get("name", ""):
            continue
        mesh = gltf.json["meshes"][node["mesh"]]
        primitive = mesh["primitives"][0]
        positions = gltf.read_accessor(primitive["attributes"]["POSITION"])
        normals = gltf.read_accessor(primitive["attributes"]["NORMAL"])
        uvs = gltf.read_accessor(primitive["attributes"]["TEXCOORD_0"])
        indices = [i[0] for i in gltf.read_accessor(primitive["indices"])]
        world = [gltf.to_world(node_index, p) for p in positions]

        # The back wall: the biggest flat area facing along the tram, 20-21.5 m out.
        def facing_x(tri):
            a, b, c = (world[i] for i in tri)
            u = [b[k] - a[k] for k in range(3)]
            v = [c[k] - a[k] for k in range(3)]
            n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
            length = math.sqrt(sum(x * x for x in n))
            return (abs(n[0]) / length > 0.95, length / 2) if length > 0 else (False, 0)
        triangles = [tuple(indices[k:k + 3]) for k in range(0, len(indices), 3)]
        areas = {}
        for tri in triangles:
            facing, area = facing_x(tri)
            cx = sum(world[i][0] for i in tri) / 3
            if facing and 20.0 < abs(cx) < 21.5:
                areas[round(cx, 2)] = areas.get(round(cx, 2), 0) + area
        if not areas:
            continue
        wall_x = max(areas, key=areas.get)
        if areas[wall_x] < 3.0:
            continue
        wall = [t for t in triangles if facing_x(t)[0] and abs(sum(world[i][0] for i in t) / 3 - wall_x) < 0.02]
        floor = min(world[i][1] for t in wall for i in t)
        z0, z1 = -CAB_DOOR_WIDTH / 2, CAB_DOOR_WIDTH / 2

        regions_wall = [lambda v: z0 - v["w"][2], lambda v: v["w"][2] - z1]  # left of, right of the door
        above = [lambda v: v["w"][2] - z0, lambda v: z1 - v["w"][2], lambda v: v["w"][1] - CAB_DOOR_TOP]
        door_region = [lambda v: v["w"][2] - z0, lambda v: z1 - v["w"][2], lambda v: CAB_DOOR_TOP - v["w"][1]]

        new_positions, new_normals, new_uvs = list(positions), list(normals), list(uvs)
        body_indices, door_vertices = [], []

        def emit(polygon, target_indices, target_vertices=None):
            for k in range(1, len(polygon) - 1):
                for v in (polygon[0], polygon[k], polygon[k + 1]):
                    if target_vertices is not None:
                        target_vertices.append(v)
                    else:
                        new_positions.append(v["l"])
                        new_normals.append(v["n"])
                        new_uvs.append(v["t"])
                        target_indices.append(len(new_positions) - 1)

        wall_set = set(wall)
        for tri in triangles:
            zs = [world[i][2] for i in tri]
            if tri not in wall_set or max(zs) <= z0 or min(zs) >= z1:
                body_indices += tri
                continue
            polygon = [{"w": world[i], "l": positions[i], "n": normals[i], "t": uvs[i]} for i in tri]
            for f in regions_wall:
                emit(_clip(polygon, f), body_indices)
            piece = polygon
            for f in above:
                piece = _clip(piece, f)
            emit(piece, body_indices)
            piece = polygon
            for f in door_region:
                piece = _clip(piece, f)
            emit(piece, None, door_vertices)

        if not door_vertices:
            continue

        # The wall, with its gap.
        primitive["attributes"] = {
            "POSITION": gltf.add_accessor(new_positions, "VEC3", 5126, 34962),
            "NORMAL": gltf.add_accessor(new_normals, "VEC3", 5126, 34962),
            "TEXCOORD_0": gltf.add_accessor(new_uvs, "VEC2", 5126, 34962),
        }
        primitive["indices"] = gltf.add_accessor([(i,) for i in body_indices], "SCALAR", 5125, 34963)

        # The door, as a node of its own beside the interior, in the same space.
        door_primitive = {
            "attributes": {
                "POSITION": gltf.add_accessor([v["l"] for v in door_vertices], "VEC3", 5126, 34962),
                "NORMAL": gltf.add_accessor([v["n"] for v in door_vertices], "VEC3", 5126, 34962),
                "TEXCOORD_0": gltf.add_accessor([v["t"] for v in door_vertices], "VEC2", 5126, 34962),
            },
            "indices": gltf.add_accessor([(i,) for i in range(len(door_vertices))], "SCALAR", 5125, 34963),
            "material": primitive["material"],
        }
        gltf.json["meshes"].append({"name": "cab_door", "primitives": [door_primitive]})
        door_node = {"name": f"cab_door_{'front' if wall_x > 0 else 'rear'}", "mesh": len(gltf.json["meshes"]) - 1}
        for key in ("translation", "rotation", "scale", "matrix"):
            if key in node:
                door_node[key] = node[key]
        gltf.nodes.append(door_node)
        door_index = len(gltf.nodes) - 1
        gltf.nodes[parent].setdefault("children", []).append(door_index)
        gltf.parent[door_index] = parent

        # Hinged on one side, swinging out of the cab into the saloon.
        leaves.append({
            "kind": "cab",
            "meshes": [door_index],
            "centre": [wall_x, (floor + CAB_DOOR_TOP) / 2, 0.0],
            "hinge": (wall_x, floor, z0),
            "free_edge": (wall_x, floor, z1),
            "axis": (0.0, 1.0, 0.0),
            "toward_saloon": (-math.copysign(1.0, wall_x), 0.0, 0.0),
            "path": [(0.0, 0.0, 0.0)],
        })
        unreal.log(f"Cut a {CAB_DOOR_WIDTH:.2f} x {CAB_DOOR_TOP - floor:.2f} m door in the cab wall at {wall_x:+.2f} m")

    gltf.finish_extra_buffer()
    return leaves


def find_door_leaves(gltf):
    """Door leaves, each its panel and window, with its opening path in scene space (metres)."""
    # Door nodes: empties holding a leaf's parts (the free Flexity 2), or the leaf's
    # mesh itself with its window as a child (the G:link model).
    door_nodes = [i for i, n in enumerate(gltf.nodes) if "door" in n.get("name", "").lower()]
    # Only the outermost door nodes: a door node inside another belongs to it.
    door_nodes = [i for i in door_nodes if not any(a in door_nodes for a in _ancestors(gltf, i))]

    parts = []
    for i in door_nodes:
        meshes = gltf.descendants_with_mesh(i)
        if not meshes:
            continue
        lo, hi = gltf.bounds(meshes)
        parts.append({"node": i, "meshes": meshes, "centre": [(lo[k] + hi[k]) / 2 for k in range(3)]})

    # Panel and window of one leaf sit together; group them.
    leaves = []
    for part in parts:
        for leaf in leaves:
            if all(abs(leaf["centre"][k] - part["centre"][k]) < 0.15 for k in range(3)):
                leaf["parts"].append(part)
                break
        else:
            leaves.append({"centre": part["centre"], "parts": [part]})
    for leaf in leaves:
        leaf["meshes"] = [m for p in leaf["parts"] for m in p["meshes"]]
        lo, hi = gltf.bounds(leaf["meshes"])
        leaf["centre"] = [(lo[k] + hi[k]) / 2 for k in range(3)]

    if not leaves:
        unreal.log_warning("No door nodes found in the model; importing it with its doors shut.")
        return []

    # The side axis is the horizontal one along which every leaf sits about the
    # same distance out; the length axis is the other. glTF is Y up.
    side_axis = min((0, 2), key=lambda k: max(abs(l["centre"][k]) for l in leaves) - min(abs(l["centre"][k]) for l in leaves))
    length_axis = 2 if side_axis == 0 else 0

    # Opening paths from the animation, for the leaves that have one.
    for leaf in leaves:
        leaf["path"] = None
        for part in leaf["parts"]:
            track = gltf.translation_track(part["node"])
            if not track:
                continue
            start = track[0][1]
            deltas = [(t, gltf.parent_delta_to_world(part["node"], tuple(v[k] - start[k] for k in range(3)))) for t, v in track]
            furthest = max(abs(d[length_axis]) for _t, d in deltas)
            if furthest < 1e-4:
                continue
            open_time = next(t for t, d in deltas if abs(d[length_axis]) >= 0.999 * furthest)
            times = [open_time * s / (PATH_SAMPLES - 1) for s in range(PATH_SAMPLES)]
            leaf["path"] = [gltf.parent_delta_to_world(part["node"], tuple(_sample(track, t)[k] - start[k] for k in range(3))) for t in times]
            leaf["open_seconds"] = open_time
            break

    # The rest mirror the leaf opposite them: same slide, push out the other way.
    # A tram is symmetric side to side and end to end: a leaf with no animation copies the
    # leaf that is its mirror image across the side, across the middle, or both, mirroring
    # the path to match. Repeated, since a copied leaf can be another's mirror image.
    changed = True
    while changed:
        changed = False
        for leaf in leaves:
            if leaf["path"] is not None:
                continue
            for flip_along, flip_side in ((False, True), (True, False), (True, True)):
                along = -leaf["centre"][length_axis] if flip_along else leaf["centre"][length_axis]
                side = -leaf["centre"][side_axis] if flip_side else leaf["centre"][side_axis]
                twins = [o for o in leaves if o["path"] is not None
                         and abs(o["centre"][length_axis] - along) < 0.1
                         and abs(o["centre"][side_axis] - side) < 0.1]
                if twins:
                    flips = {length_axis: flip_along, side_axis: flip_side}
                    leaf["path"] = [tuple(-d[k] if flips.get(k) else d[k] for k in range(3)) for d in twins[0]["path"]]
                    changed = True
                    break
            else:
                # Or its partner in the same doorway, beside it on the same side: the two
                # halves slide apart, so the same path with its slide reversed.
                partners = [o for o in leaves if o["path"] is not None
                            and abs(o["centre"][side_axis] - leaf["centre"][side_axis]) < 0.1
                            and 0.5 < abs(o["centre"][length_axis] - leaf["centre"][length_axis]) < 1.1]
                if partners:
                    leaf["path"] = [tuple(-d[k] if k == length_axis else d[k] for k in range(3)) for d in partners[0]["path"]]
                    changed = True
    for leaf in leaves:
        if leaf["path"] is None:
            unreal.log_warning(f"Door leaf at {leaf['centre']} has no animation and no mirror image to copy; it will not open.")
            leaf["path"] = [(0.0, 0.0, 0.0)]

    for leaf in leaves:
        leaf["kind"] = "passenger"
    leaves.sort(key=lambda l: (l["centre"][length_axis], l["centre"][side_axis]))
    return leaves


def _ancestors(gltf, i):
    while i in gltf.parent:
        i = gltf.parent[i]
        yield i


def write_variant(gltf, keep_meshes, name):
    """A copy of the glTF showing only the meshes of keep_meshes, without animation, in SPLIT_DIR."""
    data = copy.deepcopy(gltf.json)
    for i, node in enumerate(data["nodes"]):
        if "mesh" in node and i not in keep_meshes:
            del node["mesh"]
    data.pop("animations", None)
    # Files the glTF names are beside it, which need not be SPLIT_DIR's parent.
    prefix = os.path.relpath(os.path.dirname(os.path.abspath(gltf.path)), SPLIT_DIR).replace("\\", "/") + "/"
    for item in data.get("buffers", []) + data.get("images", []):
        if "uri" in item and not item["uri"].startswith("data:"):
            item["uri"] = prefix + item["uri"]
    os.makedirs(SPLIT_DIR, exist_ok=True)
    path = os.path.join(SPLIT_DIR, name)
    json.dump(data, open(path, "w", encoding="utf-8"))
    return path


# ---------------------------------------------------------------------------
# Importing into Unreal.

def find_source():
    found = {}
    for root, dirs, files in os.walk(SOURCE_DIR):
        dirs[:] = [d for d in dirs if os.path.join(root, d) != SPLIT_DIR]
        for name in files:
            ext = os.path.splitext(name)[1].lower()
            if ext in EXTENSIONS:
                found.setdefault(ext, []).append(os.path.join(root, name))
    for ext in EXTENSIONS:
        if found.get(ext):
            if len(found[ext]) > 1:
                unreal.log_warning(f"Several {ext} files found, using the first: {found[ext]}")
            return found[ext][0]
    return None


def _set(obj, name, value):
    try:
        obj.set_editor_property(name, value)
    except Exception as error:  # Property names move between engine versions.
        unreal.log_warning(f"Could not set {name} on {obj.get_name()}: {error}")


def make_pipeline(combine, with_materials):
    pipeline = unreal.InterchangeGenericAssetsPipeline()

    meshes = pipeline.get_editor_property("common_meshes_properties")
    _set(meshes, "force_all_mesh_as_type", unreal.InterchangeForceMeshType.IFMT_STATIC_MESH)
    _set(meshes, "bake_meshes", True)

    mesh_pipeline = pipeline.get_editor_property("mesh_pipeline")
    _set(mesh_pipeline, "import_static_meshes", True)
    _set(mesh_pipeline, "import_skeletal_meshes", False)
    _set(mesh_pipeline, "combine_static_meshes_behavior",
         unreal.InterchangeCombineStaticMeshesBehavior.VISIBLE_ONLY if combine else unreal.InterchangeCombineStaticMeshesBehavior.DO_NOT_COMBINE)

    _set(pipeline.get_editor_property("animation_pipeline"), "import_animations", False)

    if not with_materials:
        material_pipeline = pipeline.get_editor_property("material_pipeline")
        _set(material_pipeline, "import_materials", False)
        _set(material_pipeline.get_editor_property("texture_pipeline"), "import_textures", False)
    return pipeline


def import_meshes(path, destination, combine, with_materials=True):
    """Imports path into destination; returns the static meshes it made."""
    pipeline = make_pipeline(combine, with_materials)
    params = unreal.ImportAssetParameters()
    params.set_editor_property("is_automated", True)
    params.set_editor_property("replace_existing", True)
    params.get_editor_property("override_pipelines").append(unreal.SoftObjectPath(pipeline.get_path_name()))

    manager = unreal.InterchangeManager.get_interchange_manager_scripted()
    manager.import_asset(destination, unreal.InterchangeManager.create_source_data(path), params)
    manager.wait_until_all_tasks_done(True)

    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    meshes = [unreal.EditorAssetLibrary.load_asset(str(a.package_name)) for a in registry.get_assets_by_path(destination, recursive=False)
              if a.asset_class_path.asset_name == "StaticMesh"]
    if not meshes:
        raise RuntimeError(f"Importing {path} made no static mesh. Interchange only imports once per scripted "
                           "session: run this through import_flexity2.ps1, not directly.")
    return meshes


def _size(mesh):
    box = mesh.get_bounding_box()
    return box.max.distance(box.min)


def remove_excluded_geometry(mesh):
    """Deletes the polygons of any excluded material slot. Polygon groups follow slot order."""
    description = mesh.get_static_mesh_description(0)
    slots = [str(material.material_slot_name) for material in mesh.static_materials]
    removed = 0
    for index, slot in enumerate(slots):
        if slot not in EXCLUDED_SLOTS:
            continue
        group = unreal.PolygonGroupID(index)
        if not description.is_polygon_group_valid(group):
            continue
        for polygon in list(description.get_polygon_group_polygons(group)):
            description.delete_polygon(polygon)
            removed += 1
        unreal.log(f"Removed {slot} geometry from the mesh")
    if removed:
        mesh.build_from_static_mesh_descriptions([description])


def _sampler_for(texture):
    if texture.get_editor_property("compression_settings") == unreal.TextureCompressionSettings.TC_NORMALMAP:
        return unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL
    return unreal.MaterialSamplerType.SAMPLERTYPE_COLOR if texture.get_editor_property("srgb") else unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR


def build_opaque_material(name, two_sided):
    """A plain opaque PBR material from the glTF textures named after material `name`."""
    library = unreal.MaterialEditingLibrary
    material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        f"{name}_Opaque", DESTINATION, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("two_sided", two_sided)

    def sample(suffix, y):
        texture = unreal.EditorAssetLibrary.load_asset(f"{DESTINATION}/{name}_{suffix}")
        if texture is None:
            return None
        node = library.create_material_expression(material, unreal.MaterialExpressionTextureSample, -400, y)
        node.set_editor_property("texture", texture)
        node.set_editor_property("sampler_type", _sampler_for(texture))
        return node

    base = sample("baseColor", 0)
    if base:
        library.connect_material_property(base, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
    packed = sample("metallicRoughness", 250)
    if packed:  # glTF packs roughness in green and metallic in blue.
        library.connect_material_property(packed, "G", unreal.MaterialProperty.MP_ROUGHNESS)
        library.connect_material_property(packed, "B", unreal.MaterialProperty.MP_METALLIC)
    normal = sample("normal", 500)
    if normal:
        library.connect_material_property(normal, "RGB", unreal.MaterialProperty.MP_NORMAL)

    library.recompile_material(material)
    return material


def fix_materials(body):
    """Replaces the imported materials that do not compile.

    The interior's glass partitions come through as glTF transmission, which
    the importer turns into a thin-translucent material that reads scene
    depth. That cannot be made opaque, and as translucent the whole interior
    would cast no shadows and sort badly. It is replaced with a plain opaque
    material from the same textures; those few partitions lose their
    see-through.

    The exterior keeps the translucency the importer gives it for the windows.
    Its downside is that those parts cast no shadows.
    """
    for index, slot in enumerate(body.static_materials):
        material = slot.get_editor_property("material_interface")
        if not isinstance(material, unreal.Material):
            continue
        if material.get_editor_property("shading_model") != unreal.MaterialShadingModel.MSM_THIN_TRANSLUCENT:
            continue
        replacement = build_opaque_material(str(slot.material_slot_name), material.get_editor_property("two_sided"))
        body.set_material(index, replacement)
        unreal.log(f"{slot.material_slot_name}: replaced with opaque {replacement.get_name()}")


def _texture_samples(material, expression, seen=None):
    """Texture samples feeding an expression, following its inputs back."""
    seen = seen if seen is not None else set()
    if expression is None or expression.get_name() in seen:
        return []
    seen.add(expression.get_name())
    found = [expression] if isinstance(expression, unreal.MaterialExpressionTextureBase) else []
    for upstream in unreal.MaterialEditingLibrary.get_inputs_for_material_expression(material, expression):
        found += _texture_samples(material, upstream, seen)
    return found


def see_through_windows(body):
    """Opens the windows of a model whose colour textures carry the glass in their alpha.

    The G:link model's windows are painted in the same texture as the body, with
    the glass in the alpha channel. Interchange imports those materials opaque, so
    the windows came out solid (and the driver could not see out). Each such
    material becomes masked by that alpha, a clean cut: where the texture is
    glass the body is open, and the panes (glink_glass, see glass_material) fill
    it with real glass. The body stays opaque, casts shadows and keeps its shading.
    """
    library = unreal.MaterialEditingLibrary
    for slot in body.static_materials:
        material = slot.get_editor_property("material_interface")
        if not isinstance(material, unreal.Material):
            continue
        base = library.get_material_property_input_node(material, unreal.MaterialProperty.MP_BASE_COLOR)
        samples = [t for t in _texture_samples(material, base)
                   if t.get_editor_property("texture") and "opacity" in t.get_editor_property("texture").get_name().lower()]
        if not samples:
            continue
        library.connect_material_property(samples[0], "A", unreal.MaterialProperty.MP_OPACITY_MASK)
        material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
        material.set_editor_property("opacity_mask_clip_value", 0.5)
        library.recompile_material(material)
        unreal.EditorAssetLibrary.save_loaded_asset(material)
        unreal.log(f"{slot.material_slot_name}: windows see-through (masked from {samples[0].get_editor_property('texture').get_name()} alpha)")


GLASS = "/Game/OzTrains/RollingStock/Materials/M_OzTramGlass"
GLASS_SLOT = "glink_glass"


def glass_material():
    """Tram window glass: translucent, faintly tinted, smooth and reflective, seen from both sides."""
    if unreal.EditorAssetLibrary.does_asset_exist(GLASS):
        return unreal.load_asset(GLASS)
    library = unreal.MaterialEditingLibrary
    folder, name = GLASS.rsplit("/", 1)
    material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property("two_sided", True)
    _set(material, "translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE)

    def constant(value, x, y):
        node = library.create_material_expression(material, unreal.MaterialExpressionConstant, x, y)
        node.set_editor_property("r", value)
        return node

    tint = library.create_material_expression(material, unreal.MaterialExpressionConstant3Vector, -400, -100)
    tint.set_editor_property("constant", unreal.LinearColor(0.025, 0.035, 0.035, 1.0))
    library.connect_material_property(tint, "", unreal.MaterialProperty.MP_BASE_COLOR)
    library.connect_material_property(constant(0.0, -400, 50), "", unreal.MaterialProperty.MP_METALLIC)
    library.connect_material_property(constant(0.7, -400, 150), "", unreal.MaterialProperty.MP_SPECULAR)
    library.connect_material_property(constant(0.04, -400, 250), "", unreal.MaterialProperty.MP_ROUGHNESS)
    library.connect_material_property(constant(0.18, -400, 350), "", unreal.MaterialProperty.MP_OPACITY)
    library.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    return material


def glaze(mesh):
    """Puts the glass material on every pane slot."""
    for index, slot in enumerate(mesh.static_materials):
        if str(slot.material_slot_name) == GLASS_SLOT:
            mesh.set_material(index, glass_material())


def use_body_materials(mesh):
    """Door meshes are imported without materials; give them the body's, by slot name."""
    # The body's own material for each slot, by name: what it ended up with after fixing.
    body = unreal.EditorAssetLibrary.load_asset(f"{DESTINATION}/{MESH_NAME}")
    by_slot = {str(s.material_slot_name): s.material_interface for s in body.static_materials} if body else {}
    for index, slot in enumerate(mesh.static_materials):
        if str(slot.material_slot_name) == GLASS_SLOT:
            mesh.set_material(index, glass_material())
            continue
        if isinstance(by_slot.get(str(slot.material_slot_name)), unreal.MaterialInterface):
            mesh.set_material(index, by_slot[str(slot.material_slot_name)])
            continue
        material = (unreal.EditorAssetLibrary.load_asset(f"{DESTINATION}/{slot.material_slot_name}_Opaque")
                    or unreal.EditorAssetLibrary.load_asset(f"{DESTINATION}/{slot.material_slot_name}"))
        if isinstance(material, unreal.MaterialInterface):
            mesh.set_material(index, material)
        else:
            unreal.log_warning(f"{mesh.get_name()}: no body material named {slot.material_slot_name}")


def walkable(mesh):
    """Players walk in and around the tram: collide with the real polygons, not a hull.

    And no Nanite: a tram is a few tens of thousands of vertices, and cooked for a
    packaged game the Nanite build came out with NaN in its bounds, which got the
    whole tram culled (invisible) there.

    Double-sided, too: a face wound backwards in the model would otherwise be a hole
    to walk through (the exporter turns such faces round; this is the safety net)."""
    body_setup = mesh.get_editor_property("body_setup")
    body_setup.set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
    body_setup.set_editor_property("double_sided_geometry", True)
    nanite = mesh.get_editor_property("nanite_settings")
    nanite.enabled = False
    mesh.set_editor_property("nanite_settings", nanite)
    mesh.modify()


def match_parts(gltf_centres, unreal_centres):
    """Matches glTF parts (scene metres) to imported meshes (Unreal cm) by position.

    Tries every signed axis permutation, pairs each part with the nearest mesh,
    and keeps the permutation that fits best. Returns (mesh index per part,
    function taking a glTF vector to Unreal).
    """
    best = None
    for order in itertools.permutations(range(3)):
        for signs in itertools.product((1, -1), repeat=3):
            convert = lambda v, o=order, sg=signs: [100.0 * sg[k] * v[o[k]] for k in range(3)]
            matches, worst = [], 0.0
            for centre in gltf_centres:
                c = convert(centre)
                distances = [sum((c[k] - u[k]) ** 2 for k in range(3)) ** 0.5 for u in unreal_centres]
                nearest = min(range(len(distances)), key=distances.__getitem__)
                matches.append(nearest)
                worst = max(worst, distances[nearest])
            if best is None or worst < best[0]:
                best = (worst, matches, order, signs)
    worst, matches, order, signs = best
    if worst > 5.0 or len(set(matches)) != len(matches):
        raise RuntimeError(f"Could not match door parts to the imported meshes (worst {worst:.1f} cm).")
    return matches, (lambda v: unreal.Vector(*(100.0 * signs[k] * v[order[k]] for k in range(3))))


def centre_of(mesh):
    box = mesh.get_bounding_box()
    return [(box.min.x + box.max.x) / 2, (box.min.y + box.max.y) / 2, (box.min.z + box.max.z) / 2]


def import_body(source, gltf, leaves):
    if unreal.EditorAssetLibrary.does_directory_exist(DESTINATION):
        unreal.EditorAssetLibrary.delete_directory(DESTINATION)

    body_source = source
    if gltf is not None:
        door_meshes = {m for leaf in leaves for m in leaf["meshes"]}
        all_meshes = {i for i, n in enumerate(gltf.nodes) if "mesh" in n}
        body_source = write_variant(gltf, all_meshes - door_meshes, "body.gltf")
        write_variant(gltf, door_meshes, "doors.gltf")

    if gltf is not None and section_nodes(gltf):
        write_variant(gltf, set(section_nodes(gltf)), "sections.gltf")

    meshes = import_meshes(body_source, DESTINATION, combine=True)
    meshes.sort(key=_size, reverse=True)
    if len(meshes) > 1:
        unreal.log_warning(f"{len(meshes)} meshes imported; using the largest as the body.")
    body_path = f"{DESTINATION}/{MESH_NAME}"
    if not unreal.EditorAssetLibrary.rename_asset(meshes[0].get_path_name().split(".")[0], body_path):
        raise RuntimeError(f"Could not rename {meshes[0].get_path_name()} to {body_path}")
    body = unreal.EditorAssetLibrary.load_asset(body_path)

    remove_excluded_geometry(body)
    fix_materials(body)
    see_through_windows(body)
    glaze(body)
    walkable(body)

    # The model asset, body only; the doors stage adds the doors.
    model = unreal.AssetToolsHelpers.get_asset_tools().create_asset(MODEL_NAME, DESTINATION, unreal.OzRailVehicleModel, unreal.DataAssetFactory())
    model.set_editor_property("body", body)
    # The G:link's detailed cab controls, modelled in this model's frame (import_cab_controls.py).
    controls = [f"/Game/OzTrains/RollingStock/GLinkCab/SM_GLinkCabControls{end}" for end in ("Front", "Rear")]
    if TRAM == "GLinkTram" and all(unreal.EditorAssetLibrary.does_asset_exist(c) for c in controls):
        model.set_editor_property("fittings", [unreal.load_asset(c) for c in controls])
    unreal.EditorAssetLibrary.save_directory(DESTINATION)

    size = body.get_bounding_box().max - body.get_bounding_box().min
    unreal.log(f"Imported {body_path}: {size.x / 100:.1f} x {size.y / 100:.1f} x {size.z / 100:.1f} m")
    if min(size.x, size.y) > 400.0:
        unreal.log_warning("The body is over 4 m wide: something besides the tram is in it, "
                           "and the tram will not sit centred on the track.")


def section_nodes(gltf):
    """Nodes holding each section's mesh (export_glink_tram.py names them section_0 to section_6)."""
    return [i for i, n in enumerate(gltf.nodes) if "mesh" in n and n.get("name", "").startswith("section_")]


def import_sections(gltf):
    """Imports the body again one mesh per section, with each section's bogie, for a tram that bends."""
    nodes = section_nodes(gltf)
    if not nodes:
        unreal.log("No sections in the model: it stays one rigid body.")
        return
    destination = f"{DESTINATION}/Sections"
    if unreal.EditorAssetLibrary.does_directory_exist(destination):
        unreal.EditorAssetLibrary.delete_directory(destination)
    meshes = import_meshes(os.path.join(SPLIT_DIR, "sections.gltf"), destination, combine=False, with_materials=False)
    gltf_centres = []
    for node in nodes:
        lo, hi = gltf.bounds([node])
        gltf_centres.append([(lo[k] + hi[k]) / 2 for k in range(3)])
    matches, to_unreal = match_parts(gltf_centres, [centre_of(m) for m in meshes])

    bogies = {}
    for i, n in enumerate(gltf.nodes):
        name = n.get("name", "")
        if name.startswith("bogie_section_"):
            bogies[int(name.rsplit("_", 1)[1])] = gltf.world(i)[0]

    sections = []
    for node, mesh_index in zip(nodes, matches):
        mesh = meshes[mesh_index]
        use_body_materials(mesh)
        walkable(mesh)
        index = int(gltf.nodes[node]["name"].rsplit("_", 1)[1])
        entry = unreal.OzRailSectionModel()
        entry.set_editor_property("mesh", mesh)
        if index in bogies:
            entry.set_editor_property("has_bogie", True)
            entry.set_editor_property("bogie", to_unreal(bogies[index]))
        sections.append(entry)
    model = unreal.EditorAssetLibrary.load_asset(f"{DESTINATION}/{MODEL_NAME}")
    if model is None:
        raise RuntimeError("Run the body stage first.")
    model.set_editor_property("sections", sections)
    unreal.EditorAssetLibrary.save_directory(DESTINATION)
    unreal.log(f"Imported {len(sections)} sections, {len(bogies)} on bogies")


def import_doors(gltf, leaves):
    if unreal.EditorAssetLibrary.does_directory_exist(DOOR_DESTINATION):
        unreal.EditorAssetLibrary.delete_directory(DOOR_DESTINATION)

    meshes = import_meshes(os.path.join(SPLIT_DIR, "doors.gltf"), DOOR_DESTINATION, combine=False, with_materials=False)

    # Each door part (a panel or a window) moves with its leaf.
    parts = [(m, leaf) for leaf in leaves for m in leaf["meshes"]]
    gltf_centres = []
    for node, _leaf in parts:
        lo, hi = gltf.bounds([node])
        gltf_centres.append([(lo[k] + hi[k]) / 2 for k in range(3)])
    matches, to_unreal = match_parts(gltf_centres, [centre_of(m) for m in meshes])

    entries = []
    for (node, leaf), mesh_index in zip(parts, matches):
        mesh = meshes[mesh_index]
        use_body_materials(mesh)
        walkable(mesh)
        entry = unreal.OzRailDoorLeafModel()
        entry.set_editor_property("mesh", mesh)
        entry.set_editor_property("open_path", [to_unreal(d) for d in leaf["path"]])
        if leaf["kind"] == "cab":
            entry.set_editor_property("kind", unreal.OzRailDoorKind.CAB)
            pivot = to_unreal(leaf["hinge"])
            axis = to_unreal(leaf["axis"])
            axis = unreal.Vector(axis.x / 100.0, axis.y / 100.0, axis.z / 100.0)
            free = to_unreal(leaf["free_edge"])
            saloon = to_unreal(leaf["toward_saloon"])
            # A quarter turn about the hinge moves the free edge by axis x (edge - pivot);
            # pick the direction that takes it into the saloon. Axis mapping may mirror,
            # so this is decided in Unreal's space.
            v = (free.x - pivot.x, free.y - pivot.y, free.z - pivot.z)
            a = (axis.x, axis.y, axis.z)
            turned = (a[1] * v[2] - a[2] * v[1], a[2] * v[0] - a[0] * v[2], a[0] * v[1] - a[1] * v[0])
            sign = 1.0 if turned[0] * saloon.x + turned[1] * saloon.y + turned[2] * saloon.z > 0 else -1.0
            entry.set_editor_property("hinge_pivot", pivot)
            entry.set_editor_property("hinge_axis", axis)
            entry.set_editor_property("open_angle_degrees", 90.0 * sign)
        entries.append(entry)

    model = unreal.EditorAssetLibrary.load_asset(f"{DESTINATION}/{MODEL_NAME}")
    if model is None:
        raise RuntimeError("Run the body stage first.")
    model.set_editor_property("door_leaves", entries)
    unreal.EditorAssetLibrary.save_directory(DESTINATION)

    last = entries[0].get_editor_property("open_path")[-1]
    unreal.log(f"Imported {len(entries)} door parts for {len(leaves)} leaves; part 1 opens to ({last.x:.1f}, {last.y:.1f}, {last.z:.1f}) cm")


def main():
    source = find_source()
    if source is None:
        raise RuntimeError(
            f"No {'/'.join(EXTENSIONS)} file under {SOURCE_DIR}. "
            "Download the model (see SourceArt/README.md) and extract it there.")

    stage = os.environ.get("OZ_IMPORT_STAGE", "body")
    unreal.log(f"Importing {source}, stage {stage}")

    gltf, leaves = None, []
    if source.lower().endswith(".gltf"):
        gltf = Gltf(source)
        leaves = find_door_leaves(gltf) + (cut_cab_doors(gltf) if TRAM == "Flexity2" else [])
        unreal.log(f"Found {len(leaves)} door leaves; opening takes {max((l.get('open_seconds', 0) for l in leaves), default=0):.2f} s in the model")
    else:
        unreal.log_warning("Not a .gltf: importing the body only, doors shut.")

    if stage == "body":
        import_body(source, gltf, leaves)
    elif stage == "doors":
        if leaves:
            import_doors(gltf, leaves)
    elif stage == "sections":
        if gltf is not None:
            import_sections(gltf)
    else:
        raise RuntimeError(f"Unknown OZ_IMPORT_STAGE {stage}")


main()
