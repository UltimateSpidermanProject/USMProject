// N05: world/comic_page and the panel components it draws. The corpus case
// (OPENUSM_CORPUS) decodes every comic panel of the game's scene streams.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <set>
#include <string>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "format/scene_stream.h"
#include "test_harness.h"
#include "world/comic_page.h"

using namespace openusm;
namespace C = openusm::world::comic_page;

namespace {
bool near(float a, float b, float by = 0.05f) { return std::fabs(a - b) < by; }

// A 640x480 page seen square on, so in a 640x480 window one unit is a pixel.
format::PcanimPageSample page() {
    format::PcanimPageSample out{};
    out.rotation = {0, -0.7071068f, 0.7071068f, 0};
    out.position = {-3.2f, 10, -2.4f};
    out.aspect = 640.0f / 480.0f;
    out.near_plane = 1;
    out.far_plane = 1999;
    out.field_of_view = 2 * std::atan(0.32f);
    out.orthographic = true;
    return out;
}
format::PcanimPanel panel(float x, float y, float w, float h, float z = 0) {
    format::PcanimPanel out;
    out.first_frame = 0;
    out.last_frame = 1;
    out.frame_count = 2;
    out.slots = 1;
    out.order = {0};
    format::PcanimPanelSample pose;
    pose.position = {x, y, z};
    pose.rotation = {0, 0, 0, 1};
    pose.size = {w, h};
    pose.opacity = 1;
    out.samples.assign(2, pose);
    return out;
}
format::PcanimPanel word(float x, float y, const char* name, float z = 0) {
    auto out = panel(x, y, 100, 40, z);
    out.slots |= 8;
    out.order = {0, 3};
    out.images[0].names = {name};
    out.images[0].samples.assign(2, {{0, 0, 1, 1}, 0, 1, 1});
    return out;
}

std::vector<std::uint8_t> read_page_rig(const std::filesystem::path& root) {
    std::vector<std::uint8_t> rig;
    if (const auto game = fs::read_file((root / "GAME.PCPACK").string()))
        if (const auto dir = format::parse_pcpack_directory(game->data(), game->size()))
            for (const auto& row : dir->tl_entries)
                if (row.tl_type == 11 && row.name_hash == retail_hash("page_camera") && row.payload_size)
                    if (const auto view = format::pcpack_payload_view(game->data(), game->size(), row))
                        rig.assign(view->data, view->data + view->size);
    return rig;
}
}  // namespace

OPENUSM_TEST(ComicPage, a_word_is_upright_and_page_y_goes_up) {
    const auto view = C::page_view(page(), 640, 480);
    CHECK_TRUE(view.valid());
    const auto out = C::compose(view, {word(100, 440, "Kaboom")}, 0);
    CHECK_EQ(out.steps.size(), std::size_t{1});
    CHECK_EQ(out.steps[0].quad.texture, std::string("Kaboom"));
    for (const auto& p : out.steps[0].quad.points) {
        CHECK_TRUE(near(p[0], p[2] < 0.5f ? 50.0f : 150.0f));  // left edge at u = 0
        CHECK_TRUE(near(p[1], p[3] < 0.5f ? 20.0f : 60.0f));   // near the top, its top at v = 0
    }
}

OPENUSM_TEST(ComicPage, a_word_keeps_its_shape_in_a_wide_window) {
    const auto out = C::compose(C::page_view(page(), 1280, 720), {word(320, 240, "Kaboom")}, 0);
    CHECK_EQ(out.steps.size(), std::size_t{1});
    const auto& p = out.steps[0].quad.points;
    CHECK_TRUE(near(p[3][0] - p[0][0], 150));
    CHECK_TRUE(near(std::fabs(p[3][1] - p[0][1]), 60));
}

OPENUSM_TEST(ComicPage, a_panel_turns_counterclockwise) {
    auto turned = word(320, 240, "Kaboom");
    for (auto& pose : turned.samples) pose.rotation = {0, 0, std::sin(0.785398f), std::cos(0.785398f)};  // 90 degrees
    const auto out = C::compose(C::page_view(page(), 640, 480), {turned}, 0);
    CHECK_EQ(out.steps.size(), std::size_t{1});
    // The left end of the word is now at the bottom.
    for (const auto& p : out.steps[0].quad.points) CHECK_TRUE(near(p[1], p[2] < 0.5f ? 290.0f : 190.0f));
}

OPENUSM_TEST(ComicPage, a_rolled_page_turns_about_its_eye) {
    const float r = 0.7071068f, half = 0.785398f;  // 90 degrees
    auto rolled = page();
    rolled.rotation = {r * std::sin(half), -r * std::cos(half), r * std::cos(half), -r * std::sin(half)};
    for (const float sign : {1.0f, -1.0f}) {  // a quaternion and its opposite are one turn
        for (auto& v : rolled.rotation) v *= sign;
        // 100 right of the page's middle goes 100 up, and the word reads upwards.
        const auto out = C::compose(C::page_view(rolled, 640, 480), {word(420, 240, "Kaboom")}, 0);
        CHECK_EQ(out.steps.size(), std::size_t{1});
        for (const auto& p : out.steps[0].quad.points) {
            CHECK_TRUE(near(p[1], p[2] < 0.5f ? 190.0f : 90.0f));
            CHECK_TRUE(near(p[0], p[3] < 0.5f ? 300.0f : 340.0f));
        }
    }
    auto tilted = page();
    tilted.rotation = {0.3f, -0.64f, 0.64f, 0.3f};  // not square on: not drawn
    CHECK_TRUE(!C::page_view(tilted, 640, 480).valid());
}

OPENUSM_TEST(ComicPage, panels_go_back_to_front_and_components_in_their_order) {
    auto shot = panel(320, 240, 640, 480, -50);
    shot.slots |= 0x24;
    shot.order = {0, 2, 5};
    shot.cameras = {11, 22};
    shot.camera_count = 2;
    shot.views[0].assign(2, {{0, 0, 1, 1}, 0, 1, 1});
    shot.views[0][1].index = 1;
    shot.gutter.samples.assign(2, {{-8, -8, 8, 8}, 7});
    const auto view = C::page_view(page(), 640, 480);
    const auto out = C::compose(view, {word(100, 440, "Kaboom", 50), shot}, 1);
    CHECK_EQ(out.panels, std::size_t{2});
    CHECK_EQ(out.steps.back().quad.texture, std::string("Kaboom"));  // nearer to the page camera
    const auto& picture = out.steps[out.steps.size() - 2];
    CHECK_TRUE(picture.picture);
    CHECK_EQ(picture.view.camera, 22u);  // the frame's own camera (0x735B84)
    CHECK_TRUE(near(picture.view.height_over_width, 0.75f));
}

OPENUSM_TEST(ComicPage, a_scissor_crops_what_follows_it) {
    auto shot = panel(320, 240, 400, 200);
    shot.slots |= 0x22;
    shot.order = {0, 1, 5};
    shot.cameras = {11};
    shot.camera_count = 1;
    shot.views[0].assign(2, {{0, 0, 1, 1}, 0, 1, 1});
    shot.scissor.samples.assign(2, {{0, 0, 0.25f, 1}, {-200, -100, 200, 100}, 0});
    const auto out = C::compose(C::page_view(page(), 640, 480), {shot}, 0);
    CHECK_EQ(out.steps.size(), std::size_t{1});
    CHECK_TRUE(near(out.steps[0].view.clip[0], 120) && near(out.steps[0].view.clip[2], 220));
    CHECK_TRUE(near(out.steps[0].view.box[2], 520));  // the lens still spans the whole panel
    for (auto& s : shot.scissor.samples) s.rect = {0, 0, 0, 1};
    CHECK_TRUE(C::compose(C::page_view(page(), 640, 480), {shot}, 0).steps.empty());
}

OPENUSM_TEST(ComicPage, a_picture_smaller_than_its_panel_holds_its_edges) {
    auto small = word(320, 240, "Kaboom");
    for (auto& s : small.images[0].samples) s.rect = {0.25f, 0, 0.75f, 1};
    const auto out = C::compose(C::page_view(page(), 640, 480), {small}, 0);
    CHECK_EQ(out.steps.size(), std::size_t{3});
    for (const auto& step : out.steps)
        for (const auto& p : step.quad.points) CHECK_TRUE(p[2] > 0 && p[2] < 1);
    CHECK_TRUE(near(out.steps[1].quad.points[0][0], 295) && near(out.steps[1].quad.points[3][0], 345));
}

OPENUSM_TEST(ComicPage, camera_flags_place_and_freeze_the_picture) {
    auto shot = panel(320, 240, 400, 200);
    shot.name = 7;
    shot.slots |= 0x20;
    shot.order = {0, 5};
    shot.cameras = {11};
    shot.camera_count = 1;
    const auto view = C::page_view(page(), 640, 480);
    const auto drawn = [&](const format::PcanimPanelImage::Sample& s) {
        shot.views[0].assign(2, s);
        const auto out = C::compose(view, {shot}, 0);
        CHECK_EQ(out.steps.size(), std::size_t{1});
        return out.steps[0].view;
    };
    const auto live = drawn({{0, 0, 1, 1}, 0, 1, 1});
    CHECK_EQ(live.hold, std::uint64_t{0});
    // Bit 1 (0x735B8D) keeps the picture; its rect is still the panel's own.
    const auto kept = drawn({{0, 0, 1, 1}, 0, 1, 3});
    CHECK_TRUE(kept.hold != 0);
    CHECK_TRUE(kept.box == live.box);
    // Bit 9 (0x735C15): the rect is on the page, the panel a window onto it.
    const auto paged = drawn({{0, 0, 640, 480}, 0, 1, 0x201});
    CHECK_EQ(paged.hold, std::uint64_t{0});
    CHECK_TRUE(near(paged.box[0], 0) && near(paged.box[2], 640) && near(paged.box[1], 0) && near(paged.box[3], 480));
    CHECK_TRUE(near(paged.clip[0], 120) && near(paged.clip[2], 520));
}

OPENUSM_TEST(ComicPage, a_camera_draws_only_its_cast_lists) {
    CHECK_EQ(C::shows(0x1fd), C::kShowAll);
    CHECK_TRUE(C::wipes(C::shows(0x1fd)));
    const auto hero_only = C::shows(0x11);  // V10_Bebt_IGC1: he steps out of his panel
    CHECK_EQ(hero_only, 1u);
    CHECK_FALSE(C::wipes(hero_only));
    CHECK_TRUE(C::drawn(hero_only, 1));
    CHECK_FALSE(C::drawn(hero_only, 2) || C::drawn(hero_only, 0));
    CHECK_TRUE(C::drawn(C::shows(0x21), 2));
    CHECK_FALSE(C::drawn(C::shows(0x0d), 1));  // the empty street: nobody of the cast (0x530980)
    CHECK_TRUE(C::drawn(C::shows(0x0d), 0));
    const std::vector<std::vector<std::string>> none(4), named{{"BEETLE"}, {"SABLE", "BEETLE"}, {}, {"VAN"}};
    CHECK_EQ(int{C::cast_list(retail_hash("HERO"), true, named)}, 1);
    CHECK_EQ(int{C::cast_list(retail_hash("beetle"), true, named)}, 2);  // the first list wins
    CHECK_EQ(int{C::cast_list(retail_hash("SABLE"), true, named)}, 3);
    CHECK_EQ(int{C::cast_list(retail_hash("VAN"), true, named)}, 5);
    CHECK_EQ(int{C::cast_list(retail_hash("RHINO"), true, named)}, 0);
    CHECK_EQ(int{C::cast_list(retail_hash("RHINO"), true, none)}, 2);  // 0x740BD5
    CHECK_EQ(int{C::cast_list(retail_hash("RHINO"), false, none)}, 0);
}

// Slot 9: the page so far through a colour map, over the whole panel (0x73DA60).
OPENUSM_TEST(ComicPage, a_colour_map_covers_its_panel) {
    auto one = panel(320, 240, 200, 100);
    one.slots |= 1u << 9;
    one.order = {0, 9};
    one.grade.technique = 4;
    one.grade.texture = "colormap_binoc";
    one.grade.samples = {{0, 0.5f, 1}, {0, 0, 1}};
    const auto view = C::page_view(page(), 640, 480);
    const auto on = C::compose(view, {one}, 0);
    CHECK_EQ(on.steps.size(), std::size_t{1});
    CHECK_TRUE(on.steps[0].quad.grade && on.steps[0].quad.texture == "colormap_binoc");
    CHECK_TRUE(near(on.steps[0].quad.points[0][0], 220) && near(on.steps[0].quad.points[3][0], 420));
    CHECK_TRUE(C::compose(view, {one}, 1).steps.empty());  // 0x735E23: no opacity, no map
    one.grade.samples[0].flags = 0;
    CHECK_TRUE(C::compose(view, {one}, 0).steps.empty());
}

// Slots 10 and 11 (0x735E80, 0x733680): who is drawn how in the panel's pictures.
OPENUSM_TEST(ComicPage, a_panel_draws_its_cast_lists_in_their_own_way) {
    using Look = render::CastLook;
    auto one = panel(320, 240, 200, 100);
    one.slots |= 1u << 5 | 3u << 10;
    one.order = {0, 5, 10, 11};
    one.cameras = {7};
    one.camera_count = 1;
    one.camera_first = {0, 1};
    one.views[0].assign(2, {{0, 0, 1, 1}, 0, 1, 0x1fd});
    format::PcanimPanelCast::Sample flat, lined;
    flat.fill = {0.5f, 0, 0};
    flat.outline_width = 2;
    flat.flags = 0xe9;  // on, flat, lists 0 and 1
    lined.outline = {0, 0.5f, 1};
    lined.outline_width = 2;
    lined.flags = 0x87;  // on, ink, second line, list 1
    one.casts[0].samples = {flat, flat};
    one.casts[1].samples = {lined, lined};
    one.casts[1].samples[1].outline_width = -7;
    const auto at = [&](std::size_t frame) {
        const auto out = C::compose(C::page_view(page(), 640, 480), {one}, frame);
        CHECK_EQ(out.steps.size(), std::size_t{1});
        return out.steps[0].view.looks;
    };
    const auto looks = at(0);
    CHECK_EQ(looks[0].flags, std::uint32_t{Look::On | Look::Silhouette});
    CHECK_TRUE(near(looks[0].fill[0], 0.5f));
    CHECK_EQ(looks[1].flags, std::uint32_t{Look::On | Look::Ink | Look::Line});  // the later one is written over
    CHECK_TRUE(near(looks[1].line[2], 1) && near(looks[1].width, 2));
    CHECK_EQ(looks[2].flags, 0u);
    CHECK_EQ(at(1)[1].flags, std::uint32_t{Look::On | Look::Ink});  // 0x4D2909: no line without a width
    one.casts[0].samples[0].flags = 0xe8;
    CHECK_EQ(at(0)[0].flags, 0u);
    CHECK_TRUE(C::look_of(0) == 0 && C::look_of(1) == 0 && C::look_of(5) == 4);
}

OPENUSM_TEST(ComicPage, hidden_components_draw_nothing) {
    auto off = word(100, 440, "Kaboom");
    for (auto& s : off.images[0].samples) s.flags = 0;  // 0x73578E
    CHECK_TRUE(C::compose(C::page_view(page(), 640, 480), {off}, 0).steps.empty());
    auto faded = word(100, 440, "Kaboom");
    for (auto& s : faded.samples) s.opacity = 0;
    CHECK_TRUE(C::compose(C::page_view(page(), 640, 480), {faded}, 0).steps.empty());
}

OPENUSM_TEST(ComicPage, the_clock_does_not_lose_a_frame_at_packet_boundaries) {
    for (const int rate : {30, 60, 120}) {
        double elapsed = 0;
        const float step = 1.0f / static_cast<float>(rate);
        for (int key = 0; key < 18000; ++key) {
            CHECK_TRUE(C::animation_frame(elapsed) == static_cast<float>(key));
            for (int i = 0; i < rate / 30; ++i) elapsed += static_cast<double>(step);
        }
    }
}

OPENUSM_TEST(ComicPage, subframes_move_the_camera_words_and_ink_together) {
    auto start = page(), end = page();
    end.position[0] -= 0.20f;  // a pan of 20 units
    end.background[0] = 1;
    for (auto& v : end.rotation) v = -v;  // same rotation
    const auto middle = C::sample_page({start, end}, 0, 0.5f);
    CHECK_TRUE(near(middle.background[0], 0.5f));
    const auto view = C::page_view(middle, 640, 480);
    CHECK_TRUE(view.valid() && near(view.eye_x, 330));
    auto text = word(200, 240, "onim_01");
    text.samples[1].position[0] = 260;
    text.samples[1].size[0] = 140;
    text.samples[1].rotation[3] = -1;
    text.images[0].samples[1].opacity = 0;
    text.order.push_back(7);
    text.colours[0].samples = {{{0, 0, 0, 1}, 2}, {{1, 0, 0, 1}, 2}};
    const auto out = C::compose(view, {text}, 0, 0.5f);
    CHECK_EQ(out.steps.size(), std::size_t{2});
    const auto& picture = out.steps[0].quad;
    CHECK_TRUE(near(picture.points[0][0], 160) && near(picture.points[3][0], 280));
    CHECK_EQ(picture.argb, 0x80ffffffu);
    CHECK_EQ(out.steps[1].quad.argb, 0xff800000u);
}

OPENUSM_TEST(ComicPage, no_blend_through_a_hidden_key_or_an_image_swap) {
    auto text = word(320, 240, "onim_01");
    const auto view = C::page_view(page(), 640, 480);
    text.samples[0].position[1] -= 512;
    text.samples[0].flags = 5;
    text.samples[0].opacity = 0;
    text.samples[1].flags = 1;
    CHECK_TRUE(C::compose(view, {text}, 0, 0.95f).steps.empty());
    text.samples[0] = text.samples[1];
    text.images[0].names.push_back("onim_02");
    text.images[0].samples[1].index = 1;
    text.images[0].samples[1].opacity = 0.25f;
    const auto out = C::compose(view, {text}, 0, 0.95f);
    CHECK_EQ(out.steps.size(), std::size_t{1});
    CHECK_EQ(out.steps[0].quad.texture, std::string("onim_01"));
    CHECK_EQ(out.steps[0].quad.argb, 0xffffffffu);
    CHECK_EQ(C::compose(view, {text}, 1).steps.front().quad.texture, std::string("onim_02"));
}

OPENUSM_TEST(ComicPage, a_frozen_camera_keeps_its_picture_as_its_window_moves) {
    auto moving = panel(320, 240, 200, 100);
    moving.name = 42;
    moving.order = {0, 1, 5};
    moving.samples[1].position[0] += 40;
    moving.scissor.samples = {{{0, 0, 1, 1}, {-100, -50, 100, 50}, 0},
                              {{0.5f, 0, 1, 1}, {-100, -50, 100, 50}, 0}};
    moving.cameras = {7};
    moving.camera_count = 1;
    moving.views[0].assign(2, {{0, 0, 1, 1}, 0, 1, 0x1ff});
    const auto view = C::page_view(page(), 640, 480);
    const auto out = C::compose(view, {moving}, 0, 0.5f);
    CHECK_EQ(out.steps.size(), std::size_t{1});
    const auto& frozen = out.steps.front().view;
    CHECK_TRUE(frozen.hold != 0 && frozen.hold == C::compose(view, {moving}, 0).steps.front().view.hold);
    CHECK_TRUE(near(frozen.box[0], 240) && near(frozen.clip[0], 290));
}

OPENUSM_TEST(ComicPageCorpus, every_panel_decodes_with_its_words) {
    const char* root_env = std::getenv("OPENUSM_CORPUS");
    if (!root_env || !*root_env) SKIP_AT("set OPENUSM_CORPUS to read the comic panels");
    const std::filesystem::path root = root_env;
    std::vector<std::filesystem::path> files{root.parent_path() / "SCNANIMS_PC.PAK"};
    for (const auto& entry : std::filesystem::directory_iterator(root))
        if (entry.path().extension() == ".PCPACK") files.push_back(entry.path());
    std::set<std::uint32_t> seen;
    std::size_t panels = 0, failed = 0, disordered = 0, graded = 0, other_grades = 0;
    std::array<std::size_t, 2> casts{};
    std::size_t pages = 0, rolled = 0, unseen = 0;
    const auto rig = read_page_rig(root);
    std::set<std::string> maps;
    std::set<std::string> shown;
    for (const auto& path : files) {
        const auto bytes = fs::read_file(path.string());
        if (!bytes) continue;
        const auto dir = format::parse_pcpack_directory(bytes->data(), bytes->size());
        if (!dir) continue;
        for (const auto& row : dir->tl_entries) {
            if (row.tl_type != 10 || !row.payload_size) continue;
            const auto data = format::pcpack_payload_view(bytes->data(), bytes->size(), row);
            if (!data || !seen.insert(row.name_hash).second) continue;
            const auto stream = format::parse_scene_stream(data->data, data->size);
            if (!stream) continue;
            for (const auto& packet : stream->packets)
                for (const auto& clip : packet.clips) {
                    if (clip.kind == format::kSceneClipRigid && clip.rig == retail_hash("page_camera"))
                        if (const auto track = format::decode_pcanim_page({data->data + clip.offset, clip.size},
                                                                          {rig.data(), rig.size()}))
                            for (const auto& sample : *track) {
                                const auto view = C::page_view(sample, 640, 480);
                                ++pages;
                                unseen += !view.valid();
                                rolled += view.valid() && std::fabs(view.sine) > 0.03f;
                            }
                    if (clip.kind != format::kSceneClipPanel) continue;
                    ++panels;
                    const auto one = format::decode_pcanim_panel({data->data + clip.offset, clip.size});
                    if (!one) {
                        ++failed;
                        continue;
                    }
                    std::uint32_t order = 0;
                    for (const auto slot : one->order) order |= 1u << slot;
                    disordered += order != one->slots || one->order.empty() || one->order[0] != 0;
                    if (!one->grade.samples.empty()) {
                        ++graded;
                        other_grades += one->grade.technique != 4;
                        if (one->grade.samples[0].flags & 1u) maps.insert(one->grade.texture);
                    }
                    for (std::size_t i = 0; i < 2; ++i) casts[i] += !one->casts[i].samples.empty();
                    for (const auto& image : one->images)
                        for (const auto& s : image.samples)
                            if ((s.flags & 1u) && s.index < image.names.size()) shown.insert(image.names[s.index]);
                }
        }
    }
    std::printf("    [comic] streams=%zu panels=%zu images=%zu\n", seen.size(), panels, shown.size());
    CHECK_TRUE(panels > 10000);
    CHECK_EQ(failed, std::size_t{0});
    std::printf("    [comic] pages=%zu rolled=%zu unseen=%zu\n", pages, rolled, unseen);
    CHECK_TRUE(pages > 60000);
    CHECK_EQ(unseen, std::size_t{0});
    CHECK_TRUE(rolled > 150);  // the change of Venom into Spidey, mostly
    CHECK_EQ(graded, std::size_t{158});  // slots 9, 10 and 11
    CHECK_EQ(other_grades, std::size_t{0});
    CHECK_TRUE(maps == (std::set<std::string>{"colormap_binoc", "colormap_hue_green", "colormap_video"}));
    CHECK_EQ(casts[0], std::size_t{380});
    CHECK_EQ(casts[1], std::size_t{25});
    CHECK_EQ(disordered, std::size_t{0});  // the base comes first, every component once
    for (const auto* name : {"klak", "Kaboom", "Wham", "blam", "splat", "spak", "boom_text", "spidey_twip_panel",
                             "F_freeze", "S03_S_screee", "S05_Z", "aagghh_text", "fump_text", "ffwp"})
        CHECK_MSG(shown.count(name) == 1, name);
}

// Inspect the animation tracks of every S01 comic, including the short pages
// the campaign smoke test normally skips. No external screenshots required.
OPENUSM_TEST(ComicPageCorpus, s01_timing_across_all_nine_streams) {
    const char* root_env = std::getenv("OPENUSM_CORPUS");
    if (!root_env || !*root_env) SKIP_AT("set OPENUSM_CORPUS to read the S01 pages");
    const std::filesystem::path root = root_env;
    const auto rig = read_page_rig(root);
    CHECK_TRUE(!rig.empty());
    std::map<std::uint32_t, std::size_t> lengths;
    std::map<std::string, std::set<std::size_t>> shown;
    std::size_t changed = 0, samples = 0;
    for (const auto* pack : {"S01_IGC2_PACK.PCPACK", "S01_IGC3_PACK.PCPACK", "S01_DODGE_PACK.PCPACK"}) {
        const auto bytes = fs::read_file((root / pack).string());
        CHECK_MSG(bytes, pack);
        const auto dir = format::parse_pcpack_directory(bytes->data(), bytes->size());
        CHECK_TRUE(dir);
        for (const auto& entry : dir->tl_entries) {
            if (entry.tl_type != 10 || !entry.payload_size) continue;
            const auto data = format::pcpack_payload_view(bytes->data(), bytes->size(), entry);
            CHECK_TRUE(data);
            const auto stream = format::parse_scene_stream(data->data, data->size);
            CHECK_TRUE(stream);
            auto& frame = lengths[entry.name_hash];
            for (const auto& packet : stream->packets) {
                std::vector<format::PcanimPanel> panels;
                std::vector<format::PcanimPageSample> pages;
                for (const auto& clip : packet.clips) {
                    const format::PcmeshBytes part{data->data + clip.offset, clip.size};
                    if (clip.kind == format::kSceneClipRigid && clip.rig == retail_hash("page_camera")) {
                        auto track = format::decode_pcanim_page(part, {rig.data(), rig.size()});
                        CHECK_TRUE(track);
                        pages = std::move(*track);
                    }
                    if (clip.kind != format::kSceneClipPanel) continue;
                    auto panel_track = format::decode_pcanim_panel(part);
                    CHECK_TRUE(panel_track);
                    panels.push_back(std::move(*panel_track));
                }
                CHECK_TRUE(!pages.empty());
                for (std::size_t i = 0; i < pages.size(); ++i, ++frame) {
                    const auto at = [&](float t) {
                        const auto view = C::page_view(C::sample_page(pages, i, t), 1280, 720);
                        CHECK_TRUE(view.valid());
                        return C::compose(view, panels, i, t);
                    };
                    const auto key = at(0), middle = at(0.5f);
                    CHECK_TRUE(!key.steps.empty() && !middle.steps.empty());
                    ++samples;
                    for (const auto& step : key.steps)
                        if (!step.picture && !step.quad.texture.empty()) shown[step.quad.texture].insert(frame);
                    for (std::size_t j = 0; j < key.steps.size() && j < middle.steps.size(); ++j) {
                        const auto& a = key.steps[j];
                        const auto& b = middle.steps[j];
                        if (a.picture != b.picture) continue;
                        if (a.picture ? a.view.box != b.view.box : a.quad.points != b.quad.points) {
                            ++changed;
                            break;
                        }
                    }
                }
            }
        }
    }
    CHECK_EQ(lengths.size(), std::size_t{9});
    CHECK_EQ(lengths[0xC8669CE0u] + lengths[0xC8669CE1u], std::size_t{923});
    CHECK_EQ(lengths[0x88DD1E61u], std::size_t{701});
    CHECK_EQ(shown["S01_spideysense"].size(), std::size_t{6});
    CHECK_EQ(shown["S01_standoff"].size(), std::size_t{300});
    CHECK_EQ(shown["S01_standoff_blur"].size(), std::size_t{103});
    for (const auto* name : {"S01_dodger01", "S01_dodger02", "S01_dodger03", "S01_dodger04"})
        CHECK_MSG(!shown[name].empty(), name);
    // IGC2, second stream. All three words cross the boundary at frame 480.
    const auto word_run = [&](const char* name, std::size_t start) {
        CHECK_EQ(shown[name].size(), 507u - start);
        for (std::size_t i = start; i <= 506; ++i) CHECK_MSG(shown[name].count(i) == 1, name);
    };
    word_run("onim_01", 442);
    word_run("onim_02", 443);
    word_run("onim_03", 445);
    std::printf("    [S01] frames=%zu moving_subframes=%zu\n", samples, changed);
    CHECK_EQ(samples, std::size_t{2144});
    CHECK_TRUE(changed > 100);
}
