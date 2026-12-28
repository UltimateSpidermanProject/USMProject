// Vertex morphs (format/pcmorph): PCMORPH sets, the cut scene morph slider
// clip and VISEME lip sync. The synthetic tests check the readers against
// images built by the same rules; the corpus test is the evidence: every
// PCMORPH, every slider clip of every scene stream and every VISEME must
// decode, and every morph set whose mesh shares its pack must bind to it
// (kind-2 frame 0 equal to the PCMESH bind positions).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/cut_scene.h"
#include "format/pcmesh.h"
#include "format/pcmesh_decode.h"
#include "format/pcmorph.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "format/scene_stream.h"
#include "test_harness.h"

using namespace openusm::format;

namespace {

struct Image {
    std::vector<std::uint8_t> b;
    std::size_t put(std::uint32_t value) {
        const auto at = b.size();
        b.resize(at+4);
        std::memcpy(b.data()+at,&value,4);
        return at;
    }
    std::size_t putf(float value) {
        std::uint32_t raw = 0;
        std::memcpy(&raw,&value,4);
        return put(raw);
    }
    void set(std::size_t at, std::uint32_t value) { std::memcpy(b.data()+at,&value,4); }
};

// One set "head000": frame 0 absolute (3 vertices), frame 1 deltas on
// vertices 0 and 2 (runs: apply 1 skip 1, apply 1 skip 0).
std::vector<std::uint8_t> synthetic_morph() {
    Image m;
    m.put(kPcmorphMagic);
    m.put(kPcmorphVersion);
    m.put(1);
    const auto dir = m.put(0);
    m.set(dir,static_cast<std::uint32_t>(m.b.size()));
    const auto entry = m.put(3u << 24);
    const auto entry_record = m.put(0);
    const auto entry_name = m.put(0);
    m.set(entry_record,static_cast<std::uint32_t>(m.b.size()));
    m.put(0);
    m.put(2);
    const auto table_slot = m.put(0);
    m.set(table_slot,static_cast<std::uint32_t>(m.b.size()));
    std::size_t sections[2];
    for (std::uint32_t f = 0; f < 2; ++f) {
        m.put(f == 0 ? 2 : 1);
        m.put(1);
        sections[f] = m.put(0);
    }
    std::size_t data[2];
    for (std::size_t f = 0; f < 2; ++f) {
        const auto record = m.b.size();
        m.set(sections[f],static_cast<std::uint32_t>(record));
        m.put(3);
        m.put(1);
        data[f] = m.put(0);
        while (m.b.size() < record+136) m.put(0);
    }
    m.set(data[0],static_cast<std::uint32_t>(m.b.size()));
    m.put(3);
    for (int v = 0; v < 9; ++v) m.putf(static_cast<float>(v));
    m.set(data[1],static_cast<std::uint32_t>(m.b.size()));
    m.put(1u | (1u << 16));
    m.putf(1); m.putf(2); m.putf(3);
    m.put(1u);
    m.putf(-1); m.putf(-2); m.putf(-3);
    m.set(entry_name,static_cast<std::uint32_t>(m.b.size()));
    m.put(openusm::retail_hash("head000"));
    for (const char c : std::string("head000")) m.b.push_back(static_cast<std::uint8_t>(c));
    m.b.push_back(0);
    (void)entry;
    return m.b;
}

DecodedPcMesh synthetic_mesh() {
    DecodedPcMesh mesh;
    for (int v = 0; v < 3; ++v) {
        DecodedPcMeshVertex vertex;
        vertex.position = {static_cast<float>(3*v),static_cast<float>(3*v+1),static_cast<float>(3*v+2)};
        mesh.vertices.push_back(vertex);
    }
    DecodedPcMeshSection section;
    section.vertex_count = 3;
    mesh.sections.push_back(section);
    return mesh;
}

// frames 3, two frames per block: blocks of 2 and 1 poses.
std::vector<std::uint8_t> synthetic_slider() {
    std::vector<std::uint8_t> b(0x94+36);
    const auto put = [&](std::size_t at, std::uint32_t v) { std::memcpy(b.data()+at,&v,4); };
    put(0x44,3);
    put(0x48,0x2aa);
    put(0x54,8);
    put(0x58,4);
    put(0x64,2);
    put(0x68,2);
    put(0x80,1);
    put(0x8C,0);
    put(0x90,24);
    const std::uint8_t poses[3][12] = {
        {0xff,0,0,0,0,0,0,0,0,0,0,0},
        {5,7,0xff,0,0,0,255,51,0,0,0,0},
        {39,0xff,0,0,0,0,102,0,0,0,0,0}};
    std::memcpy(b.data()+0x94,poses,sizeof poses);
    return b;
}

}  // namespace

OPENUSM_TEST(Pcmorph, parses_binds_and_blends_a_synthetic_set) {
    const auto bytes = synthetic_morph();
    const auto morph = parse_pcmorph(bytes.data(),bytes.size());
    CHECK_OK(morph, "synthetic PCMORPH");
    CHECK_EQ(morph->sets.size(), std::size_t(1));
    const auto* set = find_pcmorph_set(*morph,openusm::retail_hash("head000"));
    CHECK_TRUE(set != nullptr);
    CHECK_EQ(set->name, std::string("head000"));
    CHECK_EQ(set->frames.size(), std::size_t(2));
    CHECK_EQ(set->frames[0].sections[0].absolute.size(), std::size_t(3));
    CHECK_EQ(set->frames[1].sections[0].deltas.size(), std::size_t(2));
    CHECK_EQ(set->frames[1].sections[0].deltas[1].first, 2u);
    const auto mesh = synthetic_mesh();
    const auto binding = bind_pcmorph(*set,mesh);
    CHECK_OK(binding, "bind");
    CHECK_EQ(binding->morphed_vertices, std::size_t(2));
    std::vector<std::array<float,3>> offsets(3);
    blend_pcmorph(*set,*binding,{{1,0.5f},{0,1.0f},{9,1.0f}},offsets);
    CHECK_TRUE((offsets[0] == std::array<float,3>{0.5f,1.0f,1.5f}));
    CHECK_TRUE((offsets[1] == std::array<float,3>{}));
    CHECK_TRUE((offsets[2] == std::array<float,3>{-0.5f,-1.0f,-1.5f}));
}

OPENUSM_TEST(Pcmorph, rejects_a_base_that_disagrees_with_the_mesh_and_bad_runs) {
    const auto bytes = synthetic_morph();
    const auto morph = parse_pcmorph(bytes.data(),bytes.size());
    CHECK_OK(morph, "synthetic PCMORPH");
    auto mesh = synthetic_mesh();
    mesh.vertices[1].position[0] += 1;
    CHECK_FALSE(bind_pcmorph(morph->sets[0],mesh).has_value());
    mesh = synthetic_mesh();
    mesh.sections[0].vertex_count = 2;
    CHECK_FALSE(bind_pcmorph(morph->sets[0],mesh).has_value());
    // A run that applies past the section end.
    auto broken = bytes;
    for (std::size_t at = 0; at+4 <= broken.size(); at += 4) {
        std::uint32_t word = 0;
        std::memcpy(&word,broken.data()+at,4);
        if (word == (1u | (1u << 16))) {
            word = 4u | (1u << 16);
            std::memcpy(broken.data()+at,&word,4);
            break;
        }
    }
    CHECK_FALSE(parse_pcmorph(broken.data(),broken.size()).has_value());
    CHECK_FALSE(parse_pcmorph(bytes.data(),bytes.size()-8).has_value());
}

OPENUSM_TEST(Pcmorph, decodes_slider_poses_and_their_weights) {
    const auto clip = synthetic_slider();
    const auto poses = decode_morph_slider(clip.data(),clip.size());
    CHECK_OK(poses, "slider");
    CHECK_EQ(poses->size(), std::size_t(3));
    CHECK_TRUE(morph_slider_weights((*poses)[0],40).empty());
    const auto two = morph_slider_weights((*poses)[1],40);
    CHECK_EQ(two.size(), std::size_t(2));
    CHECK_EQ(two[0].frame, 5u);
    CHECK_TRUE(two[0].weight == 1.0f);
    CHECK_TRUE(std::abs(two[1].weight-0.2f) < 1e-6f);
    // An index past the set aborts the whole pose (0x7385D0).
    CHECK_TRUE(morph_slider_weights((*poses)[2],39).empty());
    CHECK_EQ(morph_slider_weights((*poses)[2],40).size(), std::size_t(1));
    auto bad = clip;
    const std::uint32_t wrong = 20;
    std::memcpy(bad.data()+0x90,&wrong,4);  // first block no longer 2 poses
    CHECK_FALSE(decode_morph_slider(bad.data(),bad.size()).has_value());
}

OPENUSM_TEST(Pcmorph, slider_instance_names_its_entity_by_hash) {
    using openusm::retail_hash;
    CHECK_TRUE(morph_slider_targets(retail_hash("slidermary_jane"),retail_hash("mary_jane")));
    CHECK_TRUE(morph_slider_targets(retail_hash("sliderhero"),retail_hash("hero")));
    CHECK_FALSE(morph_slider_targets(retail_hash("sliderhero"),retail_hash("mary_jane")));
    CHECK_FALSE(morph_slider_targets(retail_hash("mary_jane"),retail_hash("mary_jane")));
}

OPENUSM_TEST(Pcmorph, samples_viseme_rows_without_interpolation) {
    Image v;
    v.put(2); v.put(11); v.put(3); v.put(30); v.putf(0.3f); v.put(0);
    const float rows[6] = {0, 0.5f, 1, 0, 0, 0};
    for (const auto w : rows) v.putf(w);
    const auto viseme = parse_viseme(v.b.data(),v.b.size());
    CHECK_OK(viseme, "viseme");
    CHECK_EQ(viseme->frames, 3u);
    bool done = true;
    auto w = viseme_weights(*viseme,0.0f,&done);
    CHECK_FALSE(done);
    CHECK_EQ(w.size(), std::size_t(1));
    CHECK_EQ(w[0].frame, 2u);  // weight i -> morph frame i+1
    w = viseme_weights(*viseme,0.0666f);  // frame 1 (truncated)
    CHECK_EQ(w.size(), std::size_t(1));
    CHECK_EQ(w[0].frame, 1u);
    CHECK_TRUE(viseme_weights(*viseme,0.07f).empty());  // frame 2: all zero
    CHECK_TRUE(viseme_weights(*viseme,0.1f,&done).empty());
    CHECK_TRUE(done);
    CHECK_FALSE(parse_viseme(v.b.data(),v.b.size()-4).has_value());
}

OPENUSM_TEST(PcmorphCorpus, every_morph_slider_and_viseme_decodes) {
    const char* root_env = std::getenv("OPENUSM_CORPUS");
    if (!root_env || !*root_env) SKIP_AT("set OPENUSM_CORPUS to decode the PC morph resources");
    const std::filesystem::path root = root_env;
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(root))
        if (entry.path().extension() == ".PCPACK") files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    files.push_back(root.parent_path() / "SCNANIMS_PC.PAK");
    const auto morph_rig = openusm::retail_hash("morph");
    std::size_t morphs = 0, sets = 0, frames = 0, bound = 0, bind_failed = 0, visemes = 0;
    std::size_t sliders = 0, poses = 0, pose_weights = 0, errors = 0, packet_length = 0;
    std::uint32_t max_index = 0;
    bool mary_jane = false;
    for (const auto& path : files) {
        const auto bytes = openusm::fs::read_file(path.string());
        if (!bytes) continue;
        const auto dir = parse_pcpack_directory(bytes->data(), bytes->size());
        if (!dir) continue;
        const auto pack = path.stem().string();
        for (const auto& row : dir->generic_entries) {
            if (!row.payload_size) continue;
            const auto view = pcpack_payload_view(bytes->data(),bytes->size(),row);
            if (!view) continue;
            if (row.key_type == kVisemeKeyType) {
                const auto viseme = parse_viseme(view->data,view->size);
                if (!viseme) { ++errors; std::printf("    [morph] %s viseme %08X: %s\n",pack.c_str(),row.name_hash,
                                                     openusm::to_string(viseme.error())); continue; }
                ++visemes;
            }
            if (row.key_type != kPcmorphKeyType) continue;
            const auto morph = parse_pcmorph(view->data,view->size);
            if (!morph) {
                ++errors;
                std::printf("    [morph] %s %08X: %s\n",pack.c_str(),row.name_hash,openusm::to_string(morph.error()));
                continue;
            }
            ++morphs;
            sets += morph->sets.size();
            for (const auto& set : morph->sets) frames += set.frames.size();
            // Bind each set to the same-named mesh of the TL2 row of the
            // PCMORPH's own name, when this pack holds it.
            for (const auto& tl : dir->tl_entries) {
                if (tl.tl_type != 2 || tl.name_hash != row.name_hash || !tl.payload_size) continue;
                const auto mesh_view = pcpack_payload_view(bytes->data(),bytes->size(),tl);
                if (!mesh_view) continue;
                const auto mesh = parse_pcmesh(mesh_view->data,mesh_view->size);
                if (!mesh) continue;
                for (std::size_t i = 0; i < mesh->meshes.size(); ++i) {
                    const auto geometry = decode_pcmesh_mesh(mesh_view->data,mesh_view->size,*mesh,i);
                    if (!geometry) continue;
                    const auto* set = find_pcmorph_set(*morph,geometry->name.hash);
                    if (!set) continue;
                    const auto binding = bind_pcmorph(*set,*geometry);
                    if (!binding) {
                        ++bind_failed;
                        std::printf("    [morph] %s %s: bind %s\n",pack.c_str(),set->name.c_str(),
                                    openusm::to_string(binding.error()));
                        continue;
                    }
                    ++bound;
                    if (pack == "S02_IGC1_PACK" && set->name == "mary_jane000") {
                        mary_jane = set->frames.size() == 40 && binding->vertex_count == geometry->vertices.size() &&
                                    binding->morphed_vertices > 0 && binding->morphed_vertices <= 0x26E + 0x17B;
                        std::printf("    [morph] mary_jane000 frames=%zu morphed_vertices=%zu of %zu\n",
                                    set->frames.size(),binding->morphed_vertices,binding->vertex_count);
                    }
                }
                break;
            }
        }
        for (const auto& row : dir->tl_entries) {
            if (row.tl_type != kSceneAnimTlType || !row.payload_size) continue;
            const auto view = pcpack_payload_view(bytes->data(),bytes->size(),row);
            if (!view) continue;
            const auto stream = parse_scene_stream(view->data,view->size);
            if (!stream) continue;
            for (const auto& packet : stream->packets)
                for (const auto& clip : packet.clips) {
                    if (clip.rig != morph_rig) continue;
                    ++sliders;
                    const auto decoded = decode_morph_slider(view->data+clip.offset,clip.size);
                    if (!decoded || decoded->empty()) {
                        ++errors;
                        std::printf("    [morph] %s slider %08X: %s\n",pack.c_str(),clip.instance,
                                    decoded ? "no pose" : openusm::to_string(decoded.error()));
                        continue;
                    }
                    // The slider spans its packet like the character clips.
                    if (decoded->size() == packet.character_frames()) ++packet_length;
                    for (const auto& pose : *decoded) {
                        ++poses;
                        for (std::size_t i = 0; i < 6 && pose[i] != 0xff; ++i) {
                            ++pose_weights;
                            max_index = std::max<std::uint32_t>(max_index,pose[i]);
                        }
                    }
                }
        }
    }
    std::printf("    [morph] pcmorph=%zu sets=%zu frames=%zu bound=%zu bind_failed=%zu visemes=%zu sliders=%zu "
                "poses=%zu weights=%zu max_index=%u packet_length=%zu errors=%zu\n",morphs,sets,frames,bound,bind_failed,
                visemes,sliders,poses,pose_weights,max_index,packet_length,errors);
    CHECK_EQ(errors, std::size_t(0));
    CHECK_EQ(bind_failed, std::size_t(0));
    CHECK_EQ(sets, std::size_t(318));
    CHECK_EQ(visemes, std::size_t(185));
    CHECK_TRUE(sliders > 0 && poses > 0);
    CHECK_TRUE(max_index < 40);
    CHECK_TRUE(bound > 0);
    CHECK_TRUE(mary_jane);
}
