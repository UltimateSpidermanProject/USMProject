# Shared texture tools for the original game and USMProject

Before editing the DDS, find its pack and target in the [asset browser](modding/index.html#q=US_BODY_HIGH&type=Textures&pack=ULTIMATE_SPIDERMAN). Check the source format, shader, map role and alpha behavior in **Shaders & materials**. See [Texture shaders and alpha](TEXTURE_SHADERS.md) for a suit, a street and a window example. For a regular USMProject mod, use a texture change and leave the installed pack intact.

**Status as of 2026-11-13 — PARTIAL.** Evidence comes from `SOURCE_CODE`,
`PCPACK_DIRECTORY` and `DIFFERENTIAL`. This first release extracts DDS files
and edits their image data in copies of PCPACK files. The 2026-11-14 test
adds an experimental method for increasing DDS dimensions.

Visual confirmation of the fixed-size replacement is **PARTIAL — confirmed
by the user**. On 2026-11-13 the user reported that Spider-Man's body appeared
pink in the modified copy. Independent visual verification is pending.
Area transitions, reloading and stability remain untested.

## Compatibility requirements

`pack_texture` links only to `USMProject_core` and uses `parse_pcpack_directory`.
In fixed-size mode, the output PCPACK retains its original length, directory,
entry order, resource identities, offsets, DDS headers and every byte outside
the selected image. Only the compressed mipmap data of a DXT1, DXT3 or DXT5
DDS may change.

USMProject reads the generated pack with its existing readers. It requires no
separate mod format. The automated test reads the written file back, compares
**every byte** and decodes **every mip level** with `decode_dds_image`.
This verifies reader and decoder compatibility. Visual rendering and a full
campaign playthrough remain outside the scope of this test.

Select a resource by **pack + TL type 1 + vector ordinal**. The tool records
the hash, but duplicate names make the hash alone insufficient for selection.
The ordinal corresponds to the `vector_index` field in the manifest.

## Building

Build the tools as part of the normal project. The build requires neither
the reference source corpus nor the retail executable.

```text
cmake -S USMProject -B <build> -DOPENUSM_BUILD_TOOLS=ON
cmake --build <build> --target pack_texture pack_model USMProject_tests
```

The tested Windows i686 binary uses MinGW with the `win32` thread model
and its matching DLLs. If you move the dynamically linked executable to
another folder, include `libgcc_s_dw2-1.dll`, `libstdc++-6.dll` and
`libwinpthread-1.dll` from the same toolchain.

## Using the tools on Windows

Supply input paths explicitly. All output paths must be **new**, under
`%TEMP%` and outside the repository. The tools reject existing paths,
attempts to overwrite the original, and paths that resolve outside the
permitted location. Junction and symbolic link tests require permission
to create the test link. In this run, Windows denied link creation and
Linux allowed it.

In the following PowerShell session, replace the `PATH` placeholders in
`$tool`, `$pack` and `$dictionary` with your paths.

```powershell
$tool = 'PATH\pack_texture.exe'
$pack = 'PATH\ULTIMATE_SPIDERMAN.PCPACK'
$dictionary = 'PATH\string_hash_dictionary.txt'
$work = Join-Path $env:TEMP ('usm-textures-' + [guid]::NewGuid())
New-Item -ItemType Directory -Path $work | Out-Null

# List entries. Names are optional for extraction and replacement.
& $tool list $pack --dictionary $dictionary

# Extract all recognized DDS files and manifest.json.
& $tool extract $pack --out "$work\textures" --dictionary $dictionary

# Use the vector ordinal shown in the listing. The hash and global TL row cannot select the texture.
$row = 0
& $tool preview $pack --row $row --out "$work\original.bmp"

# Visible positive control. Fill every mipmap with opaque magenta.
& $tool diagnostic $pack --row $row --out "$work\magenta.dds"
& $tool replace $pack --row $row --dds "$work\magenta.dds" --out "$work\ULTIMATE_SPIDERMAN.PCPACK"
& $tool verify $pack --row $row --modified "$work\ULTIMATE_SPIDERMAN.PCPACK"
& $tool preview "$work\ULTIMATE_SPIDERMAN.PCPACK" --row $row --out "$work\modified.bmp"
```

`extract --row N` exports one texture. The manifest records the pack and
its size, resource hash, domains, ordinal, record location, payload offset
and size, format, dimensions, mipmap count and any reason the editor rejected
the entry. Missing names appear as `null`. The tool never invents names or
uses dictionary names as output paths.

The TL1 vector also contains non-DDS entries. The tool reports them through
`dds_error` and skips them during image extraction. Explicitly selecting
one with `--row` stops extraction and displays an explanation.

For artwork edits, start with the extracted DDS and preserve its DXT format,
dimensions and mipmap count. Use a DDS editor or
[Microsoft texconv](https://github.com/microsoft/DirectXTex/wiki/texconv).
When converting from PNG, explicitly select the compression format and
mip count listed in the manifest. PNG and BMP alone cannot preserve all
DDS requirements, particularly alpha. `replace` validates the metadata
and retains the original header. It discards editor-generated flags,
capability fields and reserved values.

## Testing both runtimes

Create a **complete, separate copy** of the installation outside the
repository. Replace the pack only in that copy, preserving its filename
and relative location. Never install generated files over `pc/`, `ps2/`
or the source corpus.

- **Original game.** The user confirmed the pink body in the test copy.
  Area transitions, reloading and stability still need testing. The result
  applies only to the tested pack and executable version.
- **USMProject.** Point `--game` to `Data\packs\pc` in the same copy. You can
  also import the pack into the viewer. Keep neighboring packs and
  `amalga_PC.PAK` in their original relative locations so dependencies
  resolve. Automated tests have verified reading and decoding. Visual
  inspection is still pending.

All three protected directory trees remained untouched. USMProject continues to
run independently of the retail executable.

## Reproducing the validation

```text
python USMProject/tests/test_pack_texture_cli.py --tool <pack_texture>
python USMProject/tests/test_pack_texture_cli.py --tool <pack_texture> --corpus <PC_PACK_ROOT> --sample <PCPACK> --row <N>
```

The first command uses synthetic fixtures. It tests the software and cannot
establish the actual file format. The second command scans the specified
corpus and creates a new temporary directory containing the extracted files,
an unchanged copy, a diagnostic DDS, the modified pack, BMP previews and
a SHA-256 report. An empty population or a run with zero valid DDS entries
produces `VACUOUS` and fails.

In this `PCPACK_DIRECTORY` run, the tool read **618/618** packs and found
**11,470** TL1 rows. It parsed **10,888** DDS files and identified **10,530**
DXT candidates for this editor. Version 1 cannot replace the remaining
**358** non-DXT images. These counts come from the current vector reader.
Historical totals from the heuristic scanner used a different counting method.

The `DIFFERENTIAL` test used `ULTIMATE_SPIDERMAN.PCPACK`, TL1 ordinal 0,
`US_BODY_HIGH`, hash `0x02eb5fd4`, 512 × 256, DXT1, five mip levels.
The unchanged copy matched the original byte for byte. The diagnostic edit
changed **82,800** image bytes and **0** bytes outside the image. All five
mip levels decoded, and every pixel in the control BMP was opaque magenta.
The input pack's SHA-256 remained unchanged. The reproduced summary is in
raw/pcpack-texture-tool-v1.json.

All six new C++ tests passed on native Linux and Windows i686. They cover
selection among duplicate hashes, all mip levels, exact aliasing, overlaps,
rejection without mutation and detection of external changes. The initial
full suite recorded **474 passed / 1 failed / 2 skipped** on Linux and
**476 passed / 1 failed / 0 skipped** on Windows. Both runs contained 477
cases, before the sixth new case was added.

The failing test was
`PcanimChannelsCorpus.venom_torso_and_legs_change_relative_vertex_positions`.
It found 91 animated bones and expected 60. This work left the affected
files untouched. A Linux control build linked the same existing objects
with the new module and test excluded. It reproduced the identical failure,
with **471 passed / 1 failed / 0 skipped** across 472 cases. The failure
therefore predates the editor. A full build with Werror also reports
a pre-existing `-Wshadow` warning at `pc_panel.cpp:117`. The normal build
completes successfully.

## Corrections made during implementation

The initial policy rejected every overlap between generic resources and TL
entries. It left **0** candidates even when the DDS data was valid. An
independent check with an internal analysis tool across the 618 packs
found **10,888** generic type 6 views whose hash, offset and size matched
their TL1 rows exactly. A further **582** exact matches were generic type 8
entries, identified as `IFL` in the `SOURCE_CODE` terminology. These entries
contain no DDS images.

The editor now permits only exact type 6 aliases and records their count.
It keeps the numerical domains separate and rejects partial overlaps and
matches based only on proximity. Negative controls change the hash, type
and size independently. The editor must reject each one.

The first Python self-check used `hashlib.file_digest`, which is unavailable
in Python 3.10 on WSL. The test harness now computes SHA-256 in chunks.
The control was rerun on Linux and Windows. The original error was confined
to the harness and yielded no evidence about the corpus.

## Testing at double resolution

Two variants of `US_BODY_HIGH` were prepared, both **1024 × 512, DXT1,
five mipmaps**. One uses opaque cyan to identify which DDS the game loaded.
The other upscales the original texture with cubic filtering in
[DirectXTex](https://github.com/microsoft/DirectXTex/wiki/texconv). It retains
the original design so you can evaluate sampling and compression at the
larger size.

`relocate` appends the new DDS at a 2,048-byte boundary, redirects the
TL1 entry and its generic type 6 view, and retains the previous DDS.
`resize-index` updates the read size in the copy of `amalga_PC.PAK`.
For this hero pack, `--fit-hero-slot` also expands the reserved slot
in the memory maps and adjusts total capacity. Install the new pack and
the corrected index together.

```powershell
& $tool relocate $pack --row $row --dds "$work\edited-2x.dds" --out "$work\ULTIMATE_SPIDERMAN.PCPACK"
& $tool verify-relocated $pack --row $row --modified "$work\ULTIMATE_SPIDERMAN.PCPACK"
& $tool resize-index $index --source-pack $pack --modified "$work\ULTIMATE_SPIDERMAN.PCPACK" --row $row --out "$work\amalga_PC.PAK" --fit-hero-slot
```

Set `$index` to the original `amalga_PC.PAK`. In the test installation,
put the pack in `Data\packs\pc` and the index in `Data\packs`. Start
`USM.exe` from that copy with its own folder as the working directory.
Use the classic suit for the first check. If the body appears cyan,
test an area transition and a reload. In USMProject, open the same pack
in the viewer or point `--game` to the pack directory in the test copy.

**VERIFIED (`PCPACK_DIRECTORY`, `DIFFERENTIAL`).** USMProject read and decoded
all five mipmaps in both variants. The pack grew from 1,314,816 to 1,665,024
bytes. An independent comparison confirmed that all existing bytes remained
intact except for four words storing sizes and offsets.

The first cyan build exited before reaching the menu. **VERIFIED** in
three `USM.exe` dumps (`DIFFERENTIAL`, `SOURCE_CODE`). The loader read a
1,665,024-byte pack into a 1,466,368-byte hero slot. The excess 198,656
bytes spilled into the adjacent language partition. In all three dumps,
`FEText::SetText` read the invalid pointer `0x7FF` at offset `0x5FE0` in
that partition. The same value occurs at offset `0x16BFE0` in the cyan
pack, inside the appended DDS. Updating the read size alone in the index
was insufficient.

The corrected copy reserves 1,667,072 bytes for the hero in all five maps
and 36,720,640 bytes of memory overall. An index comparison confirmed
that only the read size, the five slot sizes and the total capacity changed.
On 2026-11-14 the user confirmed that the body appeared cyan in the corrected
copy. This confirms that the original game loaded the 1024 × 512 DDS.
The area transition and reload tests remain open. A second test copy used
the same corrected index and the upscaled DDS in the classic colors.
The user confirmed that this variant also looked correct. [DIFFERENTIAL]

The first DirectXTex test exposed two reader defects. The reader rejected
2D DDS files that declared a depth of one without volume flags, and it read
`dwCaps` and `dwCaps2` from reserved words. Both issues were fixed and
the DDS header survey was repeated. See the DDS analysis.

## Models

`pack_model list` scans TL2 entries with the USMProject readers.
`export-obj` exports positions, UVs, normals and faces for the selected mesh.
For the procedure and the Spider-Man data, see the
[model replacement guide](PCPACK_MODEL_MODDING.md).
