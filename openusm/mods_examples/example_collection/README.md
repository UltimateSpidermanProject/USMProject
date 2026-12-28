# Cinema Pass

Adds a filmstrip banner to the Extras tab in the Remaster gallery.

## Try it in the game

1. Copy the whole example_collection folder into the active mods folder. Keep mod.json directly inside example_collection. If you use `--mods-dir`, use the folder passed to that option.
2. Open Mods, enable Cinema Pass and apply the changes.
3. In Remaster, use the new gallery interface. Open Unlockables > Extras and look for the turquoise filmstrip banner. The collection is already enabled.

## Files and targets

- `pass.png -> collector`

Edit pass.png and keep its 632 by 184 pixel dimensions. The image changes the banner only. It leaves the collection and its playback files untouched.

Save your edits and press F5 to reload. Disable the mod and apply to restore the original.

## Minimal manifest

This example keeps the same ID and targets as [mod.json](mod.json). Give a new mod its own unique ID before installing both copies.

```json
{
  "format": 1,
  "id": "example.coleccion",
  "name": "Cinema Pass",
  "version": "1.0.0",
  "author": "Example",
  "type": "ui",
  "changes": [
    {
      "kind": "ui",
      "target": "collector",
      "file": "pass.png"
    }
  ]
}
```

[USMProject modding guide](../../../docs/modding/index.html)
