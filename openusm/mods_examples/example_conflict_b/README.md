# Day Sky B

Adds green bands to the daytime sky. Enable Day Sky A to compare load order.

## Try it in the game

1. Copy the whole example_conflict_b folder into the active mods folder. Keep mod.json directly inside example_conflict_b. If you use `--mods-dir`, use the folder passed to that option.
2. Open Mods, enable Day Sky B and apply the changes.
3. Look up during the day to see green bands. Install and enable Day Sky A too. Open Conflicts, move Day Sky B below Day Sky A and apply. The lower entry wins. Reverse the order to see red bands.

## Files and targets

- `sample.png -> NAT_SKY_DAY`

Change the green bands in sample.png. Keep the target NAT_SKY_DAY in both examples to test which texture wins.

Save your edits and press F5 to reload. Disable the mod and apply to restore the original.

## Minimal manifest

This example keeps the same ID and targets as [mod.json](mod.json). Give a new mod its own unique ID before installing both copies.

```json
{
  "format": 1,
  "id": "example.conflicto_b",
  "name": "Day Sky B",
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
