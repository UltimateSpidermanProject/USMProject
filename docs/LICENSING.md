# Code and distribution

The [Noncommercial License](../LICENSE) covers original contributions supplied under those terms. You can download, study, build, modify and share them for free for noncommercial purposes. Keep the notices and identify your changes when sharing a build or fork. Selling a build, charging for early access or monetizing its download requires separate permission.

This is a source-available license. The [Open Source Definition](https://opensource.org/osd) permits commercial use, so we do not describe these terms as an open source license.

## What is covered

| Material | Terms |
| --- | --- |
| Original USMProject code and documentation released under the project license | [Noncommercial License 1.0](../LICENSE) |
| Desktop mod manager source in `modtool/` | [MIT](../modtool/LICENSE), including its existing commercial permissions |
| Vulkan headers and Volk | [Apache-2.0](../USMProject/third_party/vulkan/LICENSE-Apache-2.0.txt) and the MIT notice in [volk.h](../USMProject/third_party/volk/volk.h), respectively |
| Game data, original artwork, music, characters, trademarks and other third-party material | No permission from this project. Players supply their own PC installation. |
| Historical research and third-party excerpts | The original rights continue to apply. Keep the private research collection separate from releases. |

The manager's native animation library, `usm_anim.dll`, links the engine. The manager's MIT license alone does not describe the terms for that combined distribution.

## Container reader and provenance

The former reader was listed as a port from [USM_src_code](https://github.com/UltimateSpider-Man/USM_src_code), a project published under [GPL version 3](https://github.com/UltimateSpider-Man/USM_src_code/blob/main/LICENSE). Its README discourages commercial use. Sections 4, 5 and 10 of the license permit charging for copies and restrict additional conditions. A noncommercial condition cannot be added to material covered by that license.

The current implementation of `generic_mash`, `generic_mash_header` and `mash_info_struct` in `USMProject/engine/format/` was written from an interface and behavior specification, existing tests, and the project's buffer and result types. The replacement author did not inspect the six former implementation and header files. The specification used declaration metadata, caller expectations and test cases. Some historical tests and comments refer to the external project. This is an engineering record, not a determination of copyright clearance.

The public API and binary layout are retained for compatibility. The replacement checks input extents, alignment, offsets, class selection and storage lifetime. The existing reader tests cover those behaviors. They do not establish that all other engine modules are free of third-party material.

## Before distributing an engine build

- Review the provenance of the remaining format, animation, scripting and gameplay references listed in [Third-party notices](../THIRD_PARTY_NOTICES.md). If any protected implementation is needed, obtain compatible permission or replace it. Do not distribute a combined GPL-covered program under the project license.
- Review rights to any screenshots, logos, example assets and other media included with a package separately. Do not include retail packs, movies, game audio, game executables or the original game's proprietary movie decoder.
- For Windows releases, keep the LGPL movie DLLs replaceable. Include their licenses and provide the matching FFmpeg source and [build instructions](BUILDING.md#movie-libraries) alongside the binaries.
- Package the relevant licenses and attribution notices with source and binary releases. Test the package with a separately installed PC copy.
- Export approved release files from a reviewed revision. Earlier revisions and development research are outside this release review.
