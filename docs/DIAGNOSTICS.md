# Game diagnostics

Start the game from the launcher. When the game closes, reopen the launcher and select **Diagnostics**. It opens the local `Diagnostics` folder beside the launcher. The folder needs write access. Nothing is uploaded automatically.

- **Crash or launch failure** — Send `LastFailure.txt` after checking the timestamp. The launcher updates it when the game process exits with a nonzero code. A normal exit leaves the last failure intact. An early failure may only contain an exit code.
- **Stutter or unexpected behavior** — Sort by date and open the latest `USMProject-<process ID>.txt`. Each run starts a new report or replaces the one with a reused process ID. You can remove old reports after closing the game.
- **What to include** — Add the mission or location, what you did just before the problem, how often it happens and whether it still happens without mods. Review the text before posting it. Keep saves and original game files private.

## Reading a report

The header shows the build, UTC time, edition, renderer, memory, logical CPU count and worker count. The Vulkan section records device initialization, GPU and raw driver version when available. Graphics settings and playlist counts help reproduce the session.

Frame samples record recent FPS and the longest gap between displayed frames since the last sample, in milliseconds. Gaps above 50 ms can include loading screens and window changes. They do not identify the cause on their own.

When Windows delivers an exception to the engine, the report may include the module name and offset. An exit of `0xC0000005` indicates an invalid memory access. `0xC0000374` indicates heap corruption. Neither identifies the faulty component by itself. A power failure, system hang or forced shutdown can leave an incomplete report.
