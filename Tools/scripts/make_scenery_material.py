"""Creates the material the generated scenery is drawn with.

Run inside the editor's Python, for example:

    UnrealEditor-Cmd.exe OzTrains.uproject -run=pythonscript -script=Tools/scripts/make_scenery_material.py -EnablePlugins=PythonScriptPlugin

/Game/OzTrains/Environment/M_OzVertexColour: two-sided and lit, with base
colour from the mesh's vertex colours. Vertex alpha below 1 makes a surface
glow in its own colour (alpha 0 is fully lit up), for lamps, screens and
lit windows. The scenery builder (OzRailScenery.cpp) writes colours linear,
not sRGB.
"""

import unreal

PATH = "/Game/OzTrains/Environment"
NAME = "M_OzVertexColour"
EMISSIVE_SCALE = 8.0

mel = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary
full = f"{PATH}/{NAME}"
if assets.does_asset_exist(full):
    assets.delete_asset(full)

material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(NAME, PATH, unreal.Material, unreal.MaterialFactoryNew())
material.set_editor_property("two_sided", True)

colour = mel.create_material_expression(material, unreal.MaterialExpressionVertexColor, -800, 0)
mel.connect_material_property(colour, "", unreal.MaterialProperty.MP_BASE_COLOR)

# Emissive = colour * (1 - alpha) * scale
glow = mel.create_material_expression(material, unreal.MaterialExpressionOneMinus, -600, 250)
mel.connect_material_expressions(colour, "A", glow, "")
tinted = mel.create_material_expression(material, unreal.MaterialExpressionMultiply, -400, 200)
mel.connect_material_expressions(colour, "", tinted, "A")
mel.connect_material_expressions(glow, "", tinted, "B")
scale = mel.create_material_expression(material, unreal.MaterialExpressionConstant, -400, 350)
scale.set_editor_property("r", EMISSIVE_SCALE)
emissive = mel.create_material_expression(material, unreal.MaterialExpressionMultiply, -200, 250)
mel.connect_material_expressions(tinted, "", emissive, "A")
mel.connect_material_expressions(scale, "", emissive, "B")
mel.connect_material_property(emissive, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

roughness = mel.create_material_expression(material, unreal.MaterialExpressionConstant, -400, 450)
roughness.set_editor_property("r", 0.8)
mel.connect_material_property(roughness, "", unreal.MaterialProperty.MP_ROUGHNESS)
specular = mel.create_material_expression(material, unreal.MaterialExpressionConstant, -400, 550)
specular.set_editor_property("r", 0.3)
mel.connect_material_property(specular, "", unreal.MaterialProperty.MP_SPECULAR)

mel.recompile_material(material)
assets.save_asset(full)
unreal.log(f"Created {full}")
