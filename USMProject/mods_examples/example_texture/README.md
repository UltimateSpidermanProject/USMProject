# Street Grid

Paints a turquoise grid on the asphalt.

## Try it in the game

1. Copy the whole example_texture folder into the active mods folder. Keep mod.json directly inside example_texture. If you use `--mods-dir`, use the folder passed to that option.
2. Open Mods, enable Street Grid and apply the changes.
3. Enter free roam and look down at the center of a paved street. Look for turquoise grid lines on the dark road surface.

## Files and targets

- `sample.png -> STR_STREETMID`

Draw a new pattern in sample.png. Match opposite edges so the tiles join cleanly. Start with the original 2:1 aspect ratio for a new tile.

Save your edits and press F5 to reload. Disable the mod and apply to restore the original.

## Shader and channels

STR_STREETMID in CITY_ARENA is a 256 × 128 base map. Both usstreet and smsimple use it. Both repeat along U and V. Paint an opaque tile and compare road seams in Original and Remaster. A filename cannot change the shader.

[Inspect the target](../../../docs/modding/index.html#q=STR_STREETMID&type=Textures&pack=CITY_ARENA) · [Texture shader guide](../../../docs/TEXTURE_SHADERS.md)

## Minimal manifest

This example keeps the same ID and targets as [mod.json](mod.json). Give a new mod its own unique ID before installing both copies.

```json
{
  "format": 1,
  "id": "example.textura",
  "name": "Street Grid",
  "version": "1.0.0",
  "author": "Example",
  "type": "texture",
  "changes": [
    {
      "kind": "texture",
      "target": "STR_STREETMID",
      "file": "sample.png"
    }
  ]
}
```

[USMProject modding guide](../../../docs/modding/index.html)
