# Confirm Click

Plays a short click when you confirm a menu choice.

## Try it in the game

1. Copy the whole example_sound folder into the active mods folder. Keep mod.json directly inside example_sound. If you use `--mods-dir`, use the folder passed to that option.
2. Open Mods, enable Confirm Click and apply the changes.
3. Return to the main menu. Move the highlight, then confirm a choice with Enter or A. Listen for a short click on confirmation.

## Files and targets

- `sample.wav -> ALIASED_SOUND_FE_MM_ACCEPT`

Replace sample.wav with a short sound you own. Match the sample's uncompressed mono PCM WAV format, 16 bits per sample at 22,050 Hz.

Save your edits and press F5 to reload. Disable the mod and apply to restore the original.

## Minimal manifest

This example keeps the same ID and targets as [mod.json](mod.json). Give a new mod its own unique ID before installing both copies.

```json
{
  "format": 1,
  "id": "example.sonido",
  "name": "Confirm Click",
  "version": "1.0.0",
  "author": "Example",
  "type": "sound",
  "changes": [
    {
      "kind": "sound",
      "target": "ALIASED_SOUND_FE_MM_ACCEPT",
      "file": "sample.wav"
    }
  ]
}
```

[USMProject modding guide](../../../docs/modding/index.html)
