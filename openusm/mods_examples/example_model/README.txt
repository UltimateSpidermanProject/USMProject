Box Mailbox
Replaces a street mailbox with a simple two-piece model using the original materials.

model.glb -> CITY_ARENA / mailboxa000

1. Copy the whole example_model folder into the active mods folder. Keep mod.json directly inside example_model.
2. Open Mods, enable Box Mailbox and apply the changes.
3. Load a city area with a street mailbox. Find the rectangular box on a narrow post. Disable the mod, apply and reload the area to compare the silhouettes.

In a glTF editor, change the shape of the box in model.glb. Keep the mesh origin, normals and UV coordinates, then export a binary glTF 2.0 file.
Save your edits and press F6 to reload. Disable the mod and apply to restore the original.

See README.md for the manifest and the modding guide.

Shader and channels

This GLB keeps the donor materials. Inspect the original base texture before repainting it. If you give a primitive its own embedded base color, edit that image in the GLB and press F6 to reload the model.
See docs/TEXTURE_SHADERS.md in the USMProject folder.
