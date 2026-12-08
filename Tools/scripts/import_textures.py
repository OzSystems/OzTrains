"""Imports the CC0 surface textures and builds the scenery's surface materials.

Fetch the textures first (python Tools/scripts/fetch_textures.py), then run inside the editor's Python:

    UnrealEditor-Cmd.exe OzTrains.uproject -run=pythonscript -script=Tools/scripts/import_textures.py -EnablePlugins=PythonScriptPlugin

Makes, under /Game/OzTrains/Environment/Surfaces:

- T_<asset>_Colour, _Normal, _Packed: each Poly Haven texture set (Packed is
  ambient occlusion, roughness and metal in R, G and B).
- M_OzSurface: lit, two-sided. Samples a texture set projected from world
  position along whichever axis the surface faces most, so generated meshes
  need no UVs, at TileMetres per repeat. Vertex colour tints it:
  its brightness against ColourReference scales the texture, and HueStrength
  says how much of its hue comes through (facades take their colour from it;
  grass and asphalt keep the photo's).
- MI_<Surface>: one instance per surface the scenery builder draws (see
  EOzSurface in OzMeshBuilder.h), plus untinted ones for plain meshes.
"""

import os

import unreal

SOURCE = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "SourceArt", "Textures", "PolyHaven")
DEST = "/Game/OzTrains/Environment/Surfaces"

# Surface: (Poly Haven asset, metres per repeat, reference brightness, hue strength).
# The reference is the linear brightness of the vertex colour the scenery builder
# usually gives that surface, so its usual colour shows the texture as photographed.
SURFACES = {
    "Asphalt": ("asphalt_02", 3.0, 0.037, 0.0),
    "TrackSlab": ("concrete_floor_worn_001", 3.0, 0.19, 0.0),
    "Concrete": ("brushed_concrete_2", 3.0, 0.48, 0.0),
    "Grass": ("leafy_grass", 2.0, 0.14, 0.6),
    "Sand": ("coast_sand_04", 3.9, 0.65, 0.0),
    "Timber": ("weathered_planks", 2.0, 0.16, 0.3),
    "Metal": ("metal_plate_02", 2.0, 0.07, 0.3),
    "Facade": ("painted_plaster_wall", 2.0, 0.68, 1.0),
    "RoughConcrete": ("rough_concrete", 1.2, 0.30, 0.3),
}
# Instances for meshes without vertex colours (they read as white), with a fixed tint instead.
PLAIN = {"GrassPlain": ("Grass", (0.72, 0.95, 0.55)), "ConcretePlain": ("Concrete", (1.0, 1.0, 1.0))}

assets = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def writable(path):
    """Git LFS marks lockable assets read-only until locked; saving needs them writable."""
    package = unreal.Paths.convert_relative_path_to_full(
        os.path.join(unreal.Paths.project_content_dir(), path.replace("/Game/", "", 1) + ".uasset"))
    if os.path.exists(package):
        os.chmod(package, 0o666)


def import_texture(asset, kind, name):
    filename = os.path.join(SOURCE, asset, f"{asset}_{kind}_2k.jpg")
    if not os.path.exists(filename):
        raise RuntimeError(f"Missing {filename}: run Tools/scripts/fetch_textures.py")
    writable(f"{DEST}/{name}")
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", filename)
    task.set_editor_property("destination_path", DEST)
    task.set_editor_property("destination_name", name)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", False)
    tools.import_asset_tasks([task])
    texture = unreal.load_asset(f"{DEST}/{name}")
    if kind == "nor_gl":
        texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
        texture.set_editor_property("srgb", False)
        texture.set_editor_property("flip_green_channel", True)  # Poly Haven's are OpenGL; Unreal's are DirectX.
    elif kind == "arm":
        texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
        texture.set_editor_property("srgb", False)
    assets.save_loaded_asset(texture)
    return texture


def custom_inputs(*names):
    inputs = []
    for name in names:
        item = unreal.CustomInput()
        item.set_editor_property("input_name", name)
        inputs.append(item)
    return inputs


# HLSL shared by the three samplers: pick the axis the surface faces most and project along it.
PROJECT = """
float3 n = normalize(Nrm);
float3 a = abs(n);
float tile = max(Tile, 0.01) * 100.0;
int axis = 2;
float2 uv = Pos.xy / tile;
if (!(a.z >= a.x && a.z >= a.y)) { if (a.x >= a.y) { axis = 0; uv = Pos.yz / tile; } else { axis = 1; uv = Pos.xz / tile; } }
"""


def custom(material, code, output, x, y, *extra_inputs):
    node = mel.create_material_expression(material, unreal.MaterialExpressionCustom, x, y)
    node.set_editor_property("output_type", output)
    node.set_editor_property("inputs", custom_inputs(*extra_inputs))
    node.set_editor_property("code", code)
    return node


def build_master():
    path = f"{DEST}/M_OzSurface"
    writable(path)
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    material = tools.create_asset("M_OzSurface", DEST, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("two_sided", True)
    material.set_editor_property("tangent_space_normal", False)

    first = SURFACES["Concrete"][0]
    params = {}
    for i, (param, kind, sampler) in enumerate((("Colour", "Colour", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR),
                                                ("Normal", "Normal", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL),
                                                ("Packed", "Packed", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS))):
        node = mel.create_material_expression(material, unreal.MaterialExpressionTextureObjectParameter, -1600, -400 + 200 * i)
        node.set_editor_property("parameter_name", param)
        node.set_editor_property("texture", unreal.load_asset(f"{DEST}/T_{first}_{kind}"))
        node.set_editor_property("sampler_type", sampler)
        params[param] = node
    scalars = {}
    for i, (name, value) in enumerate((("TileMetres", 2.0), ("ColourReference", 0.5), ("HueStrength", 0.0))):
        node = mel.create_material_expression(material, unreal.MaterialExpressionScalarParameter, -1600, 300 + 100 * i)
        node.set_editor_property("parameter_name", name)
        node.set_editor_property("default_value", value)
        scalars[name] = node
    tint = mel.create_material_expression(material, unreal.MaterialExpressionVectorParameter, -1600, 600)
    tint.set_editor_property("parameter_name", "Tint")
    tint.set_editor_property("default_value", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))
    position = mel.create_material_expression(material, unreal.MaterialExpressionWorldPosition, -1600, 650)
    normal = mel.create_material_expression(material, unreal.MaterialExpressionVertexNormalWS, -1600, 750)
    colour = mel.create_material_expression(material, unreal.MaterialExpressionVertexColor, -1600, 850)

    base = custom(material, PROJECT + "return Texture2DSample(Tex, TexSampler, uv).rgb;",
                  unreal.CustomMaterialOutputType.CMOT_FLOAT3, -1100, -400, "Tex", "Pos", "Nrm", "Tile")
    world_normal = custom(material, PROJECT + """
float2 xy = Texture2DSample(Tex, TexSampler, uv).rg * 2.0 - 1.0;
float3 t = float3(xy, sqrt(saturate(1.0 - dot(xy, xy))));
float3 w = axis == 2 ? float3(t.x, t.y, t.z * sign(n.z)) : (axis == 0 ? float3(t.z * sign(n.x), t.x, t.y) : float3(t.x, t.z * sign(n.y), t.y));
return normalize(w);
""", unreal.CustomMaterialOutputType.CMOT_FLOAT3, -1100, -150, "Tex", "Pos", "Nrm", "Tile")
    packed = custom(material, PROJECT + "return Texture2DSample(Tex, TexSampler, uv).rgb;",
                    unreal.CustomMaterialOutputType.CMOT_FLOAT3, -1100, 100, "Tex", "Pos", "Nrm", "Tile")
    for node, param in ((base, "Colour"), (world_normal, "Normal"), (packed, "Packed")):
        mel.connect_material_expressions(params[param], "", node, "Tex")
        mel.connect_material_expressions(position, "", node, "Pos")
        mel.connect_material_expressions(normal, "", node, "Nrm")
        mel.connect_material_expressions(scalars["TileMetres"], "", node, "Tile")

    tinted = custom(material, """
float lum = max(dot(VC.rgb, float3(0.2126, 0.7152, 0.0722)), 1e-4);
float3 hue = VC.rgb / lum;
float3 tint = lerp(float3(1, 1, 1), hue, Hue) * (lum / max(Ref, 1e-4));
return saturate(Base * tint * Tint.rgb);
""", unreal.CustomMaterialOutputType.CMOT_FLOAT3, -700, -400, "Base", "VC", "Ref", "Hue", "Tint")
    mel.connect_material_expressions(base, "", tinted, "Base")
    mel.connect_material_expressions(colour, "", tinted, "VC")
    mel.connect_material_expressions(scalars["ColourReference"], "", tinted, "Ref")
    mel.connect_material_expressions(scalars["HueStrength"], "", tinted, "Hue")
    mel.connect_material_expressions(tint, "", tinted, "Tint")
    mel.connect_material_property(tinted, "", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(world_normal, "", unreal.MaterialProperty.MP_NORMAL)

    for channel, prop, x in (("r", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION, 0),
                             ("g", unreal.MaterialProperty.MP_ROUGHNESS, 1),
                             ("b", unreal.MaterialProperty.MP_METALLIC, 2)):
        mask = mel.create_material_expression(material, unreal.MaterialExpressionComponentMask, -700, 100 + 100 * x)
        for c in "rgba":
            mask.set_editor_property(c, c == channel)
        mel.connect_material_expressions(packed, "", mask, "")
        mel.connect_material_property(mask, "", prop)

    mel.recompile_material(material)
    assets.save_asset(path)
    return material


def build_instance(name, master, asset, tile, reference, hue, tint=(1.0, 1.0, 1.0)):
    path = f"{DEST}/MI_{name}"
    writable(path)
    if assets.does_asset_exist(path):
        instance = unreal.load_asset(path)
    else:
        instance = tools.create_asset(f"MI_{name}", DEST, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    instance.set_editor_property("parent", master)
    for param, kind in (("Colour", "Colour"), ("Normal", "Normal"), ("Packed", "Packed")):
        mel.set_material_instance_texture_parameter_value(instance, param, unreal.load_asset(f"{DEST}/T_{asset}_{kind}"))
    mel.set_material_instance_scalar_parameter_value(instance, "TileMetres", tile)
    mel.set_material_instance_scalar_parameter_value(instance, "ColourReference", reference)
    mel.set_material_instance_scalar_parameter_value(instance, "HueStrength", hue)
    mel.set_material_instance_vector_parameter_value(instance, "Tint", unreal.LinearColor(tint[0], tint[1], tint[2], 1.0))
    mel.update_material_instance(instance)
    assets.save_asset(path)


def build_glass():
    """M_OzGlass: window glass. Its colour from the vertex colour, smooth so Lumen reflects the sky and street in it."""
    path = f"{DEST}/M_OzGlass"
    writable(path)
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    material = tools.create_asset("M_OzGlass", DEST, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("two_sided", True)
    colour = mel.create_material_expression(material, unreal.MaterialExpressionVertexColor, -600, 0)
    mel.connect_material_property(colour, "", unreal.MaterialProperty.MP_BASE_COLOR)
    for value, prop, y in ((0.04, unreal.MaterialProperty.MP_ROUGHNESS, 200), (0.9, unreal.MaterialProperty.MP_SPECULAR, 300),
                           (0.15, unreal.MaterialProperty.MP_METALLIC, 400)):
        node = mel.create_material_expression(material, unreal.MaterialExpressionConstant, -400, y)
        node.set_editor_property("r", value)
        mel.connect_material_property(node, "", prop)
    mel.recompile_material(material)
    assets.save_asset(path)


for surface, (asset, _tile, _ref, _hue) in SURFACES.items():
    for kind, name in (("diff", "Colour"), ("nor_gl", "Normal"), ("arm", "Packed")):
        import_texture(asset, kind, f"T_{asset}_{name}")

master = build_master()
for surface, (asset, tile, reference, hue) in SURFACES.items():
    build_instance(surface, master, asset, tile, reference, hue)
for name, (surface, tint) in PLAIN.items():
    asset, tile, _reference, _hue = SURFACES[surface]
    build_instance(name, master, asset, tile, 1.0, 0.0, tint)
build_glass()
unreal.log(f"Built {len(SURFACES) + len(PLAIN) + 1} surface materials in {DEST}")
