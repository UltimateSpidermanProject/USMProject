# Third-party notices

USMProject uses the components listed below. Keep the license texts and copyright notices with the components you distribute. The project license covers only the material its contributors release under those terms.

## Licenses in the Windows build

Full Windows builds place these files alongside this notice in the `licenses/` folder. The links open the corresponding texts in the source repository.

| Component | License | Packaged file |
| --- | --- | --- |
| USMProject engine | [USMProject Noncommercial License 1.0][engine] | `USMProject.txt` |
| Desktop mod manager | [MIT][manager] | `Mod-manager-MIT.txt` |
| volk 1.2.198 | [MIT][volk] | `Volk-MIT.txt` |
| Vulkan headers 1.3.204 | [Apache-2.0][vulkan] | `Vulkan-Apache-2.0.txt` |
| FFmpeg movie libraries (Windows game) | [LGPL v3](https://ffmpeg.org/legal.html) | `FFmpeg-LGPL.txt` and `FFmpeg-GPL.txt` |

## Bundled components

- **[FFmpeg](https://ffmpeg.org/)**, copyright the FFmpeg developers. The Windows game dynamically links libavformat, libavcodec, libavutil, libswscale and libswresample. The FFmpeg libraries remain replaceable with compatible builds. Their licenses permit modification and reverse engineering for debugging those modifications. The engine license applies only to the project's own code. The small release build uses [unmodified FFmpeg 8.1.4 source](https://ffmpeg.org/releases/ffmpeg-8.1.4.tar.xz) and [these build instructions](https://github.com/UltimateSpidermanProject/USMProject/blob/main/scripts/build_movie_sdk.sh). The development SDK is a [shared LGPL build](https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/tag/autobuild-2026-11-30-12-45).

- **[SharpZipLib 1.4.2](https://github.com/icsharpcode/SharpZipLib/tree/v1.4.2)** (MIT). The mod manager builds the ZIP compatibility and checksum classes from `modtool/src/ThirdParty/SharpZipLib/` into the executable for reading TexMod packages. The [mod manager license][manager] includes the upstream notice.

- **Desktop mod manager** (`modtool/`). Adapted from USM Mod Tool. Copyright (c) 2026 USM Mod Tool contributors. The native animation library `usm_anim.dll` also links the engine. See [Code and distribution][scope] for the terms that apply to each part.
- **[volk 1.2.198](https://github.com/zeux/volk/tree/1.2.198)** (`USMProject/third_party/volk/`). Copyright (c) 2018-2019 Arseny Kapoulkine. The Windows Vulkan renderer links this loader statically. Include its MIT notice with the executable.
- **[Vulkan headers 1.3.204](https://github.com/KhronosGroup/Vulkan-Headers/tree/v1.3.204)** (`USMProject/third_party/vulkan/`). Copyright (c) 2014-2022 The Khronos Group Inc.

## Build tools and runtime libraries

- **Windows.** Visual Studio or Build Tools, the Windows SDK and the .NET Framework compiler are provided under Microsoft's terms. CMake can use the precompiled shader headers when they match the shader sources. Rebuilding shaders requires `glslangValidator`. See the [glslang licenses](https://github.com/KhronosGroup/glslang/blob/main/LICENSE.txt).
- **Linux and WSL.** To build for Windows, `scripts/build.sh` requires CMake, Ninja, [MinGW-w64](https://www.mingw-w64.org/) and `glslangValidator`. It links `libgcc` and `libstdc++` statically. Review the [GCC runtime licensing terms](https://gcc.gnu.org/onlinedocs/libstdc++/manual/license.html), including the GCC Runtime Library Exception, when distributing these builds.

## Game files and artwork

Players supply their own PC installation of *Ultimate Spider-Man* (2005). USMProject reads game data, movies and audio from that installation. Keep game files and proprietary libraries out of distributions.

The launcher uses a screenshot from `docs/media/screenshots/rooftop.jpg` by default. It can display the loading comic from a verified installation. A local build can embed an alternate cover. Windows builds can embed the PC `GameIcon.ico` in each executable through `OPENUSM_GAME_ICON`. The icon file stays outside the source tree. Review rights to these images and other gameplay captures in `docs/media/` before redistribution.

The game, trademarks, characters, music and artwork belong to their respective owners. Screenshots document gameplay. The modding catalog lists identifiers and technical metadata. Neither grants a license to the underlying assets.

## Compatibility data

### PC installation checks

The launcher embeds `launcher/pc-files.tsv` as `pc.tsv` and accepts either resource name. The manifest lists 760 required files with their sizes and SHA-256 digests. The optional `string_hash_dictionary.txt` supplies readable resource names for tools and diagnostics. Its contents vary between PC installations, so the launcher and setup omit it from their checks.

### PC and PlayStation 2 research

The following paths are relative to `USMProject/engine/`. Review the provenance of these values separately when preparing a release.

- `format/pcanim_residual_table.inc` contains three animation decoder tables from the PC executable.
- `world/hero_vitals.cpp` records 116 district-to-neighborhood mappings from the PC game.
- `world/input_bindings.cpp` records the default PC key bindings.
- `resource/resource_key_table.h` groups 700 resource descriptors reconstructed from the PlayStation 2 executable into ten sets of 70.

Source comments also record addresses for individual values such as speeds, timings and distances.

## Container reader and research credits

The USMProject container reader replaces an earlier implementation attributed to [UltimateSpider-Man/USM_src_code](https://github.com/UltimateSpider-Man/USM_src_code) (GPL-3.0). The [provenance record][reader] describes how the replacement was written. It covers the headers and source files for `generic_mash`, `generic_mash_header` and `mash_info_struct` in `USMProject/engine/format/`.

The earlier code retains its original license. USMProject does not bundle the external source tree. That project references decompiled game code and extracted data, and its license alone does not grant permission to redistribute third-party material.

Other references in `USMProject/engine/` fall outside the reader replacement. Retain their attribution and review them separately.

- **File formats and behavior.** Descriptions in `format/amalgapak.h`, `format/pcmesh.h`, `format/pc_scene.cpp`, `format/pc_script.cpp`, `format/pcanim_preview.cpp` and `resource/texture.h` draw on the external project. Tests also record historical compatibility expectations.
- **PC executable and scripts.** Comments in `core/chuck_vm.h`, `render/material_depth.h`, `world/aeps_sim.h` and `world/progression.h` cite observations from the game.

Research also drew on [krystalgamer/usm-debug-menu](https://github.com/krystalgamer/usm-debug-menu). [MIT license](https://github.com/krystalgamer/usm-debug-menu/blob/master/LICENSE). Copyright (c) 2021 Jose Silva.

[engine]: https://github.com/UltimateSpidermanProject/USMProject/blob/main/LICENSE
[manager]: https://github.com/UltimateSpidermanProject/USMProject/blob/main/modtool/LICENSE
[volk]: https://github.com/UltimateSpidermanProject/USMProject/blob/main/USMProject/third_party/volk/LICENSE.txt
[vulkan]: https://github.com/UltimateSpidermanProject/USMProject/blob/main/USMProject/third_party/vulkan/LICENSE-Apache-2.0.txt
[scope]: https://github.com/UltimateSpidermanProject/USMProject/blob/main/docs/LICENSING.md
[reader]: https://github.com/UltimateSpidermanProject/USMProject/blob/main/docs/LICENSING.md#container-reader-and-provenance
