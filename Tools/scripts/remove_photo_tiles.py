"""Takes the Cesium photo tiles back out of the Burleigh Heads map (undoes add_photo_tiles.py).

Run from the project root, with the Cesium plugin still installed (the map has to load):

    UnrealEditor-Cmd.exe OzTrains.uproject -run=pythonscript
        -script="Tools/scripts/remove_photo_tiles.py" -EnablePlugins=PythonScriptPlugin -unattended

Google's terms need its logo and credits on screen whenever its tiles are, so
without the tiles the game carries no map-provider overlays. The route track
then builds its own ground, the LiDAR terrain, right out to the horizon.
"""

import unreal

MAP = "/Game/OzTrains/Routes/GLink/L_BurleighHeads"

unreal.EditorLoadingAndSavingUtils.load_map(MAP)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
removed = []
for actor in actors.get_all_level_actors():
    if "Cesium" in actor.get_class().get_name():
        removed.append(actor.get_actor_label())
        actors.destroy_actor(actor)

# add_photo_tiles.py turned these off for Cesium's globe, which reaches far past the world's bounds.
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
world.get_world_settings().set_editor_property("enable_world_bounds_checks", True)

if not unreal.EditorLoadingAndSavingUtils.save_current_level():
    raise RuntimeError(f"Could not save {MAP}")
unreal.log(f"REMOVED from {MAP}: {', '.join(removed) or 'nothing'}")
