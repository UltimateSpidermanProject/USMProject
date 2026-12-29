# Scoreboard Letters

Redraws vowels and the letters in MODS as pixel shapes in both cases.

## Try it in the game

1. Copy the whole example_font folder into the active mods folder. Keep mod.json directly inside example_font. If you use `--mods-dir`, use the folder passed to that option.
2. Open Mods, enable Scoreboard Letters and apply the changes.
3. Use the Original menu interface and look for square pixels in the word MODS. Compare the vowels with an unchanged letter such as T.

## Files and targets

- `glyphs.png -> i_upupandaway`

Change glyphs in glyphs.png. Each line of glyphs.txt gives a character code followed by x, y, width and height in pixels. Uppercase and lowercase letters share cells.

Save your edits and press F5 to reload. Disable the mod and apply to restore the original.

## Minimal manifest

This example keeps the same ID and targets as [mod.json](mod.json). Give a new mod its own unique ID before installing both copies.

```json
{
  "format": 1,
  "id": "example.fuente",
  "name": "Scoreboard Letters",
  "version": "1.0.0",
  "author": "Example",
  "type": "font",
  "changes": [
    {
      "kind": "font",
      "target": "i_upupandaway",
      "file": "glyphs.png"
    }
  ]
}
```

[USMProject modding guide](../../../docs/modding/index.html)
