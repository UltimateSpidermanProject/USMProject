// Synthetic tests for the engine canvas and the parallel helpers. They test
// the software, not any retail format.

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "core/parallel.h"
#include "render/canvas.h"
#include "tests/test_harness.h"

namespace {

using openusm::render::Canvas;
using Vertex = Canvas::Vertex;

std::array<Vertex, 4> rectangle(float left, float top, float right, float bottom, std::uint32_t color) {
    return {Vertex{left, top, 0, 0, color}, Vertex{right, top, 1, 0, color},
            Vertex{left, bottom, 0, 1, color}, Vertex{right, bottom, 1, 1, color}};
}

const std::uint8_t* pixel(const Canvas::Image& image, unsigned x, unsigned y) {
    return image.rgba.data() + image.row_stride * y + 4 * x;
}

// A deterministic set of overlapping, partly transparent triangles that is
// large enough for the parallel path.
void draw_scene(Canvas& canvas) {
    std::uint32_t seed = 12345;
    const auto next = [&seed] {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<float>((seed >> 8) & 0xffffu) / 65535.0f;
    };
    for (int i = 0; i < 300; ++i) {
        const auto color = (static_cast<std::uint32_t>(64 + next() * 191) << 24) |
                           (static_cast<std::uint32_t>(next() * 255) << 16) |
                           (static_cast<std::uint32_t>(next() * 255) << 8) | static_cast<std::uint32_t>(next() * 255);
        canvas.triangle(Vertex{next() * 700 - 30, next() * 520 - 20, 0, 0, color},
                        Vertex{next() * 700 - 30, next() * 520 - 20, 0, 0, color},
                        Vertex{next() * 700 - 30, next() * 520 - 20, 0, 0, color}, nullptr,
                        Canvas::kLayoutBounds);
    }
}

}  // namespace

OPENUSM_TEST(Parallel, every_index_runs_exactly_once) {
    for (const std::size_t count : {std::size_t{0}, std::size_t{1}, std::size_t{63}, std::size_t{64},
                                    std::size_t{1000}, std::size_t{100003}}) {
        std::vector<unsigned char> hits(count, 0);
        openusm::parallel::for_each_index(count, [&](std::size_t i) { ++hits[i]; }, 16);
        bool all_once = true;
        for (const auto hit : hits) all_once = all_once && hit == 1;
        CHECK_MSG(all_once, std::string("count ") + std::to_string(count));
    }
}

OPENUSM_TEST(Parallel, run_jobs_runs_each_job_once) {
    std::vector<unsigned char> jobs(9, 0);
    openusm::parallel::run_jobs(jobs.size(), [&](std::size_t j) { ++jobs[j]; });
    for (std::size_t j = 0; j < jobs.size(); ++j) CHECK_EQ(static_cast<int>(jobs[j]), 1);
    CHECK_TRUE(openusm::parallel::worker_count() >= 1);
}

// The caller and the workers race for every job: still one run each.
OPENUSM_TEST(Parallel, jobs_taken_by_the_caller_run_once) {
    bool all_once = true;
    for (int round = 0; round < 300; ++round) {
        std::array<int, 16> hits{};
        openusm::parallel::run_jobs(hits.size(), [&](std::size_t j) { hits[j] += round + 1; });
        for (const auto hit : hits) all_once = all_once && hit == round + 1;
    }
    CHECK_TRUE(all_once);
}

OPENUSM_TEST(Canvas, opaque_rectangle_fills_exactly_its_pixels) {
    Canvas canvas;
    canvas.quad(rectangle(10, 20, 30, 25, 0xff336699u), nullptr);
    const auto& image = canvas.finish();
    std::size_t filled = 0;
    for (unsigned y = 0; y < image.height; ++y)
        for (unsigned x = 0; x < image.width; ++x) filled += pixel(image, x, y)[3] ? 1u : 0u;
    CHECK_EQ(filled, std::size_t{20 * 5});
    const auto* inside = pixel(image, 15, 22);
    CHECK_EQ(static_cast<int>(inside[0]), 0x33);
    CHECK_EQ(static_cast<int>(inside[1]), 0x66);
    CHECK_EQ(static_cast<int>(inside[2]), 0x99);
    CHECK_EQ(static_cast<int>(inside[3]), 0xff);
}

OPENUSM_TEST(Canvas, shared_edge_is_covered_once) {
    // Half-transparent: a pixel covered by both triangles would gain alpha.
    Canvas canvas;
    canvas.quad(rectangle(0, 0, 64, 64, 0x80ffffffu), nullptr);
    const auto& image = canvas.finish();
    bool uniform = true;
    for (unsigned y = 0; y < 64; ++y)
        for (unsigned x = 0; x < 64; ++x) uniform = uniform && pixel(image, x, y)[3] == 0x80;
    CHECK_TRUE(uniform);
}

OPENUSM_TEST(Canvas, clip_limits_the_drawn_area) {
    Canvas canvas;
    canvas.quad(rectangle(0, 0, 100, 100, 0xffffffffu), nullptr, {10, 10, 20, 20});
    const auto& image = canvas.finish();
    CHECK_EQ(static_cast<int>(pixel(image, 9, 15)[3]), 0);
    CHECK_EQ(static_cast<int>(pixel(image, 10, 15)[3]), 255);
    CHECK_EQ(static_cast<int>(pixel(image, 19, 19)[3]), 255);
    CHECK_EQ(static_cast<int>(pixel(image, 20, 15)[3]), 0);
}

OPENUSM_TEST(Canvas, transparent_tint_and_texture_alpha_leave_pixels_untouched) {
    Canvas canvas;
    canvas.quad(rectangle(0, 0, 8, 8, 0x00ffffffu), nullptr);
    const Canvas::Image clear_texture{1, 1, 4, {255, 0, 0, 0}};
    canvas.quad(rectangle(0, 0, 8, 8, 0xffffffffu), &clear_texture);
    const auto& image = canvas.finish();
    CHECK_EQ(static_cast<int>(pixel(image, 4, 4)[3]), 0);
}

OPENUSM_TEST(Canvas, parallel_bands_match_sequential_rasterization) {
    Canvas sequential(854), banded(854);
    sequential.set_workers(1);
    banded.set_workers(7);
    draw_scene(sequential);
    draw_scene(banded);
    const auto& a = sequential.finish();
    const auto& b = banded.finish();
    CHECK_EQ(a.rgba.size(), b.rgba.size());
    CHECK_TRUE(a.rgba == b.rgba);
    std::size_t drawn = 0;
    for (std::size_t i = 3; i < a.rgba.size(); i += 4) drawn += a.rgba[i] ? 1u : 0u;
    CHECK_MSG(drawn > 100000, std::string("the scene must exercise the parallel path; drawn ") + std::to_string(drawn));
}

OPENUSM_TEST(Canvas, wide_canvas_keeps_layout_origin_in_the_centre) {
    Canvas canvas(854);
    CHECK_EQ(canvas.side_margin, 107);
    canvas.quad(rectangle(0, 0, 1, 1, 0xffffffffu), nullptr, canvas.full_bounds());
    const auto& image = canvas.finish();
    CHECK_EQ(static_cast<int>(pixel(image, 107, 0)[3]), 255);
    CHECK_EQ(static_cast<int>(pixel(image, 106, 0)[3]), 0);
}

OPENUSM_TEST(Canvas, hud_edges_preserve_clips_and_restore_centred_coordinates) {
    // 4:3, 16:10, 16:9 (odd spare column), ultrawide and double-wide.
    for (const auto width : {640u,768u,853u,1147u,1707u}) {
        Canvas canvas(width,2.0f);
        const float centre_origin = canvas.origin_x();
        {
            const Canvas::ScopedAnchor left(canvas,Canvas::Edge::Left);
            CHECK_EQ(canvas.origin_x(),0.0f);
            canvas.quad(rectangle(10,0,30,2,0xffffffffu),nullptr,{10,0,20,2});
        }
        {
            const Canvas::ScopedAnchor right(canvas,Canvas::Edge::Right);
            CHECK_EQ(canvas.origin_x(),static_cast<float>(width-640));
            canvas.quad(rectangle(610,0,630,2,0xffffffffu),nullptr,{620,0,630,2});
        }
        CHECK_EQ(canvas.origin_x(),centre_origin);
        canvas.quad(rectangle(319,2,321,4,0xffffffffu),nullptr);
        const auto bounds = canvas.full_bounds();
        canvas.quad(rectangle(bounds.left,4,bounds.right,6,0xff000000u),nullptr,bounds);
        const auto& image = canvas.finish();
        const auto middle = 2u*(static_cast<unsigned>(canvas.side_margin)+320u);
        for (unsigned x = 0; x < image.width; ++x) {
            const bool edge = (x >= 20 && x < 40) || (x >= image.width-40 && x < image.width-20);
            CHECK_EQ(pixel(image,x,0)[3] != 0,edge);
            CHECK_EQ(pixel(image,x,4)[3] != 0,x >= middle-2 && x < middle+2);
            CHECK_EQ(static_cast<int>(pixel(image,x,8)[3]),255);
        }
    }
}

OPENUSM_TEST(Canvas, extra_margin_moves_edges_but_keeps_the_centre) {
    Canvas canvas(1000, 1.0f);
    const auto centre = canvas.origin_x();
    canvas.set_edge_inset(100);
    {
        const Canvas::ScopedAnchor left(canvas, Canvas::Edge::Left);
        CHECK_EQ(canvas.origin_x(), 100.0f);
    }
    {
        const Canvas::ScopedAnchor right(canvas, Canvas::Edge::Right);
        CHECK_EQ(canvas.origin_x(), 260.0f);
    }
    CHECK_EQ(canvas.origin_x(), centre);
}

OPENUSM_TEST(Canvas, scaled_canvas_draws_layout_units_at_display_resolution) {
    Canvas canvas(854, 2.25f);
    CHECK_EQ(canvas.pixel_width(), 1922u);
    CHECK_EQ(canvas.layout_width(), 854u);
    // One layout unit at layout x = 0 starts after the scaled side margin.
    canvas.quad(rectangle(0, 0, 4, 4, 0xffffffffu), nullptr, canvas.full_bounds());
    const auto& image = canvas.finish();
    CHECK_EQ(image.height, 1080u);
    // The margin ends at 107 * 2.25 = 240.75: pixel 241 is the first whose
    // centre lies inside, and (107 + 4) * 2.25 = 249.75 ends at pixel 249.
    const unsigned left = 241;
    CHECK_EQ(static_cast<int>(pixel(image, left, 0)[3]), 255);
    CHECK_EQ(static_cast<int>(pixel(image, left + 8, 8)[3]), 255);
    CHECK_EQ(static_cast<int>(pixel(image, left - 1, 0)[3]), 0);
    CHECK_EQ(static_cast<int>(pixel(image, left + 9, 0)[3]), 0);
}

// The retail front-end mapping (PauseMenuSystem Draw 0x60BF10): the 640x480
// layout spans the whole display, so a wide canvas stretches it horizontally.
OPENUSM_TEST(Canvas, layout_stretch_spans_the_whole_wide_canvas) {
    Canvas canvas(854);
    CHECK_TRUE(!canvas.layout_stretch());
    canvas.set_layout_stretch(true);
    canvas.quad(rectangle(0, 0, 640, 1, 0xffffffffu), nullptr);   // clipped to the 640 layout bounds
    canvas.quad(rectangle(320, 2, 640, 3, 0xffffffffu), nullptr);
    canvas.set_layout_stretch(false);
    canvas.quad(rectangle(0, 4, 1, 5, 0xffffffffu), nullptr);    // back to the centred 4:3 area
    const auto& image = canvas.finish();
    CHECK_EQ(static_cast<int>(pixel(image, 0, 0)[3]), 255);
    CHECK_EQ(static_cast<int>(pixel(image, 853, 0)[3]), 255);
    // Layout x = 320 lands on 320 * 854 / 640 = 427.
    CHECK_EQ(static_cast<int>(pixel(image, 427, 2)[3]), 255);
    CHECK_EQ(static_cast<int>(pixel(image, 426, 2)[3]), 0);
    // Unstretched, layout x = 0 starts after the 107-column margin.
    CHECK_EQ(static_cast<int>(pixel(image, 107, 4)[3]), 255);
    CHECK_EQ(static_cast<int>(pixel(image, 106, 4)[3]), 0);
}

// A 4:3 canvas is unchanged by the stretch.
OPENUSM_TEST(Canvas, layout_stretch_is_identity_on_a_4_3_canvas) {
    Canvas plain(640), stretched(640);
    stretched.set_layout_stretch(true);
    draw_scene(plain);
    draw_scene(stretched);
    CHECK_TRUE(plain.finish().rgba == stretched.finish().rgba);
}

OPENUSM_TEST(Canvas, filtered_glyph_never_reads_its_atlas_neighbour) {
    // A 2x1 atlas: an opaque white glyph beside an opaque red one. Drawing the
    // white texel magnified must not blend red in at its right edge.
    const Canvas::Image atlas{2, 1, 8, {255, 255, 255, 255, 255, 0, 0, 255}};
    Canvas canvas(640, 3);
    canvas.quad({Vertex{0, 0, 0, 0, 0xffffffffu}, Vertex{10, 0, 0.5f, 0, 0xffffffffu},
                 Vertex{0, 10, 0, 1, 0xffffffffu}, Vertex{10, 10, 0.5f, 1, 0xffffffffu}},
                &atlas, Canvas::kLayoutBounds, true);
    const auto& image = canvas.finish();
    for (unsigned x = 0; x < 30; ++x) {
        const auto* p = pixel(image, x, 15);
        CHECK_MSG(p[0] == 255 && p[1] == 255 && p[2] == 255 && p[3] == 255, std::string("x ") + std::to_string(x));
    }
}

OPENUSM_TEST(Canvas, detailed_art_keeps_a_native_one_texel_line_and_smooths_its_edges) {
    const Canvas::Image ink{3, 1, 12, {255, 255, 255, 255, 0, 0, 0, 255, 255, 255, 255, 255}};
    const auto line = std::array<Vertex, 4>{Vertex{0, 0, 0, 0, 0xffffffffu}, Vertex{6, 0, 1, 0, 0xffffffffu},
                                           Vertex{0, 4, 0, 1, 0xffffffffu}, Vertex{6, 4, 1, 1, 0xffffffffu}};
    Canvas bilinear(640, 2), detailed(640, 2);
    bilinear.quad(line, &ink);
    detailed.set_detailed_art_sampling(true);
    detailed.quad(line, &ink);
    detailed.set_detailed_art_sampling(false);

    const auto& before = bilinear.finish();
    const auto& after = detailed.finish();
    CHECK_EQ(static_cast<int>(pixel(before, 5, 2)[0]), 32);
    CHECK_EQ(static_cast<int>(pixel(after, 5, 2)[0]), 0);
    CHECK_EQ(static_cast<int>(pixel(after, 4, 2)[0]), 64);
    CHECK_EQ(static_cast<int>(pixel(after, 3, 2)[0]), 191);
    CHECK_EQ(static_cast<int>(pixel(after, 0, 2)[0]), 255);
}

OPENUSM_TEST(Canvas, sharpened_glyph_edge_is_narrower_than_a_plain_magnified_one) {
    // A soft one-texel alpha ramp, magnified 8x: sharpening keeps fewer
    // partially covered pixels across the edge.
    const Canvas::Image ramp{4, 1, 16, {255, 255, 255, 0, 255, 255, 255, 64, 255, 255, 255, 192, 255, 255, 255, 255}};
    const auto partial = [&](bool sharpen) {
        Canvas canvas(640, 2);
        canvas.quad({Vertex{0, 0, 0, 0, 0xffffffffu}, Vertex{16, 0, 1, 0, 0xffffffffu},
                     Vertex{0, 4, 0, 1, 0xffffffffu}, Vertex{16, 4, 1, 1, 0xffffffffu}},
                    &ramp, Canvas::kLayoutBounds, sharpen);
        const auto& image = canvas.finish();
        unsigned count = 0;
        for (unsigned x = 0; x < 32; ++x) {
            const auto a = pixel(image, x, 2)[3];
            count += a > 8 && a < 247;
        }
        return count;
    };
    CHECK_TRUE(partial(true) < partial(false));
}
