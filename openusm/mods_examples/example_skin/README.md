# Midnight

Adds a blue and gold fabric option to the Spider-Man costume list.

## Try it in the game

1. Copy the whole example_skin folder into the active mods folder. Keep mod.json directly inside example_skin. If you use `--mods-dir`, use the folder passed to that option.
2. Open Mods, enable Midnight and apply the changes.
3. Open Unlockables > Costumes and equip Midnight. Enter free roam with Spider-Man and check the blue and gold bands on his torso.

## Files and targets

- `sample.png -> US_BODY_HIGH`

Recolor the bands in sample.png. The skin uses the existing body mesh and its texture coordinates.

Save your edits and press F5 to reload. Disable the mod and apply to restore the original.

## Automatic portrait

To try automatic artwork, rename preview.png in your copy to preview-backup.png and apply the mod again. Open Costumes. The tile shows a model portrait, and the large view lets you inspect the outfit before equipping it. Restore the filename and reload to use the supplied image again.

## Shader and channels

US_BODY_HIGH in ULTIMATE_SPIDERMAN uses usperson and uspersonsolid. Paint the 512 × 256 body UVs. These materials use separate sphere maps for ink and highlights. Try rotating the character to check moving highlights. This example omits pack and can also affect other copies of the image.

[Inspect the target](../../../docs/modding/index.html#q=US_BODY_HIGH&type=Textures&pack=ULTIMATE_SPIDERMAN) · [Texture shader guide](../../../docs/TEXTURE_SHADERS.md)

## Minimal manifest

This example keeps the same ID and targets as [mod.json](mod.json). Give a new mod its own unique ID before installing both copies.

```json
{
  "format": 1,
  "id": "example.skin",
  "name": "Midnight",
  "version": "1.0.0",
  "author": "Example",
  "type": "skin",
  "changes": [
    {
      "kind": "texture",
      "target": "US_BODY_HIGH",
      "file": "sample.png"
    }
  ]
}
```

[USMProject modding guide](../../../docs/modding/index.html)
