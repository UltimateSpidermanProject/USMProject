// AEPS particle systems embedded in ENTITY (resource_key type 4) payloads.
//
// Retail path (USM.exe): entity unmash 0x4F0E10 -> 0x4CB2F0, then the AEPS
// loader 0x4F03B0 reads a 0x90-byte "model" with the mash stream reader
// 0x74CD50(0x90, 0x10) and unmashes it with 0x750810; 0x4CDC90 then assigns
// one material (texture) name per emitter from NUL-terminated strings that
// follow the model (VERIFIED on the corpus: the walk below ends exactly on
// those strings in 989 of 989 systems).
//
// The stream is polymorphic: an object header carries a class id < 0x37 that
// 0x74CCE0 replaces with the vtable from the registry at 0x970FB0 (filled at
// 0x74E760..). Object sizes come from vt+0x24/vt+0x2C of each class and are
// tabulated in aeps.cpp (VERIFIED, every class in the corpus).
//
// This module only decodes. Simulation and drawing live in world/aeps_sim.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace openusm::format::aeps {

struct Vec4 {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;
};

// Class ids of the 0x970FB0 registry. Names are the FourCC each class
// returns from its vtable (vt+0x24 for values/shapes, vt+0x2C for ops).
enum ClassId : std::uint32_t {
    kShaderParticle = 7,  // 0x540-byte billboard shader, vt 0x8B325C
    k1dBx = 8, k3dBx = 9, k1dPt = 10, k3dPt = 11, k4dPt = 12, k1dBu = 13, k3dBu = 14,
    kDisc = 15, kCrcl = 16, kSphe = 17, kSpSu = 18, kLine = 19,
    kXHSp = 20, kYHSp = 21, kZHSp = 22,
    kSrcA = 23, kLife = 24, kAlFd = 25, kAFIO = 26, kRFIO = 27, kLnSc = 28,
    kExSc = 29, kLScW = 30, kEScW = 31, kLScH = 32, kEScH = 33, kPsMv = 34,
    kMove = 35, kOMov = 36, kForc = 37, kClSh = 38, kVlDr = 39, kAVDr = 40,
    kVAVD = 41, kWPRf = 42, kUVFr = 43, kAngT = 44, kATEX = 45, kATEY = 46,
    kATEZ = 47, kPAtr = 48, kLAtr = 49, kDLAt = 50, kKTau = 51, kAIEV = 52,
    kAIEM = 53, kAIEP = 54,
};

// FourCC of a class id, or nullptr if the id is not in the registry.
[[nodiscard]] const char* class_tag(std::uint32_t cls) noexcept;

// A random-value / shape object (classes 8..22). `f` holds the payload floats
// that follow the 4-byte class header; `count` of them are meaningful.
struct Value {
    std::uint32_t cls = 0;  // 0 = empty slot (null pointer in the stream)
    std::array<float, 10> f{};
    int count = 0;
};

// One particle operator (classes 23..54). The 0x30-byte base (unmash
// 0x769280): +0 class, +4 float vector, +0x14 vector of value slots,
// +0x24/+0x28 u32, +0x2C channel bitmask (VERIFIED offsets).
struct Op {
    std::uint32_t cls = 0;
    std::vector<float> keys;   // keys[0..1] = active time window (0x75221A)
    std::vector<Value> slots;  // positional; empty slots keep cls == 0
    std::uint32_t field24 = 0, field28 = 0;
    std::uint32_t channel_mask = 0;
    std::uint32_t offset = 0;  // header offset inside the entity payload
};

// Class 7 shader (0x540 bytes; ctor 0x74CAC0, unmash 0x75AF00). Field names
// follow how the render variants 0x75C1E0..0x7627C0 consume them.
struct ParticleShader {
    std::uint32_t animated_frames = 0;  // +0x0C == 1: frame table +0x440 used
    std::uint32_t rotate = 0;           // +0x10 == 1: rotation table +0x3C0 used
    std::uint32_t jitter = 0;           // +0x14 == 1: position jitter block +0x4C0 used
    std::uint32_t faces_camera = 1;     // +0x18 == 0: the quad keeps the axes below (0x75AFED)
    Vec4 fixed_right{}, fixed_up{};     // +0x40, +0x50
    std::uint32_t frame_count = 0;      // +0x1C: frames in a horizontal strip
    std::uint32_t field20 = 0;
    float unit_scale = 0.0f;            // +0x28: quad size multiplier is 1/this
    std::array<Vec4, 8> colour{};       // +0x060 random rows
    std::array<Vec4, 16> colour_life{}; // +0x0E0 over normalised age
    std::array<Vec4, 8> size{};         // +0x210 random rows
    std::array<Vec4, 16> size_life{};   // +0x290 over normalised age
    Vec4 size_bias{};                   // +0x390 added to the size (z,w = pivot)
    std::array<Vec4, 8> rotation{};     // +0x3C0 random rows (degrees: x + y*t)
    std::array<Vec4, 8> frame{};        // +0x440 random rows (frame: x + y*t)
    std::array<Vec4, 6> jitter_block{}; // +0x4C0..+0x51F raw (0x75BF10 input)
    float copies = 0.0f;                // +0x520 ftol: quads drawn per particle
    float field524 = 0.0f;
    float time_offset = 0.0f;           // +0x528
    float time_scale = 0.0f;            // +0x52C
    float angle_factor = 0.0f;          // +0x53C: rotation -= factor * channel 6
};

struct Emitter {
    // Emitter +0 / +4 / +8 / +0x10, read by 0x74BA40 and the system step.
    std::uint32_t blend = 2;                 // nglBlendMode: 2 blend, 3 additive, 4 subtractive
    bool same_depth = false;                 // shader +4: all emitters at the system's depth (sort_key)
    std::uint32_t capacity = 4096;           // particles its store holds (0x751AA0)
    float start = 0.0f, end = 3.4028235e38f; // it lives in [start, end) of the system's time
    bool local = false;                      // its particles stay in the system's space
    std::uint32_t shader_class = 0;   // 0 if absent
    bool has_particle_shader = false; // shader_class == 7
    ParticleShader particle;
    float frame_columns = 1.0f, last_frame = 1.0f;  // class 3 +0x10 / +0x14 (ctor 1.0)
    std::vector<Op> ops;
    std::string material;             // texture name (0x4CDC90 / 0x773230)
    std::uint32_t offset = 0;
};

struct System {
    std::uint32_t model_offset = 0;   // 0x90 model, entity-payload relative
    std::uint32_t end_offset = 0;     // first material string
    std::uint32_t extra_objects = 0;  // model +0x14 vector of 0x2C objects
    std::vector<Emitter> emitters;
};

// Decode the model at `offset` (relative to `data`, which must be the start
// of the entity payload: stream alignment is relative to it). Returns false
// on any structural failure; `out` is then unspecified.
bool parse_system(const std::uint8_t* data, std::size_t size, std::uint32_t offset,
                  System& out);

// Locate every system in an entity payload. A candidate is a 16-aligned
// offset whose first vector has count == capacity in 1..64, whose walk
// succeeds with a shader on every emitter, and which is followed by exactly
// one printable NUL-terminated material name per emitter. (The tight
// conjunction is method 7; the corpus test is the positive control.)
std::vector<System> find_systems(const std::uint8_t* data, std::size_t size);

}  // namespace openusm::format::aeps
