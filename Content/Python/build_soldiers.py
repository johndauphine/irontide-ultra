"""Import the soldier into Unreal from the files in Export/Soldiers.

Run Tools/export_soldier.py first. Then run this inside the editor, or from a command line:

    UnrealEditor-Cmd.exe IrontideUltra.uproject -ExecutePythonScript="Content/Python/build_soldiers.py" -unattended

It replaces everything in /Game/IrontideSoldiers. ASoldier and USoldierAnim load the assets by the names that this script
gives them: SK_rifleman, and one animation for each loop.
"""
from __future__ import annotations

import json
import logging
from pathlib import Path

import unreal

from build_level import ASSETS, UnrealHandler, import_files
from build_weapons import import_textures, make_material

LOG = logging.getLogger("build_soldiers")
SOURCE = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())) / "Export/Soldiers"
ROOT = "/Game/IrontideSoldiers"
MODELS = f"{ROOT}/Models"
MESH = "SK_rifleman"
LOOPS = ("Idle", "Forward", "Backward", "Left", "Right", "Sprint")


def import_model(file: Path) -> dict[type, list]:
    """Import the mesh with its skeleton, physics asset and animations. Return the assets by type."""
    pipeline = unreal.InterchangeGenericAssetsPipeline()
    pipeline.material_pipeline.set_editor_property("import_materials", False)
    pipeline.material_pipeline.texture_pipeline.set_editor_property("import_textures", False)
    pipeline.mesh_pipeline.set_editor_property("import_skeletal_meshes", True)
    pipeline.mesh_pipeline.set_editor_property("create_physics_asset", True)
    pipeline.animation_pipeline.set_editor_property("import_animations", True)
    import_files([file], MODELS, pipeline)
    result: dict[type, list] = {unreal.SkeletalMesh: [], unreal.AnimSequence: [], unreal.PhysicsAsset: []}
    for path in ASSETS.list_assets(MODELS, recursive=True):
        asset = unreal.load_asset(path)
        if type(asset) in result:
            result[type(asset)].append(asset)
    return result


def rename(asset: unreal.Object, name: str) -> None:
    """Give an asset the name that the game looks for."""
    if asset.get_path_name() != f"{MODELS}/{name}.{name}" and not ASSETS.rename_loaded_asset(asset, f"{MODELS}/{name}"):
        LOG.error("Cannot rename %s to %s", asset.get_path_name(), name)


def dress(mesh: unreal.SkeletalMesh, materials: dict[str, unreal.Material]) -> None:
    """Give the mesh its materials."""
    slots = mesh.get_editor_property("materials")
    for slot in slots:
        slot.set_editor_property("material_interface", materials[str(slot.get_editor_property("material_slot_name"))])
    mesh.set_editor_property("materials", slots)


def main() -> None:
    """Import everything."""
    logger = logging.getLogger("build_soldiers")
    logger.setLevel(logging.INFO)
    logger.handlers = [UnrealHandler("build_soldiers")]
    logger.propagate = False
    if not (SOURCE / "materials.json").exists():
        LOG.error("There is no export in %s. Run Tools/export_soldier.py first", SOURCE)
        return
    if ASSETS.does_directory_exist(ROOT):
        ASSETS.delete_directory(ROOT)
    textures = import_textures(sorted((SOURCE / "textures").glob("*.png")), ROOT)
    entries = json.loads((SOURCE / "materials.json").read_text(encoding="utf-8"))
    # Straps, collars and some gun parts are single sheets, so all materials show both sides.
    materials = {name: make_material(name, entry["textures"], textures, ROOT, two_sided=True, skinned=True) for name, entry in entries.items()}

    assets = import_model(SOURCE / "rifleman.glb")
    if len(assets[unreal.SkeletalMesh]) != 1 or not assets[unreal.PhysicsAsset]:
        LOG.error("Expected one skeletal mesh and a physics asset, got %s", {kind.__name__: len(found) for kind, found in assets.items()})
        return
    mesh = assets[unreal.SkeletalMesh][0]
    dress(mesh, materials)
    rename(mesh, MESH)
    for loop in LOOPS:
        matches = [a for a in assets[unreal.AnimSequence] if a.get_name() == loop or a.get_name().endswith(f"_{loop}")]
        if len(matches) == 1:
            rename(matches[0], loop)
        else:
            LOG.error("Expected one animation for %s, got %d", loop, len(matches))
    ASSETS.save_directory(ROOT, only_if_is_dirty=False, recursive=True)
    LOG.info("Imported %s with %d animations and %d materials", MESH, len(assets[unreal.AnimSequence]), len(materials))


if __name__ == "__main__":
    main()
