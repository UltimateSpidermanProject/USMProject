# Diamond and Skyline

Adds a diamond to the health display and a night skyline to Remaster loading screens.

## Try it in the game

1. Copy the whole example_interface folder into the active mods folder. Keep mod.json directly inside example_interface. If you use `--mods-dir`, use the folder passed to that option.
2. Open Mods, enable Diamond and Skyline and apply the changes.
3. Play as Spider-Man and check the portrait beside the health bar. In Remaster, select the new loading screen interface and start a mission to see the skyline. A mission-specific cover takes priority.

## Files and targets

- `sample.png -> I_HG_SPIDERMAN_ICON`
- `loading.png -> loading`

Keep the transparent border in sample.png. Use a 16:9 image for loading.png and leave the bottom strip clear for captions.

Save your edits and press F5 to reload. Disable the mod and apply to restore the original.

## Shader and channels

These images are drawn by the interface. Keep the icon edges transparent and preview them over dark and bright scenes. For the loading cover, check the full frame and title placement. A world shader cannot be selected for a UI image.

[Inspect the target](../../../docs/modding/index.html#q=I_HG_SPIDERMAN_ICON) · [Texture shader guide](../../../docs/TEXTURE_SHADERS.md)

## Minimal manifest

This example keeps the same ID and targets as [mod.json](mod.json). Give a new mod its own unique ID before installing both copies.

```json
{
  "format": 1,
  "id": "example.interfaz",
  "name": "Diamond and Skyline",
  "version": "1.0.0",
  "author": "Example",
  "type": "ui",
  "changes": [
    {
      "kind": "ui",
      "target": "I_HG_SPIDERMAN_ICON",
      "file": "sample.png"
    },
    {
      "kind": "ui",
      "target": "loading",
      "file": "loading.png"
    }
  ]
}
```

[USMProject modding guide](../../../docs/modding/index.html)
