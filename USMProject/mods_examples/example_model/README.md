# Box Mailbox

Replaces a street mailbox with a simple two-piece model using the original materials.

## Try it in the game

1. Copy the whole example_model folder into the active mods folder. Keep mod.json directly inside example_model. If you use `--mods-dir`, use the folder passed to that option.
2. Open Mods, enable Box Mailbox and apply the changes.
3. Load a city area with a street mailbox. Find the rectangular box on a narrow post. Disable the mod, apply and reload the area to compare the silhouettes.

## Files and targets

- `model.glb -> CITY_ARENA / mailboxa000`

In a glTF editor, change the shape of the box in model.glb. Keep the mesh origin, normals and UV coordinates, then export a binary glTF 2.0 file.

Save your edits and press F6 to reload. Disable the mod and apply to restore the original.

## Shader and channels

This GLB keeps the donor materials. Inspect the original base texture before repainting it. If you give a primitive its own embedded base color, edit that image in the GLB and press F6 to reload the model.

[Inspect the target](../../../docs/modding/index.html#q=mailboxa000) · [Texture shader guide](../../../docs/TEXTURE_SHADERS.md)

## Minimal manifest

This example keeps the same ID and targets as [mod.json](mod.json). Give a new mod its own unique ID before installing both copies.

```json
{
  "format": 1,
  "id": "example.modelo",
  "name": "Box Mailbox",
  "version": "1.0.0",
  "author": "Example",
  "type": "model",
  "changes": [
    {
      "kind": "model",
      "target": "mailboxa000",
      "pack": "CITY_ARENA",
      "file": "model.glb"
    }
  ]
}
```

[USMProject modding guide](../../../docs/modding/index.html)
