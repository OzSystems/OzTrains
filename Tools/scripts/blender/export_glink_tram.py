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
  the glass a glass material.

Parts are sorted into sections by which section marker (the model's glink_seg
empties) they are nearest. The model's licence allows modifying it; it is
handled by its numbers here, never looked at.
"""

import os

import bpy
from mathutils import Matrix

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

# Sections: each non-door part, baked into world space, joined with the rest of its section.
groups = {i: [] for i in range(len(centres))}
for obj in list(bpy.data.objects):
    if obj.type != "MESH" or is_door(obj):
        continue
    world = obj.matrix_world.copy()
    obj.data = obj.data.copy()
    obj.data.transform(world)
    if world.determinant() < 0.0:
        obj.data.flip_normals()  # mirrored halves: keep the faces facing out
    obj.parent = None
    obj.matrix_world = Matrix.Identity(4)
    groups[nearest_section(world_centre_x(obj))].append(obj)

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
                          export_yup=True, export_texture_dir="textures", use_visible=False)
print("GLINK_EXPORT wrote", OUT)
