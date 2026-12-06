"""Creates /Game/OzTrains/Routes/GLink/L_BurleighHeads from the engine's default template.

The map holds lighting, sky and one AOzRailRouteTrack, which builds the G:link
track and platforms around Burleigh Heads from Data/Processed/glink when play
begins. The game mode puts the tram at platform 1. Real surroundings
(Cesium for Unreal with Google Photorealistic 3D Tiles) are added to this map
by hand once the plugin is installed; see Docs/cesium.md.

Run from the project root:

    UnrealEditor-Cmd.exe OzTrains.uproject -run=pythonscript
        -script="Tools/scripts/make_burleigh_heads_map.py" -EnablePlugins=PythonScriptPlugin -unattended
"""

import unreal

MAP_PATH = "/Game/OzTrains/Routes/GLink/L_BurleighHeads"
TEMPLATE = "/Engine/Maps/Templates/Template_Default"

if unreal.EditorAssetLibrary.does_asset_exist(MAP_PATH):
    raise RuntimeError(f"{MAP_PATH} already exists; delete it first to regenerate it.")

world = unreal.EditorLoadingAndSavingUtils.new_map_from_template(TEMPLATE, False)
if world is None:
    raise RuntimeError(f"Could not create a map from {TEMPLATE}")

actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
for actor in actors.get_all_level_actors():
    # The route track brings its own ground; the template's floor would z-fight with it.
    if isinstance(actor, unreal.StaticMeshActor) and "floor" in actor.get_actor_label().lower():
        actor.destroy_actor()

track = actors.spawn_actor_from_class(unreal.OzRailRouteTrack, unreal.Vector(0, 0, 0))
track.set_actor_label("GLinkTrack")

if not unreal.EditorLoadingAndSavingUtils.save_map(world, MAP_PATH):
    raise RuntimeError(f"Could not save {MAP_PATH}")
unreal.log(f"Saved {MAP_PATH}")
