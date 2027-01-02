# USMProject Mods

To choose an image for a texture mod, open the [asset browser](../docs/modding/index.html), choose the source pack and check **Shaders & materials**. See [Texture shaders and alpha](../docs/TEXTURE_SHADERS.md) for the channel layout, shared materials and differences between Original and Remaster.

USMProject Mods brings the USMProject mod library, profiles, conflict resolution, mod creation and viewers for models, animations and textures into one window.

Run `Mods.cmd` in the USMProject folder or open `modtool\bin\USMProjectMods.exe`. You need 64-bit Windows with .NET Framework 4.7.2 or later. Keep `USMProjectMods.exe`, `usm_anim.dll` (used by the animation viewer) and `LICENSE` together.

On first launch, USMProject Mods uses your Windows display language when available and falls back to English. Choose **English**, **Español**, **Deutsch**, **Français** or **Italiano** in the language selector next to the **Settings** gear at the top right. Your choice takes effect immediately and is saved for the next launch. This guide uses the English labels.

## The window

Hover over an icon in the top toolbar to see its name and what it does. From left to right, the tools are grouped by task.

| Toolbar icons | What they do |
|---|---|
| **New mod** | Create a mod from your own files. |
| **Import a mod** | Import a ZIP, `mod.json`, a classic TexMod `.tpf`, `texmod.def` or `TexMod.log`. |
| **Import folder** | Add a folder containing `mod.json`. |
| **Open mods folder** | Open the installed mods in File Explorer. |
| **Models**, **Animations**, **Textures** | Inspect original game assets in the read-only viewer. |
| **Back up everything** | Save a copy of the mod list and a ZIP for each mod. |
| **Restore mod** | Open **Settings › Backups** to select a removed mod and return it to the library. |
| **Open the backups** | Open your backup folder in File Explorer. |
| **Refresh library** | Check the mods folder for changes. You can also press **F5**. |

The **Settings** gear opens the language, theme and folder options. Its other tabs cover backups, activity, keyboard shortcuts and credits.

The row below the toolbar has four tabs.

| Tab | What you'll find |
|---|---|
| **Library** | Installed mods in load order, each with a thumbnail, status and on/off switch. Select one to see details on the right. |
| **Examples** | Sample mods you can install as disabled copies in your library. |
| **Profiles** | Saved combinations of mods, load order and game edition. |
| **Conflicts** | Errors, overlapping changes and controls for choosing which mod takes priority. |

**Save** and **Play** are on the right of the tab row. The **Original** and **Remaster** selector appears only in builds that include Remaster.

Notifications appear at the bottom and disappear automatically. Error messages stay until you dismiss them. When you can reverse an action, the notification includes an **Undo** button. **Settings › Activity** keeps a record of these actions.

## Getting started

1. In **Examples**, choose a mod and click **Install**. The app opens this tab when the library is empty.
2. To add your own mod or one you downloaded, use **Import a mod** for a ZIP or `mod.json`, or **Import folder** for an unpacked mod. You can also drop several files or folders onto the window at once. Each mod needs a unique ID. Dropping a texture, model or sound opens **New mod** with that file. For older texture packs, see [Importing TexMod textures](#importing-texmod-textures).
3. In **Library**, switch on the mods you want. Search checks the name, author, ID, tags, target, pack and file.
4. Clear the search and set the filter to **All** to drag rows into load order. You can also select a mod and press **Alt + ↑** or **Alt + ↓**, or use the arrow buttons below the list. When two enabled mods change the same resource, the one lower in the list wins.
5. Choose the edition if the selector is visible, then click **Play**. This saves the list and starts that edition through `USMProject.exe` in the portable package or `Play.cmd` in a source build. Use **Save** to keep your changes without launching the game. If USMProject was already open, restart it to apply all changes.
6. Select added suit variants in the game's **Costumes** tab. The mod manager keeps your selection.

## Importing TexMod textures

USMProject Mods converts supported classic TexMod packages into native texture mods for Original and Remaster. You can use the importer's output without installing TexMod. The manager reads texture data, never runs code from the package and leaves the game's PCPACK files unchanged.

1. Open **Settings › General**. Under **Original game (read-only)**, click **Change…** and select the PC game's `USM.exe` or one of its `.PCPACK` files.
2. Choose **Import a mod** (**Ctrl + O**) or drag a `.tpf` onto the window. For loose textures, open `texmod.def` or `TexMod.log` with its images in the same folder. Extract any outer RAR or 7z archive first.
3. In **New mod**, review each image, **What it replaces (name or 0x hash)** and **Only in this pack**. If the manager finds no match or several plausible destinations, use **Textures** or the [asset browser](../docs/modding/index.html) to identify the original. Fill in the resource name or game hash and the pack. Leave the pack blank only if you want to replace every copy of that resource.
4. Check **Name**, **Author** and the unique mod ID. For an extra costume, select **New suit for Spider-Man** or **New suit for Venom** under **Is it a suit?**. Keep shared scenery changes in a separate mod so they also work with other outfits.
5. Review possible conflicts and click **Create mod**. Enable the new entry in **Library**, check **Conflicts** and click **Save**. In the game, select an added suit under **Pause → Unlockables → Costumes** while playing as that hero.

Drop several packages to review them in order. Creating a mod opens the next draft. Use the X above the file list to clear the queue and keep the current draft. Hover over the summary to see which installed mods share a target. The Conflicts tab only lists changes that are active together.

**How matching works.** TexMod identifies a texture by its contents. The manager compares that ID with the highest-resolution image (the first mip level) of installed textures. USMProject uses the resource's name or name hash and an optional pack. Pasting a TexMod ID into the target field can point to the wrong resource, even though both IDs look like `0x1234ABCD`.

**Example.** For a replacement of Spider-Man's body, check [US_BODY_HIGH in ULTIMATE_SPIDERMAN](../docs/modding/index.html#q=US_BODY_HIGH&type=Textures&pack=ULTIMATE_SPIDERMAN). Enter `US_BODY_HIGH` as the target and `ULTIMATE_SPIDERMAN` as the pack. Omitting `preview.png` lets the game render the Spider-Man portrait.

**Limits.** The importer reads PNG, JPEG, 24/32-bit BMP or TGA, and supported DDS files (uncompressed RGB or DXT1/3/5). It writes PNG textures. A loose definition must use relative paths within its folder. Each texture may have up to 8,192 pixels per side and 64 MiB per file. A package can map up to 512 textures with a 384 MiB limit on decoded pixels. Missing images, unsupported encodings or differences between game copies can prevent a match or a conversion.

## Shortcuts

| Keys | Action |
|---|---|
| **Ctrl + S** | Save the load order and enabled mods. In the editor, save `mod.json`. |
| **F5** | Reload the library |
| **Ctrl + F** | Search |
| **Ctrl + P** | Open profiles |
| **Alt + ↑** and **Alt + ↓** | Change the selected mod's priority |
| **Space**, **Enter** or double-click | Enable or disable the selected mod |
| **Space** in Animations | Play or pause |
| **Ctrl + O** | Import a mod or open a TexMod package or log |
| **Ctrl + N** | Create a new mod |
| **Ctrl + 1** through **Ctrl + 9** | Open Library, Examples, Profiles, Conflicts, New mod, Models, Animations, Textures or Settings, in that order |
| **Esc** | Close a notification or prompt |

Use **Tab** and the arrow keys to navigate the entire app. When the 3D model has focus, the arrows rotate it, **+** and **−** zoom in and out, and **Home** centers it.

If the game or another window changes the mod list, USMProject Mods reloads it when the window regains focus. If you also have unsaved changes, it warns you and leaves them untouched.

## Choosing an example

In **Examples**, choose a mod and click **Install**. **See JSON** displays its manifest. To make changes, edit the copy in your library. When you disable the mod and save, the game goes back to the resource that takes priority in the remaining list.

| Example and manifest | Where to check it |
|---|---|
| [Midnight](../USMProject/mods_examples/example_skin/mod.json) | Select the suit variant with blue and gold stripes. |
| [Jointed Mannequin](../USMProject/mods_examples/example_rigged_model/mod.json) | Try the character model under **Costumes**. Return to the base suit to undo the change. |
| [Box Mailbox](../USMProject/mods_examples/example_model/mod.json) | Replaces the city's `mailboxa000` object. |
| [Street Grid](../USMProject/mods_examples/example_texture/mod.json) | Look for a turquoise grid on the road. |
| [Diamond and Skyline](../USMProject/mods_examples/example_interface/mod.json) | Check the health indicator and the nighttime loading background in Remaster. |
| [Scoreboard Letters](../USMProject/mods_examples/example_font/mod.json) | Check the vowels and the letters in MODS. |
| [Cinema Pass](../USMProject/mods_examples/example_collection/mod.json) | Changes the Extras header in Remaster. The extras are already enabled. |
| [Confirm Click](../USMProject/mods_examples/example_sound/mod.json) | Listen for the sound when you confirm a menu option. |
| [Silent Menu](../USMProject/mods_examples/example_music/mod.json) | Replace `sample.wav` with [your own 16-bit PCM audio](../docs/MODS.md#custom-music) to hear your music. |
| [Menu Wording](../USMProject/mods_examples/example_text/mod.json) | Look for two changed options in the Spanish menu. |
| [Day Sky A](../USMProject/mods_examples/example_conflict_a/mod.json) and [Day Sky B](../USMProject/mods_examples/example_conflict_b/mod.json) | Enable both and check the conflict over the daytime sky. Reverse their order in Library. The later of the two rows takes priority for that resource. |

To add your own character variant, use `"mode": "add"` together with the `character` field. The [character costume guide](../docs/MODS.md#character-costumes) explains how this differs from a direct replacement.

## Mod profiles

Open **Profiles** or press **Ctrl + P**. Enter a name and choose **Save the current list** to keep the load order, enabled mods and selected edition. You can save a selection before applying it to the game. Each file goes in `modtool/Perfiles`.

**Load in the library** displays the new order. Review any conflicts and use **Save** or **Play** to apply it. If an enabled mod is missing, install it before loading the profile. Mods installed since the profile was saved appear at the end of the list, switched off. If there's an incompatibility, the app restores the previous selection. Your saved game and in-game suit choices stay intact.

**Export JSON** saves a copy of the ID list in `modtool/Exportaciones`. Share the actual assets separately. **Import JSON** lets you read that file in another library or restore a combination archived in `modtool/Respaldos/Perfiles`. Use **Import a mod** or **Import folder** on the toolbar to add the mod files themselves. **Archive** moves a profile into the archive folder. You can undo this from the notification.

## Load order and conflicts

**Conflicts** lists errors and overlapping changes. When two mods overlap, you'll see them side by side, the current winner and buttons to give the other mod priority or disable one. To try this, install and enable **Day Sky A** and **Day Sky B**. Both change `NAT_SKY_DAY`.

- The app resolves `requires` and `load_after` first. When two applicable changes target the same resource, the last one in the resulting order wins.
- The check compares the target type and hash, whether you specified a name or `0x` followed by eight hexadecimal digits. An empty pack field matches every pack. A whole-pack replacement is also checked against any individual changes that could affect that pack.
- Suit variants only compete when in use. Duplicate files inside one mod produce a warning.
- Errors include a missing or disabled requirement, explicit incompatibility, wrong edition, duplicate ID, dependency cycle or missing asset. Errors in an enabled mod block saving. Priority conflicts still allow you to save.

## Creating and editing mods

Click **New mod** on the toolbar, enter a name and author, then add or drop your files. Choose a type, the target to replace and, where applicable, a pack for each file. Missing information appears in red. Use **Is it a suit?** to specify a new Spider-Man or Venom variant. You can also create an empty mod and fill in paths under **Edit JSON**. The editor validates the manifest when you save, points to the line containing any error and backs up the previous version. Examples stay read-only until you install a copy.

| Type | File | Use |
| --- | --- | --- |
| `texture` | PNG, DDS | Texture name or hash |
| `model` | GLB | Mesh name and optional pack |
| `ui` | PNG | Interface elements, including `loading` |
| `font` | TTF, OTF, PNG | A PNG atlas requires a TXT file with the same base name |
| `text` | JSON | Target language |
| `music` | WAV | Music target with no pack |
| `sound` | WAV | Sound effect |
| `pack` | PCPACK | Name of the entire pack |

For an added Spider-Man suit, the in-game Costumes gallery renders a portrait from the model and its textures if you omit the image. To supply your own artwork for the gallery and the mod manager’s details pane, place `preview.png` beside `mod.json`. The limits are 4 MiB, 4096 pixels per side and 4,194,304 pixels total. The editor checks keys, types, format version 1, IDs, paths, extensions, file sizes and whether the files exist. USMProject checks actual asset compatibility at load time.

## Original game viewer

**Models**, **Animations** and **Textures** share your selection. You can view a character, play its animations and inspect each texture.

- Filter the list to show all models, characters only or packs. Search by name or pack and sort by column.
- **Models** shows the mesh, bones, in-game appearance and outline. Export the model as GLB, just the bones or all textures in the pack.
- **Animations** lets you search, play, loop, choose one of four speeds and use the timeline to stop at a particular frame.
- **Textures** shows textures from the model or the entire pack, with zoom, transparency and PNG export. The preview lists the shaders used by the selected model. Hover over the shader names for the source pack and texture ID. If the model has no matching material, the viewer shows the pack and ID instead. Click **Shader wiki** to open that texture in the offline browser. **Shaders & materials** lists references across models and explains the alpha channel, UVs and estimated Remaster lighting.
- **Replace it in a mod…** asks for your file and opens **New mod** with the target filled in.

The viewer reads the original packs and leaves them unchanged. If it can't find the game, it asks you to choose a folder. You can change this under **Settings › General**. Exports go to `modtool\Exportaciones`.

## Data and recovery

Paths are relative to the executable's location. `<USMProject>` is the folder containing `modtool`.

| Purpose | Folder or file |
| --- | --- |
| Library | `<USMProject>\USMProject\mods` |
| Mod list read by the game | `%LOCALAPPDATA%\USMProject\mods.json` |
| This app's language, theme and game folder | `%LOCALAPPDATA%\USMProject\modtool.json` |
| Original game, read-only | `<USMProject>\pc\Ultimate Spider-Man` or the folder selected in Settings |
| Profiles | `<USMProject>\modtool\Perfiles` |
| Backups and removed mods | `<USMProject>\modtool\Respaldos` |
| ZIP archives and exported assets | `<USMProject>\modtool\Exportaciones` |

If you already have a profile or mod library from a previous release, USMProject keeps using its existing folder until you move it. When both folders exist, the new path takes priority. Close the game and manager before moving any files.

**Remove from the library** moves a disabled mod's entire folder into `Respaldos\Retirados`. Click **Restore mod** on the toolbar to open **Settings › Backups**. Select a removed mod and click **Put it back in the library**. It returns disabled if its ID is available. The editor and profile saver back up the previous version before replacing it.

**Export ZIP** includes the manifest and declared files. Use **Back up everything** on the toolbar or **Back up now** under **Settings › Backups** to create a ZIP for each mod and copy the mod list if it exists. The preview and standard documents `LEEME.txt`, `README.md`, `README.txt` and `LICENSE.txt` are included when present. Keep your other working files separately. To restore a package, remove it first if its ID is still installed, then import its ZIP. To restore the profile, close the game and copy the backed-up `mods.json` to the profile path.

The ZIP importer accepts a single manifest at the archive root or inside one folder. It limits input to 1024 files, 384 MiB total and 256 MiB per file, with lower limits for some types. It rejects absolute paths, reserved names, paths outside the folder, links, duplicates and undeclared ZIP entries other than TXT or Markdown documents. Only use packages from trusted sources.

## Building and testing

`BUILD.bat` in the repository root builds the game and the tool. To build and test only the tool, run

```powershell
powershell -ExecutionPolicy Bypass -File modtool\build.ps1 -Test
```

The build uses the C# compiler from Visual Studio or its Build Tools and the .NET Framework libraries included with Windows. It downloads nothing. The executable goes into `modtool\bin`, alongside `usm_anim.dll` if you've already built the game. Animation playback requires this library. The public examples from `USMProject\mods_examples` are embedded in the executable. `gameplay_previews.txt` lists the development examples that are held back. Rebuild the tool when the public examples change.

`-Test` runs `USMProjectMods.exe --self-test` without opening any windows. It uses a separate library and profile in `build\modtool` and writes the result to `build\modtool\test.log`. To capture every page, use `--captures --size 1280x780 --scale 1.5 --lang en --theme dark --out FOLDER`. **Do not publish screenshots from the viewer** because they contain game material.

## Interface code

| File | Contents |
|---|---|
| `src/Gui/Theme.cs` | Colors, typography and spacing |
| `src/Gui/Controls.cs` | Buttons, lists, fields and other controls |
| `src/Gui/Shell.cs` | Window navigation, notifications and keyboard shortcuts |
| `src/Gui/StudioBar.cs` | Top toolbar, tabs, language and edition selectors |
| `src/Gui/ToolSymbols.cs` | Vector artwork for the toolbar icons |
| `src/Gui/ToolLabels.cs` | Toolbar labels and hover help in five languages |
| `src/Gui/*Page.cs` | One page per file |
| `src/Gui/LangTable.cs` | Shared interface text in five languages, one row per string |

The toolbar draws its own icons. Other controls use Windows fonts. No external icon library is required.

## Credits

Adapted from **USM Mod Tool**, copyright © 2026 USM Mod Tool contributors, under the MIT license included in `LICENSE` and `bin\LICENSE`. USMProject Mods retains the viewer, pack reader, exporter, icon, Windows manifest and animation library. This version manages mods through the USMProject library.
