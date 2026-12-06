"""Creates /Game/OzTrains/Routes/TestOval/L_TestOval from the engine's default template.

The map only holds lighting, sky and a player start. The track and the tram are
spawned by AOzTrainsGameMode when play begins, so this map never needs editing
when the test layout changes.

Run from the project root:

    UnrealEditor-Cmd.exe OzTrains.uproject -run=pythonscript
        -script="Tools/scripts/make_test_oval_map.py" -EnablePlugins=PythonScriptPlugin -unattended
"""

import unreal

MAP_PATH = "/Game/OzTrains/Routes/TestOval/L_TestOval"
TEMPLATE = "/Engine/Maps/Templates/Template_Default"

if unreal.EditorAssetLibrary.does_asset_exist(MAP_PATH):
    raise RuntimeError(f"{MAP_PATH} already exists; delete it first to regenerate it.")

world = unreal.EditorLoadingAndSavingUtils.new_map_from_template(TEMPLATE, False)
if world is None:
    raise RuntimeError(f"Could not create a map from {TEMPLATE}")

# AOzRailTestTrack brings its own ground, sized to the oval; the template's
# small floor would only z-fight with it.
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors()
for actor in actors:
    if isinstance(actor, unreal.StaticMeshActor) and "floor" in actor.get_actor_label().lower():
        unreal.log(f"Removing template floor {actor.get_actor_label()}")
        actor.destroy_actor()

if not unreal.EditorLoadingAndSavingUtils.save_map(world, MAP_PATH):
    raise RuntimeError(f"Could not save {MAP_PATH}")

unreal.log(f"Saved {MAP_PATH}")
