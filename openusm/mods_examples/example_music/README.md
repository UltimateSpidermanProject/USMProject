# Silent Menu

Replaces the main menu theme with one second of silence. Menu sound effects remain audible.

## Try it in the game

1. Copy the whole example_music folder into the active mods folder. Keep mod.json directly inside example_music. If you use `--mods-dir`, use the folder passed to that option.
2. Open Mods, enable Silent Menu and apply the changes.
3. Return to the main menu with music and sound effects turned up. Navigate a few entries. The music should be silent while the navigation sounds still play.

## Files and targets

- `sample.wav -> FE_MUSIC_MAINMENU`

Replace sample.wav with audio you own. Match the sample's uncompressed mono PCM WAV format, 16 bits per sample at 22,050 Hz.

Save your edits and press F5 to reload. Disable the mod and apply to restore the original.

## Minimal manifest

This example keeps the same ID and targets as [mod.json](mod.json). Give a new mod its own unique ID before installing both copies.

```json
{
  "format": 1,
  "id": "example.musica",
  "name": "Silent Menu",
  "version": "1.0.0",
  "author": "Example",
  "type": "music",
  "changes": [
    {
      "kind": "music",
      "target": "FE_MUSIC_MAINMENU",
      "file": "sample.wav"
    }
  ]
}
```

[USMProject modding guide](../../../docs/modding/index.html)
