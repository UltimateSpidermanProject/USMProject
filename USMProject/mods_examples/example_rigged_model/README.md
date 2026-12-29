# Jointed Mannequin

Adds a block mannequin to the costume list to demonstrate how named joints follow animations.

## Try it in the game

1. Copy the whole example_rigged_model folder into the active mods folder. Keep mod.json directly inside example_rigged_model. If you use `--mods-dir`, use the folder passed to that option.
2. Open Mods, enable Jointed Mannequin and apply the changes.
3. Open Unlockables > Costumes and equip Jointed Mannequin. In free roam, run and jump to see the blocks follow the arm and leg joints.

## Files and targets

- `model.glb -> ULTIMATE_SPIDERMAN / ultimate_spiderman000`
- `model.glb -> PK_V03_THROW_DOWN / ultimate_spiderman000`

Edit model.glb while preserving joint names and skin weights. Both pack entries use this file, so a change affects both appearances.

Save your edits and press F6 to reload. Disable the mod and apply to restore the original.

## Automatic portrait

This example omits preview.png. Open Costumes to see a portrait generated from the model. To use your own image, add preview.png alongside mod.json in your copy, then reload the mod.

## Shader and channels

The character keeps its donor lighting. Put alphaMode inside a GLB material if you need a mask or transparency. The texture manifest cannot select a shader. Press F6 and reload the scene to check model changes.

[Inspect the target](../../../docs/modding/index.html#q=US_BODY_HIGH&type=Textures&pack=ULTIMATE_SPIDERMAN) · [Texture shader guide](../../../docs/TEXTURE_SHADERS.md)

## Minimal manifest

This example keeps the same ID and targets as [mod.json](mod.json). Give a new mod its own unique ID before installing both copies.

```json
{
  "format": 1,
  "id": "example.modelo_huesos",
  "name": "Jointed Mannequin",
  "version": "1.0.0",
  "author": "Example",
  "type": "model",
  "changes": [
    {
      "kind": "model",
      "target": "ultimate_spiderman000",
      "pack": "ULTIMATE_SPIDERMAN",
      "file": "model.glb"
    },
    {
      "kind": "model",
      "target": "ultimate_spiderman000",
      "pack": "PK_V03_THROW_DOWN",
      "file": "model.glb"
    }
  ]
}
```

[USMProject modding guide](../../../docs/modding/index.html)
