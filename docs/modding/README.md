# USMProject modding wiki

[USMProject](../../README.md) / **Modding** · [First mod](../MODS.md#your-first-five-minutes) · [Example packs](../../USMProject/mods_examples/README.md) · [Mod manager manual](../../modtool/README.md)

## Try a mod

1. Run `Mods.cmd`, open **Examples** and install `example_text`.
2. In the game, open **Mods**, highlight the text example and press **Space** to enable it. Press **R** to apply.
3. Return to the English main menu. **KEEP PLAYING** and **NEW ADVENTURE** confirm the text replacement.

The manager installs a copy. Edit the installed files in `USMProject/mods/` to keep the examples intact.

## Find an asset

Open `docs/modding/index.html` in your extracted copy, or choose **Modding wiki** on the project homepage. The searchable catalog works offline. Search by name, hash, shader, pack or sound bank.

| Try this search | What to look for |
| --- | --- |
| `FE_MM_ACCEPT` | The menu confirmation sound. Inspect the alias and its linked wave and bank before making a replacement. |
| `I_HG_SPIDERMAN_ICON` | An interface texture. Check its dimensions and alpha before exporting a PNG. |
| `STR_STREETMID` | A road texture. Open **Shaders & materials** to inspect how the renderer uses it. |

## Guides

| Task | Reference |
| --- | --- |
| Add an in-game menu or debug tools | [Gameplay SDK](gameplay.html) |
| Write `mod.json` | [A complete example](../MODS.md#a-complete-example) · [Resource types](../MODS.md#resource-types) |
| Replace a suit or change its preview | [Character costumes](../MODS.md#character-costumes) · [Automatic portraits](../MODS.md#automatic-costume-portraits) |
| Replace a sound or add music | [Sound aliases and direct requests](../MODS.md#sound-aliases-and-direct-requests) · [Custom music](../MODS.md#custom-music) |
| Repaint a texture | [Shaders and alpha](../TEXTURE_SHADERS.md) · [Texture tools](../PCPACK_TEXTURE_TOOLS.md) |
| Import a model | [PC model tools](../PCPACK_MODEL_MODDING.md) · [GLB materials](../MODS.md#glb-model-materials) |
| Fix a conflict | [Load order](../MODS.md#load-order-and-conflicts) · [Troubleshooting](../MODS.md#troubleshooting) |
