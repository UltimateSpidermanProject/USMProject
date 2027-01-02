# USMProject mods

**Replacing an image?** Check [Texture shaders and alpha](TEXTURE_SHADERS.md) first. The same image can supply a wall mask, a character highlight or an opaque street surface, depending on its material. In the [asset browser](modding/index.html#q=STR_STREETMID&type=Textures&pack=CITY_ARENA), select a texture and open **Shaders & materials**. A texture change inherits the existing shader. A `shader` field in `mod.json` is invalid.

Use the [Asset browser](modding/index.html) to look up resource names, IDs and packs. For audio, start with [Sound lookup](modding/index.html#q=FE_MM_ACCEPT). The index links each request alias to the wave and banks it uses.

## Your first five minutes

1. In USMProject Mods, open **Examples** and click **Install** on `example_text`. You can also copy that folder from `USMProject/mods_examples` into `USMProject/mods`. A standalone viewer launched without the launcher looks for `mods` beside its executable. Check that you have `mods/example_text/mod.json`. Leave `_source` outside the active library.
2. Open **Mods** from the main menu. You can also press **M** on the main menu or while paused. On a controller, press **Y** while paused.
3. Select a mod with **Up** or **Down** and press **Space** to toggle it. In Remaster, press **Down** on the last mod to enter the **2 × 6 action grid** below the list. **Left** or **Right** also moves focus from the list to the actions. Navigate the grid with the arrow keys or D-pad and press **Enter** or **A** to run the selected action. A vertical move past the outer edge returns to the selected mod. You can also click a row or button.
4. Press **R** to apply your changes. **Escape** closes the menu and discards any unapplied edits. With the English text example active, look for **KEEP PLAYING** and **NEW ADVENTURE**. The Spanish version displays “SEGUIR JUGANDO” and “NUEVA AVENTURA”.
5. Edit `en.json` or `es.json` in the installed copy, save it as UTF-8 and press **F5** or choose **Apply**. **F6** also requests a model reload. A key assigned under **Controls** retains its gameplay function.

Mods start disabled. The game opens original assets read-only. Mod preferences live in `mods.json` beside `graphics.txt`. Runs with `--hidden` leave those preferences unchanged. To try another library, pass `--mods-dir "D:\my mods"`. To start without loading mods, use `--no-mods`. If USMProject closes unexpectedly with mods active, choose **Start without mods** to check the game for one session or **Start with mods** to load your usual selection. Enter starts without mods. Both options keep your saved preferences.

## TexMod texture packs

To use an existing texture pack, open **USMProject Mods** and select the original PC game under **Settings › General**. Choose **Import a mod** (**Ctrl + O**) or drop a classic `.tpf` file onto the window. You can also open `texmod.def` or `TexMod.log` alongside the referenced images. Extract any outer RAR or 7z archive first.

The manager looks for a matching first mip level in the installed game textures. A TexMod ID describes texture contents. The `target` in `mod.json` identifies a game resource by name or name hash. When a match is missing or ambiguous, check the [asset browser](modding/index.html) and set the target and pack manually. For example, Spider-Man's body uses `US_BODY_HIGH` in `ULTIMATE_SPIDERMAN`. Some packages need manual work or contain unsupported images.

Review the name, author, suit choice and possible conflicts in **New mod**. Click **Create mod**, enable the result in **Library** and click **Save**. Choose added Spider-Man or Venom suits in **Unlockables → Costumes**. The conversion leaves the original PCPACK files intact and runs no code from the package. Both editions can use the resulting native mod without TexMod installed.

See [Importing TexMod textures](../modtool/README.md#importing-texmod-textures) for detailed steps and limits.

## Share a .usmmod package

Select a mod in the USMProject Mods library and choose **Export .usmmod**. The tool saves a compressed file in its export folder. Attach that file to a Discord message to share it.

To install one, choose **Import a mod** in USMProject Mods or **Import mod** in the game's Mods menu. The game uses the installed Mod Tool to validate and install the package. Imported mods start disabled. Select the new mod and apply it when ready. Mod Tool also accepts existing ZIPs and the TexMod formats listed above.

A native package is a ZIP archive with these files at its root:

- `usm-package.json` with `{"format":"usmproject.mod","version":1}`.
- The existing `mod.json` and the files it references, including any font atlas sidecars. Relative paths within the mod are preserved.
- Optional `preview.png` and small README or license files.

The package version is separate from the manifest schema and the mod's own version. Android support is planned around the same package. A different tool may use the same extension, so USMProject verifies the package header on import.

## A complete example

Save this manifest as `mod.json` and place `road.png` in the same folder.

```json
{
  "format": 1,
  "id": "workshop.road",
  "name": "Turquoise road",
  "author": "Workshop",
  "version": "1.0.0",
  "type": "texture",
  "description": {"es": "Cambia la calzada.", "en": "Changes the road."},
  "editions": ["original", "remaster"],
  "tags": ["city"],
  "requires": [],
  "load_after": [],
  "incompatible": [],
  "changes": [
    {"kind": "texture", "target": "STR_STREETMID", "file": "road.png", "pack": "CITY_ARENA"}
  ]
}
```

A mod ID can contain lowercase letters, digits, periods, hyphens and underscores. Every change needs a `kind`, a `target` and a `file`. The target can be a resource name or an eight-digit hexadecimal hash such as `0x1234ABCD`. Add `preview.png` to the mod folder for a thumbnail. A description can be a plain string or an object with localized strings keyed by `es`, `en`, `fr`, `de` and `it`.

## Load order and conflicts

Press **U** to move a mod up and **J** to move it down. When two changes overlap, the last one applied wins. A change without a `pack` overlaps a pack-specific change to the same resource. A complete pack can override earlier changes. Press **C** to list affected mods. The game checks pack names and texture targets in the background. Warnings about missing targets may appear after the list opens. Use the detail pages to review changes and warnings.

To see how priority works, install `example_conflict_a` and `example_conflict_b`. Both change the daytime sky. Enable both, apply the changes, reverse their order and apply again.

| Manifest field | Effect |
|---|---|
| `requires` | All listed mod IDs must be present and enabled. |
| `load_after` | The mod loads after each listed mod that is present and enabled. |
| `incompatible` | The listed combinations cannot load together. |

A disabled dependency, a dependency cycle or a duplicate ID produces an error. **Create a new mod** prepares an empty folder and a manifest. **Editing mode** watches active files during play and waits for writes to finish before reloading them.

## Resource types

| Kind | Files and scope |
|---|---|
| `texture` | RGBA PNG or compatible DDS. Vulkan generates scene mipmaps only for textures used exclusively by buildings. Character and suit replacements keep a single texture level. Images can be up to 8,192 pixels on each side. Each input file can be up to 64 MiB, with a shared budget of 384 MiB. **Export textures** saves the hero's textures as PNGs named by hash in `mods/_exportado` and skips existing files. |
| `ui` | A PNG targeted by the panel texture ID. |
| `model` | GLB 2.0 with an internal BIN chunk, indexed triangles, positions, normals and UV0. Apply transforms before export. Characters require `JOINTS_0` and `WEIGHTS_0`, up to four normalized floating-point weights per vertex, named bones and a compatible pose. The importer splits parts that exceed 20 bones. Specify the pack and mesh name, such as `mailboxa000` in `CITY_ARENA`. |
| `font` | A private TTF or OTF, or a PNG with a matching TXT file of the same base name. Each line contains five space-separated integers in this order — Windows-1252 character code, x, y, width and height. Omitted glyphs and the original font metrics remain unchanged. |
| `text` | One JSON file per language. For example, target `es` and supply an object whose keys are text IDs and whose values are translations. |
| `pack` | A complete PCPACK applied in memory. Use the pack name as the target. |
| `music` | A 16-bit PCM WAV. See [Custom music](#custom-music). |
| `gameplay` | A JSON menu for the [Gameplay SDK](modding/gameplay.html). Omit `pack`. |
| `sound` | A 16-bit PCM WAV targeted by the requested alias or effect name. See [Sound aliases and direct requests](#sound-aliases-and-direct-requests). |

## Character costumes

Enable the packages under **Mods** and press **R** to apply them. A short sound marks a selection change. A confirmation sound signals success and a lower-pitched sound indicates an error. Check the status message at the bottom of the menu. **F5** reloads images and fonts. Use **F6** for models.

In free roam, open **Pause → Unlockables → Costumes**, choose a variant for the current hero and press **Enter** or **A**. The **gold check mark** identifies the equipped costume. You can enable several variants at once and wear one per hero. The game saves this choice with your mod preferences and preserves progress on the original costumes. To restore the regular model, choose a built-in costume or the Venom entry, as appropriate.

Use `"type": "skin"` to group textures and models or `"type": "model"` for a GLB. The loader recognizes Spider-Man and Venom packs. To make your intent explicit, set `"character": "spiderman"` or `"character": "venom"` together with `"mode": "add"`. A skin with no character specified defaults to Spider-Man if the loader cannot identify Venom. Use `"mode": "replace"` for changes that should always apply while the mod is enabled. Object models replace their resources directly. The costume gallery can make its own portrait for an added Spider-Man suit.

### Automatic costume portraits

For Spider-Man skins and models in **add** mode, leave out `preview.png` to show a portrait of the model wearing the new textures in **Unlockables → Costumes**. The game renders the head and chest from the idle pose. Highlight a tile to inspect the rotating model before equipping it. The gold check stays on the worn suit.

For custom artwork, place a valid `preview.png` beside `mod.json`. It takes priority in the tile and appears in the large Remaster preview before equipping. Keep important details near the center. The Remaster tile is 164 × 116 design units. The generated portrait is 328 × 232 and stays in memory. USMProject never writes it to the mod folder.

After editing the texture, press **F5**. After changing a GLB, press **F6** and reopen Costumes. For a quick test, enable two added suits that change the same body texture. The two tiles should show different colors, and switching the highlighted tile should leave the equipped model unchanged.

## Custom music

### Personal MP3 playlists

Start the game once to create two folders beside `USMProject.exe`. Drop your own MP3 files directly into either folder and restart the game. The music volume setting applies to both playlists. No Mod Tool, JSON or WAV conversion is needed.

| Folder | When it plays |
| --- | --- |
| `CustomMusic/FreeRoam/` | While exploring the city outside story missions |
| `CustomMusic/Combat/` | During nearby fights and for six seconds after the last combat action |

Tracks shuffle within each folder. An empty folder leaves the game's music in place for that activity. Remove the MP3s and restart to restore the normal score. Cutscenes keep their own audio.

Use mono or stereo MP3s at 8–96 kHz. Each folder accepts up to 2,048 tracks. Both file size and decoded 16-bit audio are limited to 128 MiB per track (about 12 minutes at 44.1 kHz stereo). The player skips unreadable tracks. Windows N editions may need the Media Feature Pack. The session report logs counts and playback changes without recording song names.

### Replacing a specific track with a mod

Place a 16-bit PCM WAV in your mod folder. The file can be mono or stereo, with a sample rate from 8 to 96 kHz and a maximum size of 64 MiB. A music change uses the music channel, respects its volume setting and matches the track name or alias the game requests. Omit `pack`. This example replaces the main menu track when you put `menu.wav` beside `mod.json`.

```json
{
  "format": 1,
  "id": "local.menu",
  "name": "My menu theme",
  "version": "1.0",
  "author": "Local",
  "type": "music",
  "changes": [
    { "kind": "music", "target": "FE_MUSIC_MAINMENU", "file": "menu.wav" }
  ]
}
```

Other targets include `FE_MUSIC_CREDITS` and `CIT_01SH01_MUS_Cityloop_1` through `CIT_01SH01_MUS_Cityloop_4`. Apply the mod while the track is playing to change the sample without restarting the mission. The playback position adjusts to the replacement file's duration.

## Remaster loading screens

The `loading` UI target replaces the entire image. For a specific mission, append the script ID to `loading_`, as in `loading_s02_workout`. A mission-specific cover takes priority over the general one. To change the lettering, target the `remaster` or `i_upupandaway` font. Test the two changes separately with `example_interface` and `example_font`.

```json
[
  { "kind": "ui", "target": "loading", "file": "portada.png" },
  { "kind": "font", "target": "remaster", "file": "letras.ttf" }
]
```

## Collector's Edition

Extras are available under **Unlockables** from the start, including on existing saves. In Remaster, open the **Extras** tab. In Original, use the two entries at the bottom of the menu. **Enter** or **A** starts and stops playback. **Escape** or **B** also exits a video. Collector's Edition flags are applied in memory and leave campaign rewards locked until you earn them.

With your own PS2 disc image, you can watch the video for each extra and the X-Men trailer. The player looks for the ISO in the `ps2` folder alongside `pc` and uses a local installation of 64-bit VLC 3. If the ISO is elsewhere, set `OPENUSM_COLLECTOR_ISO` to its full path. The player reads the original video and audio directly from the disc image without extracting files. If video playback cannot start, the player tries the PC audio. The G4 entry plays the full interview from the disc or the first part of the PC audio. Parts 2, 3 and 4 of the PC audio have separate entries.

## Using one mesh in several scenes

Street gameplay and a cutscene can load the same character from different packs. The rigged model example, `example_rigged_model`, declares two changes to `ultimate_spiderman000` that both use `model.glb`. One targets `ULTIMATE_SPIDERMAN` and the other targets `PK_V03_THROW_DOWN`.

For a different scene, run `pack_model list` on its pack to find the actual mesh name. In this version, specify the pack for each model change. If you omit it, the loader tries to infer the pack by stripping trailing digits from the mesh name. That search can miss copies.

A primitive without an assigned GLB material inherits the material of the mesh it replaces. To change the donor artwork, add a `texture` change. Omit `pack` from that change to reach copies with the same texture name. If the artwork also appears on other characters, restrict the texture change to the pack you need.

## Testing without changing your profile

In PowerShell, set `$testDir` to an existing temporary directory. Set `$viewer` to the viewer executable, `$packs` to the PC pack directory and `$examples` to the examples directory. Run the commands in a separate PowerShell session so the temporary environment stays isolated.

The first viewer command tests the menu and checks the Spanish labels in the text example. Repeat it with `--remaster-ui --picture 3` to test the other edition. The second mounts the model and costume examples, draws a reference frame and runs 100 alternating reloads.

```powershell
$env:LOCALAPPDATA = Join-Path $testDir 'profile'
$env:TEMP = $env:TMP = $testDir
& $viewer --game $packs --language spanish --hidden --frames 2 --mods-dir $examples --mods-test
& $viewer --pack (Join-Path $packs 'ULTIMATE_SPIDERMAN.PCPACK') --mesh-row 0 --mesh 0 --auto-texture --renderer vulkan --hidden --frames 2 --mods-dir $examples --mods-test
```

## Troubleshooting

- Check the filename and line number in the error message. The manifest parser rejects JSON comments, trailing commas and duplicate keys.
- Use paths relative to the mod folder. Avoid links, drive letters, reserved Windows names and `..`. Mods contain data only. The loader never runs the example generator or code supplied by a mod.
- If a damaged file interrupts a reload, the previous working version stays active. Fix the file and apply the changes again.
- A topology change can prevent facial expressions from working. An existing mesh instance may need a scene reload. Geometry-only replacements use the donor materials.
- Share only your own files. Keep private exports and original game packs out of the examples.

## USMProject Mods

Run **Mods.cmd** to open the manager and **USMProject.exe** to open the launcher. If you downloaded the source code, run [BUILD.bat](BUILDING.md#on-windows-buildbat) first. Both use the library in `USMProject/mods` and the profile in `%LOCALAPPDATA%\USMProject`.

If you already have a profile or mod library from a previous release, USMProject keeps using its existing folder until you move it. When both folders exist, the new path takes priority. Close the game and manager before moving any files.

The examples are embedded in the manager and available in `USMProject/mods_examples`. The built-in Mod Menu installs into the active mods folder on first launch. See the [Gameplay SDK](modding/gameplay.html) for its JSON format and actions. Collector's Edition extras work with every example disabled. To try a package, install it from **Examples**, enable it in **Library** and click **Save**. If you install and enable both conflict examples, the later row takes priority. Open **Conflicts** to check the result after reordering them.

## Sound aliases and direct requests

Start with [Sound lookup](modding/index.html#q=FE_MM_ACCEPT). Search for `FE_MM_ACCEPT` or `aliased_sound_fe_mm_accept`. Both searches lead to the same wave in `CITY_ARENA.WBK`, at index 33. The **requested name** determines which replacement plays.

| Request | ID | When to use it |
|---|---|---|
| `ALIASED_SOUND_FE_MM_ACCEPT` | `0x4EEDD2AD` | The Mods menu requests this wave directly for its confirmation sound. Use this target to test `example_sound`. |
| `FE_MM_ACCEPT` | `0x49D2C453` | Use this target when the caller requests the alias. Its GLOBAL record selects the same wave with a gain multiplier of 0.5 and a pitch multiplier of 1. |

USMProject checks for a direct wave first. If it finds none, it resolves one alias through the GLOBAL table in `GAME.PCPACK`. The mod lookup uses the original request ID. A replacement for the wave therefore leaves requests made through `FE_MM_ACCEPT` unchanged, and replacing that alias leaves direct requests unchanged. Other aliases that share the wave keep their own behavior.

The shipped `example_sound` example uses a short test click for the direct request.

```json
{"kind":"sound","target":"ALIASED_SOUND_FE_MM_ACCEPT","file":"sample.wav"}
```

To replace only requests through the alias, use the following change. To cover both request names, include both objects in `changes`.

```json
{"kind":"sound","target":"FE_MM_ACCEPT","file":"sample.wav"}
```

Original first requests `ALIASED_SOUND_FE_PS_ACCEPT` when confirming from pause. This name has no separate wave in the reference installation, so the menu falls back to `ALIASED_SOUND_FE_MM_ACCEPT`. The alias `FE_PS_ACCEPT` points to the same wave and only affects requests made under that alias. Test the direct main-menu cue by applying the example from **Mods** on the main menu.

The engine keeps the bank and alias settings for gain, pitch, spatial position and distance. After a reload, the new sample plays the next time the game requests that sound. The optional `pack` field limits the change to a WBK bank. Use the on-disk filename without its extension, such as `CITY_ARENA`.

Use a 16-bit PCM WAV with the same limits as [Custom music](#custom-music). The `example_music` example includes one second of silence to test `FE_MUSIC_MAINMENU`. Replace `sample.wav` with your own WAV. A manifest entry can replace an existing request, but it cannot make the game play a missing resource.

## Customizing extras

The `example_collection` mod replaces the Remaster **Extras** tab banner with a PNG using `kind` set to `ui` and `target` set to `collector`. The recommended size is 632 × 184 pixels. The example installs no videos, voice tracks or disc files. The `example_font` example supplies a font atlas and its metrics. The `example_interface` example demonstrates loading screen artwork.

## Reloading models

**F6** waits for a district load or cutscene to finish before making the new model active. If you request another reload, the latest request wins. Switching characters or exiting cancels the pending request.

To equip a model or skin in `add` mode, pause the game and open **Unlockables → Suits**. The main menu lets you inspect variants. To return to the base model, use the same tab while paused whenever variants are available.

## GLB model materials

Each primitive with a material index retains its color, texture and alpha when the importer splits it into bone palettes. The index identifies the material even when several materials share a name. Primitives without a material keep the materials of the object they replace.

- **Base color.** The loader supports `pbrMetallicRoughness.baseColorTexture` with a PNG embedded in the BIN chunk and `TEXCOORD_0`. The RGBA components of `baseColorFactor` must be between 0 and 1. They work with or without a texture. RGB factors are applied in linear color space. Alpha is applied separately.
- **Transparency and wrapping.** `OPAQUE` ignores alpha. `MASK` uses `alphaCutoff` between 0 and 1, with a default of 0.5. `BLEND` uses the translucent pass. The loader reads `doubleSided` and supports `REPEAT` and `CLAMP_TO_EDGE` for `wrapS` and `wrapT`. Masking happens before filtering.
- **Rendering limits.** The engine retains the donor rig, comic-style lighting and character reflections. It does not implement PBR shading, metallic or roughness properties, normal maps, emission or per-texture filter selection. The importer rejects UV sets other than 0, `KHR_texture_transform` and `MIRRORED_REPEAT`. Character passes and the D3D9 viewer retain their face-culling and transparency-sorting limitations.
- **Reload behavior.** The model and its maps become active together. **F5** keeps both when it reuses the pack. **F6** validates and replaces the model and its materials. The change becomes visible when the new scene loads. A failed reload leaves the previously active package in place.
