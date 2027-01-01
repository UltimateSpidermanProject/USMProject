# Windows updates

## For players

Choose `USMProject-Windows-Portable.zip` (Original and Remaster) or `USMProject-Original-Portable.zip` (Original only) on the [latest release page](https://github.com/UltimateSpidermanProject/USMProject/releases/latest). Extract the entire ZIP to a new writable folder outside your PC game installation. Run `USMProject.exe` and select your PC game folder. Open `Mods.cmd` for the mod manager.

### Updating to v1.0.7

Close the game, the mod manager and any extra launcher windows. From v1.0.6, choose **Updates → Check now** and then **Restart and update**. From v1.0.5 or earlier, take the v1.0.6 transition update first, then repeat the check in the restarted launcher. If you have no Updates menu, use the portable ZIP for your edition.

The file-in-use warning is part of the v1.0.7 launcher. An older launcher can still show **Update failed** while installing this version. See [how to release a locked file](#if-windows-reports-that-asset_viewer_win32exe-is-in-use).

### Moving from v1.0.5 or earlier to the x64 movie player

On v1.0.5, close the game and mod manager, then open **Updates → Check now**. Once v1.0.6 is ready, choose **Restart and update**. The launcher downloads one package for your edition (about 7.2 MB for Windows or 6.7 MB for Original). Keep the existing installation, game data, saves and mods. Leave any quarantined files alone.

The old installer requires 21 specific entries. Its signed transition package contains a plain-text retirement notice at the old helper path, even if the file was already missing. Nothing runs from that path. The new launcher installs the five x64 movie libraries and both license texts from its signed package, then removes only the exact notice on successful startup. Subsequent updates use the new format.

If an update fails, close other launcher windows and retry. If the old launcher itself cannot run, use the **-Portable.zip** for a fresh installation. The ZIPs without **-Portable** are for the old updater only.

### If Windows reports that asset_viewer_win32.exe is in use

Close the game normally, exit the mod manager and close extra launcher windows. If the game is still listed under **Task Manager → Details**, let it finish closing. If the file stays locked, restart Windows and open only the launcher. Choose **Updates → Check now**, then **Restart and update** when ready.

Older launchers can show **Update failed** again at startup after a failed installation. A manual **Check now** retries that version. If the problem persists, save a copy of `.launcher\updates\failed.txt` before retrying. Remove personal paths before sharing the message. You can also extract the matching **-Portable.zip** to a new folder and select the original game folder there. Keep your existing installation and mods until you have verified the new copy.

### Updating the x64 movie player build

At startup, portable builds check the latest stable GitHub Release in the background. The launcher, engine and mod manager travel in one package for your edition. The game can run without an internet connection. You can keep using the installed version while a download is in progress.

* Choose **Updates → Restart and update** to install a ready download immediately. Close the game, mod manager and other launcher windows first.
* Closing the launcher, reopening it or starting a game leaves a downloaded update pending. Only **Restart and update** starts installation. The launcher rechecks the selected version and the ZIP before starting the installer, then checks them again before extracting files.
* Turn **Automatic download** off for manual updates. **Check now** looks for a release and downloads it. Choose **Restart and update** to install it.
* In a source build, automatic updates are off by default. Enabling them opts the local binaries into the stable channel. Local source edits stay on disk.

The updater checks the signed manifest, version, edition, archive size and SHA-256. It restricts the incoming file list to known application locations, then checks that list against the [catalog embedded in the new launcher](../launcher/update-files.txt). Only the installed launcher’s catalog can authorize retiring a file. A new component cannot overwrite an unrelated existing file. Game data, saves, installed mods, profiles and settings are outside those destinations. A normal installation error or failed launcher startup test triggers rollback. If a file cannot be restored, keep the backup folder named in `.launcher/updates/failed.txt`. Close other programs before retrying **Check now**. If necessary, extract a fresh portable ZIP to a new folder.

## Repairing a source download

If a Windows source build stops at `rules.ninja`, open the updated launcher in that source folder. On startup it restores missing or known older versions of `BUILD.bat` and `scripts\build_windows.ps1`. Look in **Updates** for the repair result. Close the launcher before running `BUILD.bat` again.

The launcher carries both files inside the verified update. After installation it can repair them offline, even with automatic downloads disabled. It leaves custom scripts, Git checkouts and standalone portable installations alone. If a script is locked or read-only, close the other build or restore write access and open the launcher again.

Repair only changes the two build scripts. It skips older source trees that lack `USMProject/tools/movie_win32.h`. To move those builds to the x64 player, download a fresh source snapshot, update your Git checkout or use the [portable release](https://github.com/UltimateSpidermanProject/USMProject/releases/latest).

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

To require publisher signatures, pass `-RequireSignature` to `scripts/package_windows.ps1`. The same certificate signs `USMProject.exe`, `USMProjectMods.exe` and the project binaries. For a standalone build use `launcher/build.ps1 -Sign` or `modtool/build.ps1 -Sign`. These options stop with an error if the certificate or timestamp settings are missing. Only distribute files from a successful run.

[SmartScreen reputation](https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/smartscreen-reputation) depends on the publisher and the downloaded file. A new, correctly signed binary may still trigger a warning.

## Publishing a stable version

The [Windows release workflow](../.github/workflows/release.yml) builds both editions from one reviewed commit. The Original job applies [the Remaster exclusion list](../USMProject/remaster_files.txt) before building. The two Windows runners compile the game and Mod Tool, run the tests and probe the ZIPs using the same Bink-only SDK. The workflow checks the v1 manifests, FFmpeg source and launcher icon source against pinned hashes.

1. Update [version.txt](../launcher/version.txt) on `main` to a higher three-part version. Review all changes, especially the workflow, signer and launcher public key. Wait for the regular builds. Test gameplay, movies, installation and rollback on both editions and scan the packages before tagging.
2. In **Actions → Windows release → Run workflow**, select `main` for a rehearsal. This uses a disposable key, verifies both manifests and all seven checksums, and skips publication. The two ZIP artifacts are available for five days.
3. From the reviewed, up-to-date `main` checkout, push the matching tag once. This starts the production release.

```powershell
$tag = 'v' + (Get-Content launcher/version.txt -Raw).Trim()
git push origin "HEAD:refs/tags/$tag"
```

Only tag pushes to the canonical repository can publish. The workflow checks the tag, version and current `main` commit before building, signing and publishing. The `release-signing` environment permits only version tags. Its `USMPROJECT_UPDATE_KEY` secret holds the launcher's private signing key as a Base64 CSP blob. Only the signing step receives it. Keep the protected local backup. Limit tag creation to trusted maintainers and review changes to workflows before pushing a tag. The separate publishing job has write access and verifies both signatures against the checked-in public key. Windows publisher signing is a separate step described above.

GitHub receives a draft with eight files. The workflow checks each uploaded name, size, state and SHA-256 digest before publishing and verifies that the result is immutable and latest. Keep release immutability enabled in the repository settings. If a run fails after creating a draft, inspect its assets and the Actions log before removing the unpublished draft and rerunning. Never reuse a published version. You can edit the title and release notes after publication.

### Maintaining compatibility after v1.0.6

Keep both signed **v1 manifests** (`USMProject-Windows.update` and `USMProject-Original.update`) from v1.0.6 on every later stable release. Their signed version points old clients to the unchanged transition ZIPs under the v1.0.6 tag. Keep those ZIPs available. Never point a v1 client at a v2 ZIP. Players who skipped v1.0.6 can then use the new launcher to get the latest version.

The normal v2 channel uses the **-Portable** files. Add or retire runtime components by updating `launcher/update-files.txt` together with the build. Keep the launcher last. New paths must fit the updater's allowed application directories and file types. Maintain the stable entry points for the game, launcher, mod manager and edition. Test installation and rollback before publishing.

Keep the build scripts embedded in the launcher. When a published script needs replacement, add its SHA-256 to [BuildRepair.cs](../launcher/BuildRepair.cs) using UTF-8 with LF line endings, including the final newline. Test a repair from that release before publishing.

The launcher reads `releases/latest/download/USMProject-Windows-Portable.update` or `USMProject-Original-Portable.update`, then downloads the ZIP from the signed version's tag. Never replace an existing version in place. Drafts, commits and prereleases do not advance this channel. Publish a higher version to roll out a correction. A signing-key change requires a transition plan.
