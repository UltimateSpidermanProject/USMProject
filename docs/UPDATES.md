# Windows updates

## For players

Download [Windows with Original and Remaster](https://github.com/UltimateSpidermanProject/USMProject/releases/latest/download/USMProject-Windows.zip) or [Original only](https://github.com/UltimateSpidermanProject/USMProject/releases/latest/download/USMProject-Original.zip). Extract the entire ZIP to a writable folder outside your PC game installation and run `OpenUSM.exe`. Select the folder containing your PC copy of the game. Open `Mods.cmd` for the mod manager.

If your old launcher has no **Updates** menu, this first download is manual. Keep the old folder until the new launcher works. For a separate portable installation you can copy your old `game_folder.txt`, `openusm/mods` library and mod manager profiles across with both programs closed.

At startup, portable builds check the latest stable GitHub Release in the background. The launcher, engine and mod manager travel in one package for your edition. The game can run without an internet connection. You can keep using the installed version while a download is in progress.

* Choose **Updates → Restart and update** to install a ready download immediately. Close the game, mod manager and other launcher windows first.
* With automatic downloads enabled, closing the launcher normally installs a ready update. Starting the game instead leaves it for the next normal launcher start.
* Turn **Automatic download** off for manual updates. **Check now** looks for a release and downloads it. Choose **Restart and update** to install it.
* In a source build, automatic updates are off by default. Enabling them opts the local binaries into the stable channel. Local source edits stay on disk.

The updater checks the signed manifest, version, edition, archive size, SHA-256 and [exact package entries](../launcher/update-files.txt). Game data, saves, installed mods, profiles and settings are outside those destinations. A normal installation error or failed launcher startup test triggers rollback. If a file cannot be restored, keep the backup folder named in `.launcher/updates/failed.txt`. Close other programs before retrying **Check now**. If necessary, extract a fresh portable ZIP to a new folder.

## Customize the launcher

Open **Customize** to switch between the automatic background, the rooftop screenshot and your own image. **Automatic** shows the loading comic after verification. Use **Choose image** or drop a PNG, JPG or BMP on the Customize screen. The launcher keeps a copy under `.launcher/`, so you can move the original file.

Choose **Selection color** or **Accent color** to open the color picker. Left and right cycle through preset colors. Changes are saved automatically and only affect the launcher. **Restore defaults** resets both colors and the background. Your imported image remains available under **Background**.

## Publishing a stable version

1. Choose a new three-part package version in [version.txt](../launcher/version.txt) on both source editions. Each version corresponds to one immutable tag such as `v1.0.0`. Keep the version, public key and package layout compatible with installed launchers.
2. Set `$env:OPENUSM_GAME_ICON` to the absolute path of the release `GameIcon.ico` outside the checkout. Keep it set for both builds, tests and packaging. Build each edition with `BUILD.bat all` in a clean checkout without a game installation. Run `scripts\test_updates.ps1` and the usual engine and manager tests. The package script uses Roslyn from Visual Studio Build Tools and checks the Windows icon of each extracted executable against the selected file.
3. Run `scripts\package_windows.ps1 -Destination <output-folder>` on main and the same command with `-Original` in the original checkout, using the same output folder. Test the two extracted ZIPs. Both must contain the appropriate edition of the engine.
4. On the publishing computer run `scripts\sign_windows.ps1 -Directory <output-folder>` in Windows PowerShell. It requires the release key protected for the publishing Windows account. Keep that key outside the repository and release. Only the public key belongs in the launcher.
5. Create a draft GitHub release on the matching main commit. Attach both ZIPs, the matching `.update` files and `SHA256SUMS.txt`. Verify all five uploaded files, publish as latest and check the public links above. Keep the previous release available to players.

The launcher reads `releases/latest/download/USMProject-Windows.update` or `USMProject-Original.update`, then downloads the ZIP from the signed version's tag. Never replace an existing version in place. Drafts, commits and prereleases do not advance this channel. Publish a higher version to roll out a correction. A signing key change or a change to the list of files needs a compatible transition release first.
