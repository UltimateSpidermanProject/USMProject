// ai_interaction_data (type 58) unmash walk. Synthetic fixtures test the
// walker; the corpus test is the evidence (reference 13).
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "format/ai_interaction.h"
#include "format/pcpack_directory.h"
#include "test_harness.h"

using namespace openusm::format;

namespace {

void put32(std::vector<std::uint8_t>& b, std::size_t at, std::uint32_t v) {
    if (b.size() < at + 4) b.resize(at + 4, 0);
    std::memcpy(b.data() + at, &v, 4);
}

// Header + two anim records (0x92 with an enum key, 0x91 without), one
// sound, one strength test and one attach node whose bone is "AB". Offsets
// derived by hand from the read sizes in ai_interaction.h:
//   0xA8 hdr, 0xA8 ptrs(2) -> 0xB0, 0x92 rec -> 0xC0, 0x93 key -> 0xC8,
//   0x91 rec -> 0xD4, sound ptr -> 0xD8, sound -> 0xEC, test ptr -> 0xF0,
//   test -> 0x10C, attach -> 0x120, node ptr -> 0x124, node -> 0x14C,
//   "AB\0" -> 0x14F, align 4 -> 0x150.
std::vector<std::uint8_t> fixture() {
    std::vector<std::uint8_t> b(0x150, 0);
    put32(b, 0x20, 2); put32(b, 0x24, 0x37000000u);  // anim mVector
    put32(b, 0x58, 1); put32(b, 0x5C, 0x37000100u);  // sounds
    put32(b, 0x98, 1); put32(b, 0x9C, 0x37000200u);  // strength tests
    put32(b, 0x68, 0x37000300u);                     // attach*
    put32(b, 0xB0, 0x92); put32(b, 0xB4, 0x1C001ACE); put32(b, 0xB8, 0x11111111); put32(b, 0xBC, 0x22222222);
    put32(b, 0xC0, 0x93); put32(b, 0xC4, 3);
    put32(b, 0xC8, 0x91); put32(b, 0xCC, 0); put32(b, 0xD0, 0x33333333);
    put32(b, 0xD8, 0x44444444);                      // sound hash
    const float half = 0.5f; std::uint32_t hb; std::memcpy(&hb, &half, 4);
    put32(b, 0xF0, hb);                              // strength word 0
    put32(b, 0x10C + 4, 1); put32(b, 0x10C + 8, 0x37000400u);  // attach mVector n=1
    put32(b, 0x124 + 0x14, 2);                       // node mString length
    b[0x14C] = 'A'; b[0x14D] = 'B'; b[0x14E] = 0; b[0x14F] = 0xA1;
    return b;
}

}  // namespace

OPENUSM_TEST(AiInteraction, synthetic_walk_reads_every_part) {
    const auto b = fixture();
    const auto r = parse_ai_interaction(b.data(), b.size(), 0);
    CHECK_OK(r, "fixture parses");
    CHECK_EQ(r->consumed, std::size_t{0x150});
    CHECK_EQ(r->anims.size(), std::size_t{2});
    CHECK_EQ(r->anims[0].type, 0x92u);
    CHECK_EQ(r->anims[0].anim_hash, 0x11111111u);
    CHECK_EQ(r->anims[0].extra[0], 0x22222222u);
    CHECK_TRUE(r->anims[0].has_key);
    CHECK_EQ(r->anims[0].key.type, 0x93u);
    CHECK_EQ(r->anims[0].key.value, 3u);
    CHECK_TRUE(!r->anims[1].has_key);
    CHECK_EQ(r->anims[1].anim_hash, 0x33333333u);
    CHECK_EQ(r->sounds.size(), std::size_t{1});
    CHECK_EQ(r->sounds[0].words[0], 0x44444444u);
    CHECK_EQ(r->strength_tests.size(), std::size_t{1});
    CHECK_EQ(r->strength_tests[0].as_float(0), 0.5f);
    CHECK_TRUE(r->has_attach);
    CHECK_EQ(r->attach_nodes.size(), std::size_t{1});
    CHECK_EQ(r->attach_nodes[0].bone, std::string("AB"));
    CHECK_TRUE(r->anim_for_key(3) == &r->anims[0]);
    CHECK_TRUE(r->anim_for_key(4) == nullptr);
}

OPENUSM_TEST(AiInteraction, unknown_virtual_type_and_truncation_fail) {
    auto b = fixture();
    put32(b, 0xB0, 0x77);  // not a verified virtual type
    CHECK_TRUE(!parse_ai_interaction(b.data(), b.size(), 0));
    const auto good = fixture();
    CHECK_TRUE(!parse_ai_interaction(good.data(), 0x140, 0));  // cut inside the attach node string
    CHECK_TRUE(!parse_ai_interaction(good.data(), 0xA0, 0));   // shorter than the header
    // A null m_data word skips the vector even when its count is set (0x6B8050).
    auto skip = fixture();
    put32(skip, 0x24, 0);
    CHECK_TRUE(!parse_ai_interaction(skip.data(), skip.size(), 0) ||
               parse_ai_interaction(skip.data(), skip.size(), 0)->anims.empty());
}

OPENUSM_TEST(AiInteraction, virtual_sizes_match_get_mash_sizeof) {
    CHECK_EQ(ai_interaction_virtual_size(0x91), 0xCu);
    CHECK_EQ(ai_interaction_virtual_size(0x92), 0x10u);
    CHECK_EQ(ai_interaction_virtual_size(0x0C), 0x1Cu);
    CHECK_EQ(ai_interaction_virtual_size(0x93), 0x8u);
    CHECK_EQ(ai_interaction_virtual_size(0x0D), 0xCu);
    CHECK_EQ(ai_interaction_virtual_size(0x0E), 0xCu);
    CHECK_EQ(ai_interaction_virtual_size(0x00), 0u);
}

OPENUSM_TEST(AiInteractionCorpus, every_type58_resource_walks_to_its_size) {
    const char* environment = std::getenv("OPENUSM_CORPUS");
    if (environment == nullptr || environment[0] == '\0') {
        SKIP_AT("OPENUSM_CORPUS is not set; no retail evidence was exercised");
    }
    const auto files = openusm::fs::list_directory(environment);
    CHECK_OK(files, "corpus directory must enumerate");
    std::size_t packs = 0, resources = 0, parsed = 0, exact = 0, short_walk = 0, failed = 0;
    std::size_t anims = 0, keyed = 0, sounds = 0, tests = 0, attach = 0, nodes = 0;
    std::map<std::uint32_t, std::size_t> types;
    std::map<std::uint32_t, std::size_t> key_types;
    std::map<std::size_t, std::size_t> phases;
    std::vector<std::string> failures;
    for (const auto& file : *files) {
        if (file.is_directory || openusm::fs::extension_of(file.path) != ".PCPACK") continue;
        const auto image = openusm::fs::read_file(file.path);
        if (!image) continue;
        const auto dir = parse_pcpack_directory(image->data(), image->size());
        if (!dir) continue;
        ++packs;
        for (const auto& e : dir->generic_entries) {
            if (e.key_type != kAiInteractionResourceType) continue;
            ++resources;
            if (e.payload_offset + e.payload_size > image->size()) { ++failed; continue; }
            ++phases[static_cast<std::size_t>(e.payload_offset & 15u)];
            const auto r = parse_ai_interaction(image->data() + e.payload_offset, e.payload_size,
                                                static_cast<std::size_t>(e.payload_offset & 15u));
            if (!r) {
                ++failed;
                if (failures.size() < 8) failures.push_back(file.path + " " + std::to_string(e.name_hash));
                continue;
            }
            ++parsed;
            if (r->consumed == e.payload_size) ++exact; else ++short_walk;
            anims += r->anims.size();
            for (const auto& a : r->anims) {
                ++types[a.type];
                if (a.has_key) { ++keyed; ++key_types[a.key.type]; }
            }
            sounds += r->sounds.size();
            tests += r->strength_tests.size();
            if (r->has_attach) ++attach;
            nodes += r->attach_nodes.size();
        }
    }
    std::printf("AI_INTERACTION corpus: packs=%zu resources=%zu parsed=%zu exact=%zu short=%zu failed=%zu\n",
                packs, resources, parsed, exact, short_walk, failed);
    std::printf("AI_INTERACTION parts: anims=%zu keyed=%zu sounds=%zu strength_tests=%zu attach=%zu nodes=%zu\n",
                anims, keyed, sounds, tests, attach, nodes);
    for (const auto& [t, n] : types) std::printf("AI_INTERACTION record type=0x%02X count=%zu\n", t, n);
    for (const auto& [t, n] : key_types) std::printf("AI_INTERACTION key type=0x%02X count=%zu\n", t, n);
    for (const auto& [p, n] : phases) std::printf("AI_INTERACTION payload phase=%zu count=%zu\n", p, n);
    for (const auto& f : failures) std::printf("AI_INTERACTION failed %s\n", f.c_str());
    CHECK_MSG(resources > 0, "positive control: the corpus must contain type-58 resources");
    CHECK_EQ(failed, std::size_t{0});
    CHECK_EQ(exact, resources);
}
