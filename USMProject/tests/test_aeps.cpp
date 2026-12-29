// Tests for format/aeps and world/aeps_sim. Synthetic cases test the
// software, never the format (reference 13). Corpus cases (OPENUSM_CORPUS) walk
// every ENTITY payload and print their own denominators first (reference 48).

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
#include "format/aeps.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/aeps_sim.h"

namespace A = openusm::format::aeps;
namespace S = openusm::world::aeps;

namespace {

// --- a tiny writer that builds a stream the way 0x74CD50 reads it ---------
struct W {
    std::vector<std::uint8_t> b;
    void pad(std::size_t align) { while (b.size() % align) b.push_back(0xA1); }
    std::size_t at() const { return b.size(); }
    void u32(std::uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i))); }
    void f32(float f) { std::uint32_t v; std::memcpy(&v, &f, 4); u32(v); }
    void zeros(std::size_t n) { b.insert(b.end(), n, 0); }
    void put_u32(std::size_t o, std::uint32_t v) { std::memcpy(&b[o], &v, 4); }
    void put_f32(std::size_t o, float v) { std::memcpy(&b[o], &v, 4); }
    void vec(std::uint32_t count, bool present) { u32(0); u32(count); u32(present ? 1 : 0); u32(count); }
};

// One system: 1 emitter, class-7 shader, ops SrcA(window 0..0.1, 100/s),
// Move, Life; SrcA slot 8 (lifetime) = 1dPt 0.5. Material "fx_test".
std::vector<std::uint8_t> build_system(std::size_t lead) {
    W w;
    w.zeros(lead);
    w.pad(16);
    const std::size_t model = w.at();
    w.vec(1, true);      // +0x00 emitters
    w.zeros(4);
    w.vec(0, false);     // +0x14 extra objects
    w.zeros(0x90 - 0x24);
    w.pad(4);
    w.u32(1);            // emitter pointer table
    const std::size_t em = w.at();
    w.u32(64); w.f32(0.0f); w.f32(3.4e38f); w.u32(1); w.u32(0);  // capacity, start, end, ?, local
    w.u32(1); w.u32(1);  // shader ptr, op list ptr
    const std::size_t sh = w.at();      // shader header: align 0 -> 4
    w.zeros(0x540);
    w.put_u32(sh, 7);
    w.put_u32(sh + 0x18, 1);      // faces the camera
    w.put_f32(sh + 0x40, 1.0f);   // else: right = +x, up = +z
    w.put_f32(sh + 0x58, 1.0f);
    w.put_u32(sh + 0x530, 4);
    w.put_u32(sh + 0x1C, 1);
    w.put_f32(sh + 0x28, 0.005f);
    for (std::size_t i = 0; i < 8; ++i) { w.put_f32(sh + 0x60 + 16 * i, 1.0f); w.put_f32(sh + 0x60 + 16 * i + 12, 1.0f); }
    for (std::size_t i = 0; i < 16; ++i) for (std::size_t k = 0; k < 4; ++k) w.put_f32(sh + 0xE0 + 16 * i + 4 * k, 1.0f);
    for (std::size_t i = 0; i < 8; ++i) { w.put_f32(sh + 0x210 + 16 * i, 2.0f); w.put_f32(sh + 0x210 + 16 * i + 4, 2.0f); }
    for (std::size_t i = 0; i < 16; ++i) { w.put_f32(sh + 0x290 + 16 * i, 1.0f); w.put_f32(sh + 0x290 + 16 * i + 4, 1.0f); }
    w.put_f32(sh + 0x390 + 8, 0.5f); w.put_f32(sh + 0x390 + 12, 0.5f);
    w.put_f32(sh + 0x520, 1.0f);
    w.put_f32(sh + 0x52C, 1.0f);
    const std::size_t ol = w.at();   // op list 0x14
    w.vec(3, true); w.zeros(4);
    w.u32(1); w.u32(1); w.u32(1);
    auto op = [&w](std::uint32_t cls, std::uint32_t size, std::vector<float> keys,
                   std::uint32_t field28, std::vector<std::pair<int, float>> slots) {
        const std::size_t h = w.at();
        w.zeros(size);
        w.put_u32(h, cls);
        w.put_u32(h + 8, static_cast<std::uint32_t>(keys.size()));
        w.put_u32(h + 0xC, keys.empty() ? 0 : 1);
        w.put_u32(h + 0x18, slots.empty() ? 0 : 16);
        w.put_u32(h + 0x1C, slots.empty() ? 0 : 1);
        w.put_u32(h + 0x28, field28);
        for (float k : keys) w.f32(k);
        if (!slots.empty()) {
            std::vector<float> val(16, 0.0f);
            std::vector<bool> has(16, false);
            for (auto& s : slots) { has[static_cast<std::size_t>(s.first)] = true; val[static_cast<std::size_t>(s.first)] = s.second; }
            for (int i = 0; i < 16; ++i) w.u32(has[static_cast<std::size_t>(i)] ? 1 : 0);
            for (int i = 0; i < 16; ++i) {
                if (!has[static_cast<std::size_t>(i)]) continue;
                w.b.push_back(0xA1);  // padding the reader must skip
                w.pad(4);
                w.u32(A::k1dPt); w.f32(val[static_cast<std::size_t>(i)]);
            }
        }
    };
    op(A::kSrcA, 0x34, {0.0f, 0.1f, 100.0f, 1.0f}, 0, {{8, 0.5f}});
    op(A::kMove, 0x30, {0.0f, 3.4e38f}, 1, {});
    op(A::kLife, 0x30, {0.0f, 3.4e38f}, 1, {});
    const char* name = "fx_test";
    w.b.insert(w.b.end(), name, name + std::strlen(name) + 1);
    w.zeros(16);
    (void)model; (void)em; (void)ol;
    return w.b;
}

}  // namespace

OPENUSM_TEST(Aeps, synthetic_system_walks_to_its_material_string) {
    const auto img = build_system(0x30);
    const auto systems = A::find_systems(img.data(), img.size());
    CHECK_EQ(systems.size(), std::size_t{1});
    if (systems.empty()) return;
    const A::System& s = systems[0];
    CHECK_EQ(s.model_offset, std::uint32_t{0x30});
    CHECK_EQ(s.emitters.size(), std::size_t{1});
    const A::Emitter& e = s.emitters[0];
    CHECK_TRUE(e.has_particle_shader);
    CHECK_EQ(e.material, std::string("fx_test"));
    CHECK_EQ(e.ops.size(), std::size_t{3});
    CHECK_EQ(e.ops[0].cls, std::uint32_t{A::kSrcA});
    CHECK_EQ(e.ops[0].slots.size(), std::size_t{16});
    CHECK_EQ(e.ops[0].slots[8].cls, std::uint32_t{A::k1dPt});
    CHECK_EQ(e.ops[0].slots[7].cls, std::uint32_t{0});
    CHECK_EQ(e.ops[0].keys.size(), std::size_t{4});
    CHECK_EQ(e.particle.unit_scale, 0.005f);
}

OPENUSM_TEST(Aeps, truncated_or_garbage_is_rejected) {
    auto img = build_system(0x30);
    img.resize(img.size() - 40);  // cuts into the material name
    CHECK_EQ(A::find_systems(img.data(), img.size()).size(), std::size_t{0});
    std::vector<std::uint8_t> zeros(4096, 0);
    CHECK_EQ(A::find_systems(zeros.data(), zeros.size()).size(), std::size_t{0});
    CHECK_EQ(A::class_tag(23), std::string("SrcA"));
    CHECK_TRUE(A::class_tag(55) == nullptr);
}

OPENUSM_TEST(AepsSim, srca_count_carries_the_fraction) {
    float carry = 0.0f;
    // 100/s at 1/60 s: 1.666 -> 1 then 2.333 -> 2 then 1.0 -> 1 (0x766C20).
    CHECK_EQ(S::srca_count(1.0f / 60.0f, 100.0f, 1.0f, carry), 1);
    CHECK_EQ(S::srca_count(1.0f / 60.0f, 100.0f, 1.0f, carry), 2);
    CHECK_EQ(S::srca_count(1.0f / 60.0f, 100.0f, 3.0f, carry), 6);  // n * trunc(mult)
    float c2 = 0.0f;
    CHECK_EQ(S::srca_count(0.005f, 100.0f, 1.0f, c2), 0);
    CHECK_TRUE(std::fabs(c2 - 0.5f) < 1e-6f);
}

OPENUSM_TEST(AepsSim, life_table_clamps_and_interpolates) {
    A::Vec4 t[16];
    for (int i = 0; i < 16; ++i) t[i] = {static_cast<float>(i), 0, 0, 0};
    CHECK_EQ(S::life_table(t, -1.0f).x, 0.0f);
    CHECK_TRUE(std::fabs(S::life_table(t, 0.5f).x - 7.5f) < 1e-5f);
    CHECK_TRUE(std::fabs(S::life_table(t, 2.0f).x - 14.85f) < 1e-4f);  // 0.99 * 15
}

OPENUSM_TEST(AepsSim, synthetic_system_spawns_moves_and_dies) {
    const auto img = build_system(0);
    const auto systems = A::find_systems(img.data(), img.size());
    CHECK_EQ(systems.size(), std::size_t{1});
    if (systems.empty()) return;
    S::Instance in;
    S::start(in, &systems[0], {1, 2, 3}, 7);
    int frames = 0;
    std::size_t peak = 0;
    while (!S::finished(in) && frames < 200) {
        S::advance(in, 0.01f);
        peak = std::max(peak, S::live_particles(in));
        ++frames;
    }
    // 100/s for t in [0, 0.1] at 0.01 s steps: 11 frames x 1 particle.
    CHECK_TRUE(peak >= 10 && peak <= 11);
    CHECK_TRUE(S::finished(in));
    CHECK_TRUE(frames > 50 && frames < 70);  // lifetime 0.5 s after the last spawn
    // A weapon effect goes with its record's seconds, whatever it still emits.
    S::start(in, &systems[0], {1, 2, 3}, 7);
    in.ends = 0.05f;
    for (int i = 0; i < 4; ++i) S::advance(in, 0.01f);
    CHECK_TRUE(!S::finished(in) && S::live_particles(in) > 0);
    for (int i = 0; i < 2; ++i) S::advance(in, 0.01f);
    CHECK_TRUE(S::finished(in));
    in.ends = S::Instance{}.ends;
    S::start(in, &systems[0], {1, 2, 3}, 7);
    S::advance(in, 0.01f);
    std::vector<S::Billboard> q;
    S::build_billboards(in, {1, 0, 0}, {0, 1, 0}, q);
    CHECK_EQ(q.size(), std::size_t{1});
    if (!q.empty()) {
        // size 2x2 (rand row 2 * life 1), pivot (0.5, 0.5): centred quad.
        CHECK_TRUE(std::fabs(q[0].corner[0].x - 0.0f) < 1e-5f);
        CHECK_TRUE(std::fabs(q[0].corner[0].y - 3.0f) < 1e-5f);
        CHECK_TRUE(std::fabs(q[0].corner[2].x - 2.0f) < 1e-5f);
        CHECK_TRUE(std::fabs(q[0].corner[2].y - 1.0f) < 1e-5f);
        CHECK_EQ(q[0].u[1], 1.0f);
    }
}

// ---------------------------------------------------------------------------
// Corpus
// ---------------------------------------------------------------------------


// Emitter +0 / +4 / +8: 0x751ABB, 0x74BC6F..0x74BE6B; +0x10: 0x76652C.
OPENUSM_TEST(AepsSim, an_emitter_keeps_its_capacity_window_and_space) {
    const auto img = build_system(0);
    auto systems = A::find_systems(img.data(), img.size());
    CHECK_EQ(systems.size(), std::size_t{1});
    if (systems.empty()) return;
    auto& em = systems[0].emitters[0];
    CHECK_EQ(em.capacity, 64u);
    CHECK_EQ(em.blend, 4u);
    // 0x7636D0: a later emitter of the system goes nearer, unless +4 says no.
    CHECK_EQ(S::sort_key(em, 2, 10.0f), 9.75f);
    em.same_depth = true;
    CHECK_EQ(S::sort_key(em, 2, 10.0f), 10.0f);
    CHECK_TRUE(em.start == 0.0f && em.end > 1e38f && !em.local);
    em.capacity = 3;
    em.start = 0.2f;
    em.end = 0.4f;
    em.local = true;
    S::Instance in;
    S::start(in, &systems[0], {5, 0, 0}, 7);
    for (int i = 0; i < 15; ++i) S::advance(in, 0.01f);
    CHECK_EQ(S::live_particles(in), std::size_t{0});
    CHECK_FALSE(S::finished(in));
    for (int i = 0; i < 15; ++i) S::advance(in, 0.01f);
    CHECK_EQ(S::live_particles(in), std::size_t{3});
    // Its particles live in the system's space and go with it.
    CHECK_EQ(in.emitters[0].particles[0].position.x, 0.0f);
    in.origin.x = 9.0f;
    std::vector<S::Billboard> q;
    S::build_billboards(in, {1, 0, 0}, {0, 1, 0}, q);
    CHECK_TRUE(q.size() == 3 && std::fabs(q[0].corner[0].x - 8.0f) < 1e-5f);
    // 0x75AFED: +0x18 == 0 lies on its own axes, turned with the system.
    em.particle.faces_camera = 0;
    in.axis_x = {0, 0, 1};
    in.axis_z = {-1, 0, 0};
    q.clear();
    S::build_billboards(in, {1, 0, 0}, {0, 1, 0}, q);
    CHECK_TRUE(q.size() == 3 && std::fabs(q[0].corner[0].z + 1.0f) < 1e-5f && std::fabs(q[0].corner[0].x - 8.0f) < 1e-5f &&
               std::fabs(q[0].corner[2].x - 10.0f) < 1e-5f && q[0].corner[0].y == q[0].corner[2].y);
    em.particle.faces_camera = 1;
    for (int i = 0; i < 12; ++i) S::advance(in, 0.01f);
    CHECK_EQ(S::live_particles(in), std::size_t{0});
    CHECK_TRUE(S::finished(in));
}

// Classes 0..3 and their operators, against the arithmetic of 0x754BD0,
// 0x756740, 0x7573C0, 0x766D20, 0x766EF0, 0x7646F0 and 0x765A00.
OPENUSM_TEST(AepsSim, plain_quads_follow_their_channels) {
    namespace S = openusm::world::aeps;
    A::System sys;
    sys.emitters.resize(1);
    auto& em = sys.emitters[0];
    em.shader_class = 2;
    const auto op = [](std::uint32_t cls, std::vector<float> keys) {
        A::Op o;
        o.cls = cls;
        o.field28 = 1;
        o.keys = {0.0f, 1e9f};
        o.keys.insert(o.keys.end(), keys.begin(), keys.end());
        return o;
    };
    em.ops = {op(A::kLScH, {2.0f}), op(A::kAFIO, {0.5f, 1.0f, 0.75f}), op(A::kPAtr, {0, 0, 0, 4.0f})};
    S::Instance in;
    S::start(in, &sys, {0, 0, 0}, 1);
    S::Particle p;
    p.position = {2, 0, 0};
    p.angle = 0;
    p.age = 0.25f;
    p.width = 0.5f;
    in.emitters[0].particles = {p};
    S::advance(in, 0.1f);
    const auto& q = in.emitters[0].particles[0];
    CHECK_TRUE(std::fabs(q.height - 1.2f) < 1e-5f);
    CHECK_TRUE(std::fabs(q.alpha - 0.5f) < 1e-5f);
    CHECK_TRUE(std::fabs(q.velocity.x + 0.1f) < 1e-5f);  // 4 * 0.1 / 2^2 towards the point
    // ClSh: halfway in its span of life, halfway between its colours; held outside it.
    em.ops = {op(A::kClSh, {0.0f, 1, 0, 0.5f, 0.5f, 0, 1, 0.5f})};
    S::advance(in, 0.0f);
    CHECK_TRUE(std::fabs(q.colour.x - 0.5f) < 1e-5f && std::fabs(q.colour.y - 0.5f) < 1e-5f && std::fabs(q.colour.z - 0.5f) < 1e-5f);
    in.emitters[0].particles[0].age = 0.75f;
    S::advance(in, 0.0f);
    CHECK_TRUE(std::fabs(q.colour.x - 0.5f) < 1e-5f);
    in.emitters[0].particles[0].age = 0.25f;
    // WPRf: below y = 0 and falling, it comes back with half its speed.
    em.ops = {op(A::kWPRf, {0, 1, 0, 0, 0, 0, 0.5f})};
    in.emitters[0].particles[0].position.y = -0.1f;
    in.emitters[0].particles[0].velocity.y = -2.0f;
    S::advance(in, 0.1f);
    CHECK_TRUE(std::fabs(q.velocity.y - 1.0f) < 1e-5f);
    in.emitters[0].particles[0].position.y = 0.0f;
    in.emitters[0].particles[0].velocity.y = 0.0f;
    std::vector<S::Billboard> out;
    S::build_billboards(in, {1, 0, 0}, {0, 1, 0}, out);
    CHECK_EQ(out.size(), std::size_t{1});
    CHECK_TRUE(std::fabs(out[0].corner[0].x - 1.5f) < 1e-5f && std::fabs(out[0].corner[0].y - 1.2f) < 1e-5f);
    // ClSh: with the keys of S05's mine fuse, red at birth and black at the
    // end; outside its two ages the colour stays. (The fuse itself shows
    // yellow rings: its class 7 shader has a colour table of its own.)
    in.emitters[0].particles[0].colour = {0.25f, 0.25f, 0.25f};
    em.ops = {op(A::kClSh, {0, 1, 0, 0, 0.5f, 0, 0, 0})};
    S::advance(in, 0.0f);
    CHECK_TRUE(q.age == 0.25f && std::fabs(q.colour.x - 0.5f) < 1e-5f && q.colour.y == 0.0f && q.colour.z == 0.0f);
    em.ops = {op(A::kClSh, {0.5f, 1, 1, 1, 1, 0, 0, 0})};
    S::advance(in, 0.0f);
    CHECK_TRUE(std::fabs(q.colour.x - 0.5f) < 1e-5f && q.colour.y == 0.0f);
    in.emitters[0].particles[0].colour = {1, 1, 1};
    em.ops.clear();
    // AngT stands the quad along its velocity: moving left, up is left.
    em.shader_class = 3;
    em.frame_columns = 4;
    em.last_frame = 3;
    em.ops.push_back(op(A::kAngT, {}));
    in.emitters[0].particles[0].frame = 2;
    out.clear();
    S::build_billboards(in, {1, 0, 0}, {0, 1, 0}, out);
    CHECK_TRUE(std::fabs(out[0].corner[0].x - 1.0f) < 1e-5f && std::fabs(out[0].corner[1].x - 1.0f) < 1e-5f);
    CHECK_TRUE(out[0].u[0] == 0.5f && out[0].u[1] == 0.75f && out[0].v[0] == 0.0f);
}

OPENUSM_TEST(AepsCorpus, every_entity_system_walks_to_its_materials) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root) { std::printf("    SKIP_AT: OPENUSM_CORPUS not set\n"); return; }
    namespace fs = std::filesystem;
    std::vector<fs::path> packs;
    std::error_code ec;
    for (const auto& de : fs::directory_iterator(root, ec)) {
        if (de.path().extension() == ".PCPACK") packs.push_back(de.path());
    }
    std::sort(packs.begin(), packs.end());
    std::size_t entities = 0, with = 0, systems = 0, emitters = 0, ops = 0, srca = 0, values = 0;
    std::size_t particle_shaders = 0, other_shaders = 0;
    bool tingling = false, genhit_in_peter = false, explo = false;
    std::map<std::uint32_t, std::size_t> op_census;
    const std::uint32_t h_tingling = openusm::retail_hash("FX_SPIDEY_TINGLING");
    const std::uint32_t h_peter = openusm::retail_hash("PETER_HOODED");
    const std::uint32_t h_explo = openusm::retail_hash("FX_EXPLO_GROUNDMED");
    std::vector<std::uint8_t> img;
    for (const auto& p : packs) {
        auto bytes = openusm::fs::read_file(p.string());
        if (!bytes) continue;
        img = std::move(*bytes);
        auto dir = openusm::format::parse_pcpack_directory(img.data(), img.size());
        if (!dir) continue;
        for (const auto& row : dir->generic_entries) {
            if (row.key_type != 4 || row.payload_size == 0) continue;
            auto view = openusm::format::pcpack_payload_view(img.data(), img.size(), row);
            if (!view) continue;
            ++entities;
            const auto found = A::find_systems(view->data, view->size);
            if (!found.empty()) ++with;
            for (const auto& s : found) {
                ++systems;
                for (const auto& e : s.emitters) {
                    ++emitters;
                    (e.has_particle_shader ? particle_shaders : other_shaders)++;
                    for (const auto& op : e.ops) {
                        ++ops;
                        ++op_census[op.cls];
                        if (op.cls == A::kSrcA) ++srca;
                        for (const auto& v : op.slots) values += v.cls != 0;
                    }
                }
                if (row.name_hash == h_tingling && s.model_offset == 0x3A0 && s.emitters.size() == 5 &&
                    s.emitters[0].material == "fx_glow_01" && s.emitters[4].material == "fx_sm_sense" &&
                    s.end_offset == 0x26F0) {
                    tingling = true;
                }
                if (row.name_hash == h_peter && s.model_offset == 0x5A30 && s.emitters.size() == 5 &&
                    s.emitters[0].material == "fx_hit_02" && s.emitters[2].material == "fx_halo_09") {
                    genhit_in_peter = true;
                }
                if (row.name_hash == h_explo) explo = true;
            }
        }
    }
    std::printf("    packs=%zu entities=%zu with_systems=%zu systems=%zu emitters=%zu ops=%zu SrcA=%zu values=%zu shader7=%zu other=%zu\n",
                packs.size(), entities, with, systems, emitters, ops, srca, values, particle_shaders, other_shaders);
    for (const auto& [cls, n] : op_census) std::printf("      %s %zu\n", A::class_tag(cls), n);
    CHECK_EQ(packs.size(), std::size_t{618});
    CHECK_EQ(entities, std::size_t{2150});
    CHECK_EQ(with, std::size_t{978});
    CHECK_EQ(systems, std::size_t{989});
    CHECK_EQ(emitters, std::size_t{3751});
    CHECK_EQ(ops, std::size_t{11627});
    CHECK_EQ(values, std::size_t{37633});
    CHECK_EQ(particle_shaders, std::size_t{3740});
    CHECK_EQ(other_shaders, std::size_t{11});
    // Independent control: 3759 raw SrcA signatures in the type-4 payloads
    // (u32 0x17, float vector count == capacity > 0); all must be inside a
    // walked system (measured by the scratch byte scanner, reference 9).
    CHECK_EQ(srca, std::size_t{3759});
    CHECK_MSG(tingling, "FX_SPIDEY_TINGLING positive control (5 emitters, ends at 0x26F0)");
    CHECK_MSG(genhit_in_peter, "PETER_HOODED embeds fx_genhit (fx_hit_02 ... fx_halo_09)");
    CHECK_MSG(explo, "FX_EXPLO_GROUNDMED system present");
}
