Street Grid
Paints a turquoise grid on the asphalt.

sample.png -> STR_STREETMID

1. Copy the whole example_texture folder into the active mods folder. Keep mod.json directly inside example_texture.
2. Open Mods, enable Street Grid and apply the changes.
3. Enter free roam and look down at the center of a paved street. Look for turquoise grid lines on the dark road surface.

Draw a new pattern in sample.png. Match opposite edges so the tiles join cleanly. Start with the original 2:1 aspect ratio for a new tile.
Save your edits and press F5 to reload. Disable the mod and apply to restore the original.

See README.md for the manifest and the modding guide.

Shader and channels

STR_STREETMID in CITY_ARENA is a 256 × 128 base map. Both usstreet and smsimple use it. Both repeat along U and V. Paint an opaque tile and compare road seams in Original and Remaster. A filename cannot change the shader.
See docs/TEXTURE_SHADERS.md in the USMProject folder.
