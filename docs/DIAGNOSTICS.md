# Game diagnostics

Start the game from the launcher. **Diagnostics > Open logs** opens the local `Diagnostics` folder beside the launcher. The folder needs write access. Nothing is uploaded automatically.

- **Crash or launch failure** — Send `LastFailure.txt` after checking the timestamp. The launcher updates it when the game process exits with a nonzero code. A normal exit leaves the last failure intact. An early failure may only contain an exit code.
- **Stutter or unexpected behavior** — Sort by date and open the latest `USMProject-<process ID>.txt`. Each run starts a new report or replaces the one with a reused process ID. You can remove old reports after closing the game.
- **What to include** — Add the mission or location, what you did just before the problem, how often it happens and whether it still happens without mods. Review the text before posting it. Keep saves and original game files private.

## Share a performance capture

Open **Diagnostics**, enable **Record performance on launch**, and start Original or Remaster. Reproduce the slowdown and reopen Diagnostics. **Copy report and open GitHub** copies the preview and opens the project's performance form. Paste the capture into the form, describe the slowdown, then submit it. The issue is public.

The optional capture keeps a rolling set of up to 32 short activity windows. It records the build, edition, renderer, GPU vendor and device IDs, raw driver version, CPU count, memory, mission, activity, resolution, graphics settings and frame timing. It includes the time spent on known stages such as streaming, actor loading, movie decoding and presentation. The capture excludes usernames, paths, saves, input, screenshots, unique device identifiers and mod names. Recording is off until enabled. Turning it off applies to future launches. The game writes the report locally in the background and sends no data.

The frame timing fields describe intervals between presented frames. `p95_ms_upper` is the upper bound of the timing bucket that contains the 95th percentile. `max_render_ms` measures time spent inside a render attempt. `stage_peak_ms` reports peak main-thread time per scope. A scale value of zero means automatic. To compare a stutter with and without window focus, leave the game visible in both cases. The report puts focused and unfocused frames in separate windows using the foreground field and omits time spent minimized. Compare matching activities and settings. A prerecorded movie can intentionally present fewer frames per second than gameplay.

## Reading a report

The header shows the build, UTC time, edition, renderer, memory, logical CPU count and worker count. The Vulkan section records device initialization, GPU and raw driver version when available. Graphics settings and playlist counts help reproduce the session.

Frame samples record recent FPS and the longest gap between displayed frames since the last sample, in milliseconds. Gaps above 50 ms can include loading screens and window changes. They do not identify the cause on their own.

When Windows delivers an exception to the engine, the report may include the module name and offset. An exit of `0xC0000005` indicates an invalid memory access. `0xC0000374` indicates heap corruption. Neither identifies the faulty component by itself. A power failure, system hang or forced shutdown can leave an incomplete report.

## Test a graphics startup failure

Hold **Shift** while clicking **Play** for the edition you want in the launcher. This session uses basic Vulkan rendering, one sample per pixel and synchronized presentation. Your saved graphics preferences stay intact. Launch normally to switch back.

Compare the two reports for the same edition and game files. The compatibility run should contain `Vulkan: compatibility=1`. Include both reports and your GPU driver version when reporting a crash. If the crash happens before Vulkan starts, the last startup message is particularly useful.
