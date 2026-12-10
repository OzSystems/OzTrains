"""Exports the G:link tram model (CGTrader, bought separately) to glTF for import_flexity2.ps1.

    blender --background --disable-autoexec SourceArt/ThirdParty/GLinkTram/glink_tram.blend
            --python Tools/scripts/blender/export_glink_tram.py

Writes SourceArt/ThirdParty/GLinkTram/gltf/glink_tram.gltf, ready for the
importer:

- each of the seven sections as one object, section_0 (the -X end) to
  section_6, so the tram can bend between them; the doors stay as they are,
  with the animations the importer reads their paths from;
- an empty, bogie_section_<n>, at the centre of the bogie under each section
  that has one (the ends and the two short modules);
- every window pane on its own material, glink_glass, so the importer can give
  the glass a glass material;
- every part with its modifiers applied: the model builds much of itself with
  Mirror modifiers (half the seats, the panels between the sections), which a
  plain export leaves out;
- every face turned the way it is seen. Blender draws both sides of a face,
  so the model looks whole there, but many of its faces are wound backwards
  (half of some seat blocks, the floor plates by the gangways, a cab door),
  and Unreal draws, and collides with, the front of a face only. So rays are
  cast from the aisle and from around the outside, and each connected piece
  of the model seen mostly from behind is turned round (made consistent
  first, where it is wound both ways).

Parts are sorted into sections by which section marker (the model's glink_seg
empties) they are nearest. The model's licence allows modifying it; it is
handled by its numbers here, never looked at.
"""

import math
import os

import bmesh
import bpy
from mathutils import Matrix, Vector

OUT = os.path.join(os.path.dirname(bpy.data.filepath), "gltf", "glink_tram.gltf")

centres = sorted(o.matrix_world.translation.x for o in bpy.data.objects if o.type == "EMPTY" and o.name.startswith("glink_seg"))
if len(centres) != 7:
    raise RuntimeError(f"Expected the model's seven glink_seg section markers, found {len(centres)}")


def nearest_section(x):
    return min(range(len(centres)), key=lambda i: abs(centres[i] - x))


def world_centre_x(obj):
    xs = [(obj.matrix_world @ v.co).x for v in obj.data.vertices] or [obj.matrix_world.translation.x]
    return 0.5 * (min(xs) + max(xs))


def is_door(obj):
    while obj is not None:
        if "door" in obj.name.lower():
            return True
        obj = obj.parent
    return False


def frange(start, stop, step):
    count = int(round((stop - start) / step))
    return [start + i * step for i in range(count + 1)]


def viewpoints():
    """Where faces are seen from: down the aisle, standing and seated, and all round the outside."""
    inside = [(Vector((x, y, z)), 6.0) for x in frange(-20.5, 20.5, 0.25) for y in (-0.6, 0.0, 0.6) for z in (1.2, 1.95)]
    outside = [(Vector((x, y, z)), 12.0) for x in frange(-24.0, 24.0, 0.5) for y in (-4.5, 4.5) for z in (0.8, 2.5, 5.0)]
    outside += [(Vector((x, y, z)), 12.0) for x in (-27.0, 27.0) for y in (-2.0, 0.0, 2.0) for z in (1.0, 2.5, 4.0)]
    outside += [(Vector((x, 0.0, 8.0)), 12.0) for x in frange(-24.0, 24.0, 0.5)]
    return inside + outside


def directions():
    out = []
    for elevation in (-50, -20, 0, 20, 50):
        for azimuth in range(0, 360, 15):
            a, e = math.radians(azimuth), math.radians(elevation)
            out.append(Vector((math.cos(a) * math.cos(e), math.sin(a) * math.cos(e), math.sin(e))))
    return out + [Vector((0.0, 0.0, -1.0)), Vector((0.0, 0.0, 1.0))]


def face_the_viewer(objects):
    """Turns round each connected piece of these meshes that is seen mostly from behind.

    Each object's mesh must be its evaluated mesh (no modifiers), so a ray's face index is
    the mesh's. A face is seen from the front when its normal (as drawn: an object with a
    negative scale is drawn turned inside out, so its normals are taken as transformed)
    faces the ray. Per piece, of: as it is, turned round, made consistent, and made
    consistent and turned round, the one seen from behind least is kept, if it is clearly
    better than as it is. Then any single face still clearly seen from behind (a floor
    plate joined to a gangway wall that faces the right way, say) is turned on its own."""
    bpy.context.view_layer.update()
    depsgraph = bpy.context.evaluated_depsgraph_get()
    scene = bpy.context.scene
    wanted = {obj.name: obj for obj in objects}
    seen = {name: ([0] * len(obj.data.polygons), [0] * len(obj.data.polygons)) for name, obj in wanted.items()}
    rays = directions()
    for origin, reach in viewpoints():
        for direction in rays:
            hit, _, _, index, obj, matrix = scene.ray_cast(depsgraph, origin, direction, distance=reach)
            if not hit or obj.name not in wanted:
                continue
            normal = matrix.to_3x3() @ obj.data.polygons[index].normal
            seen[obj.name][0 if normal.dot(direction) < 0.0 else 1][index] += 1

    before = after = changed_faces = 0
    for name, obj in wanted.items():
        front, back = seen[name]
        if not any(back):
            continue
        mesh = obj.data
        bm = bmesh.new()
        bm.from_mesh(mesh)
        bm.faces.ensure_lookup_table()
        unvisited = set(range(len(bm.faces)))
        reversed_now = [False] * len(bm.faces)
        changed = False
        while unvisited:
            start = unvisited.pop()
            piece, stack = [start], [start]
            while stack:
                for edge in bm.faces[stack.pop()].edges:
                    for neighbour in edge.link_faces:
                        if neighbour.index in unvisited:
                            unvisited.remove(neighbour.index)
                            piece.append(neighbour.index)
                            stack.append(neighbour.index)
            f_sum = sum(front[i] for i in piece)
            b_sum = sum(back[i] for i in piece)
            before += b_sum
            if b_sum == 0:
                continue
            faces = [bm.faces[i] for i in piece]
            normals = [f.normal.copy() for f in faces]
            bmesh.ops.recalc_face_normals(bm, faces=faces)
            flipped = [f.normal.dot(n) < 0.0 for f, n in zip(faces, normals)]
            b_recalc = sum(front[i] if fl else back[i] for i, fl in zip(piece, flipped))
            options = {"as is": b_sum, "turned": f_sum, "consistent": b_recalc, "consistent, turned": f_sum + b_sum - b_recalc}
            best = min(options, key=options.get)
            if b_sum - options[best] < max(3, 0.25 * (f_sum + b_sum)):
                best = "as is"
            # The faces are now as recalc_face_normals left them; reverse what the choice needs.
            reverse = {"as is": [f for f, fl in zip(faces, flipped) if fl],
                       "turned": [f for f, fl in zip(faces, flipped) if not fl],
                       "consistent": [],
                       "consistent, turned": faces}[best]
            if reverse:
                bmesh.ops.reverse_faces(bm, faces=reverse)
            for i, fl in zip(piece, flipped):
                reversed_now[i] = {"as is": False, "turned": True, "consistent": fl, "consistent, turned": not fl}[best]
            if best != "as is":
                changed = True
        # Face by face: any face still seen from behind three times as often as from the front.
        singles = []
        for i, rev in enumerate(reversed_now):
            ahead, behind = (back[i], front[i]) if rev else (front[i], back[i])
            if behind >= 4 and behind >= 3 * ahead:
                singles.append(bm.faces[i])
                reversed_now[i] = not rev
        if singles:
            bmesh.ops.reverse_faces(bm, faces=singles)
            changed = True
        after += sum(front[i] if rev else back[i] for i, rev in enumerate(reversed_now))
        changed_faces += sum(reversed_now)
        if changed:
            bm.to_mesh(mesh)
            if mesh.has_custom_normals and "custom_normal" in mesh.attributes:
                mesh.attributes.remove(mesh.attributes["custom_normal"])  # they would point the old way
            mesh.update()
        bm.free()
    print(f"GLINK_EXPORT faces seen from behind: {before} of the rays' hits before, {after} after; {changed_faces} faces turned round")


# Glass: every window pane (door windows too) on one material of its own.
glass = bpy.data.materials.new("glink_glass")
for obj in bpy.data.objects:
    if obj.type == "MESH" and "window" in obj.name.lower():
        obj.data = obj.data.copy()
        obj.data.materials.clear()
        obj.data.materials.append(glass)

# Bogie markers, before the bogies are merged into their sections.
for obj in list(bpy.data.objects):
    if obj.type == "MESH" and obj.name.startswith("bogie"):
        x = obj.matrix_world.translation
        marker = bpy.data.objects.new(f"bogie_section_{nearest_section(x.x)}", None)
        marker.location = x.copy()
        bpy.context.scene.collection.objects.link(marker)

# Doors: their modifiers applied in their own space (they keep their animations), so the
# faces can be turned the way they are seen.
bpy.context.view_layer.update()
depsgraph = bpy.context.evaluated_depsgraph_get()
doors = [obj for obj in bpy.data.objects if obj.type == "MESH" and is_door(obj)]
for obj in doors:
    obj.data = bpy.data.meshes.new_from_object(obj.evaluated_get(depsgraph), preserve_all_data_layers=True, depsgraph=depsgraph)
    obj.modifiers.clear()

# Sections: each non-door part, with its modifiers applied (much of the model is built with
# Mirror modifiers: half the seats, the panels between the sections, the lights), baked
# into world space, and joined with the rest of its section.
bpy.context.view_layer.update()
depsgraph = bpy.context.evaluated_depsgraph_get()
groups = {i: [] for i in range(len(centres))}
for obj in list(bpy.data.objects):
    if obj.type != "MESH" or is_door(obj):
        continue
    world = obj.matrix_world.copy()
    obj.data = bpy.data.meshes.new_from_object(obj.evaluated_get(depsgraph), preserve_all_data_layers=True, depsgraph=depsgraph)
    obj.modifiers.clear()
    obj.data.transform(world)
    if world.determinant() < 0.0:
        obj.data.flip_normals()  # mirrored halves: keep the faces facing out
    obj.parent = None
    obj.matrix_world = Matrix.Identity(4)
    groups[nearest_section(world_centre_x(obj))].append(obj)

face_the_viewer(doors + [obj for parts in groups.values() for obj in parts])

for index, parts in groups.items():
    if not parts:
        continue
    target = parts[0]
    with bpy.context.temp_override(active_object=target, selected_editable_objects=parts, selected_objects=parts):
        bpy.ops.object.join()
    target.name = f"section_{index}"
    target.data.name = f"section_{index}"
print("GLINK_EXPORT sections:", ", ".join(f"{i}: {len(p)} parts" for i, p in groups.items()))

os.makedirs(os.path.dirname(OUT), exist_ok=True)
bpy.ops.export_scene.gltf(filepath=OUT, export_format="GLTF_SEPARATE", export_animations=True,
                          export_yup=True, export_texture_dir="textures", use_visible=False,
                          export_apply=True)
print("GLINK_EXPORT wrote", OUT)
