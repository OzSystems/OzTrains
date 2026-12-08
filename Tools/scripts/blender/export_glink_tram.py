"""Exports the G:link tram model (CGTrader, bought separately) to glTF for import_flexity2.ps1.

    blender --background --disable-autoexec SourceArt/ThirdParty/GLinkTram/glink_tram.blend
            --python Tools/scripts/blender/export_glink_tram.py

Writes SourceArt/ThirdParty/GLinkTram/gltf/glink_tram.gltf, keeping the door
animations the importer reads the door paths from.
"""

import os

import bpy

OUT = os.path.join(os.path.dirname(bpy.data.filepath), "gltf", "glink_tram.gltf")
os.makedirs(os.path.dirname(OUT), exist_ok=True)
bpy.ops.export_scene.gltf(filepath=OUT, export_format="GLTF_SEPARATE", export_animations=True,
                          export_yup=True, export_texture_dir="textures", use_visible=False)
print("GLINK_EXPORT wrote", OUT)
