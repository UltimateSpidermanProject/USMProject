# Building and testing

Building never needs game data. Playing does, and so do some of the tests, which are skipped without it.

## On Windows: BUILD.bat

To play without compiling, choose the Windows ZIP for your edition on the [latest release page](https://github.com/UltimateSpidermanProject/USMProject/releases/latest). If there are two ZIPs for that edition, choose the one ending in `-Portable.zip`.
Extract it into a new folder outside both the source tree and your game folder. Open `USMProject.exe` and select your PC game folder.

When updating a build made with a localized compiler from before the container reader change, set `CLEAN=1` for the first build. Older Ninja caches may have missed header dependencies. A new checkout requires no extra steps.

The Windows build places the [distribution notices](LICENSING.md) in `build/windows/licenses/` and beside the mod manager in `modtool/bin/licenses/`. Keep them with the corresponding binaries.

Double-click `BUILD.bat`. It uses Microsoft's C++ tools, Visual Studio 2022 or later or its free Build Tools, and builds:

| Result | What it is |
|---|---|
| `build\windows\asset_viewer_win32.exe` | The game and the model viewer. The name is historical. |
| FFmpeg DLLs in `build\windows` | Decode the three opening logos and pre-rendered mission videos in the 64-bit game process. Keep all five DLLs beside the game executable. |
| `build\windows\usm_anim.dll` | Animation decoder of the mod manager |
| `build\windows\pack_texture.exe`, `pack_model.exe` | Command-line tools for [textures](PCPACK_TEXTURE_TOOLS.md) and [models](PCPACK_MODEL_MODDING.md) |
| `modtool\bin\USMProjectMods.exe` | The mod manager |

`BUILD.bat all` adds the unit tests and the rest of the tools. The log is `build\build.log`. It builds again only what changed;
`set CLEAN=1` before it starts over, and `set JOBS=2` limits the parallel jobs on computers with little memory.

If Ninja cannot read `build.ninja` or `CMakeFiles\rules.ninja`, the log identifies the file and CMake regenerates it once.
If the problem persists or Ninja is missing, the script uses Microsoft NMake in `build\obj-win-nmake`.
This build uses the same compiler and output folders, but runs one job at a time. Compiler and linker errors stop the build immediately.
If the build fails, include the first error from `build\build.log` in your report. Remove personal folder names before posting.

If the tools are missing, it offers two ways:

- **winget**, included in Windows, installs *Visual Studio Build Tools 2022* from Microsoft, version 17.14.47, with the C++ workload. It checks the
  SHA-256 of the installer against the published one. That installer then downloads the components from Microsoft: about 2 GB.
- **By hand**: [Build Tools for Visual Studio](https://visualstudio.microsoft.com/visual-cpp-build-tools/), ticking *Desktop development with C++*.

The Vulkan headers and Volk are in `USMProject/third_party`, and the shaders come already translated.

## Movie libraries

The first Windows configure downloads a pinned [FFmpeg 8.1 shared LGPL SDK](https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/tag/autobuild-2026-11-30-12-45) and checks its SHA-256 before extracting headers, import libraries, five DLLs and the license. Native Linux unit tests need no SDK. To build offline, set `USMPROJECT_FFMPEG_ROOT` to the absolute SDK folder containing `include`, `lib`, `bin` and `LICENSE.txt`.

For portable releases, build the small Bink-only SDK from [FFmpeg 8.1.4 source](https://ffmpeg.org/releases/ffmpeg-8.1.4.tar.xz). On Linux or WSL with MinGW-w64, run the following from the repository root, adjusting the archive path.

```sh
sudo apt install make gcc gcc-mingw-w64-x86-64-win32 xz-utils
bash scripts/build_movie_sdk.sh ~/Downloads/ffmpeg-8.1.4.tar.xz build/movie-sdk
export USMPROJECT_FFMPEG_ROOT="$PWD/build/movie-sdk"
```

For MSVC, set `$env:USMPROJECT_FFMPEG_ROOT = (Resolve-Path .\build\movie-sdk).Path` in PowerShell before running `.\BUILD.bat all`. Use a fresh build folder for packaging. Include the two FFmpeg license texts, publish the matching source archive with the release and keep the build script available. See [third-party notices](../THIRD_PARTY_NOTICES.md).

Run `scripts\test.ps1 -Only movies,frontend,mission -Game "path to game"` after a full build. The movie test reads the PC files locally with sound output disabled, checks the three logos through the last frame and verifies that mission audio can override the embedded track.

## Launcher and file verification

The Windows build also generates `USMProject.exe` in the project root. Start it and select the installation folder containing `USM.exe` and `Data`. The launcher checks the files against its reference catalog. After verification, choose Original or Remaster. Both editions use the same local files and save data.

The launcher stores the selected path in `game_folder.txt` and caches verification results under `.launcher/`. Both are ignored by version control. Use **Verify files** to run the full check again. A patched or localized installation can differ from the reference edition. Avoid replacing your game files to match an unexpected check result.

The launcher accepts both verified versions of the PC text table `Data\usm_lte.usm` (4,188 and 4,208 bytes). The larger table includes five additional keyboard labels. The launcher checks the size and SHA-256 together on every launch. Keep the file that came with your installation.

## Changing a shader

Install `glslangValidator` (package `glslang-tools`, or the Vulkan SDK) and run `scripts/shaders.sh`, from Linux or WSL. The build stops
if a shader is newer than its translation. If the program is installed, the build translates the shaders by itself.

## From Linux or WSL

This is the build that has been used the longest and the one that has to be free of warnings. It makes the same Windows programs with MinGW-w64,
except the mod manager, and it also runs the unit tests on Linux. Tested on **Ubuntu 22.04**:

```sh
sudo apt install cmake ninja-build g++ g++-mingw-w64-x86-64 glslang-tools
```

| Linux or WSL | From Windows, through WSL | Result |
|---|---|---|
| `bash scripts/build.sh deps` | `scripts\build.ps1 deps` | Says which packages are missing |
| `bash scripts/build.sh tests` | `scripts\build.ps1 tests` | Builds and runs the unit tests |
| `bash scripts/build.sh tests Pause,Subtitles` | `scripts\build.ps1 tests Pause,Subtitles` | Only the tests whose name contains one of those words |
| `bash scripts/build.sh windows` | `scripts\build.ps1 windows` | Leaves the Windows programs in `build/windows` |

WSL is installed once with `wsl --install -d Ubuntu-22.04`. Use `-Distro Ubuntu-22.04` if that is not your default distribution. If PowerShell
refuses to run a script, start it with `powershell -ExecutionPolicy Bypass -File scripts\build.ps1 ...`.

`USMProject/tools/asset_viewer_win32.cpp` is one very large file: it alone can take several minutes and a few GB of memory.

## Where the game is

Everything looks for a folder with `Data\packs\amalga_PC.PAK`, in this order:

1. the variable `OPENUSM_GAME`
2. the folder that `SETUP - drop your game folder here.bat` saved in `game_folder.txt`
3. `pc\`
4. any folder directly inside `pc\`

Git ignores `game_folder.txt` and `pc\`. USMProject opens those files for reading only. The mod manager can use another folder, chosen in its settings.

## Tests

`scripts\test.ps1` runs on Windows, after `BUILD.bat all` or `scripts\build.ps1 windows`: the unit tests plus hidden runs of the game itself (city, Venom,
first mission, a cut scene, menus). It uses its own profile in `build\windows\test`, so it does not touch your saves. Without game data the
runs of the game say `SKIPPED`. `-Only city,venom` picks some of them, and `-Campaign` adds the run through all the chapters
(about 40 minutes).

## Game files stay on your PC

`python scripts/check_repo.py` fails if it finds a file of the game by name, extension or content, long tables of numbers or encoded data inside
the code, or private data. GitHub runs it on every change. With `--game "D:\path\to\your\game"` it also compares every file with your copy, on your
computer: no list of its files is published.

## Options of the CMake project

| Option | Default | Meaning |
|---|---|---|
| `OPENUSM_REMASTER` | On if its files are in the tree | Include the Remaster renderer and interface in the same build as Original. |
| `OPENUSM_VULKAN` | Off (the scripts turn it on) | Vulkan renderer |
| `OPENUSM_BUILD_TOOLS`, `OPENUSM_BUILD_TESTS` | On | Tools and tests |
