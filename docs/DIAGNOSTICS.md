# Game diagnostics

Start the game from the launcher. **Diagnostics > Open logs** opens the local `Diagnostics` folder beside the launcher. The folder needs write access. Nothing is uploaded automatically.

- **Crash or launch failure** — Send `LastFailure.txt` after checking the timestamp. The launcher updates it when the game process exits with a nonzero code. A normal exit leaves the last failure intact. An early failure may only contain an exit code.
- **Stutter or unexpected behavior** — Sort by date and open the latest `USMProject-<process ID>.txt`. Each run starts a new report or replaces the one with a reused process ID. You can remove old reports after closing the game.
- **What to include** — Add the mission or location, what you did just before the problem, how often it happens and whether it still happens without mods. Review the text before posting it. Keep saves and original game files private.

## Check the resolution

In the session report, find the last `Presentation` line after changing resolution. On a native 4K borderless desktop,
`requested`, `drawn` and `extent` should all be `3840x2160`, with `scaled=0` and `dpi_aware=1`.
A smaller window or a lower desktop resolution can require a final resize even if the game draws a 4K image.

In Remaster, `internal` on the `Remaster` line shows the size of the 3D scene before smart scaling.
Choose **Smart scaling → Off** to keep the scene at the selected resolution. Auto can reduce it under GPU load.

## HD building facades

**Graphics → HD building facades** applies the next time the city is loaded. It starts enabled in Remaster and disabled in Original. Each edition remembers its own setting.

The city loader doubles the resolution of eligible opaque wall textures from the installed PC packs and stores the results locally. Glass, animated surfaces, characters and shared textures keep their usual paths. Texture mods have priority. The cache fits about 256 MiB and regenerates missing entries as districts load. The session log prints `FACADE_HD` counts for generated and reused textures per district. This option increases texture size independently of the display resolution.

## Remaster cinematic cache

The first playback uses the installed DAT while the Remaster prepares a local MP4 in the background. Finished copies are kept in the active profile's `cache/movies-4k-v1` folder. They preserve the source aspect ratio within 3840 × 2160. The audio and subtitle timeline come from the game. The cache keeps up to about 2 GiB across movies and prefers preserving recently played entries.

In the session log, `MOVIE_CACHE generated` confirms a completed copy and `MOVIE_CACHE hit` confirms reuse. The hit shows the stored dimensions and the frame dimensions sent to the GPU. Vulkan applies the cinema filter to both the direct DAT and cached playback. A changed DAT gets a fresh copy. If the cache is missing, damaged or unavailable, the player can read the original DAT directly. In-engine cinematics keep the live camera, animation and effects and use the selected Remaster rendering resolution and scale.

## Choose a GPU

Open **Diagnostics → GPU on next launch**. The launcher asks the game for the GPU models Vulkan detects on this computer. Select a model, close the game if it's running and start either edition. **Last GPU** shows which card rendered the last session. That card can differ from the one driving your laptop screen.

- **Auto** prefers a compatible dedicated GPU. It also works on computers with integrated graphics only.
- Each available GPU has its own entry. Identical models get numbered labels. The choice is saved in `.launcher/gpu-preference.txt` using the device's Vulkan UUID when available. Drivers without unique UUIDs use the vendor ID, device ID and position among identical models. If you rearrange identical cards with such a driver, check your choice again.
- If a GPU is unplugged, the game can use another compatible GPU without forgetting your choice. Reopen Diagnostics after connecting a GPU to refresh the list.
- Preferences saved by version 1.10.1 still work. Choose a specific model to replace an older vendor preference. If you start the engine directly, `asset_viewer_win32.exe --list-gpus` prints local device IDs and names. Set `USMPROJECT_GPU` to the ID from the second column or to `auto`. Keep device IDs private. The launcher supplies its own selection when starting the engine.

Check the latest log for `Vulkan: candidate=`, `Vulkan: selected=` and `GPU=`. If a requested GPU is missing or unusable, the game tries another compatible adapter and reports `fallback=1`. An adapter missing from the Vulkan list cannot be selected by the game. Include these lines in a report. Leave both adapters enabled.

For slow gameplay, compare at least 15 seconds of active play to a separate pause window in the same session. The pause menu may reuse a cached scene. The optional capture includes GPU type, number of Vulkan adapters and whether an explicit preference fell back. MSAA and VSync describe the active Vulkan presentation settings.

## Share a performance capture

Open **Diagnostics**, enable **Record performance on launch**, and start Original or Remaster. Reproduce the slowdown and reopen Diagnostics. **Copy report and open GitHub** copies the preview and opens the project's performance form. Paste the capture into the form, describe the slowdown, then submit it. The issue is public.

The optional capture keeps a rolling set of up to 32 short activity windows. It records the build, edition, renderer, GPU vendor and device IDs, raw driver version, CPU count, memory, mission, activity, resolution, graphics settings and frame timing. It includes the time spent on known stages such as streaming, actor loading, movie decoding and presentation. The capture excludes usernames, paths, saves, input, screenshots, unique device identifiers and mod names. Recording is off until enabled. Turning it off applies to future launches. The game writes the report locally in the background and sends no data.

The frame timing fields describe intervals between presented frames. `p95_ms_upper` is the upper bound of the timing bucket that contains the 95th percentile. `max_render_ms` measures time spent inside a render attempt. `stage_peak_ms` reports peak main-thread time per scope. A scale value of zero means automatic. To compare a stutter with and without window focus, leave the game visible in both cases. The report puts focused and unfocused frames in separate windows using the foreground field and omits time spent minimized. Compare matching activities and settings. A prerecorded movie can intentionally present fewer frames per second than gameplay.

In Remaster, `enhanced_gpu_mean_ms` and `enhanced_gpu_peak_ms` measure the enhanced rendering pass using GPU timestamps from the previous completed draw. They exclude presentation, the CPU simulation and the frame limiter. A window at a scene transition can include the last draw of the previous scene. If `enhanced_gpu_samples` is zero, no measurement was available. Compare sustained windows. A large `gpu_wait` on its own is a CPU wait and does not measure how much time the GPU spent shading.

## Reading a report

The header shows the build, UTC time, edition, renderer, memory, logical CPU count and worker count. The Vulkan section records device initialization, GPU and raw driver version when available. Graphics settings and playlist counts help reproduce the session.

Frame samples record recent FPS and the longest gap between displayed frames since the last sample, in milliseconds. Gaps above 50 ms can include loading screens and window changes. They do not identify the cause on their own.

When Windows delivers an exception to the engine, the report may include the module name and offset. An exit of `0xC0000005` indicates an invalid memory access. `0xC0000374` indicates heap corruption. Neither identifies the faulty component by itself. A power failure, system hang or forced shutdown can leave an incomplete report.

## Test a graphics startup failure

Hold **Shift** while clicking **Play** for the edition you want in the launcher. This session uses basic Vulkan rendering, one sample per pixel and synchronized presentation. Your saved graphics preferences stay intact. Launch normally to switch back.

Compare the two reports for the same edition and game files. The compatibility run should contain `Vulkan: compatibility=1`. Include both reports and your GPU driver version when reporting a crash. If the crash happens before Vulkan starts, the last startup message is particularly useful.
