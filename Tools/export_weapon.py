"""Convert the rifle and the first-person arms of the browser game to files that Unreal Engine can import.

The result goes to `Export/Weapons`, which Git ignores because this tool can write it again:

    carbine.glb      SM_carbine (receiver, trigger, sight), SM_carbine_bolt, SM_carbine_magazine and the two arms
    materials.json   the texture set of each material
    textures/        colour, normal and ORM (occlusion, roughness, metal) maps

All meshes share the origin of the gun: at the grip, metres, Y up, -Z toward the muzzle. The arms come from
`SourceData/carbine_arms.json`, which Tools/bake_arms.mjs writes.

Usage (Python packages: numpy, pillow):
    python Tools/export_weapon.py --source ../irontide
"""
from __future__ import annotations

import argparse
import json
import logging
import struct
from pathlib import Path

import numpy as np
from PIL import Image

from glb import GlbWriter

LOG = logging.getLogger("export_weapon")
ROOT = Path(__file__).resolve().parent.parent
COMPONENTS = {5120: "i1", 5121: "u1", 5122: "<i2", 5123: "<u2", 5125: "<u4", 5126: "<f4"}
WIDTHS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}
MAPS = {"color": "RGB", "normal": "RGB", "orm": "RGB"}
MOVING = {"bolt", "magazine"}  # Parts that move on their own. Everything else is one mesh.


def read_glb(path: Path) -> dict[str, dict[str, np.ndarray]]:
    """Return the arrays of each named mesh node of a GLB file."""
    data = path.read_bytes()
    length = struct.unpack_from("<I", data, 12)[0]
    doc, blob = json.loads(data[20:20 + length]), data[28 + length:]

    def array(number: int) -> np.ndarray:
        accessor = doc["accessors"][number]
        view = doc["bufferViews"][accessor["bufferView"]]
        kind, width = np.dtype(COMPONENTS[accessor["componentType"]]), WIDTHS[accessor["type"]]
        start = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
        stride = view.get("byteStride", kind.itemsize * width)
        rows = np.ndarray((accessor["count"], width), kind, blob, start, (stride, kind.itemsize))
        if accessor.get("normalized"):
            return np.maximum(rows / np.iinfo(kind).max, -1).astype("<f4")
        return rows.copy()

    result = {}
    for node in doc["nodes"]:
        if "mesh" not in node:
            continue
        if node.keys() & {"translation", "rotation", "scale", "matrix"}:
            raise ValueError(f"{path.name}: node {node['name']} has a transform, which this tool does not apply")
        (primitive,) = doc["meshes"][node["mesh"]]["primitives"]
        result[node["name"]] = {
            "POSITION": array(primitive["attributes"]["POSITION"]).astype("<f4"),
            "NORMAL": array(primitive["attributes"]["NORMAL"]).astype("<f4"),
            "TEXCOORD_0": array(primitive["attributes"]["TEXCOORD_0"]).astype("<f4"),
            "index": array(primitive["indices"]).astype("<u4").ravel(),
        }
    return result


def read_arm(data: dict) -> dict[str, np.ndarray]:
    """Return the arrays of a baked arm, with smooth normals."""
    position = np.array(data["position"], "<f4").reshape(-1, 3)
    index = np.array(data["index"], "<u4")
    corners = position[index.reshape(-1, 3)]
    face = np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0])
    # Texture seams split a point into several vertices. Add up the faces per place, so that no seam shows in the light.
    _, place = np.unique(position.round(5), axis=0, return_inverse=True)
    total = np.zeros((place.max() + 1, 3))
    for corner in range(3):
        np.add.at(total, place.ravel()[index[corner::3]], face)
    normal = total[place.ravel()]
    normal /= np.maximum(np.linalg.norm(normal, axis=1, keepdims=True), 1e-12)
    return {"POSITION": position, "NORMAL": normal.astype("<f4"), "TEXCOORD_0": np.array(data["uv"], "<f4").reshape(-1, 2), "index": index}


def main() -> None:
    """Read the command line and write the export."""
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--source", type=Path, required=True, help="folder of the browser game's repository")
    parser.add_argument("--output", type=Path, default=ROOT / "Export/Weapons", help="folder for the result")
    args = parser.parse_args()
    logging.basicConfig(level=logging.INFO, format="%(levelname)s %(name)s: %(message)s")

    assets = args.source / "public/assets/weapons"
    gun = json.loads((ROOT / "SourceData/weapons.json").read_text(encoding="utf-8"))["WEAPONS"]["carbine"]
    arms = json.loads((ROOT / "SourceData/carbine_arms.json").read_text(encoding="utf-8"))
    glb = GlbWriter("irontide-ultra export_weapon.py")
    materials: dict[str, dict] = {}

    def primitive(stem: str, arrays: dict[str, np.ndarray], offset: tuple | list = (0, 0, 0)) -> dict:
        """Move a part into place and give it the material that is named after its texture set."""
        name = f"M_{stem}"
        materials[name] = {"mode": "opaque", "textures": stem}
        attributes = {key: value for key, value in arrays.items() if key != "index"}
        attributes["POSITION"] = (attributes["POSITION"] + np.array(offset, "<f4")).astype("<f4")
        return {"material": glb.material({"name": name}), "attributes": attributes, "index": arrays["index"]}

    fixed = []
    for name, arrays in read_glb(assets / gun["files"]["gun"]).items():
        if name in MOVING:
            glb.mesh(f"SM_carbine_{name}", [primitive("carbine", arrays)])
        else:
            fixed.append(primitive("carbine", arrays))
    optic, magazine = gun["files"]["optic"], gun["files"]["magazine"]
    fixed += [primitive(optic, arrays, gun["sight"]["optic"]) for arrays in read_glb(assets / f"{optic}.glb").values()]
    glb.mesh("SM_carbine", fixed)
    glb.mesh("SM_carbine_magazine", [primitive(magazine, arrays) for arrays in read_glb(assets / f"{magazine}.glb").values()])
    for side, data in arms.items():
        glb.mesh(f"SM_carbine_arm_{side}", [primitive("glove", read_arm(data))])

    textures = args.output / "textures"
    textures.mkdir(parents=True, exist_ok=True)
    glb.write(args.output / "carbine.glb")
    (args.output / "materials.json").write_text(json.dumps(materials, indent=1) + "\n", encoding="utf-8", newline="\n")
    for entry in materials.values():
        for kind, mode in MAPS.items():
            stem = f"{entry['textures']}_{kind}"
            Image.open(assets / f"{stem}.webp").convert(mode).save(textures / f"{stem}.png", compress_level=4)
    LOG.info("Wrote %d meshes and %d texture sets to %s", len(glb.doc["meshes"]), len(materials), args.output)


if __name__ == "__main__":
    main()
