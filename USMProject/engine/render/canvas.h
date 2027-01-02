#pragma once

// Software RGBA canvas for 2D panels: menus, the pause screen and the HUD.
//
// The retail panels are authored on a 640x480 layout. A canvas can be wider
// (for wide displays); the extra columns are split evenly as side margins and
// layout x = 0 stays at the left edge of the 4:3 area.
//
// Callers always draw in layout units. A resolution scale renders the layout
// at display resolution (1.5 for 720 lines, 2.25 for 1080) so text and panels
// are not stretched up from 480 lines. Above scale 1 textures are sampled
// bilinearly inside each triangle's own texel rectangle (atlas neighbours do
// not bleed in), and glyph quads can sharpen their magnified alpha edges.
//
// Triangles are recorded in submission order and rasterized by finish() or
// pixels(). Large batches are rasterized in parallel row bands; every band
// walks the whole list in order, so the image is identical to a sequential
// rasterization.

#include <array>
#include <cstdint>
#include <vector>

#include "format/dds_image.h"
#include "format/pc_panel.h"

namespace openusm::render {

struct CanvasClip {
    float left, top, right, bottom;
};

class Canvas {
public:
    using Vertex = format::PcPanelVertex;
    using Image = format::DdsImage;

    static constexpr unsigned kLayoutWidth = 640, kLayoutHeight = 480;
    static constexpr float kMaxScale = 4.5f;  // 2160 physical lines
    static constexpr CanvasClip kLayoutBounds{0, 0, kLayoutWidth, kLayoutHeight};

    explicit Canvas(unsigned canvas_width = kLayoutWidth, float scale = 1);
    Canvas(Canvas&&) = default;
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;
    Canvas& operator=(Canvas&&) = delete;

    // Columns on each side of the 640-wide layout area.
    const int side_margin;

    [[nodiscard]] unsigned pixel_width() const noexcept { return image_.width; }
    // Layout columns covered by the canvas, margins included.
    [[nodiscard]] unsigned layout_width() const noexcept { return layout_width_; }
    // Pixels per layout unit.
    [[nodiscard]] float scale() const noexcept { return scale_; }
    [[nodiscard]] CanvasClip full_bounds() const noexcept;

    void set_edge_inset(float inset) noexcept { edge_inset_ = inset; }
    [[nodiscard]] float edge_inset() const noexcept { return edge_inset_; }

    // Keep the 640-unit panel and its clips together while drawing at a screen edge.
    enum class Edge { Left, Right };
    class ScopedAnchor {
    public:
        ScopedAnchor(Canvas& canvas, Edge edge, float dx = 0) : canvas_(canvas), saved_(canvas.origin_x_) {
            canvas_.origin_x_ = dx + (edge == Edge::Left ? canvas.edge_inset_ : static_cast<float>(canvas.layout_width_ - kLayoutWidth)-canvas.edge_inset_);
        }
        ScopedAnchor(const ScopedAnchor&) = delete;
        ScopedAnchor& operator=(const ScopedAnchor&) = delete;
        ~ScopedAnchor() { canvas_.origin_x_ = saved_; }
    private:
        Canvas& canvas_;
        float saved_;
    };
    // Direct pixel writers (the terrain minimap) need the same origin as the quads.
    [[nodiscard]] float origin_x() const noexcept { return layout_stretch_ ? 0.0f : origin_x_; }

    // Nothing is waiting to be drawn (before the first finish / pixels).
    [[nodiscard]] bool idle() const noexcept { return pending_.empty(); }
    // Rasterizes pending triangles and returns the composed image.
    const Image& finish();
    // Same, for callers that write pixels directly between draws.
    Image& pixels();

    // Retail front-end mapping. When set, the 640x480 layout covers the whole
    // canvas: layout x scales by layout_width()/640 instead of sitting in the
    // centred 4:3 area. USM.exe draws its menus with a fixed world-to-view
    // (x/320 - 1, y/240 - 1; PauseMenuSystem Draw 0x60BF10, 0x619132),
    // aspect 1.0 (0x76B800) and the full-backbuffer viewport, so a wide
    // display stretches the layout horizontally. Applies to triangles
    // submitted while it is set.
    void set_layout_stretch(bool stretch) noexcept { layout_stretch_ = stretch; }
    [[nodiscard]] bool layout_stretch() const noexcept { return layout_stretch_; }

    // Workers used for large batches: 0 uses the engine default, 1 forces
    // sequential rasterization.
    void set_workers(unsigned workers) noexcept { workers_ = workers; }

    // Preserve the interior of magnified texels and smooth their boundaries.
    // Glyph quads keep their own coverage filter.
    void set_detailed_art_sampling(bool enabled) noexcept { detailed_art_sampling_ = enabled; }

    // Vertex colors are ARGB. A texture modulates the interpolated color.
    // Pixels whose resulting alpha is below 0.5 are left untouched.
    // `sharpen` (glyphs) restores a one-pixel alpha edge after magnification.
    void triangle(Vertex a, Vertex b, Vertex c, const Image* texture, CanvasClip clip, bool sharpen = false);
    void quad(const std::array<Vertex, 4>& v, const Image* texture, CanvasClip clip = kLayoutBounds,
              bool sharpen = false);

private:
    struct Prepared {
        Vertex a, b, c;
        const Image* texture;
        CanvasClip clip;
        int left, top, right, bottom;
        float inverse_area;
        float sharpen;
        float sample_width_x, sample_width_y;
        bool filtered;
        int texel_left, texel_top, texel_right, texel_bottom;
        std::array<std::array<float, 4>, 3> color;
    };

    unsigned layout_width_;
    float scale_;
    Image image_;
    std::vector<Prepared> pending_;
    unsigned workers_ = 0;
    float origin_x_ = static_cast<float>(side_margin), edge_inset_ = 0;
    bool layout_stretch_ = false;
    bool detailed_art_sampling_ = false;

    void rasterize(const Prepared& t, int band_top, int band_bottom);
    void flush();
};

// Enlarges a glyph atlas by `factor` once, at load time, so magnified text
// is drawn from a sharper source. Bicubic (Catmull-Rom) on premultiplied
// colour, then the alpha edge is steepened by `edge_contrast` around half
// coverage. UVs are unchanged: a glyph keeps the same normalized rectangle.
format::DdsImage upscale_glyph_atlas(const format::DdsImage& atlas, unsigned factor, float edge_contrast = 2.0f);

}  // namespace openusm::render
