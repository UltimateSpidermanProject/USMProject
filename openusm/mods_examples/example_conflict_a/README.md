# Day Sky A

Adds red bands to the daytime sky. Enable Day Sky B to compare load order.

## Try it in the game

1. Copy the whole example_conflict_a folder into the active mods folder. Keep mod.json directly inside example_conflict_a. If you use `--mods-dir`, use the folder passed to that option.
2. Open Mods, enable Day Sky A and apply the changes.
3. Look up during the day to see red bands. Install and enable Day Sky B too. Open Conflicts, move Day Sky A below Day Sky B and apply. The lower entry wins. Reverse the order to see green bands.

## Files and targets

- `sample.png -> NAT_SKY_DAY`

Change the red bands in sample.png. Keep the target NAT_SKY_DAY in both examples so the conflict remains visible.

Save your edits and press F5 to reload. Disable the mod and apply to restore the original.

## Minimal manifest

This example keeps the same ID and targets as [mod.json](mod.json). Give a new mod its own unique ID before installing both copies.

```json
{
  "format": 1,
  "id": "example.conflicto_a",
  "name": "Day Sky A",
  "version": "1.0.0",
  "author": "Example",
  "type": "texture",
  "changes": [
    {
      "kind": "texture",
      "target": "NAT_SKY_DAY",
      "file": "sample.png"
    }
  ]
}
```

[USMProject modding guide](../../../docs/modding/index.html)
