// Generic scene-animation stream walker (format/scene_stream). The synthetic
// tests check the walker; the corpus test is the evidence about the format.

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pcanim.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "format/scene_stream.h"
#include "test_harness.h"

using namespace openusm::format;

namespace {

void put(std::vector<std::uint8_t>& b, std::size_t at, std::uint32_t v) {
    if (b.size() < at+4) b.resize(at+4);
    std::memcpy(b.data()+at,&v,4);
}

// Two rigs, two packets: packet 0 has a camera clip and a character clip,
// packet 1 (the last, unlinked) one character clip.
std::vector<std::uint8_t> synthetic() {
    std::vector<std::uint8_t> b(0x50+2*32,0);
    put(b,0,kPcanimMagic);
    put(b,8,2*32);
    put(b,12,2);
    put(b,0x30,2);
    put(b,0x34,0x90);
    put(b,0x50,openusm::retail_hash("camera"));
    put(b,0x70,0xABCD0001u);
    // packet 0 at 0x90: link 0x10C, two clips from +12
    put(b,0x90,12+0x40+0x60);
    put(b,0x94,2);
    put(b,0x98,12);
    const std::size_t c0 = 0x9C, c1 = c0+0x40;
    put(b,c0+4,0x40); put(b,c0+8,0x11u); put(b,c0+0x28,0); put(b,c0+0x2c,kSceneClipCamera);
    put(b,c1+4,0); put(b,c1+8,0x22u); put(b,c1+0x28,1); put(b,c1+0x2c,kSceneClipCharacter); put(b,c1+0x50,17);
    put(b,c1+0x5c,0);
    const std::size_t p1 = 0x90+12+0x40+0x60;
    put(b,p1,0); put(b,p1+4,1); put(b,p1+8,12);
    const std::size_t c2 = p1+12;
    put(b,c2+4,0); put(b,c2+8,0x22u); put(b,c2+0x28,1); put(b,c2+0x2c,kSceneClipCharacter); put(b,c2+0x50,9);
    put(b,c2+0x5c,0);
    return b;
}

}  // namespace

OPENUSM_TEST(SceneStream, walks_rigs_packets_and_clips) {
    const auto b = synthetic();
    const auto s = parse_scene_stream(b.data(),b.size());
    CHECK_OK(s,"synthetic stream");
    CHECK_EQ(s->rigs.size(),std::size_t(2));
    CHECK_EQ(s->packets.size(),std::size_t(2));
    CHECK_EQ(s->packets[0].clips.size(),std::size_t(2));
    CHECK_TRUE(s->packets[0].clips[0].kind == kSceneClipCamera && s->packets[0].clips[0].size == 0x40);
    CHECK_TRUE(s->packets[0].clips[1].rig == 0xABCD0001u && s->packets[0].clips[1].frames == 17);
    CHECK_EQ(s->packets[0].character_frames(),17u);
    CHECK_EQ(s->packets[1].character_frames(),9u);
    CHECK_EQ(s->packets[1].clips[0].offset+s->packets[1].clips[0].size,b.size());
}

OPENUSM_TEST(SceneStream, rejects_bad_headers_and_links) {
    auto b = synthetic();
    auto bad = b; put(bad,0,0);
    CHECK_FALSE(parse_scene_stream(bad.data(),bad.size()).has_value());
    bad = b; put(bad,8,3*32);
    CHECK_FALSE(parse_scene_stream(bad.data(),bad.size()).has_value());
    bad = b; put(bad,0x9C+0x28,2);  // rig index beyond the table
    CHECK_FALSE(parse_scene_stream(bad.data(),bad.size()).has_value());
    bad = b; put(bad,0x90,8);       // link too short for a packet header
    CHECK_FALSE(parse_scene_stream(bad.data(),bad.size()).has_value());
    CHECK_FALSE(parse_scene_stream(b.data(),b.size()-0x30).has_value());
}

OPENUSM_TEST(SceneStreamCorpus, every_tl10_stream_walks) {
    const char* root_env = std::getenv("OPENUSM_CORPUS");
    if (!root_env || !*root_env) SKIP_AT("set OPENUSM_CORPUS to walk the PC scene streams");
    const std::filesystem::path root = root_env;
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(root))
        if (entry.path().extension() == ".PCPACK") files.push_back(entry.path());
    const auto scnanims = root.parent_path()/"SCNANIMS_PC.PAK";
    if (std::filesystem::exists(scnanims)) files.push_back(scnanims);
    std::size_t rows = 0, parsed = 0, packets = 0, clips = 0, pak_rows = 0;
    std::map<std::uint32_t,std::size_t> kinds;
    std::map<std::uint32_t,std::size_t> rig_names;
    for (const auto& path : files) {
        const auto bytes = openusm::fs::read_file(path.string());
        if (!bytes) continue;
        const auto dir = parse_pcpack_directory(bytes->data(),bytes->size());
        if (!dir) continue;
        for (const auto& row : dir->tl_entries) {
            if (row.tl_type != 10 || !row.payload_size) continue;
            ++rows;
            if (path == scnanims) ++pak_rows;
            const auto view = pcpack_payload_view(bytes->data(),bytes->size(),row);
            if (!view) continue;
            const auto s = parse_scene_stream(view->data,view->size);
            if (!s) {
                std::printf("    [scene] %s %08X: %s\n",path.filename().string().c_str(),row.name_hash,
                            openusm::to_string(s.error()));
                continue;
            }
            ++parsed;
            packets += s->packets.size();
            for (const auto& p : s->packets)
                for (const auto& c : p.clips) {
                    ++clips;
                    ++kinds[c.kind];
                    ++rig_names[c.rig];
                }
        }
    }
    std::printf("    [scene] streams=%zu parsed=%zu (SCNANIMS %zu) packets=%zu clips=%zu\n",rows,parsed,pak_rows,
                packets,clips);
    for (const auto& [kind,n] : kinds) std::printf("    [scene] kind %08X x%zu\n",kind,n);
    std::printf("    [scene] camera rigs=%zu panel rigs=%zu\n",rig_names[openusm::retail_hash("camera")],
                rig_names[openusm::retail_hash("panel")]);
    // Positive control: the walk found streams; then every one must parse.
    CHECK_TRUE(rows > 0);
    CHECK_EQ(parsed,rows);
}

// Census for a generic IGC player: can each character clip's rig identity
// be resolved to a skeleton (TL11) and a mesh (TL2) row of the same hash, in
// the stream's own pack or in any pack? Prints the counts; asserts only the
// positive control (the walk found character clips).
OPENUSM_TEST(SceneStreamCorpus, character_rigs_resolve_to_pack_rows) {
    const char* root_env = std::getenv("OPENUSM_CORPUS");
    if (!root_env || !*root_env) SKIP_AT("set OPENUSM_CORPUS to resolve the scene casts");
    const std::filesystem::path root = root_env;
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(root))
        if (entry.path().extension() == ".PCPACK") files.push_back(entry.path());
    const auto scnanims = root.parent_path()/"SCNANIMS_PC.PAK";
    if (std::filesystem::exists(scnanims)) files.push_back(scnanims);
    std::map<std::uint32_t,std::set<std::string>> skeletons, meshes;
    struct Cast { std::string pack; std::uint32_t rig, instance; };
    std::vector<Cast> cast;
    std::map<std::string,std::set<std::uint32_t>> local_skeletons, local_meshes;
    for (const auto& path : files) {
        const auto bytes = openusm::fs::read_file(path.string());
        if (!bytes) continue;
        const auto dir = parse_pcpack_directory(bytes->data(),bytes->size());
        if (!dir) continue;
        const auto name = path.filename().string();
        for (const auto& row : dir->tl_entries) {
            if (!row.payload_size) continue;
            if (row.tl_type == 11) { skeletons[row.name_hash].insert(name); local_skeletons[name].insert(row.name_hash); }
            if (row.tl_type == 2) { meshes[row.name_hash].insert(name); local_meshes[name].insert(row.name_hash); }
            if (row.tl_type != 10) continue;
            const auto view = pcpack_payload_view(bytes->data(),bytes->size(),row);
            if (!view) continue;
            const auto s = parse_scene_stream(view->data,view->size);
            if (!s) continue;
            std::set<std::pair<std::uint32_t,std::uint32_t>> seen;
            for (const auto& p : s->packets)
                for (const auto& c : p.clips)
                    if (c.kind == kSceneClipCharacter && seen.insert({c.rig,c.instance}).second)
                        cast.push_back({name,c.rig,c.instance});
        }
    }
    std::size_t skel_local = 0, skel_any = 0, mesh_rig = 0, mesh_instance = 0, none = 0;
    std::map<std::uint32_t,std::size_t> missing;
    for (const auto& c : cast) {
        const bool local = local_skeletons[c.pack].count(c.rig) != 0;
        skel_local += local;
        skel_any += skeletons.count(c.rig) != 0;
        mesh_rig += meshes.count(c.rig) != 0;
        mesh_instance += meshes.count(c.instance) != 0;
        if (!skeletons.count(c.rig)) { ++none; ++missing[c.rig]; }
    }
    std::printf("    [cast] character clips (distinct per stream)=%zu skeleton_in_own_pack=%zu skeleton_anywhere=%zu "
                "mesh_named_as_rig=%zu mesh_named_as_instance=%zu no_skeleton=%zu\n",
                cast.size(),skel_local,skel_any,mesh_rig,mesh_instance,none);
    for (const auto& [rig,n] : missing) std::printf("    [cast] no skeleton for rig %08X x%zu\n",rig,n);
    CHECK_TRUE(!cast.empty());
}
