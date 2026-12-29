# Graphics remaster plan (`remaster-visual` branch)

**Merged into the game on December 25, 2026** (see `REMASTER_VISUAL.md`). The following is the history of that branch.

## Fixes required during integration

- The headlight system kept a fixed table of 10 car models. Missions add their own cars, which caused an out-of-bounds write and a crash in S01.
  The `beam_faces` and `beam_cars` tables now grow as needed.
- Carnage began using Venom's rendering path and stopped reporting the tips of the tendrils he uses to strike (`pcanim_preview.cpp`).
- The new renderer caught up with features added to the original in the meantime, including clamped and scrolling textures, single-sided faces,
  character fades and the depressions left by ground decals.
- The `kWipe` fade flag shared a bit with `ClampU`. It now uses the combination `Flat | Grade`.

The work was limited to visuals. It left `USMProject/engine/world` and gameplay logic untouched, kept the original graphics available,
made no commits and required permission for downloads.
The user requested photo mode and smoothed models, then dropped both.

| Stage | Scope | Status |
|---|---|---|
| 0 | 64-bit build and in-process video playback | Complete |
| 1 | Black shadow moving left across menus, black screen during loading and new health bars without names | Complete |
| 2 | HDR, cartoon shader, materials and HD textures | Complete |
| 3 | Ray-traced shadows and occlusion, smart scaling | Complete |
| 4 | Reflections, cubemaps, volumetric lighting and interiors behind windows | Complete |
| 5 | Day and night, rain, particles, webs and the symbiote | Complete |
| 6 | HDR display output and distant city | Complete, untested on an HDR monitor |

Ray tracing requires a 64-bit executable because the NVIDIA driver only exposes it to 64-bit applications.

## Second batch, requested December 24 and completed

- **Completed features** include the new map (M) with the day cycle, mouse wheel zoom, hero switching, cards and tips that let play continue,
  a smaller interface, a single shadow on pause, removal of the blue bar, subtitles, portraits extending outside their frames, actual beams for lamps and headlights,
  nighttime highlights, water and shaded reflections, citywide rain, Venom's tongue and Carnage's tendrils.
- **Unverified behavior** includes the full Carnage fight and possible light pop-in during fast movement. The automated test fails to finish that fight on both the base build and the remaster. Lighting was reviewed only in still frames.
- **Known limitation** when ray tracing is off. Lamps cast no shadows, so a beam can pass through a wall.
- `scripts/build_remaster64.sh` queues builds with `flock` to avoid exhausting WSL memory.

## Where to resume

- **Build status.** The completed executables were copied to `USMProject/build/`. They were `asset_viewer_win32-latest.exe` (64-bit, with
  `movie_bridge32.exe` next to it) and `asset_viewer_win32-32bits.exe` (without ray tracing). No commits were made.
- **HDR testing** still requires an actual HDR monitor.
- **Pre-existing game issue.** The campaign test sometimes stalls in `v03_throw_down`. The automated player and the opponent fall through the ground.
  In 32-bit tests the base game stalled in 2 of 4 runs and the remaster in 3 of 4. INFERENCE. The automated player teleports just as the set of loaded districts changes.
- **Pre-existing test failure.** `OpenCity.combat_tour_runs_to_its_end` also fails on the base build, with 1286 of 1287 tests passing.
- **Pre-existing loading issue.** The ground mesh in Rhino's alley (S03) is missing even with the original graphics.
- **Stage 0.** Videos have sound. DirectSound muted the helper because its window lacked focus. `movie_sound32.h` gives Bink a device whose sounds play independently of focus.
- **Stage 1.** The title screen, Options, loading screen, free-roam welcome, pause, return to the menu and bosses were checked in a real game window.
  To capture the actual window, use the `gNOMBRE` step in `drive.ps1`. PrintWindow (`sNOMBRE`) fails during gameplay.
- **Stages 2 through 4 cover the new renderer.** Use `--picture 0..3` and `--picture-scale 50..100`, or Options > Picture > Graphics / Scaling.
  - `USMProject/tools/vulkan_enhanced.inl` manages resources and pipelines. `vulkan_enhanced_frame.inl` renders one frame. Both are included in
    `vulkan_viewport.cpp` and draw inside the window render pass, leaving the original path unchanged.
  - `USMProject/tools/shaders/enhanced/` contains the shaders. They are listed in `CMakeLists.txt` and `enhanced_shaders.h`.
  - `USMProject/tools/remaster_light.inl` handles time-of-day lighting, per-surface materials and ray-tracing geometry.
  - `OPENUSM_GPU_TIMES=1` prints `VULKAN_GPU_MS` for each pass.
- **Stage 5.** Use `--picture-time 0..5` or Options > Free-roam time. `light_hour()` chooses the time and `LightHourGuard` restores the game's own time at the end of the frame.
  Streetlights come from the districts' `obj_streetlamp` poles (`light_find_lamps`).
  As in the original game, additive glows are summed in display space (`effect.frag`).
- **Stage 6.** Use `--picture-hdr` or Options > HDR display. In HDR mode the entire frame is drawn in RGBA16F and `hdr.frag` converts it to HDR10.
  The `kFar` branch of `world.frag` handles windows in the distant city.

## Third batch, the city and environment in the new renderer (U52, requested December 25)

On December 25 the user decided that **the Original edition should render exactly as specified by the 2005 game code**, including its outlines,
lighting and shadows. Everything in this batch is NATIVE and applies only to **Remaster**.

The Remaster city has HDR lighting, shadows and reflections. The characters use comic-book shading (`comic.glsl`).

| Stage | Scope | Acceptance criteria | Status |
|---|---|---|---|
| C1 | **Comic panels and cutscenes.** Draw the scenery through `world.frag` / `light.frag` in each panel, using that panel's camera and lighting | The visual style stays consistent across panels in the same cut (`V01_IGC1_1_PACK`, `V02_CUTSCENE1_PACK`, `V02_CUTSCENE3_PACK`) | Opaque panels and covered regions of transparent panels use Remaster lighting. Authored cast styles use their own passes. |
| C2 | **Shared lighting.** Have `body_light` and the city read the same lamp list and time of day. Use the room lights indoors | The hero and the adjacent wall brighten and darken together as the hero passes a lamp | Pending |
| C3 | **Ink outlines for scenery.** Outline silhouettes of buildings, cornices, cars and trees. Measure lines with the rendering camera and thin them with distance. Exclude glass, water, sky and the distant city | Consistent screen-space thickness in `--city-shots` across all 12 test districts and no flicker while swinging | Pending |
| C4 | **Two-tone scenery.** Apply hard-edged shadows tinted by time of day over the original textures | Compare all four conditions (day, night, rain and sunset) with the original image of the same location | Pending |
| C5 | **Distance.** Blend the nearby and distant city gradually to avoid sudden model or lighting changes | No abrupt changes between frames on the automated `--city-route` run | Pending |
| C6 | **Performance.** Reach 60 FPS at 1080p on High and Ultra with automatic scaling | Run `OPENUSM_GPU_TIMES=1` before and after each stage on a rainy street | Every stage |

The Remaster compositor uses each world panel's camera for particle billboards and depth sorting within the effect list. The lit pass also handles subtractive particles. Overlapping world panels keep separate rain buffers, and cast-only and indoor panels suppress the rain overlay.

World panels without sky keep the artwork beneath their uncovered pixels. The compositor uses each camera’s depth to apply Remaster materials to solid pixels, including when the page saves a held panel.

The three C1 example packs completed their Vulkan cutscene runs. A synthetic scene verified the uncovered pixels of live and held panels and byte-identical Original captures with the Remaster panel option toggled. A visual review of the remaining cutscenes is still pending.

- Compare Original screenshots before and after each stage. Every pixel must stay the same.
- None of this work may read or modify game state.
- Keep a switch for each stage in Options > Picture until that stage is approved.
