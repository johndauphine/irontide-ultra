"""Convert a soldier of the browser game to files that Unreal Engine can import.

The result goes to `Export/Soldiers`, which Git ignores because this tool can write it again:

    rifleman.glb     SK_rifleman: body, gear and gun on one skeleton, with the loops Idle, Forward, Backward, Left, Right, Sprint
    materials.json   the texture set of each material
    textures/        colour, normal and ORM (occlusion, roughness, metal) maps

The soldier looks along -Z, in metres with Y up. The gun is a bone of the right hand. The loops come from
`SourceData/rifleman_motion.json`, which Tools/bake_soldier.mjs writes.

Usage (Python packages: numpy, pillow. Node.js without packages):
    python Tools/export_soldier.py --source ../irontide
"""
from __future__ import annotations

import argparse
import json
import logging
import struct
import subprocess
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image

from glb import GlbWriter

LOG = logging.getLogger("export_soldier")
ROOT = Path(__file__).resolve().parent.parent
MATERIALS = ("body", "gear")  # In the order of the material numbers in the browser game's file.
HAND = "R Hand"  # The bone that carries the gun.


def multiply(a: np.ndarray, b: np.ndarray) -> np.ndarray:
    """Multiply arrays of quaternions (x, y, z, w)."""
    ax, ay, az, aw = np.moveaxis(a, -1, 0)
    bx, by, bz, bw = np.moveaxis(b, -1, 0)
    return np.stack([
        aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
        aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz,
    ], -1)


def read_body(path: Path) -> tuple[dict, list[dict]]:
    """Return the header of a soldier's file and one set of arrays for each material, in the finest level of detail."""
    data = path.read_bytes()
    length = struct.unpack_from("<I", data)[0]
    header, base = json.loads(data[4:4 + length]), 4 + length
    count = header["count"]

    def array(name: str) -> np.ndarray:
        info = header["arrays"][name]
        return np.frombuffer(data, np.dtype(info["type"]).newbyteorder("<"), count * info["size"], base + info["offset"]).reshape(count, -1)

    low, high = np.array(header["min"]), np.array(header["max"])
    normal = array("normal")[:, :3] / 127
    weights = array("skinWeight").astype("f4")
    shade = array("occlusion")[:, :3] / 255
    streams = {
        "POSITION": (low + array("position")[:, :3] / 65535 * (high - low)).astype("<f4"),
        "NORMAL": (normal / np.maximum(np.linalg.norm(normal, axis=1, keepdims=True), 1e-6)).astype("<f4"),
        "TEXCOORD_0": (array("uv") / 65535).astype("<f4"),
        "COLOR_0": np.concatenate([shade, np.ones((count, 1))], 1).astype("<f4"),
        "JOINTS_0": (array("skinIndex") + 1).astype("<u2"),  # Bone 0 is the added root.
        "WEIGHTS_0": (weights / np.maximum(weights.sum(1, keepdims=True), 1)).astype("<f4"),
    }
    worn = header["variants"][0]
    parts = []
    for number in range(len(MATERIALS)):
        runs = [np.frombuffer(data, "<u2", run["count"], base + run["offset"]) for run in header["levels"][0] if run["material"] == number and run["tag"] in worn]
        used, index = np.unique(np.concatenate(runs), return_inverse=True)
        parts.append({"attributes": {k: v[used] for k, v in streams.items()}, "index": index.astype("<u4").ravel()})
    return header, parts


def gun_part(data: dict, bone: int, place: np.ndarray) -> dict:
    """Return the arrays of a part of the gun, fixed to its bone. `place` is the rest place of the bone."""
    position = np.array(data["position"], "<f4").reshape(-1, 3)
    count = len(position)
    joints = np.zeros((count, 4), "<u2")
    joints[:, 0] = bone
    return {
        "attributes": {
            "POSITION": (position + place).astype("<f4"), "NORMAL": np.array(data["normal"], "<f4").reshape(-1, 3),
            "TEXCOORD_0": np.array(data["uv"], "<f4").reshape(-1, 2), "COLOR_0": np.ones((count, 4), "<f4"),
            "JOINTS_0": joints, "WEIGHTS_0": np.tile(np.array([1, 0, 0, 0], "<f4"), (count, 1)),
        },
        "index": np.array(data["index"], "<u4"),
    }


def add_loop(glb: GlbWriter, name: str, loop: dict, names: list[str], parents: list[int]) -> None:
    """Turn the global rotations of a loop into rotations relative to the parent bone, and add it."""
    frames = loop["frames"] + loop["frames"][:1]  # The first pose again, so that the loop closes.
    turns = np.array([f["rotations"] for f in frames]).reshape(len(frames), -1, 4)
    turns /= np.linalg.norm(turns, axis=2, keepdims=True)
    still = np.tile([0.0, 0, 0, 1], (len(frames), 1, 1))
    turns = np.concatenate([still, turns], 1)  # The added root does not turn.
    tracks = []
    for bone in range(1, len(names)):
        above = turns[:, parents[bone]] * [-1, -1, -1, 1]
        local = multiply(above, turns[:, bone])
        for row in range(1, len(local)):  # The same rotation has two signs. Take the one next to the last frame.
            if local[row] @ local[row - 1] < 0:
                local[row] *= -1
        tracks.append((names[bone], "rotation", local))
    tracks.append((names[1], "translation", np.array([f["pelvis"] for f in frames])))
    glb.animation(name, np.linspace(0, loop["seconds"], len(frames)), tracks)


def write_textures(source: Path, look: str, gun: str, target: Path) -> None:
    """Unpack the textures of the body, the gear and the gun."""
    target.mkdir(parents=True, exist_ok=True)
    enemies = source / "public/assets/enemies"
    with tempfile.TemporaryDirectory(prefix="irontide-soldier-") as folder:
        script = Path(__file__).with_name("decode_maps.mjs")
        files = [enemies / f"{look}_maps.glb", enemies / f"gun_{gun}.glb"]
        subprocess.run(["node", str(script), str(enemies / "basis"), folder, *map(str, files)], check=True)
        for name, (width, height) in json.loads((Path(folder) / "maps.json").read_text(encoding="utf-8")).items():
            pixels = np.fromfile(Path(folder) / f"{name}.rgba", "u1").reshape(height, width, 4)
            Image.fromarray(pixels[..., :3]).save(target / f"{look}_{name}.png", compress_level=4)


def main() -> None:
    """Read the command line and write the export."""
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--source", type=Path, required=True, help="folder of the browser game's repository")
    parser.add_argument("--output", type=Path, default=ROOT / "Export/Soldiers", help="folder for the result")
    args = parser.parse_args()
    logging.basicConfig(level=logging.INFO, format="%(levelname)s %(name)s: %(message)s")

    motion = json.loads((ROOT / "SourceData/rifleman_motion.json").read_text(encoding="utf-8"))
    look = motion["look"]
    header, parts = read_body(args.source / f"public/assets/enemies/{look}.bin")
    names = ["Root", *(bone["name"] for bone in header["bones"]), "Gun"]
    parents = [-1, *(bone["parent"] + 1 for bone in header["bones"]), names.index(HAND)]
    if names[1:] != motion["bones"]:
        raise ValueError("SourceData/rifleman_motion.json belongs to another skeleton. Run Tools/bake_soldier.mjs again")
    joints = np.array([[0, 0, 0], *(bone["position"] for bone in header["bones"]), [0, 0, 0]], "f8")
    joints[-1] = joints[names.index(HAND)] + motion["loops"]["Idle"]["frames"][0]["gun"]

    glb = GlbWriter("irontide-ultra export_soldier.py")
    glb.skeleton(names, parents, joints)
    materials = {f"M_{look}_{name}": {"mode": "opaque", "textures": f"{look}_{name}"} for name in (*MATERIALS, "gun")}
    numbers = [glb.material({"name": name}) for name in materials]
    primitives = [part | {"material": number} for part, number in zip(parts, numbers)]
    primitives += [gun_part(part, len(names) - 1, joints[-1]) | {"material": numbers[-1]} for part in motion["parts"]]
    glb.mesh(f"SK_{look}", primitives)
    for name, loop in motion["loops"].items():
        add_loop(glb, name, loop, names, parents)

    write_textures(args.source, look, motion["gun"], args.output / "textures")
    glb.write(args.output / f"{look}.glb")
    (args.output / "materials.json").write_text(json.dumps(materials, indent=1) + "\n", encoding="utf-8", newline="\n")
    LOG.info("Wrote %s with %d bones, %d triangles and %d loops", look, len(names), sum(len(p["index"]) // 3 for p in primitives), len(motion["loops"]))


if __name__ == "__main__":
    main()
