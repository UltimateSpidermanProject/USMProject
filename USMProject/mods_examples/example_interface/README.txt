Diamond and Skyline
Adds a diamond to the health display and a night skyline to Remaster loading screens.

sample.png -> I_HG_SPIDERMAN_ICON
loading.png -> loading

1. Copy the whole example_interface folder into the active mods folder. Keep mod.json directly inside example_interface.
2. Open Mods, enable Diamond and Skyline and apply the changes.
3. Play as Spider-Man and check the portrait beside the health bar. In Remaster, select the new loading screen interface and start a mission to see the skyline. A mission-specific cover takes priority.

Keep the transparent border in sample.png. Use a 16:9 image for loading.png and leave the bottom strip clear for captions.
Save your edits and press F5 to reload. Disable the mod and apply to restore the original.

See README.md for the manifest and the modding guide.

Shader and channels

These images are drawn by the interface. Keep the icon edges transparent and preview them over dark and bright scenes. For the loading cover, check the full frame and title placement. A world shader cannot be selected for a UI image.
See docs/TEXTURE_SHADERS.md in the USMProject folder.
