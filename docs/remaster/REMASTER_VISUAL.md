# Remastered interface and graphics

The remastered interface and graphics became part of the game on December 25, 2026. They previously lived on the `remaster-visual` branch.
One 64-bit executable supports both editions. Choose **Edition** under Options > Graphics to switch between them.
The game saves your choice in `graphics.txt` (`edition` 0 for Original, 1 for Remaster) and restarts.
The first launch uses Original. In that edition the game draws none of the features below, although `graphics.txt` retains the Remaster settings for next time.

This visual layer runs on top of the USMProject viewer. It reads the game state and draws it differently.
Missions, physics, combat, the gameplay camera and save files are unaffected.
All of this is NATIVE code with no corresponding retail address. The original interface remains intact.

| File | Purpose |
|---|---|
| `USMProject/tools/remaster_ui_win32.{h,cpp}` | Draws the interface in GDI+ at the window resolution |
| `USMProject/tools/remaster_sink.h` | Collects what the original HUD would have displayed |
| `USMProject/tools/remaster_viewer.inl` | Adds menus, HUD, gallery, menu city and tests to `App` |
| `USMProject/tools/remaster_cards.inl` | Keeps bars, the minimap, tips, prompts and the FPS counter as separate images on the GPU |
| `USMProject/tools/remaster_map.inl`, `remaster_map_ui.inl` | Handles the logic and rendering of the full map (M) |
| `USMProject/tools/remaster_wipe.inl` | Draws the black shadow between screens |
| `USMProject/tools/remaster_notes.h` | Provides original text for the 40 character profiles |
| `USMProject/tools/asset_viewer_win32.cpp` | Contains only short hooks into the components above |

## Usage

- The remastered interface is on by default in Remaster. Change it under Options > Interface > Remastered interface.
  The setting is saved in `graphics.txt` (`remaster_ui`).
- `--retail-ui` / `--remaster-ui` force the corresponding interface. Both `--remaster-ui` and `--picture 1..3` also enable the Remaster edition. Use `--no-menu-city` to hide the city behind the menu.
- With `--hidden`, the remastered interface is off by default so the usual tests check the original interface.

## Test

`asset_viewer_win32.exe --game <packs> --frontend-test --remaster-ui --hidden --frames 2 --capture x.bmp`
visits every screen, checks that the same actions are reachable and saves a screenshot of each screen.

## Behavior

- The cards (`remaster_cards.inl`) are drawn once. After that, only their position and opacity change, so keeping a dialog on screen costs no FPS.
  The first four cards darken with the game's fades. Tips, questions and the FPS counter stay visible.
- Single-answer dialogs are acknowledged automatically. Their text appears at the bottom center as a tip while the game keeps running
  (`remaster_pass_boxes`). Yes/no questions wait for an answer. The usual dialog behavior remains in effect with `--hidden`.
- The mouse wheel zooms the gameplay camera in or out (`chase_zoom`). A value of 1 uses the original camera distance.
- In both editions, Pause > Switch hero uses the original game's city script (`toggle_hero`).
- Toggle subtitles under Options > Interface > Subtitles (`subtitles` in `graphics.txt`).
- The map (M) has a filterable legend, zoom, a compass and a clock. T advances one hour and R changes the time of day.

## Features that still use the original presentation

Videos, comic sound effects for combos, race medals and starts, thug health bars and pause pages that have yet to be redesigned.

## New graphics

Vulkan has a second rendering path alongside the original. Level 0 leaves the original path unchanged.

| Level | What it adds |
|---|---|
| Original | None |
| High | HDR lighting, materials, ink outlines, upscaled textures, shadow maps, screen-space occlusion, bloom and temporal anti-aliasing |
| Ultra and Ray tracing | Ray-traced shadows, occlusion, reflections and light beams. Requires a 64-bit executable and a GPU with ray query support |

Options > Picture includes graphics, smart scaling (Auto, Off, 77%, 67% or 58%), free-roam time and HDR display.
Auto starts at the selected resolution unless you set an automatic height limit. It can scale down under
sustained GPU load and return to that ceiling when load drops. Off locks the scene to 100%. Fixed percentages
ignore the automatic height limit. To test the Vulkan output, run `scripts/test_player_features.ps1 -Game "<game folder>" -FourK` on Windows.

Settings are saved in `graphics.txt` (`picture`, `picture_scale`, `picture_time`, `picture_hdr`). The first visible session
starts at the highest level the GPU supports. With `--hidden`, the level defaults to 0 unless you pass `--picture N`.

- Free-roam time only affects rendering. The game restores its own time at the end of each frame. Missions, the campaign,
  interiors and cutscenes keep the time set by the game.
- The 64-bit game plays videos in process with the [FFmpeg movie libraries](../BUILDING.md#movie-libraries). Both presentation modes share this player.

### Lighting, water, rain and symbiotes

| File under `USMProject/tools/` | Purpose |
|---|---|
| `remaster_beams.inl`, `shaders/enhanced/beams.glsl` | Reads the painted cones and flares on directional lamps and replaces them with actual lights. Handles headlights, brake lights and patrol car beacons |
| `remaster_rain.inl`, `vulkan_rain.inl`, `shaders/enhanced/rain.frag` | Anchors rain to the city independently of the camera, with drops, splashes and distant haze. Sheltered areas stay dry |
| `shaders/enhanced/seen.glsl` | Lights reflections in water, glass and puddles the same way as the rest of the scene |
| `remaster_symbiote.inl` | Handles Venom's tongue and tendrils and Carnage's tendrils and tubes |
| `shaders/comic.glsl` | Draws Remaster characters with ink lines, two-tone shading and rim lighting from the scene. Original keeps the 2005 ink and lighting |

- Up to 128 lights are distributed across a 16 × 9 screen grid. The strongest contributor at each point casts shadows when ray tracing is on.
- The original light sprite returns in the distance (`lamp_far`), beyond the reach of the real lamps.
- `seen_light()` in `seen.glsl` repeats the formulas in `light.frag`. Update both when you change those formulas.
- Carnage's tendrils come from his clips and his script (`engine/format/pcanim_preview`). They are hidden with original graphics.
- A rainy street takes about 2 ms more GPU time than before on an RTX 2060 at 960 × 720.

Diagnostic variables include `OPENUSM_GPU_TIMES`, `OPENUSM_SHOT="x y z yaw pitch"` (with `--hidden`), `OPENUSM_FLOOR`,
`OPENUSM_TURN=0..1` (phase of the cycle), `OPENUSM_HERO="x y z"` and `OPENUSM_RAIN_TIME` (with `--hidden`), and `OPENUSM_HDR_TEST` (exercises the HDR path on a standard display).
