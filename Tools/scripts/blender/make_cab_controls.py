"""Builds detailed driver's controls for the G:link tram's own cab desk, and exports them as glTF.

    blender --background --python Tools/scripts/blender/make_cab_controls.py

Writes SourceArt/RollingStock/GLinkCab/cab_controls.glb (and .blend).
Tools/scripts/import_cab_controls.py imports it, and the tram carries it as a
fitting in its body's own space, so it lines up with the model exactly.

Our own model, made in code, fitted to the desk the G:link model already has
(its shape stays as it is). The positions are that desk's surfaces, found by
ray casting the model, never by looking at it: metres in the model's frame, X
along the tram (the forward cab at +X), Y to the driver's left, Z up from the
rail top.

- the instrument pod facing the driver, 21.93-22.05 m along, 1.25-1.53 m up,
  0.46 m wide, with angled wings either side out to 0.6 m: a screen on each;
- the desk arms either side at 1.14 m, from 0.7 m out: the master controller
  on the left, door, bell and light buttons and the emergency stop on the right;
- the taller side consoles by the walls at 1.46 m, 0.9-1.0 m out: key switches;
- the shelf under the windscreen at 1.24 m: the radio;
- the footrest at 0.75 m: the dead-man pedal.

The rear cab gets the same, turned half a turn. Each cab's controls are one object
(CabControlsFront, CabControlsRear), so each rides on its own section.
"""

import math
import os

import bpy
import bmesh
from mathutils import Matrix, Vector

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
OUT_DIR = os.path.join(ROOT, "SourceArt", "RollingStock", "GLinkCab")

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene


def material(name, colour, roughness=0.5, metallic=0.0, emission=None, strength=0.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    bsdf = m.node_tree.nodes["Principled BSDF"]
    bsdf.inputs["Base Color"].default_value = (*colour, 1.0)
    bsdf.inputs["Roughness"].default_value = roughness
    bsdf.inputs["Metallic"].default_value = metallic
    if emission:
        bsdf.inputs["Emission Color"].default_value = (*emission, 1.0)
        bsdf.inputs["Emission Strength"].default_value = strength
    return m


M = {
    "bezel": material("CtlBezel", (0.012, 0.012, 0.013), 0.45),
    "screen": material("CtlScreen", (0.004, 0.007, 0.010), 0.12, 0.0, (0.02, 0.05, 0.08), 1.5),
    "ui": material("CtlScreenUi", (0.02, 0.02, 0.02), 0.2, 0.0, (0.45, 0.80, 0.95), 4.0),
    "ui_amber": material("CtlScreenAmber", (0.02, 0.02, 0.02), 0.2, 0.0, (1.0, 0.6, 0.1), 4.0),
    "plate": material("CtlPlate", (0.03, 0.032, 0.035), 0.5),
    "metal": material("CtlMetal", (0.40, 0.41, 0.42), 0.3, 0.9),
    "rubber": material("CtlRubber", (0.010, 0.010, 0.010), 0.85),
    "green": material("CtlLampGreen", (0.02, 0.10, 0.03), 0.3, 0.0, (0.15, 0.9, 0.25), 3.0),
    "amber": material("CtlLampAmber", (0.12, 0.07, 0.01), 0.3, 0.0, (1.0, 0.55, 0.08), 3.0),
    "blue": material("CtlLampBlue", (0.02, 0.04, 0.12), 0.3, 0.0, (0.2, 0.45, 1.0), 3.0),
    "white": material("CtlLampWhite", (0.2, 0.2, 0.2), 0.3, 0.0, (0.9, 0.9, 0.85), 2.0),
    "red": material("CtlRed", (0.55, 0.02, 0.02), 0.35),
    "yellow": material("CtlYellow", (0.85, 0.62, 0.02), 0.45),
    "label": material("CtlLabel", (0.65, 0.65, 0.65), 0.6),
}


def finish(obj, mat, bevel=0.0, segments=2):
    obj.data.materials.append(M[mat])
    if bevel > 0.0:
        mod = obj.modifiers.new("Bevel", "BEVEL")
        mod.width = bevel
        mod.segments = segments
        mod.limit_method = "ANGLE"
    for poly in obj.data.polygons:
        poly.use_smooth = True
    mod = obj.modifiers.new("Normals", "WEIGHTED_NORMAL")
    mod.keep_sharp = True
    return obj


def oriented(name, centre, normal, size, mat, bevel=0.003, along=None):
    """A box lying on a surface: size = (thickness along the normal, width, height in the surface)."""
    n = Vector(normal).normalized()
    w = Vector(along).normalized() if along else Vector((0.0, 0.0, 1.0)).cross(n).normalized()
    if w.length < 1e-6:
        w = Vector((0.0, 1.0, 0.0))
    h = n.cross(w).normalized()
    bpy.ops.mesh.primitive_cube_add(size=1.0)
    obj = bpy.context.active_object
    obj.name = name
    obj.scale = size
    bpy.ops.object.transform_apply(scale=True)
    obj.matrix_world = Matrix.Translation(Vector(centre) + n * (size[0] / 2.0)) @ Matrix((n, w, h)).transposed().to_4x4()
    return finish(obj, mat, bevel)


def cylinder(name, base, radius, height, mat, vertices=20, axis=(0.0, 0.0, 1.0)):
    """A round knob or button standing on base, rising along axis."""
    a = Vector(axis).normalized()
    bpy.ops.mesh.primitive_cylinder_add(vertices=vertices, radius=radius, depth=height)
    obj = bpy.context.active_object
    obj.name = name
    rotation = Vector((0.0, 0.0, 1.0)).rotation_difference(a).to_matrix().to_4x4()
    obj.matrix_world = Matrix.Translation(Vector(base) + a * (height / 2.0)) @ rotation
    return finish(obj, mat, 0.0015)


def screen(name, centre, normal, width, height, ui):
    """A display: bezel, glass, and glowing readouts."""
    n = Vector(normal).normalized()
    oriented(f"{name}Bezel", centre, n, (0.012, width + 0.03, height + 0.03), "bezel", bevel=0.004)
    face = Vector(centre) + n * 0.012
    oriented(f"{name}Glass", face, n, (0.002, width, height), "screen", bevel=0.0)
    w = Vector((0.0, 0.0, 1.0)).cross(n).normalized()
    h = n.cross(w).normalized()
    for k, (dw, dh, bar, mat) in enumerate(ui):
        oriented(f"{name}Ui{k}", face + n * 0.002 + w * (dw * width) + h * (dh * height), n, (0.001, bar * width, 0.06 * height), mat, bevel=0.0)


UP = (0.0, 0.0, 1.0)

# --- The instrument pod: three screens -------------------------------------------

pod_normal = Vector((-0.914, 0.0, 0.406))
screen("ScreenCentre", (21.99, 0.0, 1.39), pod_normal, 0.38, 0.22,
       [(0.0, 0.30, 0.55, "ui"), (-0.25, 0.05, 0.30, "ui"), (0.25, 0.05, 0.30, "ui_amber"), (0.0, -0.20, 0.80, "ui"), (0.0, -0.35, 0.40, "ui")])
for side, y in (("Left", 0.40), ("Right", -0.40)):
    wing = Vector((-0.78, -0.49 if y > 0 else 0.49, 0.39))
    screen(f"Screen{side}", (21.885, y, 1.39), wing, 0.30, 0.20,
           [(0.0, 0.30, 0.70, "ui"), (0.0, 0.05, 0.50, "ui"), (0.0, -0.20, 0.60, "ui_amber" if y < 0 else "ui"), (0.0, -0.38, 0.30, "ui")])

# --- Left desk arm: the master controller ------------------------------------------

DESK = 1.14
oriented("ControllerPlate", (21.65, 0.85, DESK), UP, (0.008, 0.16, 0.30), "plate", bevel=0.004, along=(0.0, 1.0, 0.0))
oriented("ControllerGate", (21.65, 0.85, DESK + 0.008), UP, (0.004, 0.05, 0.22), "rubber", bevel=0.002, along=(0.0, 1.0, 0.0))
for k, x in enumerate((21.56, 21.605, 21.65, 21.695, 21.74)):
    oriented(f"GateMark{k}", (x, 0.90, DESK + 0.008), UP, (0.002, 0.03, 0.004), "label", bevel=0.0, along=(0.0, 1.0, 0.0))
cylinder("ControllerShaft", (21.66, 0.85, DESK + 0.01), 0.011, 0.11, "metal")
cylinder("ControllerGrip", (21.66, 0.785, DESK + 0.135), 0.020, 0.13, "rubber", vertices=24, axis=(0.0, 1.0, 0.0))
cylinder("ControllerDeadman", (21.66, 0.825, DESK + 0.135), 0.0215, 0.05, "red", vertices=24, axis=(0.0, 1.0, 0.0))
for i, (x, mat) in enumerate(((21.52, "green"), (21.52, "white"), (21.80, "amber"))):
    cylinder(f"LeftButton{i}", (x, 0.76 + 0.09 * (i % 2), DESK), 0.014, 0.016, mat)

# --- Right desk arm: doors, bell, lights, and the emergency stop -------------------------

# (Clear of the taller side console, which starts 0.9 m out.)
oriented("RightPlate", (21.70, -0.78, DESK), UP, (0.006, 0.22, 0.20), "plate", bevel=0.004, along=(0.0, 1.0, 0.0))
lamps = ["green", "green", "amber", "white", "blue", "amber", "white", "green", "white"]
for i in range(3):
    for j in range(3):
        cylinder(f"RightButton{i}{j}", (21.63 + 0.07 * i, -0.70 - 0.075 * j, DESK + 0.006), 0.016, 0.018, lamps[i * 3 + j])
cylinder("BellButton", (21.66, -1.00, DESK), 0.024, 0.02, "yellow")
cylinder("EStopCollar", (21.85, -0.78, DESK), 0.045, 0.02, "yellow", vertices=32)
cylinder("EStopStem", (21.85, -0.78, DESK + 0.02), 0.012, 0.03, "rubber")
bpy.ops.mesh.primitive_uv_sphere_add(radius=0.035, location=(21.85, -0.78, DESK + 0.06), segments=32, ring_count=16)
mush = bpy.context.active_object
mush.name = "EStop"
mush.scale = (1.0, 1.0, 0.55)
bpy.ops.object.transform_apply(scale=True)
finish(mush, "red")

# --- Side consoles by the walls: key switches ---------------------------------------

SIDE = 1.49
for side, y in (("Left", 0.95), ("Right", -0.95)):
    oriented(f"KeyPlate{side}", (21.40, y, SIDE), UP, (0.005, 0.08, 0.22), "plate", bevel=0.003, along=(0.0, 1.0, 0.0))
    cylinder(f"KeySwitch{side}", (21.34, y, SIDE + 0.005), 0.02, 0.018, "metal")
    oriented(f"KeyBlade{side}", (21.34, y, SIDE + 0.023), UP, (0.025, 0.008, 0.03), "rubber", bevel=0.002, along=(0.0, 1.0, 0.0))
    cylinder(f"KeyLamp{side}", (21.46, y, SIDE + 0.005), 0.012, 0.012, "green" if y > 0 else "amber")

# --- Shelf under the windscreen: the radio --------------------------------------

# (The shelf is at 1.14 m along its driver's edge, stepping up to 1.24 m further forward.)
oriented("RadioBody", (22.15, -0.60, 1.14), UP, (0.07, 0.22, 0.12), "bezel", bevel=0.006, along=(0.0, 1.0, 0.0))
oriented("RadioScreen", (22.089, -0.60, 1.175), (-1.0, 0.0, 0.0), (0.002, 0.10, 0.03), "ui_amber", bevel=0.0)
oriented("Handset", (22.15, -0.42, 1.14), UP, (0.04, 0.05, 0.10), "rubber", bevel=0.012, along=(0.0, 1.0, 0.0))

# --- Footrest: the dead-man pedal -----------------------------------------------

tilt = Vector((-0.42, 0.0, 0.91))
oriented("DeadmanPedal", (21.80, -0.10, 0.75), tilt, (0.02, 0.12, 0.20), "metal", bevel=0.004)

# --- Both cabs: the rear one is the same turned half a turn --------------------------

forward = [o for o in scene.objects if o.type == "MESH"]
for o in forward:
    twin = o.copy()
    twin.data = o.data.copy()
    twin.name = o.name + "Rear"
    scene.collection.objects.link(twin)
    twin.matrix_world = Matrix.Rotation(math.pi, 4, "Z") @ o.matrix_world

# One object per cab, so each can ride on its own end section of the bending tram.
def join(objects, name):
    for o in objects:
        bpy.context.view_layer.objects.active = o
        for mod in list(o.modifiers):
            bpy.ops.object.modifier_apply(modifier=mod.name)
    with bpy.context.temp_override(active_object=objects[0], selected_editable_objects=objects, selected_objects=objects):
        bpy.ops.object.join()
    objects[0].name = name
    objects[0].data.name = name


rear = [o for o in scene.objects if o.type == "MESH" and o.name.endswith("Rear")]
join(forward, "CabControlsFront")
join(rear, "CabControlsRear")

os.makedirs(OUT_DIR, exist_ok=True)
bpy.ops.object.select_all(action="SELECT")
bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT_DIR, "cab_controls.blend"))
bpy.ops.export_scene.gltf(filepath=os.path.join(OUT_DIR, "cab_controls.glb"), export_format="GLB",
                          export_apply=True, export_yup=True, use_selection=True)
print("CAB_CONTROLS exported", len(scene.objects), "parts to", OUT_DIR)
