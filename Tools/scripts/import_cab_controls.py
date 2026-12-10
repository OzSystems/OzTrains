"""Imports the G:link cab controls (Tools/scripts/blender/make_cab_controls.py), one mesh per
cab, into /Game/OzTrains/RollingStock/GLinkCab, and fits them to the tram.

    UnrealEditor-Cmd.exe OzTrains.uproject -run=pythonscript
        -script="Tools/scripts/import_cab_controls.py" -EnablePlugins=PythonScriptPlugin -unattended

The controls are modelled in the G:link model's own frame, so they go on the
tram as a fitting of its body (UOzRailVehicleModel::Fittings) with no placing.
If the tram (/Game/ThirdParty/GLinkTram/DA_GLinkTram) is imported, they are
added to it here; import_flexity2.ps1 -Tram GLinkTram adds them too.
"""

import os

import unreal

ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
SOURCE = os.path.join(ROOT, "SourceArt", "RollingStock", "GLinkCab", "cab_controls.glb")
DESTINATION = "/Game/OzTrains/RollingStock/GLinkCab"
NAMES = ("CabControlsFront", "CabControlsRear")
TRAM = "/Game/ThirdParty/GLinkTram/DA_GLinkTram"


def _set(obj, name, value):
    try:
        obj.set_editor_property(name, value)
    except Exception as error:  # Property names move between engine versions.
        unreal.log_warning(f"Could not set {name} on {obj.get_name()}: {error}")


if unreal.EditorAssetLibrary.does_directory_exist(DESTINATION):
    unreal.EditorAssetLibrary.delete_directory(DESTINATION)

pipeline = unreal.InterchangeGenericAssetsPipeline()
meshes = pipeline.get_editor_property("common_meshes_properties")
_set(meshes, "force_all_mesh_as_type", unreal.InterchangeForceMeshType.IFMT_STATIC_MESH)
_set(meshes, "bake_meshes", True)
mesh_pipeline = pipeline.get_editor_property("mesh_pipeline")
_set(mesh_pipeline, "import_static_meshes", True)
_set(mesh_pipeline, "combine_static_meshes_behavior", unreal.InterchangeCombineStaticMeshesBehavior.DO_NOT_COMBINE)
params = unreal.ImportAssetParameters()
params.set_editor_property("is_automated", True)
params.set_editor_property("replace_existing", True)
params.get_editor_property("override_pipelines").append(unreal.SoftObjectPath(pipeline.get_path_name()))
manager = unreal.InterchangeManager.get_interchange_manager_scripted()
manager.import_asset(DESTINATION, unreal.InterchangeManager.create_source_data(SOURCE), params)
manager.wait_until_all_tasks_done(True)

registry = unreal.AssetRegistryHelpers.get_asset_registry()
found = [unreal.load_asset(str(a.package_name)) for a in registry.get_assets_by_path(DESTINATION, recursive=True)
         if a.asset_class_path.asset_name == "StaticMesh"]
if not found:
    raise RuntimeError(f"Importing {SOURCE} made no static mesh")
fitted = []
for name in NAMES:
    mesh = next((m for m in found if name.lower() in m.get_name().lower()), None)
    if mesh is None:
        raise RuntimeError(f"No {name} among the imported meshes: {[m.get_name() for m in found]}")
    path = f"{DESTINATION}/SM_GLink{name}"
    if mesh.get_path_name().split(".")[0] != path:
        unreal.EditorAssetLibrary.rename_asset(mesh.get_path_name().split(".")[0], path)
        mesh = unreal.load_asset(path)
    nanite = mesh.get_editor_property("nanite_settings")
    nanite.enabled = False  # small, and its imported materials are not made for Nanite
    mesh.set_editor_property("nanite_settings", nanite)
    mesh.modify()
    unreal.EditorAssetLibrary.save_loaded_asset(mesh, False)
    box = mesh.get_bounding_box()
    unreal.log(f"IMPORTED {path}: x {box.min.x:.0f}..{box.max.x:.0f} y {box.min.y:.0f}..{box.max.y:.0f} z {box.min.z:.0f}..{box.max.z:.0f} cm")
    fitted.append(mesh)
unreal.EditorAssetLibrary.save_directory(DESTINATION)

tram = unreal.load_asset(TRAM) if unreal.EditorAssetLibrary.does_asset_exist(TRAM) else None
if tram is not None:
    tram.set_editor_property("fittings", fitted)
    unreal.EditorAssetLibrary.save_loaded_asset(tram)
    unreal.log(f"IMPORTED fitted to {TRAM}")
