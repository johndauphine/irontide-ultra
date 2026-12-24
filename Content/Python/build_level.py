"""Build the Saltworks map in Unreal from the files in Export/Level.

Run Tools/export_level.py first. Then run this inside the editor, or from a command line:

    UnrealEditor-Cmd.exe IrontideUltra.uproject -ExecutePythonScript="Content/Python/build_level.py" -unattended

It replaces everything in /Game/Irontide. Work that is done by hand on the map belongs in another folder or in this
script, or the next run removes it.

The files use the axes of glTF: metres, Y up, right-handed. Unreal uses centimetres, Z up, left-handed. Swapping Y and
Z does both changes of axes, because the swap also mirrors.
"""
from __future__ import annotations

import json
import logging
import math
from collections import defaultdict
from pathlib import Path

import unreal

LOG = logging.getLogger("build_level")
SOURCE = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())) / "Export/Level"
ROOT = "/Game/Irontide"
MAP = f"{ROOT}/Saltworks"
UNITS = 100.0  # Centimetres in a metre.
BOUNDS_TOLERANCE = 2.0  # Centimetres by which an imported mesh may differ from the source.

ASSETS = unreal.EditorAssetLibrary
MATERIALS = unreal.MaterialEditingLibrary
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()


class UnrealHandler(logging.Handler):
    """Sends Python's log messages to the output log of the editor, with the name of the script in front."""

    def __init__(self, script: str) -> None:
        super().__init__()
        self.script = script

    def emit(self, record: logging.LogRecord) -> None:
        text = f"{self.script}: {record.getMessage()}"
        if record.levelno >= logging.ERROR:
            unreal.log_error(text)
        elif record.levelno >= logging.WARNING:
            unreal.log_warning(text)
        else:
            unreal.log(text)


def read(name: str) -> dict:
    """Read one of the exported JSON files."""
    return json.loads((SOURCE / name).read_text(encoding="utf-8"))


def place(point: list[float]) -> unreal.Vector:
    """Convert a position."""
    x, y, z = point
    return unreal.Vector(x * UNITS, z * UNITS, y * UNITS)


def turn(rotation: list[float]) -> unreal.Rotator:
    """Convert a quaternion (x, y, z, w). The mirror turns every rotation around."""
    x, y, z, w = rotation
    return unreal.Quat(-x, -z, -y, w).rotator()


# ---------------------------------------------------------------------------------------------------------------------
# Assets


def import_files(files: list[Path], folder: str, pipeline: unreal.Object | None = None) -> None:
    """Import files into a folder and wait for the result."""
    tasks = []
    for file in files:
        task = unreal.AssetImportTask()
        task.filename, task.destination_path = str(file), folder
        task.automated, task.replace_existing, task.save, task.async_ = True, True, False, False
        if pipeline:
            options = unreal.InterchangePipelineStackOverride()
            options.add_pipeline(pipeline)
            task.options = options
        tasks.append(task)
    TOOLS.import_asset_tasks(tasks)


def import_textures() -> dict[str, unreal.Texture2D]:
    """Import all texture maps and give each kind the right settings."""
    folder = f"{ROOT}/Textures"
    import_files(sorted((SOURCE / "textures").glob("*.png")), folder)
    result = {}
    for file in (SOURCE / "textures").glob("*.png"):
        texture = unreal.load_asset(f"{folder}/{file.stem}")
        if not texture:
            LOG.error("Texture %s was not imported", file.name)
            continue
        kind = file.stem.rsplit("_", 1)[1]
        if kind == "normal":
            texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
            texture.set_editor_property("srgb", False)
            texture.set_editor_property("flip_green_channel", True)  # The files are +Y up, as in OpenGL.
        elif kind in ("orm", "height"):
            texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
            texture.set_editor_property("srgb", False)
        result[file.stem] = texture
    LOG.info("Imported %d textures", len(result))
    return result


def master_material(mode: str, textures: dict[str, unreal.Texture2D]) -> unreal.Material:
    """Make the parent of all materials of one blend mode: opaque, mask or blend."""
    material = TOOLS.create_asset(f"M_Level_{mode}", f"{ROOT}/Materials", unreal.Material, unreal.MaterialFactoryNew())
    if mode == "mask":
        material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
        material.set_editor_property("two_sided", True)
        material.set_editor_property("opacity_mask_clip_value", 0.45)
    elif mode == "blend":
        material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
        material.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    # Props are drawn as instances.
    material.set_editor_property("used_with_instanced_static_meshes", True)
    material.set_editor_property("used_with_nanite", True)

    def node(kind: type, x: int, y: int) -> unreal.MaterialExpression:
        return MATERIALS.create_material_expression(material, kind, x, y)

    def sample(name: str, kind: str, sampler: unreal.MaterialSamplerType, y: int) -> unreal.MaterialExpression:
        result = node(unreal.MaterialExpressionTextureSampleParameter2D, -900, y)
        result.set_editor_property("parameter_name", name)
        result.set_editor_property("texture", textures[f"cut00_{kind}"])
        result.set_editor_property("sampler_type", sampler)
        return result

    def multiply(a: tuple, b: tuple, x: int, y: int) -> unreal.MaterialExpression:
        result = node(unreal.MaterialExpressionMultiply, x, y)
        MATERIALS.connect_material_expressions(*a, result, "A")
        MATERIALS.connect_material_expressions(*b, result, "B")
        return result

    color = sample("Color", "color", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -400)
    normal = sample("Normal", "normal", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, 0)
    orm = sample("ORM", "orm", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS, 400)
    vertex = node(unreal.MaterialExpressionVertexColor, -900, -650)
    tint = node(unreal.MaterialExpressionPerInstanceCustomData3Vector, -900, -850)
    tint.set_editor_property("data_index", 0)
    tint.set_editor_property("const_default_value", unreal.LinearColor(1, 1, 1, 1))

    base = multiply((color, "RGB"), (vertex, ""), -500, -400)
    base = multiply((base, ""), (tint, ""), -250, -400)
    MATERIALS.connect_material_property(base, "", unreal.MaterialProperty.MP_BASE_COLOR)
    MATERIALS.connect_material_property(normal, "RGB", unreal.MaterialProperty.MP_NORMAL)
    MATERIALS.connect_material_property(orm, "R", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)
    MATERIALS.connect_material_property(orm, "G", unreal.MaterialProperty.MP_ROUGHNESS)
    MATERIALS.connect_material_property(orm, "B", unreal.MaterialProperty.MP_METALLIC)
    if mode == "mask":
        MATERIALS.connect_material_property(color, "A", unreal.MaterialProperty.MP_OPACITY_MASK)
    elif mode == "blend":
        opacity = multiply((color, "A"), (vertex, "A"), -500, -150)
        MATERIALS.connect_material_property(opacity, "", unreal.MaterialProperty.MP_OPACITY)
    MATERIALS.recompile_material(material)
    return material


def glass_material() -> unreal.Material:
    """Make the dark window glass, which has no textures."""
    material = TOOLS.create_asset("M_Glass", f"{ROOT}/Materials", unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property("two_sided", True)
    material.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    color = MATERIALS.create_material_expression(material, unreal.MaterialExpressionConstant3Vector, -400, 0)
    color.set_editor_property("constant", unreal.LinearColor(0.04, 0.056, 0.05, 1))
    MATERIALS.connect_material_property(color, "", unreal.MaterialProperty.MP_BASE_COLOR)
    for value, target, y in ((0.18, unreal.MaterialProperty.MP_ROUGHNESS, 150), (0.38, unreal.MaterialProperty.MP_OPACITY, 300)):
        number = MATERIALS.create_material_expression(material, unreal.MaterialExpressionConstant, -400, y)
        number.set_editor_property("r", value)
        MATERIALS.connect_material_property(number, "", target)
    MATERIALS.recompile_material(material)
    return material


def make_materials(textures: dict[str, unreal.Texture2D]) -> dict[str, unreal.MaterialInterface]:
    """Make one material instance for each material of the export."""
    masters = {mode: master_material(mode, textures) for mode in ("opaque", "mask", "blend")}
    result = {}
    for name, entry in read("materials.json").items():
        if not entry["textures"]:
            result[name] = glass_material()
            continue
        instance = TOOLS.create_asset(name.replace("M_", "MI_", 1), f"{ROOT}/Materials", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        MATERIALS.set_material_instance_parent(instance, masters[entry["mode"]])
        for parameter, kind in (("Color", "color"), ("Normal", "normal"), ("ORM", "orm")):
            MATERIALS.set_material_instance_texture_parameter_value(instance, parameter, textures[f"{entry['textures']}_{kind}"])
        result[name] = instance
    LOG.info("Made %d materials", len(result))
    return result


def import_meshes(materials: dict[str, unreal.MaterialInterface]) -> dict[str, unreal.StaticMesh]:
    """Import the meshes of the map and of the props, and give them the materials made here."""
    pipeline = unreal.InterchangeGenericAssetsPipeline()
    pipeline.material_pipeline.set_editor_property("import_materials", False)
    pipeline.material_pipeline.texture_pipeline.set_editor_property("import_textures", False)
    pipeline.mesh_pipeline.set_editor_property("combine_static_meshes_behavior", unreal.InterchangeCombineStaticMeshesBehavior.DO_NOT_COMBINE)
    pipeline.mesh_pipeline.set_editor_property("build_nanite", True)
    pipeline.mesh_pipeline.set_editor_property("collision", False)
    folder = f"{ROOT}/Meshes"
    import_files([SOURCE / "map.glb", SOURCE / "props.glb"], folder, pipeline)

    result = {}
    for path in ASSETS.list_assets(folder, recursive=True):
        mesh = unreal.load_asset(path)
        if not isinstance(mesh, unreal.StaticMesh):
            continue
        translucent = False
        for index, slot in enumerate(mesh.static_materials):
            name = str(slot.material_slot_name)
            if name not in materials:
                LOG.error("%s has the unknown material slot %s", mesh.get_name(), name)
                continue
            mesh.set_material(index, materials[name])
            translucent |= materials[name].get_blend_mode() == unreal.BlendMode.BLEND_TRANSLUCENT
        # Bullets and feet meet the drawn surface itself. That costs more than simple shapes, but nothing is left out.
        body = mesh.get_editor_property("body_setup")
        body.set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
        settings = mesh.get_editor_property("nanite_settings")
        settings.enabled = not translucent  # Nanite cannot draw these.
        # Collision uses the simplified copy that Nanite keeps, so that copy needs all triangles.
        settings.fallback_target = unreal.NaniteFallbackTarget.PERCENT_TRIANGLES
        settings.fallback_percent_triangles = 1
        # This builds the mesh again. Without that, the navigation does not see the collision set above.
        unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem).set_nanite_settings(mesh, settings, True)
        result[mesh.get_name()] = mesh
    LOG.info("Imported %d meshes", len(result))
    return result


def check_axes(meshes: dict[str, unreal.StaticMesh], bounds: dict[str, dict]) -> None:
    """Compare the imported props with the source, so that a mirrored or turned import does not go unseen."""
    wrong = []
    for name, expected in bounds.items():
        if name not in meshes:
            wrong.append(f"{name} is missing")
            continue
        box = meshes[name].get_bounding_box()
        low, high = place(expected["min"]), place(expected["max"])
        off = max(abs(a - b) for a, b in zip((*box.min.to_tuple(), *box.max.to_tuple()), (*low.to_tuple(), *high.to_tuple())))
        if off > BOUNDS_TOLERANCE:
            wrong.append(f"{name} is off by {off:.1f} cm")
    if wrong:
        LOG.error("%d of %d props differ from the source: %s", len(wrong), len(bounds), "; ".join(wrong[:10]))
    else:
        LOG.info("All %d props have the right size and direction", len(bounds))


# ---------------------------------------------------------------------------------------------------------------------
# Map


def spawn(kind: type, position: unreal.Vector, rotation: unreal.Rotator | None = None, label: str = "") -> unreal.Actor:
    """Add an actor to the open map."""
    actor = unreal.get_editor_subsystem(unreal.EditorActorSubsystem).spawn_actor_from_class(kind, position, rotation or unreal.Rotator())
    if label:
        actor.set_actor_label(label)
    return actor


def add_map(meshes: dict[str, unreal.StaticMesh]) -> None:
    """Add the buildings, the ground, the decals and the glass. Their positions are part of the meshes."""
    for name in sorted(meshes):
        if not name.startswith(("SM_arch_", "SM_ground_", "SM_decal_", "SM_glass_")):
            continue
        component = spawn(unreal.StaticMeshActor, unreal.Vector(), label=name).static_mesh_component
        component.set_static_mesh(meshes[name])
        if name.startswith("SM_decal_"):
            # A profile replaces the collision of the mesh. The setting alone is lost when the map is loaded.
            component.set_collision_profile_name("NoCollision")
            component.set_editor_property("can_ever_affect_navigation", False)
            component.set_cast_shadow(False)


def add_props(meshes: dict[str, unreal.StaticMesh], props: list[dict]) -> None:
    """Add all props, grouped by mesh."""
    groups = defaultdict(lambda: ([], []))
    for prop in props:
        places, tints = groups[prop["mesh"]]
        size = prop["scale"]
        places.append(unreal.Transform(place(prop["position"]), turn(prop["rotation"]), unreal.Vector(size, size, size)))
        tints.append(unreal.LinearColor(*prop["tint"], 1))
    field = spawn(unreal.PropField, unreal.Vector(), label="Props")
    for name, (places, tints) in sorted(groups.items()):
        if name in meshes:
            field.add_props(meshes[name], places, tints)
    LOG.info("Placed %d props of %d kinds", len(props), len(groups))


def add_gameplay(data: dict) -> None:
    """Add the start of the player, the places where soldiers arrive, and the area in which they can walk."""
    start = data["spawn"]
    yaw = math.degrees(math.atan2(-math.cos(start["yaw"]), -math.sin(start["yaw"])))
    spawn(unreal.PlayerStart, place(start["position"]) + unreal.Vector(0, 0, 100), unreal.Rotator(roll=0, pitch=0, yaw=yaw), "PlayerStart")
    for number, point in enumerate(data["enemy"]):
        spawn(unreal.TargetPoint, place(point), label=f"SoldierSpawn_{number:02d}")
    x0, x1, z0, z1 = data["bounds"]
    volume = spawn(unreal.NavMeshBoundsVolume, unreal.Vector((x0 + x1) / 2 * UNITS, (z0 + z1) / 2 * UNITS, 500), label="Navigation")
    # The volume starts as a cube of 200 cm.
    volume.set_actor_scale3d(unreal.Vector((x1 - x0) / 2, (z1 - z0) / 2, 7))


def add_light() -> None:
    """Add a low afternoon sun, the sky, haze and a steady exposure."""
    sun = spawn(unreal.DirectionalLight, unreal.Vector(0, 0, 3000), unreal.Rotator(roll=0, pitch=-32, yaw=140), "Sun")
    light = sun.light_component
    light.set_mobility(unreal.ComponentMobility.MOVABLE)
    light.set_editor_property("intensity", 9.0)
    light.set_editor_property("use_temperature", True)
    light.set_editor_property("temperature", 5000.0)
    light.set_editor_property("atmosphere_sun_light", True)
    spawn(unreal.SkyAtmosphere, unreal.Vector(), label="Sky")
    ambient = spawn(unreal.SkyLight, unreal.Vector(0, 0, 3000), label="SkyLight").light_component
    ambient.set_mobility(unreal.ComponentMobility.MOVABLE)
    ambient.set_editor_property("real_time_capture", True)
    ambient.set_editor_property("intensity", 2.0)  # Soldiers in the shade must stay visible.
    fog = spawn(unreal.ExponentialHeightFog, unreal.Vector(0, 0, 0), label="Haze").component
    fog.set_editor_property("fog_density", 0.012)
    effects = spawn(unreal.PostProcessVolume, unreal.Vector(), label="Exposure")
    effects.set_editor_property("unbound", True)
    settings = effects.get_editor_property("settings")
    for name, value in (("auto_exposure_min_brightness", 0.6), ("auto_exposure_max_brightness", 1.6), ("local_exposure_shadow_contrast_scale", 0.65)):
        settings.set_editor_property(f"override_{name}", True)
        settings.set_editor_property(name, value)
    effects.set_editor_property("settings", settings)


def main() -> None:
    """Import everything and build the map."""
    logger = logging.getLogger("build_level")
    logger.setLevel(logging.INFO)
    logger.handlers = [UnrealHandler("build_level")]
    logger.propagate = False
    if not (SOURCE / "materials.json").exists():
        LOG.error("There is no export in %s. Run Tools/export_level.py first", SOURCE)
        return

    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    # Close the map, so that its assets can be replaced.
    unreal.EditorLoadingAndSavingUtils.new_blank_map(False)
    if ASSETS.does_directory_exist(ROOT):
        ASSETS.delete_directory(ROOT)
    placements = read("placements.json")
    meshes = import_meshes(make_materials(import_textures()))
    check_axes(meshes, placements["bounds"])
    ASSETS.save_directory(ROOT, only_if_is_dirty=False, recursive=True)

    levels.new_level(MAP)
    add_map(meshes)
    add_props(meshes, placements["props"])
    add_gameplay(read("gameplay.json"))
    add_light()
    levels.save_current_level()
    LOG.info("Saved %s", MAP)


if __name__ == "__main__":
    main()
