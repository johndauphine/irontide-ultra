# Irontide Ultra

A rebuild of [Irontide](https://github.com/johndauphine/irontide) as a Windows game in Unreal Engine, with models
prepared in Blender. The browser game stays in its own repository and is not changed by this project.

**Status:** first draft. The code and the map import for the first milestone are written, but not yet compiled or
played.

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
| `Source` | C++ code of the game: player, rifle, soldier, waves and HUD |
| `Content/Python` | Script that builds the map inside Unreal |
| `Tools` | Python and Node.js tools |
| `Export` | Converted map. Not in Git, because the tools below write it. |

## Export the gameplay numbers

Needs Python 3.10+ and Node.js 22+, and a clone of the browser game next to this folder.

```bash
python Tools/export_game_data.py --source ../irontide
```

Distances are in metres with Y up. Unreal uses centimetres with Z up, so the import must convert them.

## Convert the map

Needs the Python packages `numpy` and `pillow`, and Blender 5.2 or later for the last step.

```bash
npm install
python Tools/export_level.py --source ../irontide
blender --background --python Tools/build_blend.py -- --preview yard
```

The first tool writes the buildings, props, textures and placements to `Export/Level` (about 270 MB, and
200 MB more for the Blender file). The second one assembles them as `Saltworks.blend`. Worn paint, dirt,
puddles and rust come from shaders in the browser game, so the Unreal materials still have to add them.

The map is built from CC0 assets. Their sources are listed in the
[browser game's credits](https://github.com/johndauphine/irontide/blob/main/docs/credits/level.md).

## Build the Unreal project

Needs Unreal Engine 5.9 and Visual Studio 2022 Build Tools with C++ and the .NET Framework 4.8 SDK. Replace `ENGINE`
by the folder of the engine, and give the full path of the project file.

```bat
ENGINE\Engine\Build\BatchFiles\Build.bat IrontideUltraEditor Win64 Development -Project=FULL_PATH\IrontideUltra.uproject
ENGINE\Engine\Binaries\Win64\UnrealEditor.exe FULL_PATH\IrontideUltra.uproject -ExecutePythonScript=FULL_PATH\Content\Python\build_level.py
```

The second command imports the map from `Export/Level`. Log messages of the game are in the channel `LogIrontide`.

Models, textures, sounds and Unreal files are stored with [Git LFS](https://git-lfs.com). Run `git lfs install` once
before you clone.
