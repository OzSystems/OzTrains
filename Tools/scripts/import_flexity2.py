"""Imports the Flexity 2 tram model into /Game/ThirdParty/Flexity2/SM_Flexity2.

The model is third-party and is not in the repo. Each developer downloads it
for themselves (see SourceArt/README.md), extracts it anywhere under
SourceArt/ThirdParty/Flexity2/, and runs this from the project root:

    "C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" OzTrains.uproject
        -run=pythonscript -script="Tools/scripts/import_flexity2.py"
        -EnablePlugins=PythonScriptPlugin -unattended -nopause

It imports one combined static mesh with its materials and textures. The
model's door animation is skipped for now. Running it again replaces the
previous import. AOzRailTrainActor fits the mesh to the track itself, so the
model's scale and orientation do not need fixing here.
"""

import os

import unreal

SOURCE_DIR = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "SourceArt", "ThirdParty", "Flexity2")
DESTINATION = "/Game/ThirdParty/Flexity2"
MESH_NAME = "SM_Flexity2"

# In order of preference. glTF carries PBR materials most faithfully.
EXTENSIONS = (".glb", ".gltf", ".fbx", ".obj")

# Material slots whose geometry is not part of the tram. The Sketchfab model
# has a "Please read" note from its creator lying on the ground beside it;
# read it in the download, but keep it out of the game.
EXCLUDED_SLOTS = ("Please_Read",)


def find_source():
    found = {}
    for root, _dirs, files in os.walk(SOURCE_DIR):
        for name in files:
            ext = os.path.splitext(name)[1].lower()
            if ext in EXTENSIONS:
                found.setdefault(ext, []).append(os.path.join(root, name))
    for ext in EXTENSIONS:
        if found.get(ext):
            if len(found[ext]) > 1:
                unreal.log_warning(f"Several {ext} files found, using the first: {found[ext]}")
            return found[ext][0]
    return None


def make_pipeline():
    pipeline = unreal.InterchangeGenericAssetsPipeline()

    meshes = pipeline.get_editor_property("common_meshes_properties")
    meshes.set_editor_property("force_all_mesh_as_type", unreal.InterchangeForceMeshType.IFMT_STATIC_MESH)

    mesh_pipeline = pipeline.get_editor_property("mesh_pipeline")
    mesh_pipeline.set_editor_property("import_static_meshes", True)
    mesh_pipeline.set_editor_property("import_skeletal_meshes", False)
    mesh_pipeline.set_editor_property("combine_static_meshes_behavior", unreal.InterchangeCombineStaticMeshesBehavior.VISIBLE_ONLY)

    pipeline.get_editor_property("animation_pipeline").set_editor_property("import_animations", False)
    return pipeline


def remove_excluded_geometry(mesh):
    """Deletes the polygons of any excluded material slot. Polygon groups follow slot order."""
    description = mesh.get_static_mesh_description(0)
    slots = [str(material.material_slot_name) for material in mesh.static_materials]
    removed = 0
    for index, slot in enumerate(slots):
        if slot not in EXCLUDED_SLOTS:
            continue
        group = unreal.PolygonGroupID(index)
        if not description.is_polygon_group_valid(group):
            continue
        for polygon in list(description.get_polygon_group_polygons(group)):
            description.delete_polygon(polygon)
            removed += 1
        unreal.log(f"Removed {slot} geometry from the mesh")
    if removed:
        mesh.build_from_static_mesh_descriptions([description])


def fix_materials():
    """Fixes the one imported material that does not compile.

    The interior's glass partitions come through as glTF transmission, which
    the importer turns into a thin-translucent material without the output
    node Unreal requires, so it fails to compile and shows the default grey.
    It becomes ordinary opaque; those few partitions lose their see-through.

    The exterior keeps the translucency the importer gives it for the windows.
    Its downside is that those parts cast no shadows.
    """
    library = unreal.MaterialEditingLibrary
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    for asset in registry.get_assets_by_path(DESTINATION, recursive=True):
        if asset.asset_class_path.asset_name != "Material":
            continue
        material = unreal.EditorAssetLibrary.load_asset(str(asset.package_name))
        if material.get_editor_property("shading_model") != unreal.MaterialShadingModel.MSM_THIN_TRANSLUCENT:
            continue
        material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
        material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
        library.recompile_material(material)
        unreal.log(f"{material.get_name()}: thin translucent -> opaque default lit")


def main():
    source = find_source()
    if source is None:
        raise RuntimeError(
            f"No {'/'.join(EXTENSIONS)} file under {SOURCE_DIR}. "
            "Download the model (see SourceArt/README.md) and extract it there.")
    unreal.log(f"Importing {source}")

    if unreal.EditorAssetLibrary.does_directory_exist(DESTINATION):
        unreal.EditorAssetLibrary.delete_directory(DESTINATION)

    pipeline = make_pipeline()
    params = unreal.ImportAssetParameters()
    params.set_editor_property("is_automated", True)
    params.set_editor_property("replace_existing", True)
    params.get_editor_property("override_pipelines").append(unreal.SoftObjectPath(pipeline.get_path_name()))

    manager = unreal.InterchangeManager.get_interchange_manager_scripted()
    source_data = unreal.InterchangeManager.create_source_data(source)
    if not manager.import_asset(DESTINATION, source_data, params):
        raise RuntimeError("Interchange refused the import; see the log above.")
    manager.wait_until_all_tasks_done(True)

    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    meshes = [a for a in registry.get_assets_by_path(DESTINATION, recursive=True)
              if a.asset_class_path.asset_name == "StaticMesh"]
    if not meshes:
        raise RuntimeError(f"The import made no static mesh under {DESTINATION}.")

    # Combining should leave one mesh. If not, keep the biggest as the body.
    def size_of(asset_data):
        mesh = unreal.EditorAssetLibrary.load_asset(str(asset_data.package_name))
        return mesh.get_bounding_box().max.distance(mesh.get_bounding_box().min)

    meshes.sort(key=size_of, reverse=True)
    if len(meshes) > 1:
        unreal.log_warning(f"{len(meshes)} meshes imported; using the largest as the body.")

    body_path = str(meshes[0].package_name)
    wanted_path = f"{DESTINATION}/{MESH_NAME}"
    if body_path != wanted_path:
        if not unreal.EditorAssetLibrary.rename_asset(body_path, wanted_path):
            raise RuntimeError(f"Could not rename {body_path} to {wanted_path}")

    mesh = unreal.EditorAssetLibrary.load_asset(wanted_path)
    remove_excluded_geometry(mesh)
    fix_materials()
    unreal.EditorAssetLibrary.save_directory(DESTINATION)

    size = mesh.get_bounding_box().max - mesh.get_bounding_box().min
    unreal.log(f"Imported {wanted_path}: {size.x / 100:.1f} x {size.y / 100:.1f} x {size.z / 100:.1f} m")
    if min(size.x, size.y) > 400.0:
        unreal.log_warning("The mesh is over 4 m wide: something besides the tram is in it, "
                           "and the tram will not sit centred on the track.")


main()
