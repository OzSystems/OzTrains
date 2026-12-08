"""Adds Google Photorealistic 3D Tiles, through Cesium for Unreal, to the Burleigh Heads map.

Needs the Cesium for Unreal plugin installed to the engine and enabled in
OzTrains.uproject (see Docs/cesium.md). Run from the project root:

    UnrealEditor-Cmd.exe OzTrains.uproject -run=pythonscript
        -script="Tools/scripts/add_photo_tiles.py" -EnablePlugins=PythonScriptPlugin -unattended

Adds to /Game/OzTrains/Routes/GLink/L_BurleighHeads:

- a Cesium Georeference at the route's origin (route.json): Burleigh Heads
  station. Its height is a first guess; the route track corrects it in play
  by tracing onto the tiles beside the track (AOzRailRouteTrack::AlignPhotoTiles).
- a Cesium 3D Tileset streaming Google Photorealistic 3D Tiles from Cesium
  ion (asset 2275207), using the project's default ion token: connect to
  Cesium ion once in the editor's Cesium panel to create it.

Inside the area our own scenery covers (scenery.json's bounds) the game hides
the tiles (AOzRailRouteTrack::HideTilesOverScenery): our modelled world near
the line, the real place beyond it. (Cesium's own polygon clipping did not take
effect on these tiles in game, so it is not used.)

Run again to replace them.
"""

import json
import os

import unreal

MAP = "/Game/OzTrains/Routes/GLink/L_BurleighHeads"
GOOGLE_PHOTOREALISTIC_ION_ASSET = 2275207

# Ellipsoid height of the station's ground, so the tiles' ground just outside our
# scenery meets the LiDAR ground there: what the game measured
# (AOzRailRouteTrack::AlignPhotoTiles logs it; 44.96 to 45.04 m). Setting it here
# means the game rarely has to move the georeference, which makes Cesium rebuild
# the tiles, and is close enough when too few tiles load to measure.
FIRST_GUESS_HEIGHT = 45.0

root = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
route = json.load(open(os.path.join(root, "Data", "Processed", "glink", "route.json"), encoding="utf-8"))
latitude, longitude = route["origin"]["lat"], route["origin"]["lon"]

if not hasattr(unreal, "CesiumGeoreference"):
    raise RuntimeError("Cesium for Unreal is not loaded: install it from Fab and enable it in OzTrains.uproject")

unreal.EditorLoadingAndSavingUtils.load_map(MAP)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
for actor in actors.get_all_level_actors():
    if isinstance(actor, (unreal.CesiumGeoreference, unreal.Cesium3DTileset, unreal.CesiumCartographicPolygon)):
        actors.destroy_actor(actor)


def try_set(obj, name, value):
    """Sets a property, naming what exists if Cesium's API has moved on."""
    try:
        obj.set_editor_property(name, value)
    except Exception as error:  # noqa: BLE001
        props = [p for p in dir(obj) if not p.startswith("_")]
        raise RuntimeError(f"{type(obj).__name__} has no '{name}' ({error}). Has: {props}")


georeference = actors.spawn_actor_from_class(unreal.CesiumGeoreference, unreal.Vector(0, 0, 0))
georeference.set_actor_label("CesiumGeoreference")
try_set(georeference, "origin_latitude", latitude)
try_set(georeference, "origin_longitude", longitude)
try_set(georeference, "origin_height", FIRST_GUESS_HEIGHT)

tileset = actors.spawn_actor_from_class(unreal.Cesium3DTileset, unreal.Vector(0, 0, 0))
tileset.set_actor_label("GooglePhotorealistic3DTiles")
try_set(tileset, "tileset_source", unreal.TilesetSource.FROM_CESIUM_ION)
try_set(tileset, "ion_asset_id", GOOGLE_PHOTOREALISTIC_ION_ASSET)
try_set(tileset, "georeference", georeference)
# Collision so players can stand on it and the game can find the ground.
try_set(tileset, "create_physics_meshes", True)

# Cesium's globe reaches far past Unreal's default world bounds; actors there must not be destroyed.
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
world.get_world_settings().set_editor_property("enable_world_bounds_checks", False)

if not unreal.EditorLoadingAndSavingUtils.save_current_level():
    raise RuntimeError(f"Could not save {MAP}")
unreal.log(f"Added Google Photorealistic 3D Tiles to {MAP} at {latitude}, {longitude}")
