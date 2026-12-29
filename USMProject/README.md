# USMProject

The program: an engine written from scratch, the game that uses it, tools and tests. No game data and no
decompiled code.

| Folder | What it has |
|---|---|
| `engine/core` | Files, hashes, results, threads, the virtual machine of the mission scripts |
| `engine/format` | Readers of the game's files: packs, meshes, animations, textures, sounds, scenes, scripts |
| `engine/resource` | Finding and loading resources across packs |
| `engine/render` | Frame description, 2D canvas, materials and lighting shared by the renderers |
| `engine/world` | The rules of the game: hero, enemies, missions, city, camera, menus, saves |
| `engine/mods` | Reading and combining mods |
| `tools` | The game (`asset_viewer_win32.cpp`), the renderers, sound, and command-line tools |
| `tests` | Unit tests with their own small framework |
| `mods_examples` | Twelve example mods made for this project |

`engine` knows nothing about Windows and builds anywhere with a C++17 compiler. `remaster_files.txt` lists the files specific to Remaster. The standard build includes both editions.

Ground rules: every value comes from the game's data or program, with its origin in a comment; what is not known is marked
`UNKNOWN`; the player's files are only read.

To build, see [docs/BUILDING.md](../docs/BUILDING.md). To use the tools for textures and models:
[textures](../docs/PCPACK_TEXTURE_TOOLS.md) and [models](../docs/PCPACK_MODEL_MODDING.md).
