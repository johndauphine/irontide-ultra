"""Convert the Saltworks map of the browser game to files that Blender and Unreal Engine can import.

The result goes to `Export/Level`, which Git ignores because this tool can write it again:

    map.glb          buildings, ground, decals and glass, cut into cells so that the engine can hide unseen ones
    props.glb        one mesh for each kind of prop, at the origin
    placements.json  where each prop stands
    materials.json   the textures and the blend mode of each material
    gameplay.json    spawns, cover, objectives, ladders and collision surfaces, as in the browser game
    textures/        colour, normal, height and ORM (occlusion, roughness, metal) maps

Everything keeps the axes of glTF: metres, Y up. Importers of glTF convert this on their own, but code that reads the
JSON files must convert it.

The browser game's shaders add worn paint, dirt, puddles and rust that are not part of the textures. For the Unreal
material, the name of a building material says which surface shows through (`M_arch_paint_over_rust`), and the alpha of
the vertex colour says how damaged the top surface is.

Usage (Python packages: numpy, pillow. Node.js packages: npm install):
    python Tools/export_level.py --source ../irontide
"""
from __future__ import annotations

import argparse
import json
import logging
import math
import shutil
import subprocess
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image

from glb import GlbWriter

LOG = logging.getLogger("export_level")
ROOT = Path(__file__).resolve().parent.parent
TYPES = {"pos": ("<i2", 4), "nor": ("i1", 4), "uv": ("<f4", 2), "col": ("u1", 4), "lay": ("u1", 4)}
FLAGS = {0: "", 1: "_window", 2: "_twotone"}
MAP_BATCHES = ("arch", "ground", "decal", "glass")
# The drawn wall around the low roof of the pump house runs across the top of its stairs. The browser game never noticed,
# because its separate collision mesh has a gap there. Unreal collides with the drawn wall, so the gap is cut into it.
STAIR_GAP = ((-27.4, 2.97, -11.1), (-26.8, 4.1, -7.2))
STAIR_GAP_LAYERS = {"brick", "trim", "concrete"}  # Everything else there belongs to the stairs or the roof.
WALL_ENDS = {"x": (-27.28, -27.0), "y": (3.0, 3.92)}  # The wall is hollow, so each side of the gap needs an end face.
GROUND_TILE = 3.2  # Metres that one copy of the asphalt covers, from the ground shader of the browser game.


class Level:
    """The decoded geometry of the browser game."""

    def __init__(self, source: Path, work: Path) -> None:
        self.info = json.loads((source / "public/assets/level/scene.json").read_text(encoding="utf-8"))
        self.batches = {}
        self.materials: dict[str, dict] = {}
        self.bounds: dict[str, dict] = {}  # Filled by write_props.
        self.gap_closed = False  # Whether the wall at the pump house stairs has its end faces.
        for batch in self.info["batches"]:
            name = batch["name"]
            streams = {k: np.fromfile(work / f"{name}.{k}", t).reshape(-1, n) for k, (t, n) in TYPES.items()}
            self.batches[name] = (batch["items"], streams, np.fromfile(work / f"{name}.index", "<u4"))

    def material(self, glb: GlbWriter, batch: str, layer: int, under: int, flag: int) -> int:
        """Return the glTF material of one combination of surface, surface below and shading flag."""
        if batch == "glass":
            return glb.material({"name": "M_glass", "doubleSided": True, "alphaMode": "BLEND", "pbrMetallicRoughness": {
                "baseColorFactor": [0.04, 0.056, 0.05, 0.38], "metallicFactor": 0, "roughnessFactor": 0.18}})
        layers = self.info["layers"]
        if batch in ("prop", "cut", "decal"):
            texture = f"{'cut' if batch == 'decal' else batch}{layer:02d}"
            name = f"M_{batch}_{layer:02d}"
        else:
            texture = f"arch{layer:02d}"
            name = f"M_arch_{layers[layer]}" + (f"_over_{layers[under]}" if under != layer else "") + FLAGS[flag]
        if batch == "ground":
            name = "M_ground"
        definition = {
            "name": name, "normalTexture": glb.texture(f"textures/{texture}_normal.png"),
            "occlusionTexture": glb.texture(f"textures/{texture}_orm.png"),
            "pbrMetallicRoughness": {
                "baseColorTexture": glb.texture(f"textures/{texture}_color.png"),
                "metallicRoughnessTexture": glb.texture(f"textures/{texture}_orm.png"),
            },
        }
        if batch == "cut":
            definition |= {"alphaMode": "MASK", "alphaCutoff": 0.45, "doubleSided": True}
        elif batch == "decal":
            definition |= {"alphaMode": "BLEND"}
        return glb.material(definition)

    def primitives(self, glb: GlbWriter, batch: str, number: int) -> list[dict]:
        """Return one geometry, split by material."""
        items, streams, indices = self.batches[batch]
        item = items[number]
        (first, count), (start, length) = item["v"], item["i"]
        part = {k: v[first:first + count] for k, v in streams.items()}
        triangles = indices[start:start + length].reshape(-1, 3)

        position = (part["pos"][:, :3] * item["s"] + np.array(item["o"])).astype("<f4")
        normal = part["nor"][:, :3].astype("<f4")
        normal /= np.maximum(np.linalg.norm(normal, axis=1, keepdims=True), 1e-6)
        uv = part["uv"].astype("<f4")
        if batch == "ground":  # The browser game derives these from the place in the world.
            uv = position[:, [0, 2]] / GROUND_TILE
        # The file holds square roots with a range of 0 to 2. Vertex colours in Unreal end at 1.
        root = part["col"].astype("<f4") / 255
        color = np.concatenate([np.minimum(root[:, :3] ** 2 * 2, 1), root[:, 3:] ** 2], 1).astype("<f4")
        if batch == "cut":
            color[:, 3] = 1  # Alpha would change the cut-out here.

        # All corners of a triangle share their surface numbers, so the first corner is enough.
        key = part["lay"][triangles[:, 0]][:, [0, 1, 3]]
        result = []
        for layer, under, flag in np.unique(key, axis=0).tolist():
            chosen = triangles[(key == (layer, under, flag)).all(1)]
            used, compact = np.unique(chosen, return_inverse=True)
            attributes = {"POSITION": position[used], "NORMAL": normal[used], "TEXCOORD_0": uv[used], "COLOR_0": color[used]}
            index = compact.astype("<u4").ravel()
            if batch == "arch" and layer == under and self.info["layers"][layer] in STAIR_GAP_LAYERS:
                attributes, index, cut = cut_box(attributes, index, *STAIR_GAP)
                if cut and self.info["layers"][layer] == "brick" and position[:, 0].max() > WALL_ENDS["x"][0] and not self.gap_closed:
                    attributes, index = close_wall_ends(attributes, index)
                    self.gap_closed = True
                if not len(index):
                    continue
            result.append({"material": self.material(glb, batch, layer, under, flag), "attributes": attributes, "index": index})
        return result

    def write_map(self, path: Path) -> None:
        """Write everything that stands still and is not a prop."""
        glb = GlbWriter("irontide-ultra export_level.py")
        for batch in MAP_BATCHES:
            for number in range(len(self.batches[batch][0])):
                # Positions hold the place in the world, so an importer that drops node transforms does no harm.
                glb.mesh(f"SM_{batch}_{number:02d}", self.primitives(glb, batch, number))
        glb.write(path)
        self.note_materials(glb)
        LOG.info("Wrote %s with %d meshes and %d materials", path.name, len(glb.doc["meshes"]), len(glb.doc["materials"]))

    def write_props(self, path: Path) -> None:
        """Write the finest version of each kind of prop. Unreal makes its own levels of detail."""
        glb = GlbWriter("irontide-ultra export_level.py")
        for kind in self.info["kinds"]:
            parts = [p for batch, number in kind["lods"][0].items() for p in self.primitives(glb, batch, number)]
            glb.mesh(f"SM_{kind['name']}", parts)
            # The sizes in the browser game's file belong to the models before they were simplified, so measure again.
            corners = np.concatenate([p["attributes"]["POSITION"] for p in parts])
            self.bounds[f"SM_{kind['name']}"] = {"min": corners.min(0).tolist(), "max": corners.max(0).tolist()}
        glb.write(path)
        self.note_materials(glb)
        LOG.info("Wrote %s with %d meshes and %d materials", path.name, len(glb.doc["meshes"]), len(glb.doc["materials"]))

    def note_materials(self, glb: GlbWriter) -> None:
        """Remember the kind and the textures of each material, for engines that build their own materials."""
        for material in glb.doc["materials"]:
            mode = material.get("alphaMode", "OPAQUE").lower()
            texture = material.get("normalTexture")
            uri = glb.doc["images"][texture["index"]]["uri"] if texture else None
            self.materials[material["name"]] = {"mode": mode, "textures": Path(uri).name.removesuffix("_normal.png") if uri else None}

    def write_placements(self, path: Path) -> None:
        """Write the place of each prop. Rotations are quaternions (x, y, z, w)."""
        modes = ("static", "movable", "explosive")
        props = []
        for kind, x, y, z, yaw, pitch, roll, scale, r, g, b, mode in self.info["instances"]:
            entry = self.info["kinds"][kind]
            props.append({
                "mesh": f"SM_{entry['name']}", "surface": entry["surface"], "mode": modes[mode], "position": [x, y, z],
                "rotation": [round(v, 6) for v in quaternion(yaw, pitch, roll)], "scale": scale, "tint": [r, g, b],
            })
        # The size of each mesh lets an importer check that it turned the axes the right way.
        path.write_text(json.dumps({"units": "metres, Y up", "bounds": self.bounds, "props": props}, indent=1) + "\n", encoding="utf-8", newline="\n")
        LOG.info("Wrote %s with %d props", path.name, len(props))


def cut_box(attributes: dict[str, np.ndarray], index: np.ndarray, low: tuple, high: tuple) -> tuple[dict[str, np.ndarray], np.ndarray, int]:
    """Remove the part of a mesh inside a box. Return the attributes, the index and the number of triangles that changed."""
    names = list(attributes)
    widths = np.cumsum([attributes[n].shape[1] for n in names])[:-1]
    corners = np.concatenate([attributes[n] for n in names], 1).astype("f8")  # The position comes first.
    triangles = index.reshape(-1, 3)
    position = corners[triangles][..., :3]
    touched = ((position.max(1) > low) & (position.min(1) < high)).all(1)
    if not touched.any():
        return attributes, index, 0

    pieces = []
    for triangle in corners[triangles[touched]]:
        inside = list(triangle)
        # Each side of the box splits off what lies beyond it. What is left in the end lies in the box and goes away.
        for axis in range(3):
            for limit, sign in ((low[axis], 1), (high[axis], -1)):
                inside, outside = split(inside, axis, limit, sign)
                pieces += [(outside[0], outside[k], outside[k + 1]) for k in range(1, len(outside) - 1)]
    added = np.array(pieces).reshape(-1, corners.shape[1])
    index = np.concatenate([triangles[~touched].ravel(), np.arange(len(added)) + len(corners)]).astype("<u4")
    used, index = np.unique(index, return_inverse=True)
    streams = np.split(np.concatenate([corners, added])[used].astype("<f4"), widths, 1)
    return dict(zip(names, streams)), index.astype("<u4").ravel(), int(touched.sum())


def split(polygon: list[np.ndarray], axis: int, limit: float, sign: int) -> tuple[list[np.ndarray], list[np.ndarray]]:
    """Split a convex polygon at a plane. Return the part on the side that `sign` points to, then the other part."""
    kept, rest = [], []
    for a, b in zip(polygon, polygon[1:] + polygon[:1]):
        da, db = sign * (a[axis] - limit), sign * (b[axis] - limit)
        if da >= 0:
            kept.append(a)
        if da <= 0:
            rest.append(a)
        if da * db < 0:
            middle = a + (b - a) * da / (da - db)
            kept.append(middle)
            rest.append(middle)
    return (kept if len(kept) > 2 else []), (rest if len(rest) > 2 else [])


def close_wall_ends(attributes: dict[str, np.ndarray], index: np.ndarray) -> tuple[dict[str, np.ndarray], np.ndarray]:
    """Add the two faces of the wall that look into the gap at the pump house stairs."""
    (x0, x1), (y0, y1) = WALL_ENDS["x"], WALL_ENDS["y"]
    count = len(attributes["POSITION"])
    color = np.median(attributes["COLOR_0"], 0)
    extra = {name: [] for name in attributes}
    faces = []
    for number, (z, way) in enumerate(((STAIR_GAP[0][2], 1), (STAIR_GAP[1][2], -1))):
        for x, y in ((x0, y0), (x1, y0), (x1, y1), (x0, y1)):
            extra["POSITION"].append((x, y, z))
            extra["NORMAL"].append((0, 0, way))
            extra["TEXCOORD_0"].append((x / 2, y / 2))
            extra["COLOR_0"].append(color)
        quad = (0, 1, 2, 0, 2, 3) if way > 0 else (0, 2, 1, 0, 3, 2)
        faces += [count + number * 4 + corner for corner in quad]
    merged = {name: np.concatenate([values, np.array(extra[name], "<f4")]).astype("<f4") for name, values in attributes.items()}
    return merged, np.concatenate([index, np.array(faces, "<u4")]).astype("<u4")


def quaternion(yaw: float, pitch: float, roll: float) -> list[float]:
    """Return the rotation of Euler angles in degrees, applied in the order Y, X, Z as in the browser game."""
    (sx, sy, sz), (cx, cy, cz) = ([f(math.radians(a) / 2) for a in (pitch, yaw, roll)] for f in (math.sin, math.cos))
    return [sx * cy * cz + cx * sy * sz, cx * sy * cz - sx * cy * sz, cx * cy * sz - sx * sy * cz, cx * cy * cz + sx * sy * sz]


def write_textures(info: dict, work: Path, target: Path) -> None:
    """Convert the packed maps of the browser game to the usual colour, normal, ORM and height maps."""
    target.mkdir(parents=True, exist_ok=True)
    sizes = json.loads((work / "textures.json").read_text(encoding="utf-8"))

    def load(name: str) -> np.ndarray:
        width, height = sizes[name]
        return np.fromfile(work / f"{name}.rgba", "u1").reshape(height, width, 4)

    def save(name: str, pixels: np.ndarray) -> None:
        Image.fromarray(pixels).save(target / f"{name}.png", compress_level=4)

    def normal(x: np.ndarray, y: np.ndarray) -> np.ndarray:
        """Rebuild the third axis of a normal map, which the browser game leaves out."""
        flat = np.stack([x, y], 2).astype("f4") / 127.5 - 1
        z = np.sqrt(np.clip(1 - (flat ** 2).sum(2), 0, 1))
        return np.dstack([x, y, np.round(z * 127.5 + 127.5).astype("u1")])

    for name in sorted(n[:-2] for n in sizes if n.endswith("_c")):
        batch, layer = name[:-2], int(name[-2:])
        color, bend = load(f"{name}_c"), load(f"{name}_n")
        save(f"{name}_color", color if batch == "cut" else color[..., :3])
        if batch == "cut":  # Normal and roughness share one image.
            save(f"{name}_normal", normal(bend[..., 0], bend[..., 1]))
            rough = bend[..., 2]
            save(f"{name}_orm", np.dstack([np.full_like(rough, 255), rough, np.zeros_like(rough)]))
            continue
        save(f"{name}_normal", normal(bend[..., 1], bend[..., 3]))
        orm = load(f"{name}_r")[..., :3].copy()
        if batch == "arch":  # The third channel is height. Metal is one number for the whole surface.
            save(f"{name}_height", orm[..., 2])
            orm[..., 2] = round(info["metal"][layer] * 255)
        save(f"{name}_orm", orm)
    LOG.info("Wrote %d textures", len(list(target.glob("*.png"))))


def main() -> None:
    """Read the command line, decode the browser game's files and write the export."""
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--source", type=Path, required=True, help="folder of the browser game's repository")
    parser.add_argument("--output", type=Path, default=ROOT / "Export/Level", help="folder for the result")
    args = parser.parse_args()
    logging.basicConfig(level=logging.INFO, format="%(levelname)s %(name)s: %(message)s")

    args.output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="irontide-level-") as folder:
        work = Path(folder)
        script = Path(__file__).with_name("decode_level.mjs")
        subprocess.run(["node", str(script), str(args.source.resolve()), str(work), "--geometry", "--textures"], check=True, cwd=ROOT)
        level = Level(args.source, work)
        level.write_map(args.output / "map.glb")
        level.write_props(args.output / "props.glb")
        level.write_placements(args.output / "placements.json")
        text = json.dumps(level.materials, indent=1, sort_keys=True) + "\n"
        (args.output / "materials.json").write_text(text, encoding="utf-8", newline="\n")
        write_textures(level.info, work, args.output / "textures")
    shutil.copyfile(args.source / "public/assets/level/level.json", args.output / "gameplay.json")


if __name__ == "__main__":
    main()
