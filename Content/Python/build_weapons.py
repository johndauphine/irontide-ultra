"""Import the rifle and the first-person arms into Unreal from the files in Export/Weapons.

Run Tools/export_weapon.py first. Then run this inside the editor, or from a command line:

    UnrealEditor-Cmd.exe IrontideUltra.uproject -ExecutePythonScript="Content/Python/build_weapons.py" -unattended

It replaces everything in /Game/IrontideWeapons. The meshes keep the axes that build_level.py explains, so the muzzle
points along -Y. URifleView turns them into the view.
"""
from __future__ import annotations

import json
import logging
from pathlib import Path

import unreal

from build_level import ASSETS, MATERIALS, TOOLS, UnrealHandler, import_files

LOG = logging.getLogger("build_weapons")
SOURCE = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())) / "Export/Weapons"
ROOT = "/Game/IrontideWeapons"
# Each kind of map: compression, whether it holds colours, and the matching sampler.
KINDS = {
    "color": (unreal.TextureCompressionSettings.TC_DEFAULT, True, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR),
    "normal": (unreal.TextureCompressionSettings.TC_NORMALMAP, False, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL),
    "orm": (unreal.TextureCompressionSettings.TC_MASKS, False, unreal.MaterialSamplerType.SAMPLERTYPE_MASKS),
}


def import_textures(files: list[Path], root: str = ROOT) -> dict[str, unreal.Texture2D]:
    """Import the texture maps and give each kind the right settings."""
    import_files(files, f"{root}/Textures")
    result = {}
    for file in files:
        texture = unreal.load_asset(f"{root}/Textures/{file.stem}")
        compression, srgb, _ = KINDS[file.stem.rsplit("_", 1)[1]]
        texture.set_editor_property("compression_settings", compression)
        texture.set_editor_property("srgb", srgb)
        texture.set_editor_property("flip_green_channel", file.stem.endswith("_normal"))  # The files are +Y up.
        result[file.stem] = texture
    return result


def make_material(name: str, stem: str, textures: dict[str, unreal.Texture2D], root: str = ROOT, two_sided: bool = False, skinned: bool = False) -> unreal.Material:
    """Make one plain material from a colour, a normal and an ORM map. Skinned meshes also carry shade in their vertex colours."""
    material = TOOLS.create_asset(name, f"{root}/Materials", unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("two_sided", two_sided)
    material.set_editor_property("used_with_skeletal_mesh", skinned)
    samples = {}
    for number, (kind, (_, _, sampler)) in enumerate(KINDS.items()):
        sample = MATERIALS.create_material_expression(material, unreal.MaterialExpressionTextureSample, -500, number * 300)
        sample.set_editor_property("texture", textures[f"{stem}_{kind}"])
        sample.set_editor_property("sampler_type", sampler)
        samples[kind] = sample
    for kind, output, target in (
        ("color", "RGB", unreal.MaterialProperty.MP_BASE_COLOR),
        ("normal", "RGB", unreal.MaterialProperty.MP_NORMAL),
        ("orm", "R", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION),
        ("orm", "G", unreal.MaterialProperty.MP_ROUGHNESS),
        ("orm", "B", unreal.MaterialProperty.MP_METALLIC),
    ):
        MATERIALS.connect_material_property(samples[kind], output, target)
    if skinned:
        vertex = MATERIALS.create_material_expression(material, unreal.MaterialExpressionVertexColor, -500, -250)
        product = MATERIALS.create_material_expression(material, unreal.MaterialExpressionMultiply, -200, -100)
        MATERIALS.connect_material_expressions(samples["color"], "RGB", product, "A")
        MATERIALS.connect_material_expressions(vertex, "", product, "B")
        MATERIALS.connect_material_property(product, "", unreal.MaterialProperty.MP_BASE_COLOR)
    MATERIALS.recompile_material(material)
    return material


def import_meshes(file: Path, materials: dict[str, unreal.Material]) -> int:
    """Import the meshes, without collision, and give them their materials. Return how many there are."""
    pipeline = unreal.InterchangeGenericAssetsPipeline()
    pipeline.material_pipeline.set_editor_property("import_materials", False)
    pipeline.material_pipeline.texture_pipeline.set_editor_property("import_textures", False)
    pipeline.mesh_pipeline.set_editor_property("combine_static_meshes_behavior", unreal.InterchangeCombineStaticMeshesBehavior.DO_NOT_COMBINE)
    pipeline.mesh_pipeline.set_editor_property("build_nanite", False)
    pipeline.mesh_pipeline.set_editor_property("collision", False)
    import_files([file], f"{ROOT}/Meshes", pipeline)
    count = 0
    for path in ASSETS.list_assets(f"{ROOT}/Meshes", recursive=True):
        mesh = unreal.load_asset(path)
        if not isinstance(mesh, unreal.StaticMesh):
            continue
        for index, slot in enumerate(mesh.static_materials):
            mesh.set_material(index, materials[str(slot.material_slot_name)])
        count += 1
    return count


def main() -> None:
    """Import everything."""
    logger = logging.getLogger("build_weapons")
    logger.setLevel(logging.INFO)
    logger.handlers = [UnrealHandler("build_weapons")]
    logger.propagate = False
    if not (SOURCE / "materials.json").exists():
        LOG.error("There is no export in %s. Run Tools/export_weapon.py first", SOURCE)
        return
    if ASSETS.does_directory_exist(ROOT):
        ASSETS.delete_directory(ROOT)
    textures = import_textures(sorted((SOURCE / "textures").glob("*.png")))
    entries = json.loads((SOURCE / "materials.json").read_text(encoding="utf-8"))
    # The sleeves of the arms are open at the end, so their material needs both sides.
    materials = {name: make_material(name, entry["textures"], textures, two_sided=entry["textures"] == "glove") for name, entry in entries.items()}
    count = import_meshes(SOURCE / "carbine.glb", materials)
    ASSETS.save_directory(ROOT, only_if_is_dirty=False, recursive=True)
    LOG.info("Imported %d meshes, %d materials and %d textures", count, len(materials), len(textures))


if __name__ == "__main__":
    main()
