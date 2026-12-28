# Third-party notices

The [project license](LICENSE) covers only material licensed by its contributors. Retain the licenses below when distributing the corresponding components.

## Work included in this repository

| What | Where | Origin and licence |
|---|---|---|
| OpenUSM container reader | `openusm/engine/format/{generic_mash,generic_mash_header,mash_info_struct}.{h,cpp}` | New implementation. See the [provenance record](docs/LICENSING.md#container-reader-and-provenance) for the preceding GPL-3.0 code and the replacement method. |
| Vulkan headers 1.3.204 | `openusm/third_party/vulkan/` | [Khronos](https://github.com/KhronosGroup/Vulkan-Headers), Apache-2.0, copyright (c) 2014-2022 The Khronos Group Inc. Full text in that folder |
| Volk 1.2.198 | `openusm/third_party/volk/` | [zeux/volk](https://github.com/zeux/volk), MIT, copyright (c) 2018-2019 Arseny Kapoulkine. Full text at the end of `volk.h`. It is compiled into the Windows program |
| Desktop mod manager | `modtool/` | Adapted from USM Mod Tool, MIT, copyright (c) 2026 USM Mod Tool contributors. Full text in `modtool/LICENSE` |

## Used to build, not included

These are installed by whoever builds the project.

| What | Licence |
|---|---|
| Visual Studio or its Build Tools, and the Windows SDK | Microsoft's terms |
| [glslang](https://github.com/KhronosGroup/glslang), only to change a shader | BSD, Apache-2.0 and others |
| [MinGW-w64](https://www.mingw-w64.org/) and the GCC runtime libraries, only for the build from Linux or WSL | Their own terms, with the GCC runtime library exception |

If you distribute the compiled program, include the notice of Volk with it.

## Used while running, never included

- The data files of the original game and its movie library `binkw32.dll` are read from the copy each player owns.

## Numbers that come from the original program

The project documents technical details from the PC game for compatibility. These include the following data and observations. Their provenance should be considered separately when preparing a release.

- `openusm/engine/format/pcanim_residual_table.inc`: the code tables of the animation decoder (about 4,500 numbers).
- `openusm/engine/world/hero_vitals.cpp`: which neighbourhood each district belongs to (116 pairs).
- `openusm/engine/world/input_bindings.cpp`: the default keys.
- `openusm/engine/resource/resource_key_table.h`: 700 resource descriptors reconstructed from the PS2 executable, organized in ten groups of 70.
- `launcher/pc-files.tsv`: 761 relative PC file paths with lengths and digests for local installation checks.
- Many single constants, such as speeds, times and distances, each with its address in a comment.

## Media and local build inputs

Gameplay captures in `docs/media/` include original game artwork. The launcher embeds a project screenshot as its initial background and can read the comic from a verified installation. Windows builds can embed the installed game icon. The optional launcher cover is a local build input. Check rights to these materials separately before distributing binaries or artwork.

## References and historical sources

- [UltimateSpider-Man/USM_src_code](https://github.com/UltimateSpider-Man/USM_src_code) is published under GPL-3.0. The external source tree is not bundled. Previous versions of the container reader were attributed to this project. Their licensing is unchanged. The source project also references decompiled game code and extracted data. Its license alone does not establish permission to redistribute third-party material.
- Some format and behavior descriptions draw on that reference. Examples include `format/amalgapak.h`, `format/pcmesh.h`, `format/pc_scene.cpp`, `format/pc_script.cpp`, `format/pcanim_preview.cpp` and `resource/texture.h` under `openusm/engine/`. The tests also record historical compatibility expectations. Retain attribution and review these uses separately.
- Engine comments also cite observations from the PC program and scripts, including `core/chuck_vm.h`, `render/material_depth.h`, `world/aeps_sim.h` and `world/progression.h`. These references are outside the scope of the reader replacement.
- [krystalgamer/usm-debug-menu](https://github.com/krystalgamer/usm-debug-menu), MIT, copyright (c) 2021 Jose Silva, was consulted for research.

The game and its trademarks, characters, music and artwork belong to their respective owners. Screenshots document gameplay. The modding catalog lists identifiers and technical metadata. Neither grants a license to the underlying assets.
