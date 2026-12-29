# Which shader will my texture use?

A texture replacement supplies new pixels to an existing material. The material on each mesh section determines how USMProject reads those pixels. One image can feed several shaders. A new filename, a suffix such as `_normal`, or a different PNG resolution cannot select a shader.

**Start with the target.** In the [asset browser](modding/index.html), search for the original name or hexadecimal ID. Pick the source pack, then open **Shaders & materials**. Use the **All shaders** filter to find textures by shader. Choose **Mod targets only** to hide frame lists and other references.

## Read a texture card

- **Source** gives the original width, height and DDS format. These dimensions help preserve proportions. USMProject can scale a mod image. Direct edits to a PCPACK have stricter requirements.
- **Shader** is the material name for the rendering technique, such as `usstreet`. **Base map**, **Window map** and **Sphere map** describe what the image does in that material.
- **Remaster** estimates the lighting category before the game draws a frame. It uses the shader, source pack, original texture and material names, and flags. A window mask can turn individual pixels into glass. Sky, distant geometry and special effects can take separate passes.
- **UV** shows how the surface samples beyond the image border. Repeating textures need matching edges. Clamped textures stretch their edge pixels. Scroll values are measured in texture widths and heights per second.
- **Material references** lists the material and the pack that consumes it. A different pack can supply the actual image. In `mod.json`, use the **source** pack shown above the shader list. The `pack` field limits the replacement to that source, including every material that uses its image.

## Try these real targets

| Texture and source pack | How the material uses it | What to paint |
| --- | --- | --- |
| [STR_STREETMID](modding/index.html#q=STR_STREETMID&type=Textures&pack=CITY_ARENA) in `CITY_ARENA` | `usstreet` and `smsimple` both use the same 256 × 128 base image. Remaster classifies both as ground. The street references receive projected shadows. | Start with a 2:1 pattern. Match all repeating edges and keep the road opaque. Inspect seams from street level and above. |
| [US_BODY_HIGH](modding/index.html#q=US_BODY_HIGH&type=Textures&pack=ULTIMATE_SPIDERMAN) in `ULTIMATE_SPIDERMAN` | `usperson` and `uspersonsolid` use a 512 × 256 body image. Several sections pair it with different sphere maps. | Paint fabric and markings in the existing UV layout. Let the material add highlights, ink and the outline. Check the suit in motion and at night. |
| [US_CHAR_SPHEREMAP_NOINK_3](modding/index.html#q=US_CHAR_SPHEREMAP_NOINK_3&type=Textures&pack=ULTIMATE_SPIDERMAN) in `ULTIMATE_SPIDERMAN` | A 64 × 64 sphere map. For sections with both flags enabled, RGB supplies highlights and alpha controls ink strength. | Edit RGB and alpha separately. Compare the body from two viewing angles. The filename alone cannot tell you which flags are active. |
| [BLG_BRK_SIDE_11](modding/index.html#q=BLG_BRK_SIDE_11&type=Textures&pack=CITY_ARENA) in `CITY_ARENA` | The `usm_building` references pair this facade with `BLG_WINDOWS_TOD`. Other references use different shaders. | On the paired facade, alpha 0 reveals the window image and 255 shows the wall. Preserve this mask. Check the other uses before releasing the edit. |
| [CE_DOCK_CARGOLOGOA](modding/index.html#q=CE_DOCK_CARGOLOGOA&type=Textures&pack=CE) in `CE` | `smsimple` with cutout enabled. | Use alpha 0 for empty areas and 255 for the logo. Extend edge colors into transparent pixels to reduce distant halos. |

## Make a road replacement

Save this as `mod.json` in a new folder under `USMProject/mods`. Put your own RGBA image beside it as `road.png`.

```json
{
  "format": 1,
  "id": "workshop.road",
  "name": "Road test",
  "version": "1.0.0",
  "author": "Local",
  "type": "texture",
  "changes": [
    {
      "kind": "texture",
      "target": "STR_STREETMID",
      "pack": "CITY_ARENA",
      "file": "road.png"
    }
  ]
}
```

Enable the mod, apply it, then enter free roam. After editing the image, press **F5**. Compare the same street in Original and Remaster. If the correct image appears in multiple places, inspect the material references. A single texture change cannot isolate one consumer of a shared image.

A change accepts `kind`, `target`, `file` and optional `pack`. The manifest parser rejects extra fields such as `shader`, `material` and `alphaMode`. A texture mod cannot install GLSL code or add a new pass.

## How to paint alpha

The following rules apply to Vulkan when the corresponding material path is active. Values refer to the sampled alpha after filtering. A PNG with alpha can still be drawn as a solid surface.

| Material path | Original | Remaster with enhanced lighting |
| --- | --- | --- |
| Solid street or prop | The material draws a solid surface. | Lighting can add relief and reflections. Start with opaque RGB artwork. |
| World cutout | Keeps alpha above 128/255. | The enhanced world shader keeps alpha at or above 0.35. |
| Character cutout | Keeps alpha above zero. | The enhanced world shader uses the 0.35 threshold. A gallery preview can use a different pass. |
| Translucent or additive | Preserve the opacity gradient. `smtranslucent` with blend 3 adds light. | Test against a dark background. Bright additive material can pick up glow. |
| Wall with a window map | The base alpha mixes the wall and window images. | The uncovered window area also drives glass reflections and night lighting. A bright window map can make a room appear lit. |
| Animated ocean in `usocean2` | Wave alpha weights the specular image and contributes to coverage. A separate mask limits coverage. | Preserve the same channels. Water lighting and ripples can alter the final appearance. |

**Test at two distances.** Mipmaps can thin a cutout or reveal a dark border. For a crisp silhouette, use a binary mask and carry the neighboring RGB color under the transparent edge. For glass, smoke and glow, preserve gradual alpha where the material expects it.

## Animated textures and shared packs

[BLG_WINDOWS_TOD](modding/index.html#q=BLG_WINDOWS_TOD&type=Textures&pack=CITY_ARENA) is an IFL frame list. Open it and choose the actual image, for example [BLG_WINDOWS_N](modding/index.html#q=BLG_WINDOWS_N&type=Textures&pack=CITY_ARENA). The list shows distinct images. Playback order, timing and the active time of day come from the game. Test the relevant time or animation state. Replacing a shared window image can change many buildings.

## Models, menus and custom shaders

- A GLB primitive without a material keeps the donor material. A primitive with an imported material uses its own base color and embedded PNG. A replacement for the donor diffuse texture may then have no visible effect. A character can still use its donor sphere map.
- Set `alphaMode` inside the **GLB material**. `OPAQUE` ignores alpha, `MASK` uses `alphaCutoff` (default 0.5), and `BLEND` requests transparency. Export UV0. USMProject does not read metallic, roughness, normal or emission maps from this material. Reload model edits with **F6** and reload the scene.
- For a HUD image or a loading cover, follow the `ui` example. Check the panel's alpha and layout in the menu. World lighting categories do not predict the appearance of a menu.
- Changing shader code requires an engine build. See the [build guide](BUILDING.md) and the [mod reference](MODS.md) for the supported image and model formats.

## What the index can verify

The PC reference scan covers 618 packs and 34,472 material records. It links 7,746 of 10,888 source DDS images to at least one material reference. Of those images, 1,994 have multiple shader names. It also identifies 582 frame lists. Counts use one rendering entry per pack and ID. A generic directory row can describe the same image again.

The index follows local files, pack dependencies and shared banks. It records material references and possible frames. The game can skip unused sections, select a different frame, substitute a model or bind a texture directly in code. **No resolved shader** means the scan found no matching reference for that pack. Keep the original channels and verify the effect in the relevant scene.
