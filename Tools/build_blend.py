"""Assemble the exported map as a Blender file, and render a preview of it.

Run `export_level.py` first. The Blender file links to the textures in `Export/Level/textures`, so keep it in
`Export/Level`. Props of one kind share one mesh, so an edit to one of them changes all.

Usage, with Blender's own Python:
    blender --background --python Tools/build_blend.py -- --preview yard
or with the `bpy` package:
    python Tools/build_blend.py --preview yard
"""
from __future__ import annotations

import argparse
import json
import logging
import math
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Quaternion, Vector

LOG = logging.getLogger("build_blend")
LEVEL = Path(__file__).resolve().parent.parent / "Export/Level"
# Turns the axes of glTF (Y up) into those of Blender (Z up).
AXES = Matrix(((1, 0, 0, 0), (0, 0, -1, 0), (0, 1, 0, 0), (0, 0, 0, 1)))


def import_glb(path: Path, collection: str) -> list[bpy.types.Object]:
    """Import a GLB file into a new collection and return its mesh objects."""
    before = set(bpy.data.objects)
    bpy.ops.import_scene.gltf(filepath=str(path))
    group = bpy.data.collections.new(collection)
    bpy.context.scene.collection.children.link(group)
    objects = [o for o in bpy.data.objects if o not in before]
    for item in objects:
        for owner in item.users_collection:
            owner.objects.unlink(item)
        group.objects.link(item)
    return [o for o in objects if o.type == "MESH"]


def place_props() -> int:
    """Put a copy of each prop at every place it has in the game, and return their number."""
    library = {o.name: o.data for o in import_glb(LEVEL / "props.glb", "Library")}
    for item in list(bpy.data.collections["Library"].objects):
        bpy.data.objects.remove(item)
    bpy.data.collections.remove(bpy.data.collections["Library"])
    group = bpy.data.collections.new("Props")
    bpy.context.scene.collection.children.link(group)
    props = json.loads((LEVEL / "placements.json").read_text(encoding="utf-8"))["props"]
    for prop in props:
        item = bpy.data.objects.new(prop["mesh"], library[prop["mesh"]])
        x, y, z, w = prop["rotation"]
        place = Matrix.LocRotScale(Vector(prop["position"]), Quaternion((w, x, y, z)), Vector.Fill(3, prop["scale"]))
        # The importer has already turned the mesh, so turn the placement on both sides.
        item.matrix_world = AXES @ place @ AXES.inverted()
        item.color = (*prop["tint"], 1)
        item["surface"], item["mode"] = prop["surface"], prop["mode"]
        group.objects.link(item)
    return len(props)


def add_light() -> None:
    """Add a low, warm afternoon sun and a blue sky."""
    sun = bpy.data.objects.new("Sun", bpy.data.lights.new("Sun", "SUN"))
    sun.data.energy, sun.data.color, sun.data.angle = 5, (1, 0.83, 0.64), 0.009
    sun.rotation_euler = (math.radians(58), 0, math.radians(-50))
    bpy.context.scene.collection.objects.link(sun)
    world = bpy.context.scene.world or bpy.data.worlds.new("Sky")
    bpy.context.scene.world = world
    world.use_nodes = True
    background = next(n for n in world.node_tree.nodes if n.type == "BACKGROUND")
    background.inputs["Color"].default_value = (0.42, 0.55, 0.75, 1)
    background.inputs["Strength"].default_value = 0.8


def render(view: str, path: Path) -> None:
    """Render one of the camera views that the browser game defines."""
    shot = json.loads((LEVEL / "gameplay.json").read_text(encoding="utf-8"))["views"][view]
    camera = bpy.data.objects.new("Preview", bpy.data.cameras.new("Preview"))
    bpy.context.scene.collection.objects.link(camera)
    eye, target = (AXES @ Vector(shot[k]) for k in ("position", "target"))
    camera.location, camera.rotation_euler = eye, (target - eye).to_track_quat("-Z", "Y").to_euler()
    camera.data.sensor_fit, camera.data.angle = "VERTICAL", math.radians(shot["fov"])
    scene = bpy.context.scene
    scene.camera, scene.render.engine = camera, "CYCLES"
    scene.cycles.samples, scene.cycles.use_denoising, scene.cycles.max_bounces = 24, True, 4
    scene.render.resolution_x, scene.render.resolution_y = 1280, 720
    scene.render.image_settings.file_format, scene.render.filepath = "JPEG", str(path)
    bpy.ops.render.render(write_still=True)


def main() -> None:
    """Read the command line and build the file."""
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--preview", help="also render this view of gameplay.json, for example yard")
    # Blender passes its own arguments too, and those for this script follow "--".
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:])
    logging.basicConfig(level=logging.INFO, format="%(levelname)s %(name)s: %(message)s")

    bpy.ops.wm.read_factory_settings(use_empty=True)
    import_glb(LEVEL / "map.glb", "Map")
    count = place_props()
    add_light()
    target = LEVEL / "Saltworks.blend"
    bpy.ops.wm.save_as_mainfile(filepath=str(target), relative_remap=True)
    LOG.info("Saved %s with %d props", target.name, count)
    if args.preview:
        render(args.preview, LEVEL / f"preview_{args.preview}.jpg")
        LOG.info("Rendered preview_%s.jpg", args.preview)


if __name__ == "__main__":
    main()
