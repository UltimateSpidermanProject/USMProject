<h1 align="center">USMProject</h1>

<p align="center">
  <strong>Ultimate Spider-Man (2005) for modern Windows</strong><br>
  <a href="https://ultimatespidermanproject.github.io/">Website</a> &nbsp;·&nbsp;
  <a href="https://youtu.be/joiFiHivtjc">Watch the trailer</a> &nbsp;·&nbsp;
  <a href="#play-on-windows">Get started</a> &nbsp;·&nbsp;
  <a href="https://ultimatespidermanproject.github.io/modding/">Modding wiki</a> &nbsp;·&nbsp;
  <a href="docs/CONTROLS.md">Controls</a> &nbsp;·&nbsp;
  <a href="docs/STATUS.md">Project status</a> &nbsp;·&nbsp;
  <a href="https://discord.gg/N8xvCjch9Y">Join Discord</a>
</p>

> **Updating USMProject?** Close the game and mod manager. Select **Updates → Check now**, then **Restart and update**. If you are on v1.0.5 or earlier, install v1.0.6 first and repeat the check. [Update troubleshooting](docs/UPDATES.md#if-windows-reports-that-asset_viewer_win32exe-is-in-use)

[![USMProject Remastered — Watch the Ultimate Spider-Man trailer](docs/media/screenshots/usmproject-trailer-v2.jpg)](https://youtu.be/joiFiHivtjc)

**USMProject** is a fan-made engine for the PC edition of *Ultimate Spider-Man* (2005).

> **Game fidelity · 73% of tracked tasks complete**<br>
> 70 of 96 tasks are done, 24 are partial and 2 remain open. [Progress breakdown and known issues](docs/STATUS.md#game-fidelity)

## Features

- **Free roam and missions.** Swing through New York as Spider-Man, play as Venom and take on story missions.
- **Two editions, one save.** Choose Original or Remaster in the launcher. Remaster adds longer draw distances, reflections and a redesigned HUD.
- **Native mod support.** Toggle suits, sounds and texture packs in the game. Use the desktop mod manager to [import TexMod packages](modtool/README.md#importing-texmod-textures), change load order and check conflicts.
- **Modding tools.** Look up assets and sound aliases in the [wiki](docs/modding/README.md) or start with [one of the example mods](USMProject/mods_examples/README.md).

## Original vs. Remaster

We recorded the controls once and replayed them in both editions. Each row shows the same moment. Select a screenshot to see it at full size.

| Original | Remaster |
| :---: | :---: |
| [![Spider-Man swings past a water tower at sunset in Original](docs/media/screenshots/sunset-original.jpg)](docs/media/screenshots/sunset-original.jpg) | [![Spider-Man swings past a water tower at sunset in Remaster](docs/media/screenshots/sunset-remaster.jpg)](docs/media/screenshots/sunset-remaster.jpg) |
| [![Spider-Man leaps over the river beside the bridge in Original](docs/media/screenshots/waterfront-original.jpg)](docs/media/screenshots/waterfront-original.jpg) | [![Spider-Man leaps over the river beside the bridge in Remaster](docs/media/screenshots/waterfront-remaster.jpg)](docs/media/screenshots/waterfront-remaster.jpg) |
| [![Peter faces Venom in the rain on the football field in Original](docs/media/screenshots/venom-original.jpg)](docs/media/screenshots/venom-original.jpg) | [![Peter faces Venom in the rain on the football field in Remaster](docs/media/screenshots/venom-remaster.jpg)](docs/media/screenshots/venom-remaster.jpg) |

[Watch the comparison on YouTube](https://youtu.be/joiFiHivtjc) · [Remaster graphics settings](docs/remaster/README.md)

## Play on Windows

You’ll need **64-bit Windows 10 or 11**, a **Vulkan-capable GPU** and your own installed **PC copy of Ultimate Spider-Man**. USMProject includes the engine and tools. You supply the game files.

1. Open the [latest stable release](https://github.com/UltimateSpidermanProject/USMProject/releases/latest). For a new installation, choose **USMProject-Windows-Portable.zip** for both modes or **USMProject-Original-Portable.zip** for Original only.
2. Extract the entire ZIP to a writable folder outside your game installation.
3. Run the included launcher (**`USMProject.exe`** in current builds) and select the folder containing `USM.exe` and `Data`.
4. After verification, choose **Play Original** or, in the Windows package, **Play Remaster**.

For Steam or Playnite, select `USMProject.exe` and use `--original` in either package or `--remaster` in the dual-mode Windows package. A verified installation starts the selected mode directly. If setup is incomplete, the launcher opens for setup or repair. Start without arguments to check for updates or change settings.

**Português (Brasil)** — No inicializador, escolha **Language → Português (Brasil)** e abra **Jogar Original** ou **Jogar Remaster**. A tradução de textos já vem integrada. O áudio original é mantido. Se você usava um mod de tradução, desative-o antes de jogar. Se um instalador substituiu arquivos da pasta `Data`, restaure os originais da sua cópia e use **Verificar arquivos**.

The portable launcher checks for stable releases and downloads updates in the background. Choose **Updates → Restart and update** to install the launcher, engine and mod manager together. If your launcher has no **Updates** menu, download the Windows ZIP for your edition once. [How updates work](docs/UPDATES.md) · [Antivirus warnings](docs/UPDATES.md#antivirus-warnings)

[Build from source](docs/BUILDING.md) · [File verification](docs/BUILDING.md#launcher-and-file-verification) · [Controls](docs/CONTROLS.md)

## Costumes, music and diagnostics

- While playing as Venom, open **Unlockables → Costumes** and choose **Venom** or **Venom (Spider Emblem)**. Each hero keeps a separate selection.
- For a personal soundtrack, put your MP3s in `CustomMusic/FreeRoam` and `CustomMusic/Combat` next to the launcher. Restart the game to scan them. [Music options and limits](docs/MODS.md#custom-music)
- After a crash, open **Diagnostics** in the launcher. Check the date in `LastFailure.txt` before sharing it. For a stutter, choose the latest `USMProject-<process ID>.txt` and mention where it happened. [Reading a report](docs/DIAGNOSTICS.md)

## [Modding wiki](docs/modding/README.md)

Open **`Mods.cmd`** to install a sample pack, change load order or check for conflicts. You can toggle mods from the in-game menu. Try the public [example packs](USMProject/mods_examples/README.md). Press F7 in game to open a menu provided by an enabled [gameplay mod](docs/modding/gameplay.html).

[![USMProject Mods showing the installed mod library, conflicts and a texture preview](docs/media/mod-manager.png)](docs/modding/README.md)

[First mod](docs/MODS.md#your-first-five-minutes) · [Sound aliases](docs/MODS.md#sound-aliases-and-direct-requests) · [Texture shaders](docs/TEXTURE_SHADERS.md) · [Models](docs/PCPACK_MODEL_MODDING.md) · [Mod manager](modtool/README.md)

Use the [online asset catalog](https://ultimatespidermanproject.github.io/modding/) or open `docs/modding/index.html` in a source checkout for offline access.

<details>
<summary><strong>Branches and development</strong></summary>

| Branch | Contents |
| --- | --- |
| [main](https://github.com/UltimateSpidermanProject/USMProject/tree/main) | Both editions, launcher, mod manager, examples and wiki |
| [original](https://github.com/UltimateSpidermanProject/USMProject/tree/original) | Classic presentation only |
| [remaster](https://github.com/UltimateSpidermanProject/USMProject/tree/remaster) | Both editions for graphics and interface work |
| [dev](https://github.com/UltimateSpidermanProject/USMProject/tree/dev) | Integration branch for upcoming changes |

The [engine](USMProject/engine/) uses C++17. See [Building and testing](docs/BUILDING.md) and [Contributing](CONTRIBUTING.md) for the Windows and Linux workflows.
</details>

---

USMProject is an unofficial fan project with no affiliation to the original developers, publisher or rights holders. All trademarks belong to their respective owners.

Original USMProject contributions are available for free noncommercial use, modification and sharing. Third-party material keeps its own terms.

[Noncommercial license](LICENSE) · [Scope and attribution](docs/LICENSING.md) · [Third-party notices](THIRD_PARTY_NOTICES.md) · [Mod manager license](modtool/LICENSE)
