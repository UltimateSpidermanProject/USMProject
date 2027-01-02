#pragma once

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include <windows.h>

#include "format/dds_image.h"
#include "render/frame.h"

namespace openusm::render {

struct Capture {
    std::uint32_t width = 0, height = 0;
    std::vector<std::uint8_t> bgra;
    bool whole_view = false; // Include the HUD's screen-edge regions in a settings preview.
};

// NATIVE: a distant district for the card (tools/vulkan_scenery.inl). The first
// `solid` indices belong to surfaces that throw shadows.
struct SceneryModel {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    std::size_t solid = 0;
    std::vector<const format::DdsImage*> pictures;
    std::vector<bool> mipmapped;
};

class VulkanViewport {
public:
    struct TextureKey {
        std::wstring pack;
        std::size_t row;
        bool hd=false, height=false, cinematic=false;
        unsigned base_drop=0;
    };
    struct SceneImage {
        const format::DdsImage* pixels;
        std::optional<TextureKey> key; // Stable across scene updates for immutable images.
        bool mipmapped=false; // Only textures used exclusively by buildings.
        unsigned base_drop=0;
    };
    // Launcher probe. Enumerates display-capable adapters without creating a window.
    static void list_gpus();
    explicit VulkanViewport(HWND window, bool enhanced=true, bool safe=false);
    ~VulkanViewport();
    // U11: the buffers of a scene that is still being composed. Any thread may
    // fill one; it must be released before the viewport.
    struct Geometry;
    std::shared_ptr<Geometry> prepare_geometry(const std::vector<Vertex>& vertices,
                                               const std::vector<std::uint32_t>& indices,
                                               std::size_t extra_vertices, std::size_t extra_indices);
    // Uploads keyed images the next scene will use, up to `budget` bytes per
    // call (at least one image). True once every one of them is resident.
    void release_game_scene();
    bool upload_ahead(const std::vector<SceneImage>& textures, std::size_t budget, std::size_t max_images = 48);
    std::optional<std::array<unsigned char,16>> nvidia_uuid() const;
    struct AdapterInfo {
        std::uint32_t vendor = 0, device = 0, driver = 0;
        const char* type = "unknown";
        unsigned count = 0;
        bool fallback = false;
    };
    AdapterInfo adapter_info() const;
    // `prepared` holds the first vertices and indices of a scene of
    // `vertex_count` vertices; the rest are the frame's dynamic vertices.
    void set_scene(const std::vector<std::uint32_t>& indices,
                   const std::vector<SceneImage>& textures,
                   std::shared_ptr<Geometry> prepared = {}, std::size_t vertex_count = 0);
    // Distant districts. Any thread may prepare one. The render thread uploads
    // it in stages; only resident meshes may draw. Release them before the viewport.
    std::shared_ptr<Scenery> prepare_scenery(const SceneryModel& model);
    void upload_scenery(const std::shared_ptr<Scenery>& item, bool paced);
    static bool scenery_resident(const Scenery& item);
    static std::uint32_t scenery_texture(const Scenery& item, std::size_t picture);  // for Draw::diffuse
    static std::size_t scenery_bytes(const Scenery& item);
    std::size_t scenery_budget_overhead() const; // textures and unused mesh pages
    std::size_t scenery_picture_bytes() const;  // of the textures of all of them
    void set_graphics(unsigned samples, bool vsync);
    // The window changed. render() draws at the size it is given; when that is
    // not the window's, the picture is fitted into it with black bars.
    void window_changed();
    unsigned supported_samples() const;
    unsigned active_samples() const;
    bool vsync_active() const;
    bool can_disable_vsync() const;
    bool stencil() const;  // the passes DecalMark and DecalHole need it
    // The remastered picture (Frame::enhanced), and whether it can trace rays.
    bool enhanced_available() const;
    bool rays_available() const;
    // HDR10 output: the screen offers it, and whether to use it.
    bool hdr_available() const;
    bool prepare_surface(std::uint32_t width, std::uint32_t height);
    void prepare_targets(const Enhanced& picture);
    void set_hdr(bool on);
    void set_overlay(const format::DdsImage& image);
    // Small pictures over the overlay (a tip, a question): painted once, they
    // appear and leave by their pose alone. `x`, `y`, `w`, `h` in shares of the window.
    // The first kUnderFade of them go dark with the picture, the rest do not.
    static constexpr std::size_t kCards = 9, kUnderFade = 6, kMovieCaption = kCards;
    struct CardPose { float x = 0, y = 0, w = 0, h = 0, alpha = 0, dim = 0; };  // dim: how dark everything behind gets
    void set_card(std::size_t card, const format::DdsImage& image);
    void set_card_pose(std::size_t card, const CardPose& pose);
    // The map's icons and panels, between the overlay and the cards. Pictures
    // are kept by number; their places, in drawing order, count for the next
    // frame alone. `x`, `y` (the middle), `w`, `h` in shares of the window.
    static constexpr std::size_t kStamps = 32;
    struct Stamp { std::size_t picture = 0; float x = 0, y = 0, w = 0, h = 0, angle = 0, alpha = 1; };
    void set_stamp(std::size_t picture, const format::DdsImage& image);
    void place_stamps(std::vector<Stamp> places);
    // Black over the picture, the overlay and the first cards.
    void set_fade(float amount);
    // The black shadow over the whole picture: mode 1 enters from the right,
    // mode 2 leaves to the left, `amount` of the way.
    struct Wipe { int mode = 0; float amount = 0, seconds = 0; };
    void set_wipe(const Wipe& wipe);
    void invalidate_frozen_world();
    bool has_frozen_world(std::uint32_t width, std::uint32_t height) const;
    // Prepare the target and return its actual size for pixel-based camera regions.
    std::array<std::uint32_t,2> prepare_frame_extent(std::uint32_t width, std::uint32_t height);
    bool render(std::uint32_t width, std::uint32_t height, const Frame& frame, Capture* capture,
                Capture* world_preview = nullptr);
    // CPU milliseconds spent in the phases of the last render() call.
    struct Timing {
        double wait = 0, upload = 0, record = 0, present = 0;
        std::size_t draws = 0, vertex_bytes = 0;
    };
    Timing last_timing() const;

private:
    friend struct Scenery;
    friend struct SceneryTexture;
    friend struct SceneryStaging;
    struct State;
    std::unique_ptr<State> state_;
};

}  // namespace openusm::render
