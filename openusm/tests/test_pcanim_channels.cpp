#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/byte_reader.h"
#include "core/retail_string_hash.h"
#include "format/pcanim.h"
#include "format/pcanim_channels.h"
#include "format/pcanim_preview.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "format/scene_stream.h"
#include "test_harness.h"

namespace {

using openusm::Error;
using openusm::format::decode_pcanim_channels;

// Software fixture assembler. Each test specifies the on-wire codewords.
struct Bits {
    std::vector<std::uint8_t> bytes;
    unsigned cursor = 0;

    void append(std::uint32_t word, unsigned width) {
        for (unsigned i = 0; i < width; ++i, ++cursor) {
            if (cursor % 8 == 0) bytes.push_back(0);
            bytes.back() |= static_cast<std::uint8_t>(((word >> i) & 1u) << (cursor % 8));
        }
    }
};

std::uint32_t crc_i32le(const std::vector<std::int32_t>& samples, std::size_t first) {
    std::uint32_t crc = 0xffffffffu;
    for (std::size_t i = first; i < samples.size(); ++i) {
        const auto word = static_cast<std::uint32_t>(samples[i]);
        for (unsigned byte = 0; byte < 4; ++byte) {
            crc ^= (word >> (8 * byte)) & 255u;
            for (unsigned bit = 0; bit < 8; ++bit) {
                crc = (crc >> 1) ^ ((crc & 1u) ? 0xedb88320u : 0u);
            }
        }
    }
    return crc ^ 0xffffffffu;
}

auto corpus_row(const std::vector<std::uint8_t>& pack, const openusm::format::PcPackDirectory& directory,
                std::uint8_t type, std::size_t ordinal = 0) {
    using namespace openusm::format;
    const auto entry = std::find_if(directory.tl_entries.begin(), directory.tl_entries.end(),
        [=](const auto& row) { return row.tl_type == type && row.vector_index == ordinal; });
    CHECK_TRUE(entry != directory.tl_entries.end());
    const auto payload = pcpack_payload_view(pack.data(), pack.size(), *entry);
    CHECK_OK(payload, "selected corpus payload");
    return std::make_pair(PcmeshBytes{payload->data, payload->size}, entry->name_hash);
}

}  // namespace

OPENUSM_TEST(PcanimChannels, interleaved_runs_are_channel_local) {
    const std::array<std::uint8_t, 4> descriptors{0, 0x41, 0x82, 0xd1};
    Bits wire;
    wire.append(3, 21); wire.append(4, 21); wire.append(7, 21); wire.append(8, 21);
    wire.append(4, 3); wire.append(5, 5); wire.append(12, 8); wire.append(21, 21);
    wire.append(1, 2); wire.append(0, 1); wire.append(0, 2);  // frame 2
    wire.append(0, 1); wire.append(3, 2); wire.append(0, 1);  // frames 3..5
    wire.append(1, 2); wire.append(3, 2); wire.append(0, 1);  // frames 6..8
    wire.append(3, 2); wire.append(15, 4);                   // frame 9
    const auto result = decode_pcanim_channels(wire.bytes.data(), wire.bytes.size(),
                                               descriptors.data(), descriptors.size(), 10, false);
    CHECK_OK(result, "interleaved scalar runs");
    const std::vector<std::int32_t> expected{
        -1, 2, -3, 4, 2, -2, 6, -10,
        0, -1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0,
        0, -1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0};
    CHECK_EQ(result->values, expected);
    CHECK_EQ(result->bits_consumed, std::size_t{141});
    wire.bytes.pop_back();
    CHECK_ERR(decode_pcanim_channels(wire.bytes.data(), wire.bytes.size(),
                                    descriptors.data(), descriptors.size(), 10, false),
              Error::TruncatedInput, "truncated residual");
}

OPENUSM_TEST(PcanimChannels, wide_signed_magnitude_straddles_dword_boundaries) {
    const std::array<std::uint8_t, 2> descriptors{0xc0, 0xc0};
    Bits wire;
    wire.append(0x7ffffffdu, 31); wire.append(0x2468acf0u, 31);
    wire.append(0x11u, 31); wire.append(0x20u, 31);
    const auto result = decode_pcanim_channels(wire.bytes.data(), wire.bytes.size(),
                                               descriptors.data(), descriptors.size(), 2, true);
    CHECK_OK(result, "wide bootstrap");
    const std::vector<std::int32_t> expected{-1073741822, 0x12345678, -8, 16};
    CHECK_EQ(result->values, expected);
    CHECK_EQ(result->bits_consumed, std::size_t{124});
}

OPENUSM_TEST(PcanimChannels, unsupported_residual_can_still_read_bootstrap) {
    const std::array<std::uint8_t, 3> stream{};
    const std::uint8_t descriptor = 30;
    CHECK_OK(decode_pcanim_channels(stream.data(), stream.size(), &descriptor, 1, 2, false),
             "fixed widths precede residual dispatch");
    CHECK_ERR(decode_pcanim_channels(stream.data(), stream.size(), &descriptor, 1, 3, false),
              Error::ValidationFailed, "unsupported residual index");
    CHECK_ERR(decode_pcanim_channels(stream.data(), stream.size(), &descriptor, 1, 0, false),
              Error::BadSize, "invalid frame request");
}

OPENUSM_TEST(PcanimChannels, camera_wide_residuals_apply_bias_and_eight_frame_zero_runs) {
    constexpr std::array<std::uint8_t,4> descriptors{57,58,59,60};
    constexpr std::array<unsigned,4> widths{10,11,16,24};
    Bits wire;
    for (std::size_t i = 0; i < widths.size(); ++i) wire.append(0,31);
    for (std::size_t i = 0; i < widths.size(); ++i) wire.append(0,5);
    for (auto width : widths) wire.append(0,width);
    for (auto width : widths) wire.append((1u<<(width-1))-3,width);
    const auto result = decode_pcanim_channels(wire.bytes.data(),wire.bytes.size(),
                                               descriptors.data(),descriptors.size(),11,true);
    CHECK_OK(result,"wide camera residuals");
    CHECK_TRUE(std::all_of(result->values.begin(),result->values.end()-4,[](auto value) { return value == 0; }));
    CHECK_TRUE(std::all_of(result->values.end()-4,result->values.end(),[](auto value) { return value == -3; }));
    CHECK_EQ(result->bits_consumed,static_cast<std::size_t>(wire.cursor));
}

OPENUSM_TEST(PcanimChannelsCorpus, fathers_pride_camera_is_an_animated_world_transform) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the scene camera control");
    using namespace openusm::format;
    const auto pack = openusm::fs::read_file(std::string(root)+"/S01_IGC2_PACK.PCPACK");
    CHECK_OK(pack,"original IGC2 pack");
    const auto directory = parse_pcpack_directory(pack->data(),pack->size());
    CHECK_OK(directory,"IGC2 directory");
    const auto [scene,hash] = corpus_row(*pack,*directory,10);
    const openusm::ByteReader reader(scene.data,scene.size);
    const auto packet = reader.u32_at(0x34);
    CHECK_OK(packet,"first scene packet offset");
    const auto relative = reader.u32_at(*packet+8);
    CHECK_OK(relative,"first clip link");
    const std::size_t offset = *packet+*relative;
    const auto length = reader.u32_at(offset+4);
    CHECK_OK(length,"camera clip length");
    CHECK_TRUE(offset <= scene.size && *length <= scene.size-offset);
    const auto samples = decode_pcanim_camera({scene.data+offset,*length});
    CHECK_OK(samples,"original camera03");
    CHECK_EQ(samples->size(),std::size_t{60});
    CHECK_TRUE(std::abs(samples->front().position[0]+967.850f) < 0.01f);
    CHECK_TRUE(std::abs(samples->front().position[2]+840.163f) < 0.01f);
    CHECK_TRUE(std::abs(samples->front().field_of_view-0.950f) < 0.01f);
    CHECK_TRUE(std::abs(samples->front().far_plane-200.0f) < 0.01f);
    CHECK_TRUE(std::abs(samples->back().position[0]-samples->front().position[0]) > 0.5f);
    CHECK_TRUE(std::abs(samples->back().field_of_view-samples->front().field_of_view) > 0.01f);
    (void)hash;
}

OPENUSM_TEST(PcanimChannels, torso_residual_codes_preserve_channel_order) {
    const std::array<std::uint8_t, 3> descriptors{3, 6, 9};
    Bits wire;
    for (unsigned i = 0; i < 3; ++i) wire.append(0, 21);
    wire.append(0, 9);
    wire.append(0, 1); wire.append(1, 3); wire.append(0, 4);
    wire.append(7, 3); wire.append(2, 2);
    wire.append(0, 1); wire.append(3, 2);
    wire.append(7, 3); wire.append(5, 3); wire.append(12, 4);
    wire.append(3, 3); wire.append(3, 3); wire.append(1, 2);
    wire.append(1, 2); wire.append(0, 1); wire.append(8, 4);
    const auto result = decode_pcanim_channels(wire.bytes.data(), wire.bytes.size(),
                                               descriptors.data(), descriptors.size(), 8, false);
    CHECK_OK(result, "torso residual streams");
    const std::vector<std::int32_t> expected{
        0,0,0, 0,0,0, 0,-2,-3, 0,2,0, 0,0,1, 1,1,3, -1,-1,-1, 0,0,2};
    CHECK_EQ(result->values, expected);
    CHECK_EQ(result->bits_consumed, std::size_t{113});
}

OPENUSM_TEST(PcanimChannels, index_five_repeats_zero_for_six_frames) {
    const std::uint8_t descriptor = 5;
    Bits wire;
    wire.append(0, 24);  // frame 0 value and frame 1 delta
    wire.append(0, 2);
    wire.append(3, 2); wire.append(1, 2); wire.append(2, 2);
    const auto result = decode_pcanim_channels(wire.bytes.data(), wire.bytes.size(),
                                               &descriptor, 1, 11, false);
    CHECK_OK(result, "index five residuals");
    const std::vector<std::int32_t> expected{0,0, 0,0,0,0,0,0, 1,-1,0};
    CHECK_EQ(result->values, expected);
    CHECK_EQ(result->bits_consumed, std::size_t{32});
}

OPENUSM_TEST(PcanimChannels, indices_four_seven_and_eight_consume_distinct_prefixes) {
    const std::array<std::uint8_t, 3> descriptors{4, 7, 8};
    Bits wire;
    for (unsigned i = 0; i < 3; ++i) wire.append(0, 21);
    wire.append(0, 9);
    wire.append(0, 1); wire.append(4, 3); wire.append(1, 2);
    wire.append(0, 3);
    wire.append(1, 2); wire.append(23, 5);
    wire.append(2, 2); wire.append(7, 5);
    wire.append(15, 4); wire.append(3, 2); wire.append(31, 5);
    const auto result = decode_pcanim_channels(wire.bytes.data(), wire.bytes.size(),
                                               descriptors.data(), descriptors.size(), 7, false);
    CHECK_OK(result, "indices four, seven and eight");
    const std::vector<std::int32_t> expected{
        0,0,0, 0,0,0, 0,2,0, 0,-2,0, 0,-1,1, 0,0,-2, 1,1,2};
    CHECK_EQ(result->values, expected);
    CHECK_EQ(result->bits_consumed, std::size_t{106});
}

OPENUSM_TEST(PcanimChannels, high_dispatch_indices_use_their_pc_consumers) {
    const std::array<std::uint8_t, 2> descriptors{34, 53};
    Bits wire;
    wire.append(0, 21); wire.append(0, 21);
    wire.append(0, 6);
    wire.append(0, 1);  // 34 aliases the seven-frame zero run from index 2.
    wire.append(3, 3); wire.append(10, 4); wire.append(17, 8);
    const auto result = decode_pcanim_channels(wire.bytes.data(), wire.bytes.size(),
                                               descriptors.data(), descriptors.size(), 5, false);
    CHECK_OK(result, "PC dispatch indices 34 and 53");
    const std::vector<std::int32_t> expected{0,0, 0,0, 0,-2, 0,3, 0,6};
    CHECK_EQ(result->values, expected);
    CHECK_EQ(result->bits_consumed, std::size_t{64});
}

OPENUSM_TEST(PcanimChannelsCorpus, usmidl_matches_python_residual_checksum) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the PCANIM scalar control");
    using namespace openusm::format;
    const auto pack = openusm::fs::read_file(std::string(root) + "/ARACHNO_MAN_COSTUME.PCPACK");
    CHECK_OK(pack, "explicit fixture pack");
    const auto directory = parse_pcpack_directory(pack->data(), pack->size());
    CHECK_OK(directory, "owning PCPACK directory");
    const auto row = std::find_if(directory->tl_entries.begin(), directory->tl_entries.end(),
        [](const auto& entry) { return entry.tl_type == 8 && entry.vector_index == 0; });
    CHECK_TRUE(row != directory->tl_entries.end());
    const auto payload = pcpack_payload_view(pack->data(), pack->size(), *row);
    CHECK_OK(payload, "bounded TL8 bank");
    const auto bank = parse_pcanim(payload->data, payload->size);
    CHECK_OK(bank, "PCANIM structure");
    CHECK_EQ(bank->clips.size(), std::size_t{195});
    const auto& clip = bank->clips.front();
    CHECK_EQ(clip.name.text(), "usmidl");
    CHECK_EQ(clip.version, 0x10003u);
    CHECK_EQ(clip.skeleton_index, 0u);
    CHECK_TRUE(!bank->skeletons.empty());
    CHECK_EQ(bank->skeletons.front().hash, 0x1189ab87u);
    // The independent Python audit joins this clip with its TL11 layout and
    // reports the 4-byte mask, 24 active scalar descriptors and directory
    // ordinal 5. Only this explicitly selected fixture uses those counts.
    constexpr std::size_t ordinal = 5, mask = 4, channels = 24, frames = 42;
    const auto& anim = clip.directories[0].components;
    const auto& pose = clip.directories[1].components;
    CHECK_EQ(anim.size(), std::size_t{6});
    CHECK_EQ(pose.size(), std::size_t{6});
    const auto descriptor = anim[ordinal].bounds;
    const auto stream = pose[ordinal].bounds;
    CHECK_TRUE(descriptor.size >= mask + channels);
    const auto samples = decode_pcanim_channels(payload->data + stream.offset, stream.size,
        payload->data + descriptor.offset + mask, channels, frames, false);
    CHECK_OK(samples, "usmidl ArbitraryPO stream");
    CHECK_EQ(samples->values.size(), frames * channels);
    CHECK_EQ(samples->bits_consumed, std::size_t{758});
    CHECK_EQ(samples->values[0], -2895);
    CHECK_EQ(samples->values[1], 2895);
    CHECK_EQ(samples->values[2], 80);
    CHECK_EQ(samples->values[channels], -2);
    CHECK_EQ(samples->values[channels + 1], 2);
    CHECK_EQ(crc_i32le(samples->values, 2 * channels), 0xb52abe2du);
}

OPENUSM_TEST(PcanimChannelsCorpus, beetle_preview_deforms_weighted_vertices) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the Beetle playback control");
    using namespace openusm::format;
    const auto pack = openusm::fs::read_file(std::string(root) + "/CH_VWR_BEETLE_VIEWER.PCPACK");
    CHECK_OK(pack, "explicit Beetle pack");
    const auto directory = parse_pcpack_directory(pack->data(), pack->size());
    CHECK_OK(directory, "Beetle directory");
    const auto mesh = corpus_row(*pack, *directory, 2), bank = corpus_row(*pack, *directory, 8),
               skeleton = corpus_row(*pack, *directory, 11);
    CHECK_EQ(mesh.second,skeleton.second);
    const auto parsed = parse_pcmesh(mesh.first.data,mesh.first.size);
    CHECK_OK(parsed, "Beetle PCMESH");
    const auto geometry = decode_pcmesh_mesh(mesh.first.data,mesh.first.size,*parsed,0);
    CHECK_OK(geometry, "Beetle base positions and section mapping");
    constexpr std::size_t clip = 63;
    const auto result = build_pcanim_preview(bank.first,clip,skeleton.first,mesh.first,parsed->meshes[0],*geometry);
    CHECK_OK(result, "Beetle bind matrices and real ArbitraryPO animation");
    // U37: his whole body moves, not only the four helpers of the ArbitraryPO stream.
    CHECK_TRUE(result->torso_head && result->ik_arms && result->ik_legs);
    CHECK_EQ(result->clip_name,"btl_lsrsweeprt");
    CHECK_EQ(result->frames,std::size_t{35});
    CHECK_EQ(result->animated_bones,std::size_t{55});
    CHECK_EQ(result->influenced_vertices,geometry->vertices.size());
    const auto n = geometry->vertices.size();
    CHECK_EQ(result->positions.size(),n*35);
    std::size_t changed = 0;
    for (std::size_t i = 0; i < n; ++i) {
        if (result->positions[6*n+i] != result->positions[18*n+i]) ++changed;
    }
    CHECK_TRUE(changed > 0 && changed <= result->influenced_vertices);
    CHECK_ERR(build_pcanim_preview(bank.first,clip,{skeleton.first.data,0x78},mesh.first,parsed->meshes[0],*geometry),
              openusm::Error::TruncatedInput,"truncated skeleton directory");
}

OPENUSM_TEST(PcanimChannelsCorpus, electro_exports_full_rig_with_zero_serialized_output_count) {
    using namespace openusm::format;
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the Electro rig export control");
    const std::array fixtures{std::pair{"CH_VWR_ELECTRO_SUIT.PCPACK", 1u},
                              std::pair{"CH_VWR_ELECTRO_NOSUIT.PCPACK", 2u}};
    for (const auto& [filename, mesh_row] : fixtures) {
        const auto pack = openusm::fs::read_file(std::string(root) + "/" + filename);
        CHECK_OK(pack, filename);
        const auto directory = parse_pcpack_directory(pack->data(), pack->size());
        CHECK_OK(directory, filename);
        const auto [mesh, hash] = corpus_row(*pack, *directory, 2, mesh_row);
        const auto skeleton = std::find_if(directory->tl_entries.begin(), directory->tl_entries.end(),
            [hash](const auto& entry) { return entry.tl_type == 11 && entry.name_hash == hash; });
        CHECK_TRUE(skeleton != directory->tl_entries.end());
        const auto payload = pcpack_payload_view(pack->data(), pack->size(), *skeleton);
        CHECK_OK(payload, filename);
        const auto parsed = parse_pcmesh(mesh.data, mesh.size);
        CHECK_OK(parsed, filename);
        CHECK_TRUE(!parsed->meshes.empty());
        const auto& model = parsed->meshes.front();
        const auto rig = export_classic_pc_rig({payload->data, payload->size}, mesh, model);
        const auto bind = export_pcmesh_bind_rig(mesh, model);
        CHECK_OK(rig, filename);
        CHECK_OK(bind, filename);
        CHECK_EQ(rig->size(), std::size_t{59});
        CHECK_EQ(bind->size(), rig->size());
        std::size_t roots = 0;
        for (std::size_t i = 0; i < rig->size(); ++i) {
            CHECK_TRUE(!(*rig)[i].name.empty());
            if ((*rig)[i].parent < 0) ++roots;
            CHECK_EQ((*bind)[i].parent, -1);
            CHECK_EQ((*bind)[i].inverse_bind, (*rig)[i].inverse_bind);
        }
        CHECK_EQ(roots, std::size_t{1});
    }
}


// V08's Spider-Man: his two clips are made on GAME.PCPACK's skeleton and his mesh
// has no slot for the skeleton's output 28. Unconscious, he lies on the ground.
OPENUSM_TEST(PcanimChannelsCorpus, v08_spiderman_lies_unconscious) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the V08 rig");
    using namespace openusm::format;
    const auto pack = openusm::fs::read_file(std::string(root)+"/PK_V08_ELECTRO_FINALE.PCPACK");
    const auto game = openusm::fs::read_file(std::string(root)+"/GAME.PCPACK");
    CHECK_OK(pack, "V08 pack");
    CHECK_OK(game, "GAME pack");
    const auto find = [](const auto& bytes, std::uint32_t type, std::uint32_t hash) {
        PcmeshBytes out{};
        const auto directory = parse_pcpack_directory(bytes.data(), bytes.size());
        if (directory)
            for (const auto& row : directory->tl_entries)
                if (row.tl_type == type && row.payload_size && (!hash || row.name_hash == hash) && !out.data)
                    if (const auto view = pcpack_payload_view(bytes.data(), bytes.size(), row)) out = {view->data, view->size};
        return out;
    };
    const auto name = openusm::retail_hash("ultimate_spidey_v08");
    const auto mesh = find(*pack, 2, name), bank = find(*pack, 8, 0), rig = find(*pack, 11, name);
    const auto source = find(*game, 11, openusm::retail_hash("ultimate_spiderman"));
    CHECK_TRUE(mesh.data && bank.data && rig.data && source.data);
    const auto model = parse_pcmesh(mesh.data, mesh.size);
    CHECK_OK(model, "V08 mesh");
    const auto geometry = decode_pcmesh_mesh(mesh.data, mesh.size, *model, 0);
    CHECK_OK(geometry, "V08 geometry");
    for (std::size_t clip = 0; clip < 2; ++clip) {
        const auto preview = build_pcanim_preview(bank, clip, rig, mesh, model->meshes[0], *geometry, source);
        CHECK_OK(preview, "V08 clip");
        float low = 1e9f, high = -1e9f;
        for (std::size_t v = 0; v < geometry->vertices.size(); ++v) {
            low = std::min(low, preview->positions[v][1]);
            high = std::max(high, preview->positions[v][1]);
        }
        CHECK_TRUE(high-low < 0.9f);  // standing he measures 1.8 m
    }
}

OPENUSM_TEST(PcanimChannelsCorpus, reordered_sable_and_fury_palettes_and_fakeroot_events) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for palette and event controls");
    using namespace openusm::format;
    for (const auto* filename : {"CH_VWR_SABLE.PCPACK", "CH_VWR_NICK_FURY.PCPACK", "CH_VWR_CARNAGE.PCPACK",
                                 "CH_VWR_KONG.PCPACK", "CH_VWR_SHARON_CARTER.PCPACK", "CH_VWR_GREEN_GOBLIN.PCPACK"}) {
        const auto pack = openusm::fs::read_file(std::string(root)+"/"+filename);
        CHECK_OK(pack, filename);
        const auto directory = parse_pcpack_directory(pack->data(), pack->size());
        CHECK_OK(directory, filename);
        const std::size_t body = std::string_view(filename) == "CH_VWR_GREEN_GOBLIN.PCPACK" ? 3 : 0;
        const auto mesh = corpus_row(*pack,*directory,2,body), bank = corpus_row(*pack,*directory,8),
                   skeleton = corpus_row(*pack,*directory,11);
        const auto model = parse_pcmesh(mesh.first.data,mesh.first.size);
        CHECK_OK(model, filename);
        const auto geometry = decode_pcmesh_mesh(mesh.first.data,mesh.first.size,*model,0);
        CHECK_OK(geometry, filename);
        const bool carnage = std::string_view(filename) == "CH_VWR_CARNAGE.PCPACK";
        const auto preview = build_pcanim_preview(bank.first,carnage ? 1 : 0,skeleton.first,mesh.first,
                                                  model->meshes[0],*geometry);
        CHECK_OK(preview, filename);
        if (carnage) {
            CHECK_EQ(preview->clip_name, "cng_run");
            CHECK_EQ(preview->events.size(), std::size_t{2});
            CHECK_EQ(preview->events[0].frame, std::size_t{2});
            CHECK_EQ(preview->events[0].name_hash, 0x84c74dc5u);
            CHECK_EQ(preview->events[1].frame, std::size_t{13});
            CHECK_EQ(preview->events[1].name_hash, 0x84c74dbfu);
            continue;
        }
        CHECK_TRUE(preview->ik_arms && preview->ik_legs);
        const auto distance = [](const auto& a, const auto& b) {
            return std::hypot(a[0]-b[0], a[1]-b[1], a[2]-b[2]);
        };
        const auto span = distance(geometry->bounds->max, geometry->bounds->min);
        const auto vertices = geometry->vertices.size();
        float stretch = 0;
        for (std::size_t i = 0; i < geometry->indices.size(); i += 3) {
            for (std::size_t j = 0; j < 3; ++j) {
                const auto a = geometry->indices[i+j], b = geometry->indices[i+(j+1)%3];
                const auto rest = distance(geometry->vertices[a].position, geometry->vertices[b].position);
                if (rest <= span*0.005f) continue;
                const auto start = (preview->frames/2)*vertices;
                stretch = std::max(stretch, distance(preview->positions[start+a], preview->positions[start+b])/rest);
            }
        }
        CHECK_MSG(stretch > 0 && stretch < 8, filename);
    }
}

OPENUSM_TEST(PcanimChannelsCorpus, black_suit_plays_all_shared_spider_man_sequences) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the Black Suit shared bank");
    using namespace openusm::format;
    const auto load = [&](const char* filename) {
        auto image = openusm::fs::read_file(std::string(root) + "/" + filename);
        CHECK_OK(image, filename);
        return std::move(*image);
    };
    const auto directory = [](const auto& image) {
        const auto parsed = parse_pcpack_directory(image.data(), image.size());
        CHECK_OK(parsed, "shared bank PCPACK directory");
        return *parsed;
    };
    const auto viewer = load("CH_VWR_USM_BLACKSUIT.PCPACK");
    const auto costume = load("USM_BLACKSUIT_COSTUME.PCPACK");
    const auto classic = load("ULTIMATE_SPIDERMAN.PCPACK");
    const auto game = load("GAME.PCPACK");
    const auto viewer_directory = directory(viewer);
    const auto mesh = corpus_row(viewer, viewer_directory, 2);
    const auto target = corpus_row(viewer, viewer_directory, 11);
    const auto source = corpus_row(game, directory(game), 11, 2);
    const auto bank = corpus_row(costume, directory(costume), 8).first;
    const auto original = corpus_row(classic, directory(classic), 8).first;
    CHECK_EQ(mesh.second, target.second);
    CHECK_TRUE(source.second != target.second);
    CHECK_TRUE(pcanim_character_layout_matches(source.first, target.first));
    CHECK_TRUE(!pcanim_character_layout_matches({source.first.data, 0x70}, target.first));
    CHECK_TRUE(bank.size == original.size && std::equal(bank.data, bank.data + bank.size, original.data));

    const auto clips = parse_pcanim(bank.data, bank.size);
    CHECK_OK(clips, "embedded copy of the original Spider-Man bank");
    CHECK_EQ(clips->clips.size(), std::size_t{195});
    CHECK_EQ(clips->skeletons[0].hash, source.second);
    std::size_t web_clips = 0;
    const auto model = parse_pcmesh(mesh.first.data, mesh.first.size);
    CHECK_OK(model, "Black Suit mesh");
    const auto geometry = decode_pcmesh_mesh(mesh.first.data, mesh.first.size, *model, 0);
    CHECK_OK(geometry, "Black Suit geometry");
    const auto& selected = model->meshes[0];
    CHECK_ERR(build_pcanim_preview(bank, 0, target.first, mesh.first, selected, *geometry),
              Error::ValidationFailed, "foreign bank needs its source skeleton");
    for (std::size_t clip = 0; clip < clips->clips.size(); ++clip) {
        const auto preview = build_pcanim_preview(bank, clip, target.first, mesh.first, selected, *geometry,
                                                 source.first);
        CHECK_OK(preview, std::string(clips->clips[clip].name.text()));
        CHECK_TRUE(preview->torso_head && preview->fk_arms && preview->ik_legs);
        CHECK_EQ(preview->joints.size(), std::size_t{7});
        const auto joint = [&](const char* name) {
            for (const auto& j : preview->joints) if (j.name == openusm::retail_hash(name)) return j.at.front();
            return std::array<float,3>{-99,-99,-99};
        };
        const auto gap = [](const auto& a, const auto& b) { return std::hypot(a[0]-b[0],a[1]-b[1],a[2]-b[2]); };
        const auto &pelvis = preview->bone_rows[3], &head = preview->bone_rows[7], &chest = preview->bone_rows[11];
        // The spine is the first link of the way from the pelvis to the chest,
        // and each leg hangs from the pelvis, each on its own side.
        CHECK_TRUE(gap(joint("BIP01 SPINE"),pelvis) < gap(chest,pelvis) && gap(joint("BIP01 SPINE"),chest) < gap(head,joint("BIP01 SPINE")));
        for (const auto* side : {"L","R"}) {
            const std::string leg = std::string("BIP01 ")+side;
            const auto thigh = joint((leg+" THIGH").c_str()), calf = joint((leg+" CALF").c_str()), foot = joint((leg+" FOOT").c_str());
            CHECK_TRUE(gap(thigh,pelvis) < 0.35f && gap(calf,thigh) > 0.2f && gap(calf,thigh) < 0.7f && gap(foot,calf) > 0.2f && gap(foot,calf) < 0.7f);
        }
        const auto n = geometry->vertices.size();
        CHECK_EQ(preview->positions.size(), preview->frames*n);
        const auto begin = preview->positions.begin();
        const auto stride = static_cast<std::ptrdiff_t>(n);
        CHECK_TRUE(!std::equal(begin+stride, preview->positions.end(), begin));
        const auto hash = clips->clips[clip].name.hash;
        const bool air = hash == openusm::retail_hash("usmwebsplatfly");
        if (!air && hash != openusm::retail_hash("usmwebsubdueloop2")) continue;
        ++web_clips;
        CHECK_EQ(preview->left_hand.size(),preview->frames);
        CHECK_EQ(preview->right_hand.size(),preview->frames);
        CHECK_TRUE(preview->frames > 3 && preview->left_hand[3] != preview->right_hand[3]);
        std::size_t left = 0, right = 0, cues = 0;
        for (const auto& event : preview->events) {
            if (event.name_hash == openusm::retail_hash("WEB_START") && event.frame == 3) {
                left += event.target_hash == openusm::retail_hash("BIP01 L HAND");
                right += event.target_hash == openusm::retail_hash("BIP01 R HAND");
            }
            if (event.name_hash == openusm::retail_hash("SOUND_GROUP") && !event.arguments.empty() &&
                event.arguments.front() == openusm::retail_hash(air ? "sm_quickwebshot" : "sm_webtie") &&
                event.frame == (air ? 3u : 1u)) ++cues;
        }
        CHECK_EQ(left,air ? 0u : 1u);
        CHECK_EQ(right,1u);
        CHECK_EQ(cues,1u);
    }
    CHECK_EQ(web_clips,2u);
}

OPENUSM_TEST(PcanimChannelsCorpus, electro_decodes_high_dispatch_and_single_frame_clips) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for Electro's clips");
    using namespace openusm::format;
    struct Example {
        const char* pack;
        const char* name;
        std::size_t mesh, skeleton, clip, frames;
    };
    constexpr Example examples[] = {
        {"CH_VWR_ELECTRO_NOSUIT.PCPACK", "elcnst_flyidl", 2, 0, 13, 53},
        {"CH_VWR_ELECTRO_SUIT.PCPACK", "elcst_physics_flybk", 1, 1, 14, 1},
    };
    for (const auto& example : examples) {
        const auto pack = openusm::fs::read_file(std::string(root) + "/" + example.pack);
        CHECK_OK(pack, example.pack);
        const auto directory = parse_pcpack_directory(pack->data(), pack->size());
        CHECK_OK(directory, "Electro directory");
        const auto mesh = corpus_row(*pack, *directory, 2, example.mesh);
        const auto bank = corpus_row(*pack, *directory, 8);
        const auto skeleton = corpus_row(*pack, *directory, 11, example.skeleton);
        CHECK_EQ(mesh.second, skeleton.second);
        const auto model = parse_pcmesh(mesh.first.data, mesh.first.size);
        CHECK_OK(model, "Electro PCMESH");
        const auto geometry = decode_pcmesh_mesh(mesh.first.data, mesh.first.size, *model, 0);
        CHECK_OK(geometry, "Electro mesh geometry");
        const auto result = build_pcanim_preview(bank.first, example.clip, skeleton.first, mesh.first,
                                                 model->meshes[0], *geometry);
        CHECK_OK(result, example.name);
        CHECK_EQ(result->clip_name, example.name);
        CHECK_EQ(result->frames, example.frames);
        CHECK_TRUE(result->torso_head && result->ik_legs);
        const auto n = geometry->vertices.size();
        CHECK_EQ(result->positions.size(), result->frames*n);
        if (result->frames > 1) {
            CHECK_TRUE(result->ik_arms);
            const auto begin = result->positions.begin();
            const auto stride = static_cast<std::ptrdiff_t>(n);
            CHECK_TRUE(!std::equal(begin+stride, result->positions.end(), begin));
        }
    }
}

OPENUSM_TEST(PcanimChannelsCorpus, free_roam_venom_spider_keeps_the_tentacle_strike) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the Venom costume");
    using namespace openusm::format;
    const auto pack = openusm::fs::read_file(std::string(root) + "/VENOM_SPIDER.PCPACK");
    CHECK_OK(pack, "Venom spider emblem pack");
    const auto directory = parse_pcpack_directory(pack->data(),pack->size());
    CHECK_OK(directory, "Venom spider emblem directory");
    const auto mesh = corpus_row(*pack,*directory,2,3), bank = corpus_row(*pack,*directory,8);
    const auto suit = corpus_row(*pack,*directory,11,1), source = corpus_row(*pack,*directory,11);
    CHECK_EQ(mesh.second,openusm::retail_hash("venom_spider"));
    CHECK_EQ(mesh.second,suit.second);
    CHECK_EQ(source.second,openusm::retail_hash("venom"));
    const auto parsed = parse_pcmesh(mesh.first.data,mesh.first.size);
    CHECK_OK(parsed, "Venom spider emblem mesh");
    const auto geometry = decode_pcmesh_mesh(mesh.first.data,mesh.first.size,*parsed,0);
    CHECK_OK(geometry, "Venom spider emblem vertices");
    const auto clip = build_pcanim_preview(bank.first,13,suit.first,mesh.first,parsed->meshes[0],*geometry,source.first,true);
    CHECK_OK(clip, "Venom's first standing tentacle attack");
    CHECK_EQ(clip->clip_name,"vententa_1");
    CHECK_EQ(clip->tentacles.size(),clip->frames);
    CHECK_EQ(clip->animated_auxiliary_bones,std::size_t{31});
    // Check a rendered tentacle, not just the independent tongue track.
    CHECK_TRUE(clip->frames > 7);
    const auto& arm = clip->tentacles[7][0];
    CHECK_TRUE(arm.diameter > 0.3f);
    CHECK_TRUE(arm.points[4][2] - arm.points[0][2] > 10.0f);
}

OPENUSM_TEST(PcanimChannelsCorpus, venom_torso_and_legs_change_relative_vertex_positions) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the Venom torso playback control");
    using namespace openusm::format;
    const auto pack = openusm::fs::read_file(std::string(root) + "/VENOM.PCPACK");
    CHECK_OK(pack, "explicit Venom pack");
    const auto directory = parse_pcpack_directory(pack->data(), pack->size());
    CHECK_OK(directory, "Venom directory");
    const auto mesh = corpus_row(*pack, *directory, 2), bank = corpus_row(*pack, *directory, 8),
               skeleton = corpus_row(*pack, *directory, 11);
    CHECK_EQ(mesh.second, skeleton.second);
    const auto parsed = parse_pcmesh(mesh.first.data, mesh.first.size);
    CHECK_OK(parsed, "Venom PCMESH");
    const auto geometry = decode_pcmesh_mesh(mesh.first.data, mesh.first.size, *parsed, 0);
    CHECK_OK(geometry, "Venom base positions and section mapping");
    const auto result = build_pcanim_preview(bank.first, 0, skeleton.first, mesh.first,
                                             parsed->meshes[0], *geometry, {}, true);
    CHECK_OK(result, "Venom TorsoHead and leg IK preview");
    CHECK_TRUE(result->torso_head && result->ik_legs && result->ik_arms);
    CHECK_EQ(result->clip_name, "venidl");
    CHECK_TRUE(result->finger_curls);
    CHECK_EQ(result->frames, std::size_t{40});
    CHECK_EQ(parsed->meshes[0].bone_count(), std::uint32_t{60});
    CHECK_EQ(result->animated_bones, std::size_t{60});
    CHECK_EQ(result->animated_auxiliary_bones, std::size_t{31});
    CHECK_EQ(result->tentacles.size(), result->frames);
    const std::size_t n = geometry->vertices.size();
    CHECK_EQ(result->influenced_vertices, n);
    CHECK_EQ(result->positions.size(), n * 40);
    CHECK_EQ(result->normals.size(), result->positions.size());
    // A root-only rigid motion preserves every pairwise distance.
    const auto distance_squared = [](const auto& a, const auto& b) {
        const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
        return x*x + y*y + z*z;
    };
    const auto& poses = result->positions;
    float max_change = 0;
    float max_normal_change = 0;
    std::size_t verified_normals = 0;
    for (std::size_t i = 1; i < n; ++i) {
        const float before = distance_squared(poses[8*n], poses[8*n+i]);
        const float after = distance_squared(poses[28*n], poses[28*n+i]);
        max_change = std::max(max_change, std::abs(after - before));
        if (geometry->vertices[i].normal) {
            ++verified_normals;
            const auto& before_normal = result->normals[8*n+i];
            const auto& after_normal = result->normals[28*n+i];
            // Rotation plus blended weights must not add bone translations to a direction.
            CHECK_TRUE(distance_squared(after_normal, std::array<float, 3>{}) <= 1.01f);
            max_normal_change = std::max(max_normal_change, distance_squared(before_normal, after_normal));
        }
    }
    CHECK_TRUE(max_change > 0.0001f);
    CHECK_TRUE(verified_normals > 0 && max_normal_change > 0.001f);
}

OPENUSM_TEST(PcanimChannelsCorpus, ik_arms_independently_move_venom_carnage_and_eddie_sr) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the IK arm playback controls");
    using namespace openusm::format;
    for (const auto* filename : {"VENOM.PCPACK","CH_VWR_CARNAGE.PCPACK","CH_VWR_EDDIE_BROCK_SR.PCPACK"}) {
        const auto pack = openusm::fs::read_file(std::string(root)+"/"+filename);
        CHECK_OK(pack,filename);
        const auto directory = parse_pcpack_directory(pack->data(),pack->size());
        CHECK_OK(directory,"IK arms pack directory");
        const auto mesh = corpus_row(*pack,*directory,2), bank = corpus_row(*pack,*directory,8),
                   skeleton = corpus_row(*pack,*directory,11);
        CHECK_EQ(mesh.second,skeleton.second);
        const auto model = parse_pcmesh(mesh.first.data,mesh.first.size);
        CHECK_OK(model,"IK arms PCMESH");
        const auto geometry = decode_pcmesh_mesh(mesh.first.data,mesh.first.size,*model,0);
        CHECK_OK(geometry,"IK arms vertices");
        const auto build = [&](PcmeshBytes bytes) {
            return build_pcanim_preview(bytes,0,skeleton.first,mesh.first,model->meshes[0],*geometry);
        };
        const auto full = build(bank.first);
        CHECK_OK(full,filename);
        CHECK_TRUE(full->ik_arms && full->torso_head && full->ik_legs);
        CHECK_EQ(full->upper_spine.size(),full->frames);
        CHECK_EQ(full->head.size(),full->frames);
        const auto parsed = parse_pcanim(bank.first.data,bank.first.size);
        CHECK_OK(parsed,"IK arms PCANIM");
        const auto& descriptors = parsed->clips.front().directories[0].components;
        // The three corpus controls have active torso, legs, then arm IK.
        CHECK_TRUE(descriptors.size() > 2 && descriptors[2].bounds.size >= 24);
        const auto offset = descriptors[2].bounds.offset;
        CHECK_EQ(bank.first.data[offset],0x0fu);
        std::vector<std::uint8_t> disabled(bank.first.data,bank.first.data+bank.first.size);
        disabled[offset+1] |= 1u;
        const auto partial = build({disabled.data(),disabled.size()});
        CHECK_OK(partial,"unsupported arm track preserves torso and legs");
        CHECK_TRUE(!partial->ik_arms && partial->torso_head && partial->ik_legs);
        CHECK_EQ(full->positions.size(),partial->positions.size());
        const auto n = geometry->vertices.size();
        const auto mid = full->frames/2*n;
        std::size_t moved = 0;
        for (std::size_t i = 0; i < n; ++i) {
            float difference = 0;
            for (std::size_t axis = 0; axis < 3; ++axis) {
                difference += std::abs((full->positions[mid+i][axis]-partial->positions[mid+i][axis]) -
                                       (full->positions[i][axis]-partial->positions[i][axis]));
            }
            if (difference > 0.0001f) ++moved;
        }
        CHECK_TRUE(moved > 0 && moved < n);
        if (std::string_view(filename) == "CH_VWR_CARNAGE.PCPACK") {
            // Short bind edges used to span the detached wrist in cng_idl.
            const auto distance = [](const auto& a, const auto& b) {
                return std::hypot(a[0]-b[0],a[1]-b[1],a[2]-b[2]);
            };
            CHECK_EQ(full->frames,std::size_t{60});
            float longest = 0;
            for (std::size_t i = 0; i < geometry->indices.size(); i += 3) {
                for (std::size_t edge = 0; edge < 3; ++edge) {
                    const auto a = geometry->indices[i+edge];
                    const auto b = geometry->indices[i+(edge+1)%3];
                    const auto bind = distance(geometry->vertices[a].position,geometry->vertices[b].position);
                    if (bind < 0.005f || bind > 0.06f) continue;
                    longest = std::max(longest,distance(full->positions[18*n+a],full->positions[18*n+b]));
                }
            }
            CHECK_TRUE(longest > 0.005f && longest < 0.20f);
        }
    }
}

OPENUSM_TEST(PcanimChannelsCorpus, generic_rhino_and_eddie_clips_skin_the_mesh) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for Generic playback");
    using namespace openusm::format;
    struct Sample { const char* model; const char* source; const char* name; std::size_t clip; };
    for (const auto& sample : {
            Sample{"CH_VWR_RHINO.PCPACK","CH_VWR_RHINO.PCPACK","rhinoidl",5},
            Sample{"CH_VWR_RHINO.PCPACK","S04_RHINO_PHASE1.PCPACK","rhinoroar",6},
            Sample{"CH_VWR_EDDIE_BROCK.PCPACK","CH_VWR_EDDIE_BROCK.PCPACK","eb_idl",0}}) {
        const auto model = openusm::fs::read_file(std::string(root)+"/"+sample.model);
        const auto source = openusm::fs::read_file(std::string(root)+"/"+sample.source);
        CHECK_OK(model,sample.model);
        CHECK_OK(source,sample.source);
        const auto model_directory = parse_pcpack_directory(model->data(),model->size());
        const auto bank_directory = parse_pcpack_directory(source->data(),source->size());
        CHECK_OK(model_directory,"Generic model directory");
        CHECK_OK(bank_directory,"Generic bank directory");
        const auto mesh = corpus_row(*model,*model_directory,2);
        const auto skeleton = corpus_row(*model,*model_directory,11);
        const auto bank = corpus_row(*source,*bank_directory,8);
        CHECK_EQ(mesh.second,skeleton.second);
        const auto parsed = parse_pcmesh(mesh.first.data,mesh.first.size);
        CHECK_OK(parsed,"Generic PCMESH");
        const auto geometry = decode_pcmesh_mesh(mesh.first.data,mesh.first.size,*parsed,0);
        CHECK_OK(geometry,"Generic vertices");
        const auto preview = build_pcanim_preview(bank.first,sample.clip,skeleton.first,mesh.first,
                                                   parsed->meshes[0],*geometry);
        CHECK_OK(preview,sample.name);
        CHECK_EQ(preview->clip_name,sample.name);
        CHECK_TRUE(preview->generic && preview->frames >= 30 && preview->influenced_vertices > 0);
        const auto n = geometry->vertices.size();
        CHECK_EQ(preview->positions.size(),preview->frames*n);
        float moved = 0;
        for (std::size_t i = 0; i < n; ++i) {
            const auto& a = preview->positions[i];
            const auto& b = preview->positions[(preview->frames/2)*n+i];
            moved = std::max(moved,std::hypot(a[0]-b[0],a[1]-b[1],a[2]-b[2]));
        }
        CHECK_TRUE(moved > 0.001f);
    }
}

OPENUSM_TEST(PcanimChannelsCorpus, arachno_arm_and_leg_tracks_each_deform_the_mesh) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the Arachno-Man limb playback control");
    using namespace openusm::format;
    const auto pack = openusm::fs::read_file(std::string(root) + "/CH_VWR_ARACHNO_MAN.PCPACK");
    CHECK_OK(pack, "explicit Arachno-Man viewer pack");
    const auto directory = parse_pcpack_directory(pack->data(), pack->size());
    CHECK_OK(directory, "Arachno-Man directory");
    const auto mesh = corpus_row(*pack, *directory, 2), bank = corpus_row(*pack, *directory, 8),
               skeleton = corpus_row(*pack, *directory, 11);
    CHECK_EQ(mesh.second, skeleton.second);
    const auto parsed = parse_pcmesh(mesh.first.data, mesh.first.size);
    CHECK_OK(parsed, "Arachno-Man PCMESH");
    const auto geometry = decode_pcmesh_mesh(mesh.first.data, mesh.first.size, *parsed, 0);
    CHECK_OK(geometry, "Arachno-Man base positions and section mapping");
    const auto preview = build_pcanim_preview(bank.first, 0, skeleton.first, mesh.first,
                                              parsed->meshes[0], *geometry);
    CHECK_OK(preview, "combined torso, FK arms and IK legs");
    CHECK_TRUE(preview->torso_head && preview->fk_arms && preview->ik_legs);
    CHECK_EQ(preview->clip_name, "am_idl");
    CHECK_EQ(preview->frames, std::size_t{42});

    const auto anim = parse_pcanim(bank.first.data, bank.first.size);
    CHECK_OK(anim, "Arachno-Man PCANIM");
    const auto& clip = anim->clips.front();
    // Audit control for am_idl: IK legs and FK arms are ordinals 1 and 2 in both directories.
    CHECK_TRUE(clip.directories[0].components.size() > 2 && clip.directories[1].components.size() > 2);
    const auto desc = clip.directories[0].components[2].bounds;
    const auto stream = clip.directories[1].components[2].bounds;
    CHECK_TRUE(desc.size >= 4+24 && bank.first.data[desc.offset] == 0xff);
    const auto samples = decode_pcanim_channels(bank.first.data + stream.offset, stream.size,
        bank.first.data + desc.offset + 4, 24, preview->frames, (clip.header_words[13] & (1u << 17)) != 0);
    CHECK_OK(samples, "bounded FK stream");
    CHECK_EQ(samples->bits_consumed, std::size_t{1610});
    CHECK_EQ(crc_i32le(samples->values, 48), 0x9ba709cau);
    const auto leg_desc = clip.directories[0].components[1].bounds;
    const auto leg_stream = clip.directories[1].components[1].bounds;
    CHECK_TRUE(leg_desc.size >= 4+20 && bank.first.data[leg_desc.offset] == 0xf);
    const auto leg_samples = decode_pcanim_channels(bank.first.data + leg_stream.offset, leg_stream.size,
        bank.first.data + leg_desc.offset + 4, 20, preview->frames, (clip.header_words[13] & (1u << 17)) != 0);
    CHECK_OK(leg_samples, "bounded IK stream");
    CHECK_EQ(leg_samples->bits_consumed, std::size_t{868});
    CHECK_EQ(crc_i32le(leg_samples->values, 40), 0x6f23b6dcu);

    const auto n = geometry->vertices.size();
    CHECK_EQ(preview->positions.size(), n * preview->frames);
    const auto without_limb = [&](std::size_t offset) {
        std::vector<std::uint8_t> fallback(bank.first.data, bank.first.data + bank.first.size);
        fallback[offset+1] |= 1u;  // Outside the component's low-bit mask.
        return build_pcanim_preview({fallback.data(), fallback.size()}, 0, skeleton.first,
                                    mesh.first, parsed->meshes[0], *geometry);
    };
    const auto without_arms = without_limb(desc.offset);
    CHECK_OK(without_arms, "unsupported arms retain torso and legs");
    CHECK_TRUE(without_arms->torso_head && !without_arms->fk_arms && without_arms->ik_legs);
    const auto without_legs = without_limb(leg_desc.offset);
    CHECK_OK(without_legs, "unsupported legs retain torso and arms");
    CHECK_TRUE(without_legs->torso_head && without_legs->fk_arms && !without_legs->ik_legs);

    const auto check_deformation = [&](const PcanimPreview& partial) {
        CHECK_EQ(preview->positions.size(), partial.positions.size());
        std::size_t changed = 0, varied = 0;
        for (std::size_t i = 0; i < n; ++i) {
            const auto& a = preview->positions[30*n+i];
            const auto& b = partial.positions[30*n+i];
            const auto& c = preview->positions[8*n+i];
            const auto& d = partial.positions[8*n+i];
            float difference = 0, temporal = 0;
            for (std::size_t axis = 0; axis < 3; ++axis) {
                difference += std::abs(a[axis]-b[axis]);
                temporal += std::abs((a[axis]-b[axis])-(c[axis]-d[axis]));
            }
            if (difference > 0.00001f) ++changed;
            if (temporal > 0.00001f) ++varied;
        }
        CHECK_TRUE(changed > 0 && changed < n && varied > 0);
    };
    check_deformation(*without_arms);
    check_deformation(*without_legs);
}

OPENUSM_TEST(PcanimChannelsCorpus, pedestrian_poses_play_on_both_target_skeletons) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for pedestrian playback");
    using namespace openusm::format;
    const auto pack = openusm::fs::read_file(std::string(root) + "/CITY_ARENA.PCPACK");
    CHECK_OK(pack, "city arena pack");
    const auto directory = parse_pcpack_directory(pack->data(), pack->size());
    CHECK_OK(directory, "city arena directory");
    const auto bank = corpus_row(*pack, *directory, 8).first;
    const auto donor = corpus_row(*pack, *directory, 11, 6).first;
    for (const std::size_t row : {std::size_t{5}, std::size_t{7}}) {
        const auto [skeleton, identity] = corpus_row(*pack, *directory, 11, row);
        const auto entry = std::find_if(directory->tl_entries.begin(), directory->tl_entries.end(),
            [=](const auto& tl) { return tl.tl_type == 2 && tl.name_hash == identity && tl.payload_size; });
        CHECK_TRUE(entry != directory->tl_entries.end());
        const auto mesh = corpus_row(*pack, *directory, 2, entry->vector_index).first;
        const auto parsed = parse_pcmesh(mesh.data, mesh.size);
        CHECK_OK(parsed, "pedestrian PCMESH");
        const auto geometry = decode_pcmesh_mesh(mesh.data, mesh.size, *parsed, 0);
        CHECK_OK(geometry, "pedestrian geometry");
        const auto shared = build_pcanim_preview(bank, 0, skeleton, mesh, parsed->meshes[0],
                                                 *geometry, donor, true);
        CHECK_OK(shared, "shared walk with target limb proportions");
        CHECK_TRUE(shared->pedestrian);
        CHECK_EQ(shared->clip_name, "pedtl_walk");
        CHECK_EQ(shared->frames, std::size_t{36});
        CHECK_EQ(shared->animated_bones, std::size_t{21});
        CHECK_EQ(shared->upper_spine.size(), shared->frames);
        // SPINE1 origin from the isolated PC matrix consumer at frame 18.
        const auto expected = row == 5 ? std::array{0.00300206f, 0.25259140f, -0.02141104f}
                                       : std::array{0.00277911f, 0.29315841f, -0.01672273f};
        for (std::size_t axis = 0; axis < expected.size(); ++axis)
            CHECK_TRUE(std::abs(shared->upper_spine[18][axis]-expected[axis]) < 0.00001f);
        const auto vertices = geometry->vertices.size();
        CHECK_EQ(shared->positions.size(), vertices * shared->frames);
        CHECK_EQ(shared->normals.size(), shared->positions.size());
        std::size_t moved = 0;
        for (std::size_t i = 0; i < vertices; ++i) {
            const auto& a = shared->positions[i];
            const auto& b = shared->positions[(shared->frames/2)*vertices+i];
            CHECK_TRUE(std::isfinite(a[0]) && std::isfinite(a[1]) && std::isfinite(a[2]));
            if (std::hypot(a[0]-b[0],a[1]-b[1],a[2]-b[2]) > 0.001f) ++moved;
        }
        CHECK_TRUE(moved > vertices/2);
        CHECK_TRUE(!build_pcanim_preview(bank, 0, skeleton, mesh, parsed->meshes[0], *geometry));
        const auto direct = build_pcanim_preview(bank, 11, skeleton, mesh, parsed->meshes[0], *geometry);
        if (row == 7) {
            CHECK_OK(direct, "male-specific clap");
            CHECK_EQ(direct->clip_name, "pedtl_clap");
        } else {
            CHECK_TRUE(!direct);
        }
    }
}

OPENUSM_TEST(PcanimChannelsCorpus, carry_clip_exposes_its_arm_layer) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the carry arm-layer control");
    using namespace openusm::format;
    const auto model_pack = openusm::fs::read_file(std::string(root) + "/CH_VWR_ULTIMATE_SPIDERMAN_VWR.PCPACK");
    const auto rig_pack = openusm::fs::read_file(std::string(root) + "/GAME.PCPACK");
    const auto clip_pack = openusm::fs::read_file(std::string(root) + "/PK_PN01_HANGER.PCPACK");
    CHECK_OK(model_pack, "Spider-Man viewer pack");
    CHECK_OK(rig_pack, "Spider-Man skeleton pack");
    CHECK_OK(clip_pack, "carry mission pack");
    const auto model_dir = parse_pcpack_directory(model_pack->data(), model_pack->size());
    const auto rig_dir = parse_pcpack_directory(rig_pack->data(), rig_pack->size());
    const auto clip_dir = parse_pcpack_directory(clip_pack->data(), clip_pack->size());
    CHECK_OK(model_dir, "model directory");
    CHECK_OK(rig_dir, "rig directory");
    CHECK_OK(clip_dir, "clip directory");
    const auto mesh = corpus_row(*model_pack, *model_dir, 2).first;
    const auto skeleton = corpus_row(*rig_pack, *rig_dir, 11, 2).first;
    const auto bank = corpus_row(*clip_pack, *clip_dir, 8).first;
    const auto parsed = parse_pcmesh(mesh.data, mesh.size);
    CHECK_OK(parsed, "Spider-Man mesh");
    const auto geometry = decode_pcmesh_mesh(mesh.data, mesh.size, *parsed, 0);
    CHECK_OK(geometry, "Spider-Man geometry");
    const auto preview = build_pcanim_preview(bank, 12, skeleton, mesh, parsed->meshes[0], *geometry);
    CHECK_OK(preview, "carry arm layer over bind body");
    CHECK_TRUE(preview->partial_pose && preview->fk_arms && !preview->torso_head);
    CHECK_EQ(preview->frames, std::size_t{1});
    CHECK_EQ(preview->clip_name, "usmcarry");
    CHECK_TRUE(preview->auxiliary_pose);
    CHECK_TRUE(preview->influenced_vertices > 0);
    std::size_t changed = 0;
    for (std::size_t i = 0; i < geometry->vertices.size(); ++i) {
        const auto& a = preview->positions[i];
        const auto& b = geometry->vertices[i].position;
        CHECK_TRUE(std::isfinite(a[0]) && std::isfinite(a[1]) && std::isfinite(a[2]));
        if (std::hypot(a[0]-b[0],a[1]-b[1],a[2]-b[2]) > 0.001f) ++changed;
    }
    CHECK_TRUE(changed > 0 && changed < geometry->vertices.size());
}

namespace {

// Synthetic type 0x10000 camera clip: two frames, every channel with
// descriptor 0xC0 (frame-1 width index 3), wide quantizer.
std::vector<std::uint8_t> camera_clip(std::uint32_t mask, float scale,
                                      const std::vector<std::array<std::int32_t,2>>& channels) {
    std::vector<std::uint8_t> clip(0x50,0);
    const auto put = [&](std::size_t at, std::uint32_t v) { std::memcpy(clip.data()+at,&v,4); };
    put(0,0x100c3010u);
    put(0x2c,0x10000u);
    put(0x40,mask|(2u<<16));
    std::uint32_t scale_bits = 0;
    std::memcpy(&scale_bits,&scale,4);
    put(0x44,scale_bits);
    const std::size_t relative = (channels.size()+3)&~std::size_t{3};
    put(0x48,static_cast<std::uint32_t>(relative));
    clip.resize(0x50+relative,0);
    for (std::size_t i = 0; i < channels.size(); ++i) clip[0x50+i] = 0xc0;
    Bits wire;
    for (std::size_t frame = 0; frame < 2; ++frame)
        for (const auto& channel : channels) {
            const auto v = channel[frame];
            const auto magnitude = static_cast<std::uint32_t>(v < 0 ? -v : v);
            wire.append((magnitude<<1)|(v < 0 ? 1u : 0u),31);
        }
    clip.insert(clip.end(),wire.bytes.begin(),wire.bytes.end());
    return clip;
}

openusm::format::PcmeshBytes view(const std::vector<std::uint8_t>& clip) {
    return {clip.data(),clip.size()};
}

}  // namespace

// Mask 3 (pose + first lens channel), as in PK_LM_STORM_RACES: the decoder
// reads seven channels, the lens scalar is channel 6 and lands in
// field_of_view, and the absent second lens channel stays 0. The scale is
// negative like every corpus camera clip and simply negates each sample.
OPENUSM_TEST(PcanimCamera, mask3_decodes_pose_and_field_of_view_only) {
    using namespace openusm::format;
    // frame0 = sample*scale/4096, frame1 delta = sample*scale/1024.
    const auto clip = camera_clip(3u,-1.0f,{{0,0},{0,0},{0,0},
        {-40960,-1024},{8192,0},{0,2048},{-3072,-256}});
    const auto samples = decode_pcanim_camera(view(clip));
    CHECK_OK(samples,"mask 3 camera");
    CHECK_EQ(samples->size(),std::size_t{2});
    const auto& a = samples->front();
    const auto& b = samples->back();
    CHECK_EQ(a.position[0],10.0f);
    CHECK_EQ(a.position[1],-2.0f);
    CHECK_EQ(a.position[2],0.0f);
    CHECK_EQ(a.rotation[3],1.0f);
    CHECK_EQ(a.field_of_view,0.75f);
    CHECK_EQ(a.far_plane,0.0f);
    CHECK_EQ(b.position[0],11.0f);
    CHECK_EQ(b.position[2],-2.0f);
    CHECK_EQ(b.field_of_view,1.0f);
    CHECK_EQ(b.far_plane,0.0f);
    const auto mask = pcanim_camera_channels(view(clip));
    CHECK_OK(mask,"mask 3 channels");
    CHECK_EQ(*mask,3u);
}

// Channel order follows the set bits (PC 0x5F3990): with bit 1 clear the
// bit-2 scalar is channel 6 and lands in far_plane, not field_of_view.
OPENUSM_TEST(PcanimCamera, mask5_puts_its_single_lens_channel_in_far_plane) {
    using namespace openusm::format;
    const auto clip = camera_clip(5u,-1.0f,{{0,0},{0,0},{0,0},{0,0},{0,0},{0,0},{-819200,0}});
    const auto samples = decode_pcanim_camera(view(clip));
    CHECK_OK(samples,"mask 5 camera");
    CHECK_EQ(samples->front().far_plane,200.0f);
    CHECK_EQ(samples->front().field_of_view,0.0f);
}

// Without bit 0 no pose is stored: the lens channel is channel 0 and the
// transform stays at its defaults.
OPENUSM_TEST(PcanimCamera, lens_only_mask_leaves_the_pose_undriven) {
    using namespace openusm::format;
    const auto clip = camera_clip(6u,-1.0f,{{-3072,0},{-819200,0}});
    const auto samples = decode_pcanim_camera(view(clip));
    CHECK_OK(samples,"mask 6 camera");
    CHECK_EQ(samples->front().field_of_view,0.75f);
    CHECK_EQ(samples->front().far_plane,200.0f);
    CHECK_EQ(samples->front().position[0],0.0f);
    CHECK_EQ(samples->front().rotation[3],0.0f);
}

// Bit 3 is a publish gate in the update (0x5F5E30), not a stored channel:
// masks 7 and 0xF decode the same eight channels to the same samples.
OPENUSM_TEST(PcanimCamera, bit3_does_not_change_the_decoded_channels) {
    using namespace openusm::format;
    const std::vector<std::array<std::int32_t,2>> channels{{100,3},{-200,0},{50,-7},
        {-40960,-1024},{8192,5},{12,2048},{-3072,-256},{-819200,1024}};
    const auto seven = decode_pcanim_camera(view(camera_clip(7u,-1.0f,channels)));
    const auto fifteen = decode_pcanim_camera(view(camera_clip(15u,-1.0f,channels)));
    CHECK_OK(seven,"mask 7 camera");
    CHECK_OK(fifteen,"mask 15 camera");
    CHECK_EQ(seven->size(),fifteen->size());
    for (std::size_t i = 0; i < seven->size(); ++i) {
        CHECK_TRUE((*seven)[i].position == (*fifteen)[i].position);
        CHECK_TRUE((*seven)[i].rotation == (*fifteen)[i].rotation);
        CHECK_EQ((*seven)[i].field_of_view,(*fifteen)[i].field_of_view);
        CHECK_EQ((*seven)[i].far_plane,(*fifteen)[i].far_plane);
    }
    CHECK_EQ(fifteen->front().far_plane,200.0f);
    CHECK_EQ(*pcanim_camera_channels(view(camera_clip(15u,-1.0f,channels))),15u);
}

// A clip with no stored channel group has nothing to play.
OPENUSM_TEST(PcanimCamera, empty_mask_is_rejected) {
    using namespace openusm::format;
    const auto samples = decode_pcanim_camera(view(camera_clip(8u,-1.0f,{})));
    CHECK_FALSE(samples.has_value());
    CHECK_EQ(samples.error(),Error::ValidationFailed);
}

// Census of every scene-stream camera clip (kind 0x10000) in the PC corpus:
// the low flag bits at +0x40 select the channel groups (PC 0x5F20C0), so a
// decoder that only accepts one mask silently drops whole cutscenes.
OPENUSM_TEST(PcanimChannelsCorpus, every_scene_camera_clip_decodes) {
    const char* root_env = std::getenv("OPENUSM_CORPUS");
    if (!root_env || !*root_env) SKIP_AT("set OPENUSM_CORPUS for the scene camera census");
    using namespace openusm::format;
    const std::filesystem::path root = root_env;
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(root))
        if (entry.path().extension() == ".PCPACK") files.push_back(entry.path());
    const auto scnanims = root.parent_path()/"SCNANIMS_PC.PAK";
    if (std::filesystem::exists(scnanims)) files.push_back(scnanims);
    std::sort(files.begin(),files.end());
    std::size_t cameras = 0, decoded = 0, negative_scale = 0;
    std::map<std::uint32_t,std::size_t> masks, failures, lens_checked;
    for (const auto& path : files) {
        const auto bytes = openusm::fs::read_file(path.string());
        if (!bytes) continue;
        const auto dir = parse_pcpack_directory(bytes->data(),bytes->size());
        if (!dir) continue;
        for (const auto& row : dir->tl_entries) {
            if (row.tl_type != 10 || !row.payload_size) continue;
            const auto view = pcpack_payload_view(bytes->data(),bytes->size(),row);
            if (!view) continue;
            const auto stream = parse_scene_stream(view->data,view->size);
            if (!stream) continue;
            for (const auto& packet : stream->packets)
                for (const auto& clip : packet.clips) {
                    if (clip.kind != kSceneClipCamera) continue;
                    const PcmeshBytes bytes_of{view->data+clip.offset,clip.size};
                    const openusm::ByteReader reader(bytes_of.data,bytes_of.size);
                    const auto flags = reader.u32_at(0x40);
                    const auto scale = reader.u32_at(0x44);
                    if (!flags || !scale) continue;
                    ++cameras;
                    const auto mask = *flags & 0xffffu;
                    ++masks[mask];
                    if (*scale & 0x80000000u) ++negative_scale;
                    const auto samples = decode_pcanim_camera(bytes_of);
                    if (!samples) {
                        if (failures[mask]++ < 3)
                            std::printf("    [camera] %s flags %08X size %zu rel %08X: %s\n",
                                        path.filename().string().c_str(),*flags,clip.size,
                                        reader.u32_at(0x48).value_or(0),openusm::to_string(samples.error()));
                        continue;
                    }
                    ++decoded;
                    CHECK_EQ(samples->size(),static_cast<std::size_t>(*flags>>16));
                    const auto channels = pcanim_camera_channels(bytes_of);
                    CHECK_OK(channels,"camera channel mask");
                    // An absent lens channel is reported as 0: the retail
                    // update leaves that pose field to its caller.
                    for (const auto& s : *samples) {
                        if (!(*channels & 2u)) CHECK_EQ(s.field_of_view,0.0f);
                        if (!(*channels & 4u)) CHECK_EQ(s.far_plane,0.0f);
                    }
                    ++lens_checked[mask];
                }
        }
    }
    std::printf("    [camera] clips=%zu decoded=%zu negative_scale=%zu\n",cameras,decoded,negative_scale);
    for (const auto& [mask,n] : masks)
        std::printf("    [camera] flags&0xFFFF %04X x%zu failed=%zu\n",mask,n,failures[mask]);
    CHECK_TRUE(cameras > 0);
    CHECK_EQ(decoded,cameras);
}

namespace {

using RootMatrix = std::array<float, 16>;

RootMatrix root_matrix(float yaw_radians, std::array<float, 3> p) {
    // Row-vector rotation about +Y followed by a translation row.
    const float c = std::cos(yaw_radians), s = std::sin(yaw_radians);
    return {c,0,-s,0, 0,1,0,0, s,0,c,0, p[0],p[1],p[2],1};
}

RootMatrix root_product(const RootMatrix& a, const RootMatrix& b) {
    RootMatrix out{};
    for (std::size_t i = 0; i < 4; ++i)
        for (std::size_t j = 0; j < 4; ++j)
            for (std::size_t k = 0; k < 4; ++k) out[i*4+j] += a[i*4+k]*b[k*4+j];
    return out;
}

bool root_close(const RootMatrix& a, const RootMatrix& b, float tolerance) {
    for (std::size_t i = 0; i < a.size(); ++i)
        if (!(std::abs(a[i]-b[i]) <= tolerance)) return false;
    return true;
}

// Heading of the root's +Z axis (row 2) in the XZ plane, degrees.
float root_yaw_degrees(const RootMatrix& m) {
    return std::atan2(m[8], m[10]) * 57.2957795f;
}

}  // namespace

OPENUSM_TEST(PcanimRootMotion, delta_moves_previous_onto_current_and_wraps_through_the_end_pose) {
    using namespace openusm::format;
    const RootMatrix identity = root_matrix(0, {});
    const auto previous = root_matrix(0.3f, {1, 0, 2});
    const auto current = root_matrix(0.8f, {1.5f, 0.25f, 3});
    // 0x5FF018: the actor update actor' = delta * actor reproduces the
    // absolute track when the actor started on it.
    const auto delta = pcanim_root_delta(previous, current);
    CHECK_TRUE(root_close(root_product(delta, previous), current, 1e-5f));
    CHECK_TRUE(root_close(pcanim_root_delta(current, current), identity, 1e-5f));
    // 0x5FEF3A: across a wrap the remaining end segment and the new loop's
    // progress (from an identity start) are both applied.
    const auto end = root_matrix(1.0f, {2, 0, 4});
    const auto wrapped = pcanim_root_wrap_delta(previous, end, current);
    CHECK_TRUE(root_close(root_product(wrapped, previous), root_product(current, end), 1e-5f));
    CHECK_TRUE(root_close(pcanim_root_wrap_delta(previous, end, identity), pcanim_root_delta(previous, end), 1e-5f));
}

OPENUSM_TEST(PcanimChannelsCorpus, spider_man_fakeroot_is_translation_root_motion_and_not_the_attack_yaw) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for Spider-Man's fakeroot track");
    using namespace openusm::format;
    const auto load = [&](const char* filename) {
        auto image = openusm::fs::read_file(std::string(root) + "/" + filename);
        CHECK_OK(image, filename);
        return std::move(*image);
    };
    const auto directory = [](const auto& image) {
        const auto parsed = parse_pcpack_directory(image.data(), image.size());
        CHECK_OK(parsed, "PCPACK directory");
        return *parsed;
    };
    // The viewer's pairing: GAME's ultimate_spiderman PCSKEL, the gameplay
    // pack's mesh and its 195-clip bank (skeleton identity 0x1189AB87).
    const auto game = load("GAME.PCPACK");
    const auto hero = load("ULTIMATE_SPIDERMAN.PCPACK");
    const auto game_directory = directory(game);
    const auto hero_directory = directory(hero);
    const auto skeleton_row = std::find_if(game_directory.tl_entries.begin(), game_directory.tl_entries.end(),
        [](const auto& row) {
            return row.tl_type == 11 && row.name_hash == openusm::retail_hash("ultimate_spiderman") && row.payload_size;
        });
    CHECK_TRUE(skeleton_row != game_directory.tl_entries.end());
    const auto skeleton = corpus_row(game, game_directory, 11, skeleton_row->vector_index).first;
    const auto mesh = corpus_row(hero, hero_directory, 2).first;
    const auto bank = corpus_row(hero, hero_directory, 8).first;
    const auto clips = parse_pcanim(bank.data, bank.size);
    CHECK_OK(clips, "Spider-Man bank");
    CHECK_EQ(clips->clips.size(), std::size_t{195});
    const auto model = parse_pcmesh(mesh.data, mesh.size);
    CHECK_OK(model, "Spider-Man mesh");
    const auto geometry = decode_pcmesh_mesh(mesh.data, mesh.size, *model, 0);
    CHECK_OK(geometry, "Spider-Man geometry");
    const std::size_t n = geometry->vertices.size();
    const PcanimClipIndex index(*clips);
    const auto clip_of = [&](const char* name) {
        const auto& matches = index.by_name(name);
        CHECK_EQ(matches.size(), std::size_t{1});
        return matches.front();
    };
    const RootMatrix identity = root_matrix(0, {});

    // Population: every clip carries the six-channel transform plus the
    // scalar, and every track starts on identity, which is what the wrap
    // formula of GetPose (0x5FEF3A) assumes.
    std::size_t rotating = 0;
    for (std::size_t clip = 0; clip < clips->clips.size(); ++clip) {
        const auto preview = build_pcanim_preview(bank, clip, skeleton, mesh, model->meshes[0], *geometry);
        CHECK_OK(preview, std::string(clips->clips[clip].name.text()));
        CHECK_EQ(preview->fakeroot.size(), preview->frames);
        CHECK_EQ(preview->fakeroot_scalar.size(), preview->frames);
        CHECK_TRUE(preview->fakeroot_end.has_value());
        CHECK_TRUE(root_close(preview->fakeroot.front(), identity, 1e-4f));
        float most = 0;
        for (const auto& frame : preview->fakeroot) most = std::max(most, std::abs(root_yaw_degrees(frame)));
        if (most > 30.0f) ++rotating;
    }
    CHECK_TRUE(rotating >= 10);  // turns, swing entries, wall-run jumps

    // Positive control: a swing entry turns the root a quarter turn.
    {
        const auto preview = build_pcanim_preview(bank, clip_of("usmswingenterlt"), skeleton, mesh,
                                                  model->meshes[0], *geometry);
        CHECK_OK(preview, "usmswingenterlt");
        CHECK_TRUE(std::abs(std::abs(root_yaw_degrees(preview->fakeroot.back())) - 90.0f) < 2.0f);
    }

    // The hypothesis that the fakeroot carries the attack clips' body yaw is
    // FALSE: their root never rotates, it only steps forward.
    for (const char* name : {"usmpch_1","usmpch_2","usmpch_3","usmpch_4","usmpch_5",
                             "usmkck_1","usmkck_2","usmkck_3","usmkck_4","usmkck_5"}) {
        const auto preview = build_pcanim_preview(bank, clip_of(name), skeleton, mesh, model->meshes[0], *geometry);
        CHECK_OK(preview, name);
        for (const auto& frame : preview->fakeroot) CHECK_MSG(std::abs(root_yaw_degrees(frame)) < 1.0f, name);
        float forward = 0;
        for (const auto& frame : preview->fakeroot) forward = std::max(forward, frame[14]);
        CHECK_MSG(forward > 0.25f, name);
        // A one-shot clip's end pose is its last sample.
        CHECK_MSG(root_close(preview->fakeroot.back(), *preview->fakeroot_end, 0.01f), name);
    }

    // The attack yaw lives in the skinned pose itself: a least-squares yaw
    // of the frame-0 vertices against the bind pose differs by more than
    // 90 degrees between usmpch_1 and usmpch_2, with identity roots.
    const auto pose_yaw = [&](const PcanimPreview& preview, std::size_t frame) {
        std::array<double, 2> bind_centre{}, pose_centre{};
        for (std::size_t i = 0; i < n; ++i) {
            const auto& b = geometry->vertices[i].position;
            const auto& p = preview.positions[frame*n+i];
            bind_centre[0] += static_cast<double>(b[0]); bind_centre[1] += static_cast<double>(b[2]);
            pose_centre[0] += static_cast<double>(p[0]); pose_centre[1] += static_cast<double>(p[2]);
        }
        const double count = static_cast<double>(n);
        double c = 0, s = 0;
        for (std::size_t i = 0; i < n; ++i) {
            const auto& b = geometry->vertices[i].position;
            const auto& p = preview.positions[frame*n+i];
            const double bx = static_cast<double>(b[0])-bind_centre[0]/count;
            const double bz = static_cast<double>(b[2])-bind_centre[1]/count;
            const double px = static_cast<double>(p[0])-pose_centre[0]/count;
            const double pz = static_cast<double>(p[2])-pose_centre[1]/count;
            c += bx*px + bz*pz;
            s += bz*px - bx*pz;
        }
        return static_cast<float>(std::atan2(s, c) * 57.29577951308232);
    };
    const auto punch_1 = build_pcanim_preview(bank, clip_of("usmpch_1"), skeleton, mesh, model->meshes[0], *geometry);
    const auto punch_2 = build_pcanim_preview(bank, clip_of("usmpch_2"), skeleton, mesh, model->meshes[0], *geometry);
    CHECK_OK(punch_1, "usmpch_1");
    CHECK_OK(punch_2, "usmpch_2");
    const float turn = std::remainder(pose_yaw(*punch_2, 0) - pose_yaw(*punch_1, 0), 360.0f);
    std::printf("SPIDERMAN_ATTACK_POSE_YAW usmpch_1=%.1f usmpch_2=%.1f difference=%.1f\n",
                static_cast<double>(pose_yaw(*punch_1, 0)), static_cast<double>(pose_yaw(*punch_2, 0)),
                static_cast<double>(turn));
    CHECK_TRUE(std::abs(turn) > 90.0f);
    CHECK_TRUE(root_close(punch_1->fakeroot.front(), punch_2->fakeroot.front(), 1e-4f));

    // usmrun: a looping clip whose root advances along +Z only, while the
    // skinned body stays in place (the pose is root-relative).
    const auto run = build_pcanim_preview(bank, clip_of("usmrun"), skeleton, mesh, model->meshes[0], *geometry);
    CHECK_OK(run, "usmrun");
    CHECK_TRUE(run->looping);
    for (std::size_t f = 1; f < run->frames; ++f) {
        CHECK_TRUE(run->fakeroot[f][14] > run->fakeroot[f-1][14]);
        CHECK_TRUE(std::abs(run->fakeroot[f][12]) < 0.05f && std::abs(run->fakeroot[f][13]) < 0.05f);
        CHECK_TRUE(std::abs(root_yaw_degrees(run->fakeroot[f])) < 1.0f);
    }
    CHECK_TRUE(run->fakeroot.back()[14] > 6.0f);
    // AE_Floor_Offset: over the 0.78 m at which the scripts put their marks.
    for (const float above : run->fakeroot_scalar) CHECK_TRUE(std::abs(above - 0.78223f) < 1e-4f);
    // The loop's end pose is one sample step past the last frame.
    const float step = run->fakeroot.back()[14] - run->fakeroot[run->frames-2][14];
    CHECK_TRUE(std::abs((*run->fakeroot_end)[14] - run->fakeroot.back()[14] - step) < 0.05f);
    const auto centre_z = [&](std::size_t frame) {
        double z = 0;
        for (std::size_t i = 0; i < n; ++i) z += static_cast<double>(run->positions[frame*n+i][2]);
        return z / static_cast<double>(n);
    };
    CHECK_TRUE(std::abs(centre_z(run->frames-1) - centre_z(0)) < 0.5);
    // Chaining the per-frame deltas from an identity actor reproduces the
    // absolute track, and the wrap delta covers the end segment.
    RootMatrix actor = identity;
    for (std::size_t f = 1; f < run->frames; ++f)
        actor = root_product(pcanim_root_delta(run->fakeroot[f-1], run->fakeroot[f]), actor);
    CHECK_TRUE(root_close(actor, run->fakeroot.back(), 1e-3f));
    const auto wrap = pcanim_root_wrap_delta(run->fakeroot.back(), *run->fakeroot_end, run->fakeroot.front());
    CHECK_TRUE(std::abs(wrap[14] - step) < 0.05f);
}

// S11: Venom's arm over his run (VenCarry) is posed by IK alone, with helpers
// beside it that used to pass for the whole pose.
OPENUSM_TEST(PcanimChannelsCorpus, venom_carry_clip_exposes_its_ik_arm) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for Venom's carry clip");
    using namespace openusm::format;
    const auto body = openusm::fs::read_file(std::string(root) + "/VENOM.PCPACK");
    const auto mission = openusm::fs::read_file(std::string(root) + "/PK_S11_DEFEND_SABLE.PCPACK");
    CHECK_OK(body, "Venom's pack");
    CHECK_OK(mission, "S11's pack");
    const auto body_dir = parse_pcpack_directory(body->data(), body->size());
    const auto mission_dir = parse_pcpack_directory(mission->data(), mission->size());
    CHECK_OK(body_dir, "Venom's directory");
    CHECK_OK(mission_dir, "S11's directory");
    const auto named = [&](std::uint8_t type) {
        const auto row = std::find_if(body_dir->tl_entries.begin(), body_dir->tl_entries.end(), [&](const auto& item) {
            return item.tl_type == type && item.name_hash == openusm::retail_hash("VENOM") && item.payload_size;
        });
        CHECK_TRUE(row != body_dir->tl_entries.end());
        return corpus_row(*body, *body_dir, type, row->vector_index).first;
    };
    const auto mesh = named(2), skeleton = named(11);
    const auto bank = corpus_row(*mission, *mission_dir, 8).first;
    const auto clips = parse_pcanim(bank.data, bank.size);
    const auto parsed = parse_pcmesh(mesh.data, mesh.size);
    CHECK_OK(clips, "S11's bank");
    CHECK_OK(parsed, "Venom's mesh");
    const auto geometry = decode_pcmesh_mesh(mesh.data, mesh.size, *parsed, 0);
    CHECK_OK(geometry, "Venom's geometry");
    const PcanimClipIndex index(*clips);  // found points into it
    const auto& found = index.by_name("vencarry");
    CHECK_EQ(found.size(), std::size_t{1});
    const auto preview = build_pcanim_preview(bank, found.front(), skeleton, mesh, parsed->meshes[0], *geometry);
    CHECK_OK(preview, "VenCarry");
    CHECK_TRUE(preview->partial_pose && preview->ik_arms && !preview->torso_head);
    CHECK_EQ(preview->left_prop.size(), preview->frames);
    // The hand that holds her, before him at the height of his chest.
    const auto& hand = preview->left_prop.front();
    CHECK_TRUE(std::abs(hand[12] + 0.764f) < 0.01f && std::abs(hand[13] - 0.695f) < 0.01f && std::abs(hand[14] - 1.163f) < 0.01f);
}

// The height over the floor each clip tells (AE_Floor_Offset, 0x4BCC50) and the
// trajectory of a generic skeleton, whose last frame the clip's constants repeat.
// Every limb of the Goblin and of the Beetle follows their clips, and their soles
// are where the clip says the floor is.
OPENUSM_TEST(PcanimChannelsCorpus, goblin_and_beetle_stand_on_their_own_legs) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the Goblin's legs");
    using namespace openusm::format;
    const std::array<std::array<const char*,3>,2> actors{{{"PK_S07_GG_VS_SPIDEY","green_goblin","gg_idle"},{"S06_BEETLE","beetle","btl_idl"}}};
    for (const auto& [file, name, idle] : actors) {
        const auto pack = openusm::fs::read_file(std::string(root)+"/"+file+".PCPACK");
        CHECK_OK(pack,file);
        const auto directory = parse_pcpack_directory(pack->data(),pack->size());
        CHECK_OK(directory,file);
        PcmeshBytes mesh, skeleton;
        std::vector<PcmeshBytes> banks;
        for (const auto& row : directory->tl_entries) {
            if (!row.payload_size) continue;
            const auto payload = pcpack_payload_view(pack->data(),pack->size(),row);
            if (!payload) continue;
            if (row.tl_type == 8) banks.push_back({payload->data,payload->size});
            if (row.name_hash != openusm::retail_hash(name)) continue;
            if (row.tl_type == 2) mesh = {payload->data,payload->size};
            if (row.tl_type == 11) skeleton = {payload->data,payload->size};
        }
        CHECK_TRUE(mesh.data && skeleton.data);
        const auto model = parse_pcmesh(mesh.data,mesh.size);
        CHECK_OK(model,name);
        const auto geometry = decode_pcmesh_mesh(mesh.data,mesh.size,*model,0);
        CHECK_OK(geometry,name);
        bool seen = false;
        for (const auto& bank : banks) {
            const auto clips = parse_pcanim(bank.data,bank.size);
            if (!clips) continue;
            for (std::size_t i = 0; i < clips->clips.size() && !seen; ++i) {
                if (clips->clips[i].name.text() != idle) continue;
                const auto clip = build_pcanim_preview(bank,i,skeleton,mesh,model->meshes[0],*geometry);
                CHECK_OK(clip,idle);
                CHECK_MSG(clip->ik_legs && clip->ik_arms && clip->auxiliary_pose,name);
                float low = 1e9f;
                for (std::size_t v = 0; v < geometry->vertices.size(); ++v) low = std::min(low,clip->positions[v][1]);
                CHECK_MSG(std::abs(low+*clip_floor_offset(*clip,0)) < 0.05f,name);
                seen = true;
            }
        }
        CHECK_MSG(seen,name);
    }
}

OPENUSM_TEST(PcanimChannelsCorpus, every_rhino_clip_tells_his_floor_and_his_way) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for Rhino's floor offset");
    using namespace openusm::format;
    const auto pack = openusm::fs::read_file(std::string(root)+"/S04_RHINO_PHASE1.PCPACK");
    CHECK_OK(pack,"S04_RHINO_PHASE1");
    const auto directory = parse_pcpack_directory(pack->data(),pack->size());
    CHECK_OK(directory,"S04_RHINO_PHASE1 directory");
    PcmeshBytes mesh, skeleton, bank;
    for (const auto& row : directory->tl_entries) {
        if (!row.payload_size) continue;
        const auto payload = pcpack_payload_view(pack->data(),pack->size(),row);
        if (!payload) continue;
        if (row.name_hash == openusm::retail_hash("rhino") && row.tl_type == 2) mesh = {payload->data,payload->size};
        if (row.name_hash == openusm::retail_hash("rhino") && row.tl_type == 11) skeleton = {payload->data,payload->size};
        if (row.tl_type == 8 && !bank.data) bank = {payload->data,payload->size};
    }
    CHECK_TRUE(mesh.data && skeleton.data && bank.data);
    const auto model = parse_pcmesh(mesh.data,mesh.size);
    CHECK_OK(model,"Rhino mesh");
    const auto geometry = decode_pcmesh_mesh(mesh.data,mesh.size,*model,0);
    CHECK_OK(geometry,"Rhino geometry");
    const auto clips = parse_pcanim(bank.data,bank.size);
    CHECK_OK(clips,"Rhino bank");
    std::size_t seen = 0;
    for (std::size_t i = 0; i < clips->clips.size(); ++i) {
        const std::string name(clips->clips[i].name.text());
        if (name.rfind("rhino",0) != 0) continue;
        const auto clip = build_pcanim_preview(bank,i,skeleton,mesh,model->meshes[0],*geometry);
        if (!clip || !clip->generic) continue;
        ++seen;
        CHECK_EQ(clip->fakeroot_scalar.size(),clip->frames);
        CHECK_EQ(clip->fakeroot.size(),clip->frames);
        CHECK_TRUE(clip->fakeroot_end.has_value());
        const auto& last = clip->fakeroot.back();
        const auto& end = *clip->fakeroot_end;
        CHECK_MSG(std::abs(last[14]-end[14]) < 0.5f && std::abs(last[12]-end[12]) < 0.1f,name);
        if (name == "rhinoidl") {
            float low = 1e9f;
            for (std::size_t v = 0; v < geometry->vertices.size(); ++v) low = std::min(low,clip->positions[v][1]);
            CHECK_TRUE(std::abs(low+*clip_floor_offset(*clip,0)) < 0.05f);  // his soles on the floor
            float bind = 1e9f;
            for (const auto& v : geometry->vertices) bind = std::min(bind,v.position[1]);
            CHECK_TRUE(bind+*clip_floor_offset(*clip,0) < -0.8f);  // the bind pose is no measure of it
        }
        if (name == "rhinodashpch") CHECK_TRUE(end[14] > 16.0f && end[14] < 17.0f);
    }
    CHECK_TRUE(seen >= 40);
}
