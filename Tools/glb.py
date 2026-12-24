"""A small writer for GLB files (binary glTF 2.0) with static meshes and external textures."""
from __future__ import annotations

import json
import struct
from pathlib import Path

import numpy as np

# glTF component types by NumPy type, and the names of vectors by number of components.
COMPONENT = {np.dtype("<f4"): 5126, np.dtype("<u4"): 5125}
SHAPE = {1: "SCALAR", 2: "VEC2", 3: "VEC3", 4: "VEC4"}
ARRAY_BUFFER, ELEMENT_BUFFER = 34962, 34963


class GlbWriter:
    """Collects materials, meshes and nodes, and writes them as one GLB file."""

    def __init__(self, generator: str) -> None:
        self.blob = bytearray()
        self.doc: dict = {
            "asset": {"version": "2.0", "generator": generator}, "scene": 0, "scenes": [{"nodes": []}],
            "nodes": [], "meshes": [], "materials": [], "textures": [], "images": [], "accessors": [], "bufferViews": [],
            "samplers": [{"wrapS": 10497, "wrapT": 10497, "magFilter": 9729, "minFilter": 9987}],
        }
        self.material_ids: dict[str, int] = {}
        self.texture_ids: dict[str, int] = {}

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

    def accessor(self, values: np.ndarray, target: int) -> int:
        """Append an array to the binary part and describe it. Every array starts on a multiple of 4 bytes."""
        width = 1 if values.ndim == 1 else values.shape[1]
        entry = {"bufferView": len(self.doc["bufferViews"]), "componentType": COMPONENT[values.dtype], "count": len(values), "type": SHAPE[width]}
        if target == ARRAY_BUFFER and width == 3:  # The format demands bounds for positions, and allows them elsewhere.
            entry |= {"min": values.min(0).tolist(), "max": values.max(0).tolist()}
        data = values.tobytes()
        self.doc["bufferViews"].append({"buffer": 0, "byteOffset": len(self.blob), "byteLength": len(data), "target": target})
        self.blob += data
        self.doc["accessors"].append(entry)
        return len(self.doc["accessors"]) - 1

    def mesh(self, name: str, primitives: list[dict], translation: list[float] | None = None) -> None:
        """Add a mesh and a node that shows it. A primitive has `material`, `index` and glTF attribute arrays."""
        parts = [
            {
                "attributes": {k: self.accessor(v, ARRAY_BUFFER) for k, v in p["attributes"].items()},
                "indices": self.accessor(p["index"], ELEMENT_BUFFER), "material": p["material"],
            }
            for p in primitives
        ]
        node = {"name": name, "mesh": len(self.doc["meshes"])}
        if translation is not None:
            node["translation"] = [float(v) for v in translation]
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
