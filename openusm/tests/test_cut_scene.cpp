// CUT resource (generic key type 57) and cut_scene_player rules
// (format/cut_scene). The synthetic tests check the reader against a mash
// image built by the same rules; the corpus test is the evidence about the
// format: every key-57 row of every PCPACK must unmash to its exact end.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/cut_scene.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"

using namespace openusm::format;

namespace {

// Minimal mash writer mirroring the reader's rules: objects are 4-aligned,
// gaps are filled with 0xA1 like the retail packer, strings follow their
// owning object with a NUL and are padded to 4.
struct Mash {
    std::vector<std::uint8_t> b;
    void align() {
        while (b.size() % 4) b.push_back(0xA1);
    }
    std::size_t object(std::size_t size) {
        align();
        const auto at = b.size();
        b.resize(at + size, 0);
        return at;
    }
    void put(std::size_t at, std::uint32_t v) { std::memcpy(b.data() + at, &v, 4); }
    void mstring(std::size_t object_at, const std::string& text) {
        put(object_at + 4, static_cast<std::uint32_t>(text.size()));
        put(object_at + 8, 0x15BADBADu);
        if (text.empty()) return;
        b.insert(b.end(), text.begin(), text.end());
        b.push_back(0);
        align();
    }
    void vector(std::size_t object_at, std::size_t count, std::size_t element_size,
                const std::function<void(std::size_t, std::size_t)>& fill) {
        put(object_at + 4, static_cast<std::uint32_t>(count));
        if (!count) return;
        put(object_at + 8, 0x15BADBADu);
        const auto table = object(count * 4);
        for (std::size_t i = 0; i < count; ++i) {
            const auto at = object(element_size);
            put(table + 4 * i, 0xCDCDCDCDu);
            fill(i, at);
        }
    }
    void entity(std::size_t node_count, const std::function<void(std::size_t, std::size_t)>& fill) {
        for (std::size_t i = 0; i < node_count; ++i) {
            const auto node = object(kCutTreeNodeSize);
            put(node, 0x1C001ACEu);
            const auto at = object(kCutEntityEntrySize);
            fill(i, at);
        }
    }
};

void write_entry(Mash& m, std::size_t at, const std::string& name, std::uint32_t cls, bool keep,
                 const std::string& model, std::vector<CutDialogueCue> cues) {
    m.put(at, openusm::retail_hash(name));
    m.put(at + 4, cls);
    m.mstring(at + 8, name);
    m.b[at + 0x24] = keep ? 1 : 0;
    m.put(at + 0x20, 0xEB61A603u);
    m.mstring(at + 0x44, model);
    m.mstring(at + 0x54, "");
    m.mstring(at + 0x64, "");
    m.vector(at + 0x74, cues.size(), 8, [&](std::size_t i, std::size_t el) {
        m.put(el, cues[i].sound_hash);
        m.put(el + 4, cues[i].frame);
    });
}

// A cast of two (a spawnable MARY_JANE and LIST_0), two segments: the first
// plays one resident scene anim, needs two regions, has four entity groups,
// one camera setup, one tracking panel and a per-segment hero entry with
// dialogue; the second plays the next stream.
std::vector<std::uint8_t> synthetic(bool streamed = false) {
    Mash m;
    const auto cut = m.object(kCutSceneObjectSize);
    m.b[cut + 0x24] = 1;  // skippable
    m.b[cut + 0x27] = 1;  // hide hud
    m.b[cut + 0x31] = streamed ? 1 : 0;
    m.put(cut + 0x2C, 0x3F800000u);
    m.put(cut + 0x34, openusm::retail_hash("CAMERA01"));
    m.put(cut + 0x4C, 1);
    m.put(cut + 4, 2);
    m.put(cut + 8, 0x15BADBADu);
    m.entity(2, [&](std::size_t i, std::size_t at) {
        if (i == 0) write_entry(m, at, "MARY_JANE", openusm::retail_hash("MARY_JANE_LITE"), true, "", {});
        else write_entry(m, at, "LIST_0", 0, false, "", {});
    });
    m.vector(cut + 0x10, 2, kCutSegmentObjectSize, [&](std::size_t i, std::size_t seg) {
        m.b[seg] = 1;
        m.b[seg + 4] = 1;
        m.b[seg + 5] = static_cast<std::uint8_t>(i);
        m.put(seg + 8, i == 0 ? 2u : 0xFFFFFFFFu);
        m.put(seg + 0xAC, 0xFFFFFFFFu);
        m.put(seg + 0x94, i == 0 ? openusm::retail_hash("S02_Wk_IGC1") : 0u);
        // +0x10 table: the scene-anim hash
        m.put(seg + 0x14, 1);
        m.put(seg + 0x18, 0x15BADBADu);
        const auto table = m.object(4);
        m.put(table, openusm::retail_hash(i == 0 ? "S02_WK_IGC1_01" : "S02_WK_IGC1_02"));
        m.vector(seg + 0x20, streamed ? 1 : 0, 8, [&](std::size_t, std::size_t el) {
            m.put(el, openusm::retail_hash(i == 0 ? "S08_CLTR_IGC1_01" : "S08_CLTR_IGC1_02"));
            m.put(el + 4, kSceneAnimKeyType);
        });
        const std::vector<std::string> regions = i == 0 ? std::vector<std::string>{"FL", "FL_INT_A"}
                                                         : std::vector<std::string>{};
        m.vector(seg + 0x34, regions.size(), 0x10, [&](std::size_t r, std::size_t el) { m.mstring(el, regions[r]); });
        m.vector(seg + 0x48, 4, 0x14, [&](std::size_t g, std::size_t list) {
            const std::vector<std::string> names = g == 0 && i == 0 ? std::vector<std::string>{"NURSE", "GMAN"}
                                                                    : std::vector<std::string>{};
            m.vector(list, names.size(), 0x10, [&](std::size_t n, std::size_t el) { m.mstring(el, names[n]); });
        });
        m.vector(seg + 0x5C, i == 0 ? 1 : 0, 0x38, [&](std::size_t, std::size_t el) {
            m.mstring(el, "camera02");
            m.mstring(el + 0x10, "ELECTRO_SUITED");
            m.put(el + 0x34, 0x3F800000u);
        });
        m.vector(seg + 0x70, i == 0 ? 1 : 0, 0x7C, [&](std::size_t, std::size_t el) {
            m.mstring(el, "HERO");
            m.put(el + 0x10, openusm::retail_hash("BIP01 PELVIS"));
            m.put(el + 0x18, openusm::retail_hash("feed_panel"));
        });
        m.put(seg + 0x84 + 4, i == 0 ? 1 : 0);
        m.put(seg + 0x84 + 8, 0x15BADBADu);
        if (i == 0)
            m.entity(1, [&](std::size_t, std::size_t at) {
                write_entry(m, at, "hero", 0, false, "characters\\peter_parker\\peter_parker",
                            {{openusm::retail_hash("S02_01CN01_PET_INeedIt"), 151}});
            });
        m.mstring(seg + 0x98, "");
    });
    m.mstring(cut + 0x3C, "hero");
    return m.b;
}

std::unordered_map<std::uint32_t, std::string> load_dictionary(const std::filesystem::path& path) {
    std::unordered_map<std::uint32_t, std::string> names;
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line)) {
        const auto tab = line.find('\t');
        if (tab == std::string::npos || line.compare(0, 2, "0x") != 0) continue;
        names.emplace(static_cast<std::uint32_t>(std::strtoul(line.c_str(), nullptr, 16)), line.substr(tab + 1));
    }
    return names;
}

}  // namespace

OPENUSM_TEST(CutScene, parses_synthetic_mash_to_its_end) {
    const auto b = synthetic();
    const auto cut = parse_cut_scene(b.data(), b.size());
    CHECK_OK(cut, "synthetic cut");
    CHECK_EQ(cut->end, b.size());
    CHECK_TRUE(cut->skippable && cut->hide_hud && !cut->streamed && !cut->disable_physics);
    CHECK_TRUE(cut->speed == 1.0f);
    CHECK_EQ(cut->end_camera.hash, openusm::retail_hash("CAMERA01"));
    CHECK_EQ(cut->anchor, std::string("hero"));
    CHECK_EQ(cut->cast.size(), std::size_t(2));
    CHECK_EQ(cut->cast[0].name, std::string("MARY_JANE"));
    CHECK_TRUE(cut->cast[0].keep_after_cut);
    CHECK_EQ(cut->cast[0].class_hash, openusm::retail_hash("MARY_JANE_LITE"));
    CHECK_EQ(cut->cast[1].name, std::string("LIST_0"));
    CHECK_EQ(cut->segments.size(), std::size_t(2));
    const auto& s0 = cut->segments[0];
    CHECK_EQ(s0.scene_anims.size(), std::size_t(1));
    CHECK_EQ(s0.scene_anims[0], openusm::retail_hash("S02_WK_IGC1_01"));
    CHECK_EQ(s0.regions.size(), std::size_t(2));
    CHECK_EQ(s0.regions[1], std::string("FL_INT_A"));
    CHECK_EQ(s0.entity_groups.size(), std::size_t(4));
    CHECK_EQ(s0.entity_groups[0].size(), std::size_t(2));
    CHECK_EQ(s0.cameras.size(), std::size_t(1));
    CHECK_EQ(s0.cameras[0].target, std::string("ELECTRO_SUITED"));
    CHECK_EQ(s0.panels.size(), std::size_t(1));
    CHECK_EQ(s0.panels[0].panel_hash, openusm::retail_hash("feed_panel"));
    CHECK_EQ(s0.entities.size(), std::size_t(1));
    CHECK_EQ(s0.entities[0].model_path, std::string("characters\\peter_parker\\peter_parker"));
    CHECK_EQ(s0.entities[0].dialogue.size(), std::size_t(1));
    CHECK_EQ(s0.entities[0].dialogue[0].frame, 151u);
    CHECK_EQ(s0.sound_hash, openusm::retail_hash("S02_Wk_IGC1"));
    CHECK_EQ(s0.lighting_preset, 2);
    CHECK_TRUE(s0.flag_0 && s0.keep_pedestrians && !s0.keep_traffic);
    CHECK_EQ(cut->segments[1].lighting_preset, -1);
    CHECK_TRUE(cut->segments[1].keep_traffic);
}

OPENUSM_TEST(CutScene, rejects_truncated_and_trailing_bytes) {
    auto b = synthetic();
    CHECK_FALSE(parse_cut_scene(b.data(), b.size() - 4).has_value());
    CHECK_FALSE(parse_cut_scene(b.data(), 0x40).has_value());
    auto longer = b;
    longer.insert(longer.end(), 4, 0);
    const auto r = parse_cut_scene(longer.data(), longer.size());
    CHECK_FALSE(r.has_value());
    auto bad = b;
    if (bad.size() < 0x18) return;
    const std::uint32_t huge = 0x7FFFFFFFu;
    std::memcpy(bad.data() + 0x14, &huge, 4);  // segment count
    CHECK_FALSE(parse_cut_scene(bad.data(), bad.size()).has_value());
}

OPENUSM_TEST(CutScene, scene_anim_source_follows_streamed_flag) {
    const auto resident = synthetic(false);
    const auto streamed = synthetic(true);
    const auto a = parse_cut_scene(resident.data(), resident.size());
    const auto b = parse_cut_scene(streamed.data(), streamed.size());
    CHECK_OK(a, "resident");
    CHECK_OK(b, "streamed");
    CHECK_TRUE(scene_anim_source(*a) == SceneAnimSource::ResidentInPack);
    CHECK_TRUE(scene_anim_source(*b) == SceneAnimSource::StreamedPak);
    CHECK_EQ(segment_scene_anim_hashes(*a, a->segments[1])[0], openusm::retail_hash("S02_WK_IGC1_02"));
    CHECK_EQ(segment_scene_anim_hashes(*b, b->segments[1])[0], openusm::retail_hash("S08_CLTR_IGC1_02"));
    CHECK_EQ(b->segments[0].streamed_scene_anims[0].type, kSceneAnimKeyType);
}

OPENUSM_TEST(CutScene, playback_sequencing_rules) {
    const auto b = synthetic();
    auto cut = parse_cut_scene(b.data(), b.size());
    CHECK_OK(cut, "cut");
    CHECK_TRUE(cut_scene_can_play(*cut));
    CHECK_EQ(cut_scene_play_count(*cut), 1);
    auto empty = *cut;
    empty.segments.clear();
    CHECK_FALSE(cut_scene_can_play(empty));
    auto never = *cut;
    never.play_count = 0;
    CHECK_FALSE(cut_scene_can_play(never));
    // segment 0 of 2 done -> segment 1; segment 1 done -> stop.
    auto a = cut_scene_after_segment(0, 2, 1, false);
    CHECK_TRUE(!a.stop && a.next_segment == 1 && a.plays_left == 1);
    a = cut_scene_after_segment(1, 2, 1, false);
    CHECK_TRUE(a.stop);
    // a skip ends the list even mid-way; a second play restarts at 0.
    a = cut_scene_after_segment(0, 2, 1, true);
    CHECK_TRUE(a.stop);
    a = cut_scene_after_segment(1, 2, 2, false);
    CHECK_TRUE(!a.stop && a.next_segment == 0 && a.plays_left == 1);
    CHECK_TRUE(cut_segment_finished(true, 0, false));
    CHECK_FALSE(cut_segment_finished(true, 1, false));
    CHECK_FALSE(cut_segment_finished(false, 0, false));
    CHECK_TRUE(cut_segment_finished(false, 3, true));
    CHECK_TRUE(cut_scene_frame_dt(*cut, 0.5f) == kCutSceneMaxFrameDt);
    CHECK_TRUE(cut_scene_frame_dt(*cut, 1.0f / 30.0f) == 1.0f / 30.0f);
    CHECK_TRUE(cut_scene_accepts_skip(*cut));
}

OPENUSM_TEST(CutScene, instance_binding_rules) {
    CHECK_TRUE(classify_cut_instance("slidermary_jane") == CutBindingKind::Slider);
    CHECK_TRUE(classify_cut_instance("panel01") == CutBindingKind::Panel);
    CHECK_TRUE(classify_cut_instance("panel_game") == CutBindingKind::PanelGame);
    CHECK_TRUE(classify_cut_instance("pagecam01") == CutBindingKind::PageCamera);
    CHECK_TRUE(classify_cut_instance("mary_jane") == CutBindingKind::Entity);
    CHECK_TRUE(classify_cut_instance("page_camera") == CutBindingKind::Entity);
    CHECK_FALSE(cut_list_index("hero").has_value());
    CHECK_EQ(cut_list_index("LIST_12").value_or(99), std::size_t(12));

    const auto b = synthetic();
    const auto cut = parse_cut_scene(b.data(), b.size());
    CHECK_OK(cut, "cut");
    // The hash is case-insensitive: the stream's lower-case clip name finds
    // the cast entry, which carries a spawn class.
    auto mj = bind_cut_actor(*cut, 0, "mary_jane");
    CHECK_TRUE(mj.source == CutActorSource::WorldOrSpawn);
    CHECK_EQ(mj.resolved_name, std::string("MARY_JANE"));
    CHECK_EQ(mj.spawn_class, openusm::retail_hash("MARY_JANE_LITE"));
    auto list = bind_cut_actor(*cut, 0, "LIST_0");
    CHECK_TRUE(list.source == CutActorSource::ScriptList && list.list_index == std::size_t(0));
    // Segment tree first: "hero" is in segment 0 only and has no class.
    auto hero = bind_cut_actor(*cut, 0, "hero");
    CHECK_TRUE(hero.source == CutActorSource::WorldOnly && hero.entry != nullptr);
    CHECK_TRUE(bind_cut_actor(*cut, 1, "hero").entry == nullptr);
    // Lookup is by hash: a clip hash equal to an entry key binds to that entry.
    auto by_hash = bind_cut_actor(*cut, 0, cut->cast[1].name_hash, "black_web");
    CHECK_TRUE(by_hash.source == CutActorSource::ScriptList && by_hash.resolved_name == "LIST_0");
    CHECK_TRUE(cut_actor_end(&cut->cast[0], true) == CutActorEnd::KeepDetached);
    CHECK_TRUE(cut_actor_end(&cut->cast[1], true) == CutActorEnd::DespawnSpawned);
    CHECK_TRUE(cut_actor_end(nullptr, false) == CutActorEnd::KeepDetached);
}

// Every key-57 row of every PCPACK must unmash to its exact end. Prints, per
// CUT, the scene-anim streams of each segment (and whether each resolves to a
// TL10 row of its own pack or of SCNANIMS_PC.PAK) and the cast with its
// binding.
OPENUSM_TEST(CutSceneCorpus, every_cut_row_parses_to_its_end) {
    const char* root_env = std::getenv("OPENUSM_CORPUS");
    if (!root_env || !*root_env) SKIP_AT("set OPENUSM_CORPUS to parse the PC CUT rows");
    const std::filesystem::path root = root_env;
    const auto names = load_dictionary(root / "string_hash_dictionary.txt");
    const auto name = [&](std::uint32_t h) {
        const auto it = names.find(h);
        if (it != names.end()) return it->second;
        char buf[16];
        std::snprintf(buf, sizeof buf, "%08X", h);
        return std::string(buf);
    };
    std::set<std::uint32_t> scn_streams;
    const auto scnanims = root.parent_path() / "SCNANIMS_PC.PAK";
    if (const auto bytes = openusm::fs::read_file(scnanims.string()))
        if (const auto dir = parse_pcpack_directory(bytes->data(), bytes->size()))
            for (const auto& row : dir->tl_entries)
                if (row.tl_type == kSceneAnimTlType) scn_streams.insert(row.name_hash);
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(root))
        if (entry.path().extension() == ".PCPACK") files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    std::size_t rows = 0, parsed = 0, segments = 0, streams = 0, resolved = 0, cast = 0, streamed_cuts = 0;
    std::size_t spawnable = 0, list_entries = 0, kept = 0;
    std::map<std::string, std::size_t> per_prefix;
    for (const auto& path : files) {
        const auto bytes = openusm::fs::read_file(path.string());
        if (!bytes) continue;
        const auto dir = parse_pcpack_directory(bytes->data(), bytes->size());
        if (!dir) continue;
        std::set<std::uint32_t> local_streams;
        for (const auto& row : dir->tl_entries)
            if (row.tl_type == kSceneAnimTlType) local_streams.insert(row.name_hash);
        const auto pack = path.stem().string();
        for (const auto& row : dir->generic_entries) {
            if (row.key_type != kCutSceneKeyType || !row.payload_size) continue;
            ++rows;
            const auto view = pcpack_payload_view(bytes->data(), bytes->size(), row);
            if (!view) continue;
            const auto cut = parse_cut_scene(view->data, view->size);
            if (!cut) {
                std::printf("    [cut] %s %08X: %s\n", pack.c_str(), row.name_hash, openusm::to_string(cut.error()));
                continue;
            }
            if (cut->end != view->size) continue;
            ++parsed;
            ++per_prefix[pack.substr(0, pack.find('_'))];
            if (cut->streamed) ++streamed_cuts;
            std::printf("    [cut] %s %s segs=%zu %s anchor=%s end_cam=%s skip=%d hud=%d phys=%d\n", pack.c_str(),
                        name(row.name_hash).c_str(), cut->segments.size(),
                        cut->streamed ? "SCNANIMS" : "resident", cut->anchor.empty() ? "-" : cut->anchor.c_str(),
                        cut->end_camera.hash ? name(cut->end_camera.hash).c_str() : "-", cut->skippable,
                        cut->hide_hud, cut->disable_physics);
            for (std::size_t i = 0; i < cut->segments.size(); ++i) {
                const auto& seg = cut->segments[i];
                ++segments;
                std::string line;
                for (const auto h : segment_scene_anim_hashes(*cut, seg)) {
                    ++streams;
                    const bool ok = cut->streamed ? scn_streams.count(h) != 0 : local_streams.count(h) != 0;
                    resolved += ok;
                    line += " " + name(h) + (ok ? "" : "(MISSING)");
                }
                std::printf("      seg%zu streams:%s audio=%s regions=%zu cams=%zu panels=%zu\n", i, line.c_str(),
                            seg.sound_hash ? name(seg.sound_hash).c_str() : "-", seg.regions.size(),
                            seg.cameras.size(), seg.panels.size());
                for (const auto& e : seg.entities)
                    std::printf("        seg-actor %s model=%s lines=%zu\n", e.name.c_str(),
                                e.model_path.empty() ? "-" : e.model_path.c_str(), e.dialogue.size());
            }
            for (const auto& e : cut->cast) {
                ++cast;
                const auto b = bind_cut_actor(*cut, 0, e.name_hash, e.name);
                const char* kind = b.source == CutActorSource::ScriptList     ? "script-list"
                                   : b.source == CutActorSource::WorldOrSpawn ? "world-or-spawn"
                                                                              : "world";
                spawnable += b.source == CutActorSource::WorldOrSpawn;
                list_entries += b.source == CutActorSource::ScriptList;
                kept += e.keep_after_cut;
                std::printf("      actor %s -> %s%s%s%s\n", e.name.c_str(), kind,
                            b.spawn_class ? " class=" : "", b.spawn_class ? name(b.spawn_class).c_str() : "",
                            e.keep_after_cut ? " keep" : "");
            }
        }
    }
    std::printf("    [cut] rows=%zu parsed=%zu streamed=%zu segments=%zu streams=%zu resolved=%zu cast=%zu "
                "spawnable=%zu list=%zu kept=%zu scnanims_rows=%zu\n",
                rows, parsed, streamed_cuts, segments, streams, resolved, cast, spawnable, list_entries, kept,
                scn_streams.size());
    for (const auto& [prefix, n] : per_prefix) std::printf("    [cut] %s: %zu cuts\n", prefix.c_str(), n);
    // Positive control: the directory walk found CUT rows; every one parses
    // to its exact end and every referenced stream exists.
    CHECK_TRUE(rows > 0);
    CHECK_EQ(parsed, rows);
    CHECK_TRUE(streams > 0);
    CHECK_EQ(resolved, streams);
}
