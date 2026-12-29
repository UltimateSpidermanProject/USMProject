// AEPS particle simulation and billboard generation, ported from USM.exe.
//
// A System (format/aeps) is a list of emitters. Each emitter carries a list
// of operators run every frame by 0x752140: spawners (op +0x28 == 0, vt+0x20)
// first, then updaters (vt+0x1C), each only while the system time lies in
// the op's [keys[0], keys[1]] window (0x75221A..0x752236, VERIFIED).
// Billboards follow the class-7 shader render variants 0x75C1E0..0x7627C0
// (dispatch 0x75B415): per particle, ftol(shader +0x520) quads are emitted
// with colour / size / rotation / frame drawn from the shader tables.
// Shader classes 0..3 (draws 0x754BD0, 0x755A20, 0x756740, 0x7573C0) put one
// quad per particle, straight from its channels.
//
// Tags on each rule live in aeps_sim.cpp beside the code.
#pragma once

#include <cstdint>
#include <vector>

#include "format/aeps.h"

namespace openusm::world::aeps {

struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
};

// Per-particle channels of the AEPS store (store+0x80 + channel gives the
// byte offset; only the channels the ported ops and renderer read are kept).
struct Particle {
    Vec3 position;        // ch0
    float angle = 0.0f;   // ch6 (radians)
    float age = 0.0f;     // ch9: fraction of life, 0..1
    float life = 1.0f;    // ch10: lifetime in seconds
    Vec3 velocity;        // ch12
    float spin = 0.0f;    // ch13: angular velocity
    float seed = 0.0f;    // ch20: its float bits seed the render LCG
    // What the plain quads (shader classes 0..3) read instead of tables.
    float size = 1.0f;                 // ch1: half extent
    float width = 1.0f, height = 1.0f; // ch2, ch7: half extents of class 2
    Vec3 colour{1, 1, 1};              // ch3
    float alpha = 1.0f;                // ch4
    float frame = 0.0f;                // ch8
};

struct EmitterState {
    bool active = false;  // inside its [start, end) window
    float carry = 0.0f;   // SrcA fractional spawn carry (spawner +0x5C)
    std::vector<Particle> particles;
};

// One playing system. `origin`/`axes` stand for the system matrix
// (system +0x10) that SrcA applies to spawn positions and velocities.
struct Instance {
    const format::aeps::System* system = nullptr;
    Vec3 origin;
    Vec3 axis_x{1, 0, 0}, axis_y{0, 1, 0}, axis_z{0, 0, 1};
    float time = 0.0f;              // seconds since start
    float ends = 3.4028235e38f;     // its entity is destroyed then, whatever it still emits
    std::uint32_t owner = 0;        // the caller's: who moves it and ends it; 0 nobody
    std::uint32_t crt_rand = 1;     // CRT rand() state (import 0x86F2E8)
    std::vector<EmitterState> emitters;
};

void start(Instance& inst, const format::aeps::System* system, Vec3 origin,
           std::uint32_t seed);
// One frame. dt is clamped to 0.3 s as 0x752140 does.
void advance(Instance& inst, float dt);
// The place of an emitter in NGL's translucent list (render/material_surface.h
// translucent_key), `depth` that of the system's own place in the view. VERIFIED:
// 0x7636D0 (class 7, 0x871C94) and 0x757C90 (classes 0 to 3).
[[nodiscard]] inline float sort_key(const format::aeps::Emitter& e, std::size_t index, float depth) noexcept {
    if (e.same_depth) return depth;
    return e.shader_class == 7 ? depth - 0.125f * static_cast<float>(index) : depth + static_cast<float>(index);
}
// True once every spawner window has closed and no particle is alive.
[[nodiscard]] bool finished(const Instance& inst);
[[nodiscard]] std::size_t live_particles(const Instance& inst);

// Spawner arithmetic of SrcA vt+0x30 (0x766C20), exposed for tests:
// f = dt * rate + carry; n = trunc(f); carry = f - n; return n * trunc(mult).
int srca_count(float dt, float rate, float multiplier, float& carry);
// Life-table lookup 0x75B870 (16 rows over normalised age).
format::aeps::Vec4 life_table(const format::aeps::Vec4* table16, float t);
// Seed tempering 0x75B7C0 applied to a particle's ch20 bits.
std::uint32_t temper_seed(std::uint32_t bits);

struct Billboard {
    Vec3 corner[4];          // top-left, top-right, bottom-right, bottom-left
    float u[4] = {}, v[4] = {};
    float rgba[4] = {};
    int emitter = 0;
};

// Build every quad for the current frame. right/up are the camera axes
// (render node +0x50/+0x60). Quad size: see the INFERENCE note in the .cpp.
void build_billboards(const Instance& inst, Vec3 camera_right, Vec3 camera_up,
                      std::vector<Billboard>& out);

}  // namespace openusm::world::aeps
