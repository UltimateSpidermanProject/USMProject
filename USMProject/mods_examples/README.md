# Example mods

These packs ship as examples. The game installs `example_mod_menu` in the active mods folder on first launch with mods enabled. Open `Mods.cmd` to use an example, or copy its complete folder into `USMProject/mods/` and enable the mod in the game. Each pack has its own `mod.json` and instructions. The `_source/` directory contains tools for maintainers.

| Example | What to try |
| --- | --- |
| [Skin](example_skin/README.md) | Add a costume texture |
| [Model](example_model/README.md) | Import a model |
| [Rigged model](example_rigged_model/README.md) | See how joints and automatic costume portraits work |
| [Texture](example_texture/README.md) | Replace a world texture |
| [Interface](example_interface/README.md) | Replace an interface image |
| [Collection](example_collection/README.md) | Change the Extras banner |
| [Font](example_font/README.md) | Supply a font atlas and glyph metrics |
| [Text](example_text/README.md) | Change localized menu labels |
| [Sound](example_sound/README.md) | Replace a menu cue |
| [Music](example_music/README.md) | Set a music replacement |
| [Conflict A](example_conflict_a/README.md) | Enable alongside Conflict B to see a shared target |
| [Conflict B](example_conflict_b/README.md) | Change priority and check the winner |

Keep existing IDs when renaming folders. They identify mods in saved settings. Choose a unique ID for a new mod. See the [manifest guide](../../docs/MODS.md) and [shader reference](../../docs/TEXTURE_SHADERS.md).

## Gameplay SDK

- [Mod Menu](example_mod_menu/README.md) opens the roster of playable appearances and bosses.
- [Carnage Player](example_carnage/README.md) configures Venom’s player slot with native attacks, wall crawling, charged jumps, feeding, 200 HP and 24 damage.
- [Wolverine Player](example_wolverine/README.md) replaces Spider-Man with Wolverine and binds his native attacks to the player controls.
- [Debug Tools](example_debug_tools/README.md) adds telemetry, health and weather controls and an interior teleport list.
- [Training Menu](example_training/README.md) demonstrates a minimal menu with parameterized healing.

Press **F7** in play or **X** in pause. The [Gameplay SDK reference](../../docs/modding/gameplay.html) documents the available actions.
