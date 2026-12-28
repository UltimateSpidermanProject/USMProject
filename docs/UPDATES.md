# Windows updates

## For players

Choose `USMProject-Windows-Portable.zip` (Original and Remaster) or `USMProject-Original-Portable.zip` (Original only) on the [latest release page](https://github.com/UltimateSpidermanProject/USMProject/releases/latest). Extract the entire ZIP to a new writable folder outside your PC game installation. Run `USMProject.exe` and select your PC game folder. Open `Mods.cmd` for the mod manager.

### Moving from v1.0.5 or earlier to the x64 movie player

The first upgrade requires a **manual download**. Older launchers require the previous 32-bit helper in every update. They may show an offline message after the new release goes live. Check that the release notes mention the x64 movie player before downloading. Earlier ZIPs use the same filenames.

1. Close the launcher, game and mod manager. Keep the old folder and extract the new release separately. Leave any quarantined files alone.
2. To keep your setup, copy `game_folder.txt`, `openusm/mods` and `modtool/Perfiles` if present. Launcher preferences are in `.launcher/appearance.txt`, `.launcher/background.img`, `.launcher/language.txt` and `.launcher/automatic-updates.txt`. Leave old executables, DLLs, the `build` folder and `.launcher/updates` behind.
3. Run the new `USMProject.exe` and check your settings. Future updates use the new launcher's **Updates** menu.

### Updating the x64 movie player build

At startup, portable builds check the latest stable GitHub Release in the background. The launcher, engine and mod manager travel in one package for your edition. The game can run without an internet connection. You can keep using the installed version while a download is in progress.

* Choose **Updates → Restart and update** to install a ready download immediately. Close the game, mod manager and other launcher windows first.
* Closing the launcher, reopening it or starting a game leaves a downloaded update pending. Only **Restart and update** starts installation. The launcher rechecks the selected version and the ZIP before starting the installer, then checks them again before extracting files.
* Turn **Automatic download** off for manual updates. **Check now** looks for a release and downloads it. Choose **Restart and update** to install it.
* In a source build, automatic updates are off by default. Enabling them opts the local binaries into the stable channel. Local source edits stay on disk.

The updater checks the signed manifest, version, edition, archive size, SHA-256 and [exact package entries](../launcher/update-files.txt). Game data, saves, installed mods, profiles and settings are outside those destinations. A normal installation error or failed launcher startup test triggers rollback. If a file cannot be restored, keep the backup folder named in `.launcher/updates/failed.txt`. Close other programs before retrying **Check now**. If necessary, extract a fresh portable ZIP to a new folder.

## Repairing a source download

If a Windows source build stops at `rules.ninja`, open the updated launcher in that source folder. On startup it restores missing or known older versions of `BUILD.bat` and `scripts\build_windows.ps1`. Look in **Updates** for the repair result. Close the launcher before running `BUILD.bat` again.

The launcher carries both files inside the verified update. After installation it can repair them offline, even with automatic downloads disabled. It leaves custom scripts, Git checkouts and standalone portable installations alone. If a script is locked or read-only, close the other build or restore write access and open the launcher again.

Repair only changes the two build scripts. It skips older source trees that lack `openusm/tools/movie_win32.h`. To move those builds to the x64 player, download a fresh source snapshot, update your Git checkout or use the [portable release](https://github.com/UltimateSpidermanProject/USMProject/releases/latest).

## Antivirus warnings

If Avast, Microsoft Defender or SmartScreen blocks a file, stop there. Keep protection enabled and leave quarantined files in place. An [unrecognized app warning](https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/smartscreen-reputation) concerns publisher or file reputation. A named threat detection requires separate investigation.

1. Find the exact version and filename on the [official releases page](https://github.com/UltimateSpidermanProject/USMProject/releases). If you still have the ZIP, run `Get-FileHash -Algorithm SHA256 -LiteralPath .\USMProject-Windows-Portable.zip` in PowerShell, using your actual archive name.
2. Compare the result with the entry in `SHA256SUMS.txt` from that release. A mismatch means the download differs from the published package. A match confirms the bytes only. It does not establish that a file is safe.
3. [Report the warning](https://github.com/UltimateSpidermanProject/USMProject/issues/new?template=antivirus.yml) with the product, exact message, affected filename, release and step that triggered it. Omit personal paths and game files.

Maintainers can request a classification review from [Avast](https://www.avast.com/report-false-positive) or [Microsoft Defender](https://www.microsoft.com/en-us/wdsi/filesubmission) using the exact public release file. Never upload a player's installation or private data.

## Customize the launcher

Open **Customize** to switch between the automatic background, the rooftop screenshot and your own image. **Automatic** shows the loading comic after verification. Use **Choose image** or drop a PNG, JPG or BMP on the Customize screen. The launcher keeps a copy under `.launcher/`, so you can move the original file.

Choose **Selection color** or **Accent color** to open the color picker. Left and right cycle through preset colors. Changes are saved automatically and only affect the launcher. **Restore defaults** resets both colors and the background. Your imported image remains available under **Background**.

## Windows publisher signatures

The project's signed `.update` manifest authenticates an update to the launcher. Windows uses a separate Authenticode signature to identify a publisher.

For Authenticode builds, install the Windows SDK and configure the code-signing certificate in the publishing account's **Current User → Personal** store. Set `USMPROJECT_SIGNING_THUMBPRINT` to its 40-character thumbprint and `USMPROJECT_TIMESTAMP_URL` to the provider's HTTPS RFC 3161 endpoint before packaging. Keep the private key out of the source tree and release assets.

The package script signs staged project executables and `usm_anim.dll` with SHA-256 and verifies the publisher and timestamp with [SignTool](https://learn.microsoft.com/en-us/windows/win32/seccrypto/signtool). FFmpeg libraries keep their upstream bytes. The signed update manifest covers the entire ZIP. Missing or invalid settings during a signing attempt stop packaging. If neither variable is set, packaging warns and continues without adding publisher signatures.

## Publishing a stable version

1. Choose a new three-part package version in [version.txt](../launcher/version.txt) on both source editions. Each version corresponds to one immutable tag such as `v1.0.0`. Keep the version, public key and package layout compatible with installed launchers.
2. Build the [Bink-only FFmpeg SDK](BUILDING.md#movie-libraries) and set `USMPROJECT_FFMPEG_ROOT` to its absolute path. Set `$env:OPENUSM_GAME_ICON` to the absolute path of the release `GameIcon.ico` outside the checkout. Keep both variables set for builds, tests and packaging. Build each edition with `BUILD.bat all` in a clean checkout without a game installation. Run `scripts\test_updates.ps1`, `scripts\test_build_repair.ps1` and the usual engine and manager tests. The package script uses Roslyn from Visual Studio Build Tools and checks the Windows icon of each extracted executable against the selected file.
3. Run `scripts\package_windows.ps1 -Destination <output-folder>` on main and the same command with `-Original` in the separately built original checkout. Use the same empty output folder for the pair. Each edition produces one `-Portable.zip` for both manual installation and updates. Scan both archives and their extracted contents with up-to-date antivirus protection. Investigate any detection before publishing. Test both editions, including movie playback and a clean installation.
4. On the publishing computer run `scripts\sign_windows.ps1 -Directory <output-folder>` in Windows PowerShell. It requires the release key protected for the publishing Windows account. Keep that key outside the repository and release. Only the public key belongs in the launcher.
5. Create a draft GitHub release on the matching main commit. Attach both ZIPs, the two matching `-Portable.update` files and `SHA256SUMS.txt`. Attach the exact FFmpeg source archive used by `scripts/build_movie_sdk.sh` separately so recipients can rebuild the libraries. Verify the uploaded files and include the manual migration steps above. Publish as latest and check the public download links.

The `USMProject-2` manifest uses a separate channel so previous launchers never offer an incompatible package. Leave the v1 manifests out of the new release. The new channel uses the exact paths in `launcher/update-files.txt` for both installation and rollback. The launcher must remain the last entry.

Keep the build scripts embedded in the launcher. Existing clients reject extra ZIP entries. When a published script needs replacement, add its SHA-256 to [BuildRepair.cs](../launcher/BuildRepair.cs) using UTF-8 with LF line endings, including the final newline. Test a repair from that release before publishing.

The launcher reads `releases/latest/download/USMProject-Windows-Portable.update` or `USMProject-Original-Portable.update`, then downloads the ZIP from the signed version's tag. Never replace an existing version in place. Drafts, commits and prereleases do not advance this channel. Publish a higher version to roll out a correction. Future changes to the signing key or exact file list require a transition plan.
