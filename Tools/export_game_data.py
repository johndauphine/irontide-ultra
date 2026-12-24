"""Export the gameplay numbers of the browser game to JSON for the Unreal project.

The browser game (https://github.com/johndauphine/irontide) keeps its tuning in JavaScript modules. This tool
loads those modules with Node.js and writes one JSON file per topic, so that no number is copied by hand.

Units stay as in the source: metres, seconds, and Y up with -Z forward. Unreal uses centimetres, and Z up with
X forward, so the importer on the Unreal side must convert.

Usage:
    python Tools/export_game_data.py --source ../irontide
"""
from __future__ import annotations

import argparse
import json
import logging
import subprocess
from pathlib import Path

LOG = logging.getLogger("export_game_data")
OUTPUT = Path(__file__).resolve().parent.parent / "SourceData"

# Output file name -> module of the browser game, relative to its root.
MODULES = {
    "weapons": "src/weapons/definitions.js",
    "movement": "src/player/tuning.js",
    "enemies": "src/enemies/types.js",
    "mission": "src/game/mission.js",
}

# JSON has no Infinity, so it becomes the text "Infinity" (used for unlimited automatic fire).
# Functions are code and not data, so they are left out.
NODE_SCRIPT = """
const { pathToFileURL } = require('node:url');
import(pathToFileURL(process.argv[1]).href).then((module) => {
  const data = Object.fromEntries(Object.entries(module).filter(([, value]) => typeof value !== 'function'));
  process.stdout.write(JSON.stringify(data, (key, value) => (value === Infinity ? 'Infinity' : value)));
});
"""


def load_module(path: Path) -> dict:
    """Return the exported constants of one JavaScript module."""
    result = subprocess.run(
        ["node", "-e", NODE_SCRIPT, str(path.resolve())],
        capture_output=True, text=True, encoding="utf-8", check=False,
    )
    if result.returncode:
        raise RuntimeError(f"Node.js could not load {path}: {result.stderr.strip()}")
    return json.loads(result.stdout)


def main() -> None:
    """Read the command line and export every module."""
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--source", type=Path, required=True, help="folder of the browser game's repository")
    args = parser.parse_args()
    logging.basicConfig(level=logging.INFO, format="%(levelname)s %(name)s: %(message)s")

    OUTPUT.mkdir(exist_ok=True)
    for name, module in MODULES.items():
        data = load_module(args.source / module)
        target = OUTPUT / f"{name}.json"
        target.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8", newline="\n")
        LOG.info("Wrote %s with %s", target.name, ", ".join(data))


if __name__ == "__main__":
    main()
