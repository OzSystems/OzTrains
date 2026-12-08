"""Imports the G:link sounds into /Game/ThirdParty/GLinkSounds for UOzRailTrainSounds.

The sounds come from a Transport Fever 3 G:link mod (mod.io, mod 6144270). They
are the mod author's: kept out of the repo, for each developer's own testing,
and not to be shipped without the author's permission. Copy the mod's
content/vehicle/tram/glink_tram/sound/glink_tram/ folder (its .wav files and
clack/ folder) to SourceArt/ThirdParty/GLinkSounds/, close the editor, then:

    UnrealEditor-Cmd.exe OzTrains.uproject -run=pythonscript
        -script="Tools/scripts/import_glink_sounds.py" -EnablePlugins=PythonScriptPlugin -unattended

If the mod is installed through Transport Fever 3 on this machine, the copy is
made for you.
"""

import os
import shutil

import unreal

ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
SOURCE = os.path.join(ROOT, "SourceArt", "ThirdParty", "GLinkSounds")
MOD = os.path.join("C:/Users/Public/mod.io/10640/mods/6144270/content/vehicle/tram/glink_tram/sound/glink_tram")
DESTINATION = "/Game/ThirdParty/GLinkSounds"
LOOPS = ("glink_drive", "glink_slow", "wheels_ringing")

if not os.path.isdir(SOURCE) and os.path.isdir(MOD):
    shutil.copytree(MOD, SOURCE)
if not os.path.isdir(SOURCE):
    raise RuntimeError(f"No sounds in {SOURCE}: copy the G:link mod's sound folder there")

tools = unreal.AssetToolsHelpers.get_asset_tools()
count = 0
for folder, _dirs, files in os.walk(SOURCE):
    for name in sorted(files):
        if not name.lower().endswith(".wav"):
            continue
        task = unreal.AssetImportTask()
        task.set_editor_property("filename", os.path.join(folder, name))
        task.set_editor_property("destination_path", DESTINATION)
        task.set_editor_property("automated", True)
        task.set_editor_property("replace_existing", True)
        task.set_editor_property("save", False)
        tools.import_asset_tasks([task])
        stem = os.path.splitext(name)[0]
        sound = unreal.load_asset(f"{DESTINATION}/{stem}")
        if sound is None:
            unreal.log_warning(f"Could not import {name}")
            continue
        sound.set_editor_property("looping", stem in LOOPS)
        unreal.EditorAssetLibrary.save_loaded_asset(sound)
        count += 1
unreal.log(f"IMPORTED {count} G:link sounds into {DESTINATION}")
