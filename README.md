# Irontide Ultra

A rebuild of [Irontide](https://github.com/johndauphine/irontide) as a Windows game in Unreal Engine, with models
prepared in Blender. The browser game stays in its own repository and is not changed by this project.

**Status:** just started. There is no Unreal project and nothing playable here yet.

## First milestone

The container yard with one rifle and one type of enemy, playable from start to finish.

## What comes from the browser game

| Part | Plan |
| --- | --- |
| Weapon, movement, enemy and mission numbers | Exported to `SourceData`, see below |
| Models, textures and sounds | To be converted, in Blender where they need work |
| Game code, lighting, effects, enemy behaviour, menus | Rebuilt in Unreal |

## Folders

| Path | Contents |
| --- | --- |
| `SourceData` | Gameplay numbers as JSON. Generated, so change them in the browser game and export again. |
| `Tools` | Python tools |

## Export the gameplay numbers

Needs Python 3.10+ and Node.js 22+, and a clone of the browser game next to this folder.

```bash
python Tools/export_game_data.py --source ../irontide
```

Distances are in metres with Y up. Unreal uses centimetres with Z up, so the import must convert them.

Models, textures, sounds and Unreal files are stored with [Git LFS](https://git-lfs.com). Run `git lfs install` once
before you clone.
