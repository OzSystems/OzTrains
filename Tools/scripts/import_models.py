"""Imports one CC0 tree or plant model (from Tools/scripts/fetch_models.py) as a Nanite mesh.

Run through import_models.ps1, which does every model, one editor session each
(Interchange imports only once per scripted session).

Each becomes /Game/OzTrains/Environment/Vegetation/<asset>/SM_<asset>: one
Nanite mesh (with the foliage setting that keeps leaf area as it simplifies)
and, for each of its material slots, a material instance with the model's own
colour, normal and ARM textures:

- leaves: M_OzPlantLeaves, two-sided foliage (light shows through them);
- trunk and branches: M_OzPlantBark.

The glTF materials themselves are not imported: they mark the leaves as
alpha-blended, which Nanite cannot draw and Interchange turns into broken
materials, though the leaves are modelled shapes and need no alpha. The scenery
places the meshes (AOzRailRouteTrack); a missing one falls back to the simple
procedural tree.
"""

import os
import sys

import unreal

ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
SOURCE = os.path.join(ROOT, "SourceArt", "Models", "PolyHaven")
DESTINATION_ROOT = "/Game/OzTrains/Environment/Vegetation"
MEL = unreal.MaterialEditingLibrary
ASSETS = unreal.EditorAssetLibrary
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()


def _set(obj, name, value):
    try:
        obj.set_editor_property(name, value)
    except Exception as error:  # Property names move between engine versions.
        unreal.log_warning(f"Could not set {name} on {obj.get_name()}: {error}")


def build_master(name, foliage):
    """A material with Colour, Normal and ARM texture parameters; foliage lets light through leaves."""
    path = f"{DESTINATION_ROOT}/{name}"
    if ASSETS.does_asset_exist(path):
        return unreal.load_asset(path)
    material = TOOLS.create_asset(name, DESTINATION_ROOT, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("two_sided", True)
    if foliage:
        material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    # Drawn as Nanite meshes, many copies each: without these the game falls back to the default material.
    material.set_editor_property("used_with_nanite", True)
    material.set_editor_property("used_with_instanced_static_meshes", True)

    def texture(param, sampler, default, y):
        node = MEL.create_material_expression(material, unreal.MaterialExpressionTextureSampleParameter2D, -500, y)
        node.set_editor_property("parameter_name", param)
        node.set_editor_property("sampler_type", sampler)
        # A default of the same kind as the sampler: a mismatch fails the whole material.
        node.set_editor_property("texture", unreal.load_asset(default))
        return node

    colour = texture("Colour", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, "/Engine/EngineMaterials/DefaultDiffuse", -200)
    normal = texture("Normal", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, "/Engine/EngineMaterials/DefaultNormal", 100)
    arm = texture("ARM", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS, "/Engine/EngineMaterials/DefaultDiffuse_TC_Masks", 400)
    MEL.connect_material_property(colour, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
    MEL.connect_material_property(normal, "RGB", unreal.MaterialProperty.MP_NORMAL)
    MEL.connect_material_property(arm, "R", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)
    MEL.connect_material_property(arm, "G", unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.connect_material_property(arm, "B", unreal.MaterialProperty.MP_METALLIC)
    if foliage:
        # Light through a leaf: its own colour, darker and a little yellower.
        tint = MEL.create_material_expression(material, unreal.MaterialExpressionConstant3Vector, -500, 700)
        tint.set_editor_property("constant", unreal.LinearColor(0.55, 0.6, 0.3, 1.0))
        through = MEL.create_material_expression(material, unreal.MaterialExpressionMultiply, -200, 650)
        MEL.connect_material_expressions(colour, "RGB", through, "A")
        MEL.connect_material_expressions(tint, "", through, "B")
        MEL.connect_material_property(through, "", unreal.MaterialProperty.MP_SUBSURFACE_COLOR)
    MEL.recompile_material(material)
    ASSETS.save_loaded_asset(material)
    return material


def import_texture(folder, slot, kind, destination):
    filename = os.path.join(folder, "textures", f"{slot}_{kind}_2k.jpg")
    if not os.path.exists(filename):
        return None
    name = f"T_{slot}_{kind}"
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", filename)
    task.set_editor_property("destination_path", destination)
    task.set_editor_property("destination_name", name)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", False)
    TOOLS.import_asset_tasks([task])
    imported = list(task.get_editor_property("imported_object_paths"))
    if not imported:
        # The first texture straight after the mesh import can come back empty; once more.
        TOOLS.import_asset_tasks([task])
        imported = list(task.get_editor_property("imported_object_paths"))
    texture = unreal.load_asset(imported[0]) if imported else unreal.load_asset(f"{destination}/{name}")
    if texture is None:
        unreal.log_warning(f"Importing {filename} gave {imported}")
        return None
    if kind == "nor_gl":
        texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
        texture.set_editor_property("srgb", False)
        texture.set_editor_property("flip_green_channel", True)  # Poly Haven's are OpenGL; Unreal's are DirectX.
    elif kind == "arm":
        texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
        texture.set_editor_property("srgb", False)
    ASSETS.save_loaded_asset(texture)
    return texture


def main(asset):
    folder = os.path.join(SOURCE, asset)
    path = os.path.join(folder, f"{asset}_2k.gltf")
    if not os.path.exists(path):
        raise RuntimeError(f"{path} not found: run Tools/scripts/fetch_models.py first")
    destination = f"{DESTINATION_ROOT}/{asset}"
    if ASSETS.does_directory_exist(destination):
        ASSETS.delete_directory(destination)

    leaves_master = build_master("M_OzPlantLeaves", True)
    bark_master = build_master("M_OzPlantBark", False)

    pipeline = unreal.InterchangeGenericAssetsPipeline()
    meshes = pipeline.get_editor_property("common_meshes_properties")
    _set(meshes, "force_all_mesh_as_type", unreal.InterchangeForceMeshType.IFMT_STATIC_MESH)
    _set(meshes, "bake_meshes", True)
    mesh_pipeline = pipeline.get_editor_property("mesh_pipeline")
    _set(mesh_pipeline, "import_static_meshes", True)
    _set(mesh_pipeline, "import_skeletal_meshes", False)
    _set(mesh_pipeline, "combine_static_meshes_behavior", unreal.InterchangeCombineStaticMeshesBehavior.VISIBLE_ONLY)
    _set(pipeline.get_editor_property("animation_pipeline"), "import_animations", False)
    material_pipeline = pipeline.get_editor_property("material_pipeline")
    _set(material_pipeline, "import_materials", False)
    _set(material_pipeline.get_editor_property("texture_pipeline"), "import_textures", False)

    params = unreal.ImportAssetParameters()
    params.set_editor_property("is_automated", True)
    params.set_editor_property("replace_existing", True)
    params.get_editor_property("override_pipelines").append(unreal.SoftObjectPath(pipeline.get_path_name()))
    manager = unreal.InterchangeManager.get_interchange_manager_scripted()
    manager.import_asset(destination, unreal.InterchangeManager.create_source_data(path), params)
    manager.wait_until_all_tasks_done(True)

    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    found = [unreal.load_asset(str(a.package_name)) for a in registry.get_assets_by_path(destination, recursive=True)
             if a.asset_class_path.asset_name == "StaticMesh"]
    if not found:
        raise RuntimeError(f"Importing {path} made no static mesh")
    found.sort(key=lambda m: m.get_bounding_box().max.distance(m.get_bounding_box().min), reverse=True)
    mesh = found[0]
    if len(found) > 1:
        unreal.log_warning(f"{asset}: {len(found)} meshes imported; using the largest")

    mesh_path = f"{destination}/SM_{asset}"
    if mesh.get_path_name().split(".")[0] != mesh_path:
        if not ASSETS.rename_asset(mesh.get_path_name().split(".")[0], mesh_path):
            raise RuntimeError(f"Could not rename {mesh.get_path_name()} to {mesh_path}")
        mesh = unreal.load_asset(mesh_path)

    # Our own material per slot, from the textures the glTF names after that slot.
    for index, slot in enumerate(mesh.static_materials):
        slot_name = str(slot.material_slot_name)
        leaves = "leaves" in slot_name.lower() or "leaf" in slot_name.lower() or asset.startswith(("shrub", "grass"))
        instance = TOOLS.create_asset(f"MI_{slot_name}", destination, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        MEL.set_material_instance_parent(instance, leaves_master if leaves else bark_master)
        for kind, param in (("diff", "Colour"), ("nor_gl", "Normal"), ("arm", "ARM")):
            texture = import_texture(folder, slot_name, kind, destination)
            if texture is not None:
                MEL.set_material_instance_texture_parameter_value(instance, param, texture)
            else:
                unreal.log_warning(f"{asset}: no {kind} texture for slot {slot_name}")
        ASSETS.save_loaded_asset(instance)
        mesh.set_material(index, instance)

    nanite = mesh.get_editor_property("nanite_settings")
    nanite.enabled = True
    # Foliage: leaves keep their area as Nanite simplifies (ShapePreservation since UE 5.5).
    try:
        nanite.set_editor_property("shape_preservation", unreal.NaniteShapePreservation.PRESERVE_AREA)
    except Exception as error:  # noqa: BLE001
        unreal.log_warning(f"{asset}: could not set Nanite shape preservation ({error})")
    mesh.set_editor_property("nanite_settings", nanite)
    mesh.modify()
    ASSETS.save_directory(destination)

    box = mesh.get_bounding_box()
    size = box.max - box.min
    unreal.log(f"IMPORTED {asset}: {mesh_path}, {size.x / 100:.1f} x {size.y / 100:.1f} x {size.z / 100:.1f} m, "
               f"{len(mesh.static_materials)} materials: " + ", ".join(str(s.material_slot_name) for s in mesh.static_materials))


def rebuild_masters():
    """Makes the two master materials afresh and re-parents every model's instances onto them."""
    for name in ("M_OzPlantLeaves", "M_OzPlantBark"):
        path = f"{DESTINATION_ROOT}/{name}"
        if ASSETS.does_asset_exist(path):
            ASSETS.delete_asset(path)
    leaves_master = build_master("M_OzPlantLeaves", True)
    bark_master = build_master("M_OzPlantBark", False)
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    count = 0
    for data in registry.get_assets_by_path(DESTINATION_ROOT, recursive=True):
        if data.asset_class_path.asset_name != "MaterialInstanceConstant":
            continue
        instance = unreal.load_asset(str(data.package_name))
        name = str(data.asset_name).lower()
        leaves = "leaves" in name or "leaf" in name or "shrub" in name or "grass" in name
        MEL.set_material_instance_parent(instance, leaves_master if leaves else bark_master)
        ASSETS.save_loaded_asset(instance)
        count += 1
    unreal.log(f"IMPORTED masters rebuilt; {count} instances re-parented")


_model = sys.argv[1] if len(sys.argv) > 1 else os.environ.get("OZ_MODEL", "")
if _model == "--masters":
    rebuild_masters()
else:
    main(_model)
