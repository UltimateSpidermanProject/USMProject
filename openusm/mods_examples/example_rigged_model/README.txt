Jointed Mannequin
Adds a block mannequin to the costume list to demonstrate how named joints follow animations.

model.glb -> ULTIMATE_SPIDERMAN / ultimate_spiderman000
model.glb -> PK_V03_THROW_DOWN / ultimate_spiderman000

1. Copy the whole example_rigged_model folder into the active mods folder. Keep mod.json directly inside example_rigged_model.
2. Open Mods, enable Jointed Mannequin and apply the changes.
3. Open Unlockables > Costumes and equip Jointed Mannequin. In free roam, run and jump to see the blocks follow the arm and leg joints.

Edit model.glb while preserving joint names and skin weights. Both pack entries use this file, so a change affects both appearances.
Save your edits and press F6 to reload. Disable the mod and apply to restore the original.

See README.md for the manifest and the modding guide.

This example omits preview.png. Open Costumes to see a portrait generated from the model. To use your own image, add preview.png alongside mod.json in your copy, then reload the mod.

Shader and channels

The character keeps its donor lighting. Put alphaMode inside a GLB material if you need a mask or transparency. The texture manifest cannot select a shader. Press F6 and reload the scene to check model changes.
See docs/TEXTURE_SHADERS.md in the USMProject folder.
