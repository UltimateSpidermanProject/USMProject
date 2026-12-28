# Menu Wording

Changes the Continue and New Game labels in English and Spanish.

## Try it in the game

1. Copy the whole example_text folder into the active mods folder. Keep mod.json directly inside example_text. If you use `--mods-dir`, use the folder passed to that option.
2. Open Mods, enable Menu Wording and apply the changes.
3. Select English and return to the main menu. Look for Keep Playing and New Adventure. Switch to Spanish and check for Seguir jugando and Nueva aventura. Other languages keep their original labels.

## Files and targets

- `es.json -> es`
- `en.json -> en`

In en.json or es.json, change the quoted text for 296 (Continue or Resume) or 299 (New Game). Keep the numeric keys in quotes and save as UTF-8.

Save your edits and press F5 to reload. Disable the mod and apply to restore the original.

## Minimal manifest

This example keeps the same ID and targets as [mod.json](mod.json). Give a new mod its own unique ID before installing both copies.

```json
{
  "format": 1,
  "id": "example.texto",
  "name": "Menu Wording",
  "version": "1.0.0",
  "author": "Example",
  "type": "text",
  "changes": [
    {
      "kind": "text",
      "target": "es",
      "file": "es.json"
    },
    {
      "kind": "text",
      "target": "en",
      "file": "en.json"
    }
  ]
}
```

[USMProject modding guide](../../../docs/modding/index.html)
