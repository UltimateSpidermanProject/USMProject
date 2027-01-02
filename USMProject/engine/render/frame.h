#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace openusm::render {

struct Vertex {
    float x, y, z;
    std::uint32_t color;  // Packed ARGB.
    float u, v;
    std::array<float,3> normal{};
};

using Matrix = std::array<float,16>;
enum class Pass { Opaque, Translucent, Sky, SkyOverlay, Overlay, Marker, Character, CharacterBlend, Outline,
                  Decal, OpaqueDecal, Additive, AdditiveDecal, OpaqueFront, OpaqueFrontDecal, Subtractive,
                  // US_Decal3D 0x407260: mode 0 marks the stencil where it is seen, mode 1
                  // digs there the depth of its box. Neither writes colour.
                  DecalMark, DecalHole, Count };
enum MaterialFlag : std::uint32_t {
    Textured = 1u, VertexTint = 2u, WindowMap = 4u, Character = 8u,
    Ink = 16u, Highlight = 32u, Silhouette = 64u, AlphaTest = 128u, VertexAlpha = 256u,
    LevelLight = 512u, OpaqueAlpha = 1024u,
    // USOcean2 (PS 0x8ADF60): diffuse = frames, secondary = specular map,
    // tertiary = mask; normal.xy carries oT1 and texgen maps world xz to oT2.
    Ocean = 2048u,
    // The surface takes the projected entity shadows (Frame::projected_shadows).
    ShadowReceiver = 4096u,
    // City buildings (world/city_gradients): Frame::building_light by world
    // height on the wall and on the windows; WindowUv: the window map's UV
    // set is normal.xy; LodSteps: the vertex colour is Frame::lod_steps[y].
    BuildingLight = 32768u, WindowUv = 65536u, LodSteps = 131072u,
    // Texture addressing of the material (render/material_surface.h); wraps otherwise.
    ClampU = 262144u, ClampV = 524288u,
    // D3DCULL_CW for the passes whose pipeline draws both faces.
    FrontOnly = 1048576u,
    // N05, comic panels. Flat: the tint alone. DepthOutline: the second outline
    // of a picture. Grade: diffuse turned to grey and looked
    // up in the secondary map ("Panel" shader 0x91E460, technique 4).
    Flat = 2097152u, DepthOutline = 4194304u, Grade = 8388608u,
    // NATIVE. Of a Character: the original path draws it in the remaster's light
    // (tools/shaders/comic.glsl), so a comic panel shows the same body as the world.
    ComicLight = BuildingLight,
    // OpaqueAlpha applies only to non-character passes. On a character the
    // sphere's RGB is self-lit energy, keeping its ink alpha and base colour.
    ElectroPower = OpaqueAlpha
};
// N05: how one camera picture draws the actors of a cast list (0x733680,
// read for each actor at 0x4D27E0).
struct CastLook {
    enum : std::uint32_t { On = 1u, Ink = 2u, Line = 4u, Silhouette = 8u };
    std::uint32_t flags = 0;
    std::array<float,3> line{}, fill{};
    float width = 0;  // of the second outline, in widths of the ink line
};
// Bits 24..31 of the flags: how much of the draw is gone, of 255. A Character
// blends with what is behind it. Anything else: distance_dither.
constexpr std::uint32_t character_fade(float opacity) noexcept {
    return static_cast<std::uint32_t>((opacity < 0 ? 1.0f : opacity > 1 ? 0.0f : 1 - opacity)*255.0f+0.5f)<<24;
}

// Remastered picture (tools/shaders/enhanced): what the light does on a draw.
enum class Surface : std::uint32_t { Plain, Ground, Glass, Metal, Foliage, Person, Symbiote, Water, Glow, Sky, Far,
                                     Skip,         // a retail stand-in the new light replaces (blob shadows)
                                     Fall,         // jets and curtains of a fountain: films, not a mirror
                                     LampSprite,   // painted light: only where no real lamp reaches
                                     CarPaint, CarGlass, CarMatte };  // a vehicle: bodywork, its panes, rubber and seats

// NATIVE: a district past the resident ones ("DISTANCIA DE DIBUJADO"), whole on
// the card in buffers of its own (tools/vulkan_scenery.inl).
struct Scenery;
// Marks a texture number of a Draw as one of the distant districts' own.
inline constexpr std::uint32_t kSceneryPicture = 0x80000000u;

struct Draw {
    std::uint32_t first, count;
    std::uint32_t diffuse = 0, secondary = 0, tertiary = 0;
    // Ocean: oT2 = (world.xz - texgen.xy) * texgen.zw. Character: the rim, its
    // colour and how much of the paint's own hue it keeps (comic_rim_color).
    std::array<float,4> texgen{};
    std::array<float,4> tint{1,1,1,1};
    Pass pass = Pass::Opaque;
    std::uint32_t flags = 0;
    float extrusion = 0;  // of an outline, in widths of the ink line (Frame::pen)
    std::array<float,2> scroll{};  // added to the UVs; not with LevelLight
    bool indexed = true;
    std::array<float,3> light_direction{}, light_color{};
    float depth_layer = 1;
    // U10: retail nglSetDepthBias b (0x76DBA0); 0 = use depth_layer. Both
    // D3DRS_DEPTHBIAS and D3DRS_SLOPESCALEDEPTHBIAS get -1e-5 * b.
    float depth_bias = 0;
    std::size_t camera_region = 0; // Zero is shared, otherwise the region index plus one.
    std::uint8_t cast_list = 0;    // N05: CameraRegion::shows bit plus one, 0 = the world
    // City LOD (city_lod::render 0x540380): drawn with Frame::background_camera
    // after the sky; the world then clears depth and draws over it.
    bool background = false;
    // Remastered picture only: what the surface is made of.
    Surface surface = Surface::Plain;
    // Not 0: `first` counts in Frame::scenery[scenery-1], not in the scene.
    std::uint32_t scenery = 0;
    std::uint32_t bump = 0; // Remaster-only height texture for opaque masonry.
};

// NATIVE, the same bits for anything but a Character: the share of its pixels
// that is left out, of 127, so that a whole district can come in without being
// sorted. With `rest` it keeps exactly the pixels the other one leaves out.
[[nodiscard]] inline std::uint32_t distance_dither(float gone, bool rest) noexcept {
    const auto share = static_cast<std::uint32_t>(std::clamp(gone, 0.0f, 1.0f) * 127 + 0.5f);
    return share << 24 | (rest ? 0x80000000u : 0u);
}

// A camera with a world or cast layer and no sky leaves the paper visible
// where its geometry has no coverage.
[[nodiscard]] constexpr bool panel_needs_coverage(std::uint32_t shows) noexcept {
    return !(shows & 0x40u) && (shows & 0x3fu);
}

struct CameraRegion {
    std::uint32_t x, y, width, height;
    Matrix camera, sky;
    // N05: not 0, a comic picture that stays as it was first drawn; `box` is
    // where its lens spans (left, top, right, bottom in pixels).
    std::uint64_t hold = 0;
    std::array<float,4> box{};
    // What it draws (world/comic_page.h): cast lists, world 0x20, sky 0x40.
    // Without both of the last two it is laid over the page.
    std::uint32_t shows = 0x7f;
    std::array<CastLook,5> looks{};
    float ink = 0;  // as Frame::ink, of this lens
    Matrix background{};  // the far city's camera, for the `background` draws of this region
};

// N05: a small view drawn over the finished world view, with its border.
struct InsetRegion {
    CameraRegion view;
    std::array<std::uint32_t,4> border;  // x, y, width, height around it
    std::uint32_t border_colour;
    std::vector<Draw> lines{};  // over it: clip-space triangles of `effects`
};

// N05: a flat piece of a comic page (clip-space triangles of `effects`),
// drawn before the camera region of that index, or after the last one.
struct PageDraw {
    Draw draw;
    std::size_t before = 0;
    std::array<std::uint32_t,4> clip{};  // x, y, width, height
    bool grade = false;                  // `draw` reads what the page has so far
};

struct VertexRange {
    std::size_t first, count;
};

// One projected entity shadow (world/shadows Projector): the index ranges of
// the caster are drawn flat with `alpha` into a small map, which darkens the
// ShadowReceiver surfaces inside the projector box.
struct ProjectedShadow {
    std::array<std::array<float,4>,3> rows{};  // u, v in [-1,1], depth in metres
    float alpha = 0, depth = 0;
    std::vector<VertexRange> casters;
};
inline constexpr std::size_t kProjectedShadows = 2;

// Linear fog by view depth. Disabled while end is zero.
struct DistanceFog {
    float start = 0, end = 0;
    std::uint32_t colour = 0;  // ARGB
};

// Building shadow volumes (world/shadows): closed triangle lists in one
// buffer that only changes with the resident districts, and the ranges to
// draw this frame. Everything inside is darkened by `darkness` after the world.
struct ShadowVolumes {
    const std::vector<std::array<float,3>>* vertices = nullptr;
    std::uint64_t revision = 0;
    std::vector<VertexRange> ranges;
    float darkness = 0;
};

// NATIVE: the remastered picture. Level zero is the retail one, drawn by the
// original path without reading anything else in here.
struct PointLight {
    std::array<float,3> place{};
    float reach = 0;
    std::array<float,3> color{};
    float mist = 0;                       // how much it lights the air around it
    std::array<float,3> axis{0,-1,0};
    float edge = -2;                      // cosine of half its opening; -2: it shines all around
    float lens = 0, beam = 0, glow = 0;   // metres from `place` to where the beam starts, its light in the air, glare
};
struct Enhanced {
    unsigned level = 0;    // 0 original, 1 high, 2 ultra, 3 ray tracing
    float scale = 1;       // of the window, before the temporal upscaler
    bool automatic_scale = false, hold_scale = false;
    bool volumetric_fog = true, shadows = true, shadow_blur = true, full_bloom = true;
    std::array<float,3> eye{}, sun{0,1,0};  // sun: towards the light
    std::array<float,3> sun_color{}, sky_color{}, ground_color{}, haze{};
    float haze_density = 0, exposure = 1, wetness = 0, night = 0, seconds = 0, sun_radius = 0.006f;
    bool interior = false;
    std::array<float,4> rim{};  // on bodies: colour as painted, and how much of their own hue it keeps
    std::vector<PointLight> lights{};
    std::array<float,2> lamp_far{70,110};  // real lamps fade out over these metres, painted ones come in
    // What rays and shadow maps see, whatever the camera shows. Static draws
    // only change with `revision`.
    std::uint64_t revision = 0;
    const std::vector<Draw>* solid = nullptr;
    std::vector<Draw> moving{};
    float rain = 0, rain_seconds = 0;  // how hard it rains, 0 dry; the clock of the drops
    bool rain_detail = true;
    // Effect vertices that move with a body: their first index in
    // Frame::effects and where each one was a frame ago.
    std::vector<std::pair<std::size_t,std::vector<std::array<float,3>>>> effects_before{};
};

// Slot zero is a white texture. Matrices are column-major, with a [0,1]
// depth range and Y pointing up in clip space.
struct Frame {
    const Vertex* vertices;
    std::size_t vertex_count;
    Matrix camera, sky;
    std::uint32_t background;
    std::vector<Draw> draws;
    std::array<Vertex,6> overlay{};
    bool has_overlay = false;
    std::vector<Vertex> marker;
    std::array<float,4> view_right{}, view_up{};
    std::vector<Vertex> effects;
    std::vector<CameraRegion> camera_regions;
    std::vector<InsetRegion> insets{};  // only without camera_regions
    std::vector<PageDraw> page{};       // any: the frame is a comic page, not the world view
    // Also a page: cameras that draw only some of the cast, with no paper yet.
    [[nodiscard]] bool paged() const {
        if (!page.empty()) return true;
        for (const auto& region : camera_regions) {
            if (region.hold || region.shows != 0x7fu) return true;
            for (const auto& look : region.looks) if (look.flags) return true;
        }
        return false;
    }
    std::uint32_t world_background = 0xff9db9d5u;
    bool freeze_world = false;
    bool movie_filter = false;
    bool movie_prepared = false;
    Matrix background_camera{};
    // Ranges that may change between frames of the same composed scene.
    // If disabled the renderer copies the entire vertex array.
    bool preserve_static_vertices = false;
    std::vector<VertexRange> dynamic_vertices{};
    std::vector<ProjectedShadow> projected_shadows{};  // kProjectedShadows at most
    ShadowVolumes shadow_volumes{};
    DistanceFog fog{};
    // 256 wall colours, then 256 window colours (0 m to 50 m and to 100 m).
    std::vector<std::array<float,4>> building_light{};
    std::array<std::array<float,4>,4> lod_steps{};
    // Untextured triangles of `effects` in clip space, drawn after the overlay:
    // a screen fade beside a 4:3 overlay.
    std::uint32_t overlay_bars_first = 0, overlay_bars_count = 0;
    Enhanced enhanced{};
    std::array<float,2> pen{1,20};  // metres per unit; metres where the ink lines end
    // The original picture: g_tan_half_fov_ratio (0x921D7C) of the camera, for the
    // retail line (0x41DE40). 0: the remaster's pen (comic.glsl ink_pen).
    float ink = 0;
    // The distant districts this frame draws (Draw::scenery). They outlive render().
    std::vector<Scenery*> scenery{};
};

}  // namespace openusm::render
