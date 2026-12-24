"""A small writer for GLB files (binary glTF 2.0) with meshes, one skeleton with animations, and external textures."""
from __future__ import annotations

import json
import struct
from pathlib import Path

import numpy as np

# glTF component types by NumPy type, and the names of vectors by number of components.
COMPONENT = {np.dtype("<f4"): 5126, np.dtype("<u4"): 5125, np.dtype("<u2"): 5123}
SHAPE = {1: "SCALAR", 2: "VEC2", 3: "VEC3", 4: "VEC4", 16: "MAT4"}
ARRAY_BUFFER, ELEMENT_BUFFER = 34962, 34963


class GlbWriter:
    """Collects materials, meshes and nodes, and writes them as one GLB file."""

    def __init__(self, generator: str) -> None:
        self.blob = bytearray()
        self.doc: dict = {
            "asset": {"version": "2.0", "generator": generator}, "scene": 0, "scenes": [{"nodes": []}],
            "nodes": [], "meshes": [], "materials": [], "textures": [], "images": [], "accessors": [], "bufferViews": [],
            "skins": [], "animations": [],
            "samplers": [{"wrapS": 10497, "wrapT": 10497, "magFilter": 9729, "minFilter": 9987}],
        }
        self.material_ids: dict[str, int] = {}
        self.texture_ids: dict[str, int] = {}
        self.bones: dict[str, int] = {}

    def texture(self, uri: str) -> dict:
        """Return a glTF texture reference to an image file next to the GLB."""
        if uri not in self.texture_ids:
            self.texture_ids[uri] = len(self.doc["textures"])
            self.doc["textures"].append({"sampler": 0, "source": len(self.doc["images"])})
            self.doc["images"].append({"uri": uri})
        return {"index": self.texture_ids[uri]}

    def material(self, definition: dict) -> int:
        """Add a material once per name and return its number."""
        name = definition["name"]
        if name not in self.material_ids:
            self.material_ids[name] = len(self.doc["materials"])
            self.doc["materials"].append(definition)
        return self.material_ids[name]

    def accessor(self, values: np.ndarray, target: int | None = None) -> int:
        """Append an array to the binary part and describe it. Only the arrays of meshes have a target."""
        width = 1 if values.ndim == 1 else values.shape[1]
        entry = {"bufferView": len(self.doc["bufferViews"]), "componentType": COMPONENT[values.dtype], "count": len(values), "type": SHAPE[width]}
        if (target == ARRAY_BUFFER and width == 3) or (target is None and width == 1):
            # The format demands bounds for positions and for the times of animations, and allows them elsewhere.
            entry |= {"min": np.atleast_1d(values.min(0)).tolist(), "max": np.atleast_1d(values.max(0)).tolist()}
        data = values.tobytes()
        self.doc["bufferViews"].append({"buffer": 0, "byteOffset": len(self.blob), "byteLength": len(data)} | ({"target": target} if target else {}))
        self.blob += data + bytes(-len(data) % 4)
        self.doc["accessors"].append(entry)
        return len(self.doc["accessors"]) - 1

    def skeleton(self, names: list[str], parents: list[int], joints: np.ndarray) -> None:
        """Add bones without rotation at the given places in the model. A parent of -1 marks the root, which comes first."""
        first = len(self.doc["nodes"])
        self.bones = {name: first + number for number, name in enumerate(names)}
        for number, (name, parent) in enumerate(zip(names, parents)):
            offset = joints[number] - (joints[parent] if parent >= 0 else 0)
            node = {"name": name, "translation": [float(v) for v in offset]}
            children = [first + other for other, above in enumerate(parents) if above == number]
            self.doc["nodes"].append(node | ({"children": children} if children else {}))
        self.doc["scenes"][0]["nodes"].append(first)
        inverse = np.tile(np.eye(4, dtype="<f4").ravel(), (len(names), 1))  # Stored column by column.
        inverse[:, 12:15] = -joints
        self.doc["skins"].append({"skeleton": first, "joints": list(self.bones.values()), "inverseBindMatrices": self.accessor(inverse.astype("<f4"), None)})

    def animation(self, name: str, times: np.ndarray, tracks: list[tuple[str, str, np.ndarray]]) -> None:
        """Add an animation of the skeleton. A track is a bone, `rotation` or `translation`, and one row for each time."""
        clock = self.accessor(times.astype("<f4"))
        samplers = [{"input": clock, "output": self.accessor(values.astype("<f4")), "interpolation": "LINEAR"} for _, _, values in tracks]
        channels = [{"sampler": n, "target": {"node": self.bones[bone], "path": path}} for n, (bone, path, _) in enumerate(tracks)]
        self.doc["animations"].append({"name": name, "samplers": samplers, "channels": channels})

    def mesh(self, name: str, primitives: list[dict]) -> None:
        """
        Add a mesh and a node that shows it. A primitive has `material`, `index` and glTF attribute arrays. A mesh with
        joints follows the skeleton, which must exist by then.
        """
        parts = [
            {
                "attributes": {k: self.accessor(v, ARRAY_BUFFER) for k, v in p["attributes"].items()},
                "indices": self.accessor(p["index"], ELEMENT_BUFFER), "material": p["material"],
            }
            for p in primitives
        ]
        node = {"name": name, "mesh": len(self.doc["meshes"])}
        if any("JOINTS_0" in p["attributes"] for p in primitives):
            node["skin"] = 0
        self.doc["meshes"].append({"name": name, "primitives": parts})
        self.doc["scenes"][0]["nodes"].append(len(self.doc["nodes"]))
        self.doc["nodes"].append(node)

    def write(self, path: Path) -> None:
        """Write the file."""
        doc = {k: v for k, v in self.doc.items() if v not in ([], {})} | {"buffers": [{"byteLength": len(self.blob)}]}
        text = json.dumps(doc, separators=(",", ":")).encode()
        text += b" " * (-len(text) % 4)
        with path.open("wb") as file:
            file.write(struct.pack("<4sII", b"glTF", 2, 28 + len(text) + len(self.blob)))
            file.write(struct.pack("<I4s", len(text), b"JSON") + text)
            file.write(struct.pack("<I4s", len(self.blob), b"BIN\0"))
            file.write(self.blob)
