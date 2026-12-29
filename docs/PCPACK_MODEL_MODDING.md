# Replacing PC models

Read [Texture shaders and alpha](TEXTURE_SHADERS.md) before changing a material. A USMProject GLB primitive can use the donor material or supply an embedded base color. A body map and a sphere map serve different purposes. Check the mesh in motion and in both editions.

**Status as of 2026-11-14 — PARTIAL.** `pack_model` exports geometry to OBJ
and imports edited positions and normals back into the donor PCMESH while
keeping the pack size fixed. USMProject decoded and animated the modified copy.
The user confirmed that the head silhouette changed in the original game.

`ULTIMATE_SPIDERMAN.PCPACK` declares five TL2 entries containing eleven meshes.
TL2 row **0** contains `ultimate_spiderman000`, `001` and `002`. The first
mesh has **4,761 vertices**, **7,108 triangles** after expansion, **10 sections**,
**66 declared bones** and **2 LOD references**. The other rows include effects
and interface elements. Selecting the exact row prevents the importer from
replacing those elements along with the body. [`PCPACK_DIRECTORY`, `DIFFERENTIAL`]

```powershell
& $modelTool list $pack --row 0
& $modelTool export-obj $pack --row 0 --mesh 0 --flip-winding |
    Set-Content -Encoding utf8 "$work\ultimate_spiderman000.obj"
```

The OBJ retains the file's coordinates and UVs. `--flip-winding` reverses
the vertex order of each face for inspection in editors that use the opposite
winding convention. Geometry is grouped by section. The OBJ serves as an
editing reference. It omits the rig, skin weights, runtime materials, LODs
and morph targets. The user confirmed that the exported OBJ of the main mesh
looks correct. An animated replacement still relies on the donor PCMESH and
skeleton for those data. See the [mesh reader](../USMProject/engine/format/pcmesh_decode.h).

USMM DECOMPILER locates the meshes in the TL2 vector and selects the PCSKEL
by its TL11 identity. The classic, black, Arachno-Man and Wrestling suits
each exported 66 bones. Peter Parker and hooded Peter each exported 67,
including the second neck bone. Venom exported the 60 bones in his mesh
palette. His PCSKEL declares 91 outputs, and the exporter retains the ones
the PCMESH uses. All three GLBs passed glTF Validator.

Beetle exports 55 bones, including his IK arms and weapon mounts. For the
viewer pack, the test compared all 55 bind matrices and the normalized weights
of all 8,894 vertices against the PCMESH. The GLB passed glTF Validator.

For skins with no TL2 entry, the tool checks the prerequisites in
`amalga_PC.PAK` and compares the texture hashes against the materials'
diffuse map hashes. If the catalog and materials cannot identify a unique
donor, the interface lets you choose the parent PCPACK. This selection was
tested with the `UNLOCKABLES_CHARS_COSTUMES` texture pack and an explicit
selection of the classic PCPACK. [`PCPACK_DIRECTORY`, `DIFFERENTIAL`]

## Exporting Spider-Man's rig

`export-glb` combines the PCMESH (TL2) with the PCSKEL (TL11) of the same
character. The GLB contains the mesh, material groups and UVs, the **66 named
bones** with their hierarchy and bind matrices, and up to four weights per
vertex mapped to skeleton indices. The leg hierarchy follows the anatomy
for editing in Blender. The game computes leg IK in pelvis space. The
exporter supports the classic Ultimate Spider-Man PC rig. It exports one mesh
at a time and omits textures, LODs and animation clips.
[`PCPACK_DIRECTORY`, `SOURCE_CODE`, `DIFFERENTIAL`]

```powershell
$pack = Join-Path $packDir 'ULTIMATE_SPIDERMAN.PCPACK'
$rigPack = Join-Path $packDir 'GAME.PCPACK'
& $modelTool export-glb $pack --row 0 --mesh 0 --skeleton-pack $rigPack `
    --skeleton-row 2 --flip-winding --out "$env:TEMP/Spider-Man-rig.glb"
```

Set `$packDir` to the PC pack directory and `$modelTool` to the `pack_model`
executable. Choose a new output filename in the temporary directory.
In Blender, use **File → Import → glTF 2.0** to import the GLB and select
the armature in **Pose Mode**. Use the GLB as a template to fit another
mesh to this skeleton.

The original game's source corpus documents two approaches. Its loader
looks for loose PCMESH files in `extra` and accepts OBJ, FBX and GLB files,
adapting their scale and weights from a donor. The source also describes
mapping an external rig using bind matrices and verified bone correspondences.
This implementation provides source code evidence. Running the importer
in the original game remains untested in this study. USMProject does not
include that loader. See the importer documentation.

`import-obj` applies the edits to the donor pack. The importer requires
the indices and face order produced by `export-obj`, identical UV values,
unit-length normals and edited positions inside the model's bounding sphere.
Keep each vertex associated with its original index during editing. If you
exported with `--flip-winding`, use the same flag on import.

```powershell
& $modelTool import-obj $pack --row 0 --mesh 0 --obj "$work\editado.obj" --out "$work\ULTIMATE_SPIDERMAN.PCPACK" --flip-winding
```

The test copy raised the top of the head by 0.16 units and blended the change
smoothly into the neck on all three meshes. The edit affected **814, 158 and
66 vertices** in `000`, `001` and `002` respectively. An independent comparison
found **11,944 changed bytes**, all in positions or normals. The weights,
bones, indices, materials, textures and bounds remained byte-identical.
Exporting and reimporting the unedited OBJ produced an identical pack.
As a negative control, the importer rejected an OBJ with one reordered face.
[DIFFERENTIAL]

The USMProject evaluator compared the original and edited models using `usmidl`,
`usmrun` and three variants of `usmswingnorm`. All five clips moved all 4,761
vertices of the main mesh, retained coverage of all 66 bones and propagated
the geometry change only to the 814 edited vertices. In the original game,
the user observed the enlarged head.
[`DIFFERENTIAL` for USMProject. User observation for the original game.]

## Exporting bones from other models

Both of Electro's PCSKEL files, with and without the suit, store zero in the
count field at `+0x60`. Their components enumerate all 59 PCMESH bone slots.
The exporter checks every slot and reads the hierarchy from the PCSKEL.
Pedestrians use the 21 output slots of their `0x500` variant and the chains
from the USMProject evaluator. For other characters with IK arms, the exporter
checks the clavicle and wrist matrices before treating the output slots as
direct PCMESH indices. [`PCPACK_DIRECTORY`, `SOURCE_CODE`, `DIFFERENTIAL`]

`pack_model export-glb-bind PACK --row N --mesh N --out MODELO.glb` exports
the bind and inverse bind matrices of each bone together with the vertex
influences. Bone indices follow the PCMESH order. The nodes have numbered
names, and the GLB sets `skins[0].extras.hierarchy` to `bind-only`.
USMM DECOMPILER uses this path when it cannot find a compatible hierarchy.
[`SOURCE_CODE`]

The scan of 618 PC PCPACK files tested all 2,088 skinned meshes in the
inventory, including LOD variants and copies in different packs. Every mesh
had at least one recognized geometry section. The exporter produced 773
meshes with a hierarchy and 1,315 with the PCMESH bind pose. The test first
tried a PCSKEL with a matching identity, preferring one from the same pack.
The glTF validator processed one output for each of the 388 observed
combinations of identity, mesh name, bone count and section layout.
It reported zero errors. [`PCPACK_DIRECTORY`, `DIFFERENTIAL`]

## Fitting another character's mesh

CJ was fitted to the exported rig's bind pose. The process preserved his
topology, UVs and four textures. It remapped the leg, foot and hand weights
to Spider-Man's bones, assigned head weights and blended the weights across
the neck, torso and arms. The hands follow the wrist bones. Reproducing
finger animations requires individual finger weights. [`DIFFERENTIAL`]

Blender imported the 66 bones, all five parts of CJ and the four embedded
textures. Each vertex has between one and four weights that sum to one.
Posing the head, forearms and thigh confirmed movement across all five parts.
The editing project was saved in the bind pose. [`DIFFERENTIAL`]

## Compiling CJ for the game

`compile_classic_model.py` reads the fitted GLB, checks the bind matrices
against the donor and writes `usperson` vertices, 16-bit indices and
per-section bone palettes. It reuses the identities, global bounding
spheres, LOD links and matrices of the classic PCMESH. All three CJ
LODs use the same geometry of **1,721 vertices and 2,332 triangles**.
A 512 × 256 DXT1 DDS combines the four textures. The UVs are adjusted
to fit the atlas. [`PCPACK_DIRECTORY`, `SOURCE_CODE`, `DIFFERENTIAL`]

```powershell
python USMProject/tools/compile_classic_model.py --pack $pack --glb $cjGlb --rig $rigGlb `
    --model-tool $modelTool --texture-tool $textureTool --texconv $texconv
```

The compiler requires NumPy, Pillow and DirectXTex `texconv`. Set `$rigGlb`
to the output of the rig export command above. The compiler fits CJ's five
parts into the donor slots and accepts up to 20 bones per part. The command
prints the path to a new copy of the pack in the temporary directory.
To test it, install that file as `Data/packs/pc/ULTIMATE_SPIDERMAN.PCPACK`
in a separate copy of the game and select the classic suit.

A file comparison confirmed that the size remained **1,314,816 bytes**.
Only the PCMESH entry and the body texture mipmaps changed.
The `amalga_PC.PAK` catalog remained byte-identical. In USMProject, all three
LODs animated all 1,721 vertices during idle, running and swinging. The
USMProject city scene now loads the classic mesh and material from the gameplay
pack and retains the viewer's ALS and clip bank. Loading the ALS from the
gameplay pack as well failed with the identifier `ultimate_spiderman_vwr`.
With the corrected selection, two separate runs rendered the city with CJ
and with the original model. The copy of the original executable passed
the startup test. In-game inspection of the model in the original game
remains pending. [`DIFFERENTIAL`]
