"""Creates the material the generated scenery is drawn with.

Run inside the editor's Python, for example:

    UnrealEditor-Cmd.exe OzTrains.uproject -run=pythonscript -script=Tools/scripts/make_scenery_material.py -EnablePlugins=PythonScriptPlugin

/Game/OzTrains/Environment/M_OzVertexColour: two-sided and lit, with base
colour from the mesh's vertex colours. Vertex alpha below 1 makes a surface
glow in its own colour (alpha 0 is fully lit up), for lamps, screens and
lit windows. The scenery builder (OzRailScenery.cpp) writes colours linear,
not sRGB.

So flat colours do not look like flat paint, the engine's tiling noise is
projected onto every surface from all three axes at three sizes (40 cm grain,
4 m patches, 30 m variation) and shades the colour and roughness a little.
It uses only engine content: real surface textures come later.
"""

import unreal


def custom_inputs(*names):
    """Custom node inputs; Unreal's Python builds structs empty, then field by field."""
    inputs = []
    for name in names:
        item = unreal.CustomInput()
        item.set_editor_property("input_name", name)
        inputs.append(item)
    return inputs

PATH = "/Game/OzTrains/Environment"
NAME = "M_OzVertexColour"
EMISSIVE_SCALE = 8.0

mel = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary
full = f"{PATH}/{NAME}"
# The game's route track loads this material at startup, so it cannot be deleted
# and made again: an existing one is emptied and rebuilt in place.
if assets.does_asset_exist(full):
    material = unreal.load_asset(full)
    mel.delete_all_material_expressions(material)
else:
    material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(NAME, PATH, unreal.Material, unreal.MaterialFactoryNew())
material.set_editor_property("two_sided", True)

colour = mel.create_material_expression(material, unreal.MaterialExpressionVertexColor, -800, 0)

# Triplanar noise at three scales, in a custom node: (fine, mid, large), each 0..1.
noise_texture = unreal.load_asset("/Engine/EngineMaterials/Good64x64TilingNoiseHighFreq")
texture = mel.create_material_expression(material, unreal.MaterialExpressionTextureObject, -1400, -300)
texture.set_editor_property("texture", noise_texture)
position = mel.create_material_expression(material, unreal.MaterialExpressionWorldPosition, -1400, -150)
normal = mel.create_material_expression(material, unreal.MaterialExpressionVertexNormalWS, -1400, -50)
noise = mel.create_material_expression(material, unreal.MaterialExpressionCustom, -1100, -200)
noise.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
noise.set_editor_property("description", "Triplanar noise, three scales")
noise.set_editor_property("inputs", custom_inputs("Tex", "Pos", "N"))
noise.set_editor_property("code", """
float3 w = abs(N);
w /= max(w.x + w.y + w.z, 1e-4);
float3 result = 0;
float scales[3] = { 40.0, 400.0, 3000.0 };
for (int i = 0; i < 3; ++i)
{
    float3 p = Pos / scales[i];
    float v = Tex.SampleLevel(TexSampler, p.xy, 0).r * w.z
            + Tex.SampleLevel(TexSampler, p.xz, 0).r * w.y
            + Tex.SampleLevel(TexSampler, p.yz, 0).r * w.x;
    result[i] = v;
}
return result;
""")
mel.connect_material_expressions(texture, "", noise, "Tex")
mel.connect_material_expressions(position, "", noise, "Pos")
mel.connect_material_expressions(normal, "", noise, "N")

# Shade = 0.80 .. 1.16, mostly from the fine grain, with slower patches on top.
shade_code = mel.create_material_expression(material, unreal.MaterialExpressionCustom, -800, -200)
shade_code.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT2)
shade_code.set_editor_property("inputs", custom_inputs("Noise"))
shade_code.set_editor_property("code", """
float shade = 0.80 + 0.36 * (0.45 * Noise.x + 0.35 * Noise.y + 0.20 * Noise.z);
float rough = 0.68 + 0.24 * Noise.x;
return float2(shade, rough);
""")
mel.connect_material_expressions(noise, "", shade_code, "Noise")
shade = mel.create_material_expression(material, unreal.MaterialExpressionComponentMask, -600, -250)
shade.set_editor_property("r", True)
shade.set_editor_property("g", False)
rough_mask = mel.create_material_expression(material, unreal.MaterialExpressionComponentMask, -600, -150)
rough_mask.set_editor_property("r", False)
rough_mask.set_editor_property("g", True)
mel.connect_material_expressions(shade_code, "", shade, "")
mel.connect_material_expressions(shade_code, "", rough_mask, "")

base = mel.create_material_expression(material, unreal.MaterialExpressionMultiply, -400, -100)
mel.connect_material_expressions(colour, "", base, "A")
mel.connect_material_expressions(shade, "", base, "B")
mel.connect_material_property(base, "", unreal.MaterialProperty.MP_BASE_COLOR)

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

mel.connect_material_property(rough_mask, "", unreal.MaterialProperty.MP_ROUGHNESS)
specular = mel.create_material_expression(material, unreal.MaterialExpressionConstant, -400, 550)
specular.set_editor_property("r", 0.3)
mel.connect_material_property(specular, "", unreal.MaterialProperty.MP_SPECULAR)

mel.recompile_material(material)
assets.save_asset(full)
unreal.log(f"Created {full}")
