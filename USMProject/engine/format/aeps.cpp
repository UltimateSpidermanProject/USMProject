#include "format/aeps.h"

#include <cstring>

namespace openusm::format::aeps {
namespace {

// Object sizes per class id: vt+0x24 (shaders and values) and vt+0x2C (ops)
// of the vtables registered at 0x74E760.. (VERIFIED: every class id met by
// the corpus walk is listed and the walk closes on the material strings).
constexpr std::uint32_t kShaderSize[8] = {0x10, 0x10, 0x10, 0x18, 0x10, 0x10, 0x18, 0x540};
constexpr std::uint32_t kValueSize[15] = {
    0x0C, 0x1C, 0x08, 0x10, 0x14, 0x0C, 0x1C,  // 1dBx 3dBx 1dPt 3dPt 4dPt 1dBu 3dBu
    0x2C, 0x2C, 0x14, 0x14, 0x1C,              // Disc Crcl Sphe SpSu Line
    0x14, 0x14, 0x14};                         // XHSp YHSp ZHSp
std::uint32_t op_size(std::uint32_t cls) noexcept {
    if (cls == kSrcA) return 0x34;                 // 0x8B3404 vt+0x2C
    if (cls == kAIEV || cls == kAIEM) return 0x3C; // 0x8B3978 / 0x8B39A8
    if (cls >= kSrcA && cls <= kAIEP) return 0x30;
    return 0;
}

constexpr const char* kTags[55] = {
    "Sh00", "Sh01", "Sh02", "Sh03", "Sh04", "Sh05", "Sh06", "Shdr",
    "1dBx", "3dBx", "1dPt", "3dPt", "4dPt", "1dBu", "3dBu",
    "Disc", "Crcl", "Sphe", "SpSu", "Line", "XHSp", "YHSp", "ZHSp",
    "SrcA", "Life", "AlFd", "AFIO", "RFIO", "LnSc", "ExSc", "LScW", "EScW",
    "LScH", "EScH", "PsMv", "Move", "OMov", "Forc", "ClSh", "VlDr", "AVDr",
    "VAVD", "WPRf", "UVFr", "AngT", "ATEX", "ATEY", "ATEZ", "PAtr", "LAtr",
    "DLAt", "KTau", "AIEV", "AIEM", "AIEP"};

// The mash stream reader. 0x74CD50(size, align): align == 0 goes through
// 0x74CC40, which skips 0xA1 padding bytes and then aligns to 4; otherwise
// 0x74CC80 aligns to `align` (VERIFIED). Alignment is relative to the
// payload start, which is how the entity image is mapped.
struct Reader {
    const std::uint8_t* d;
    std::size_t size;
    std::size_t p;
    bool ok = true;

    std::uint32_t u32(std::size_t at) {
        if (at + 4 > size) { ok = false; return 0; }
        std::uint32_t v;
        std::memcpy(&v, d + at, 4);
        return v;
    }
    float f32(std::size_t at) {
        if (at + 4 > size) { ok = false; return 0.0f; }
        float v;
        std::memcpy(&v, d + at, 4);
        return v;
    }
    Vec4 v4(std::size_t at) { return Vec4{f32(at), f32(at + 4), f32(at + 8), f32(at + 12)}; }
    std::size_t read(std::size_t n, std::size_t align) {
        if (align == 0) {
            while (p < size && d[p] == 0xA1) ++p;
            align = 4;
        }
        const std::size_t r = p % align;
        if (r) p += align - r;
        const std::size_t at = p;
        p += n;
        if (p > size) ok = false;
        return at;
    }
    // A vector header is {?, count, data pointer, capacity}; a non-null
    // pointer means `count` u32 entries follow in the stream.
    std::vector<std::uint32_t> pointers(std::size_t at) {
        std::vector<std::uint32_t> out;
        const std::uint32_t count = u32(at + 4);
        const std::uint32_t ptr = u32(at + 8);
        if (!ok || count > 4096) { ok = false; return out; }
        if (ptr == 0) return out;
        const std::size_t a = read(std::size_t{count} * 4, 4);
        if (!ok) return out;
        out.reserve(count);
        for (std::uint32_t i = 0; i < count; ++i) out.push_back(u32(a + 4 * i));
        return out;
    }
};

bool read_value(Reader& r, Value& v) {
    const std::size_t h = r.read(4, 0);
    const std::uint32_t cls = r.u32(h);
    if (!r.ok || cls < k1dBx || cls > kZHSp) return false;
    const std::uint32_t sz = kValueSize[cls - k1dBx];
    r.p += sz - 4;
    if (r.p > r.size) return false;
    v.cls = cls;
    v.count = static_cast<int>((sz - 4) / 4);
    for (int i = 0; i < v.count; ++i) v.f[static_cast<std::size_t>(i)] = r.f32(h + 4 + 4 * static_cast<std::size_t>(i));
    return r.ok;
}

bool read_op(Reader& r, Op& op) {
    // 0x7523D0 / 0x7525C0 read each op as a 0x30 header (align 0) and then
    // the rest of the class size; 0x769280 unmashes the base.
    const std::size_t h = r.read(0x30, 0);
    const std::uint32_t cls = r.u32(h);
    const std::uint32_t sz = op_size(cls);
    if (!r.ok || sz == 0) return false;
    r.p += sz - 0x30;
    if (r.p > r.size) return false;
    op.cls = cls;
    op.offset = static_cast<std::uint32_t>(h);
    op.field24 = r.u32(h + 0x24);
    op.field28 = r.u32(h + 0x28);
    op.channel_mask = r.u32(h + 0x2C);
    const std::uint32_t nkeys = r.u32(h + 8);
    if (r.u32(h + 0xC) != 0 && nkeys != 0) {
        if (nkeys > 4096) return false;
        const std::size_t a = r.read(std::size_t{nkeys} * 4, 4);
        if (!r.ok) return false;
        op.keys.resize(nkeys);
        for (std::uint32_t i = 0; i < nkeys; ++i) op.keys[i] = r.f32(a + 4 * i);
    }
    const auto slots = r.pointers(h + 0x14);
    if (!r.ok) return false;
    op.slots.resize(slots.size());
    for (std::size_t i = 0; i < slots.size(); ++i) {
        if (slots[i] == 0) continue;
        if (!read_value(r, op.slots[i])) return false;
    }
    return r.ok;
}

void read_particle_shader(Reader& r, std::size_t h, ParticleShader& s) {
    s.animated_frames = r.u32(h + 0x0C);
    s.rotate = r.u32(h + 0x10);
    s.jitter = r.u32(h + 0x14);
    s.faces_camera = r.u32(h + 0x18);
    s.fixed_right = r.v4(h + 0x40);
    s.fixed_up = r.v4(h + 0x50);
    s.frame_count = r.u32(h + 0x1C);
    s.field20 = r.u32(h + 0x20);
    s.unit_scale = r.f32(h + 0x28);
    for (std::size_t i = 0; i < 8; ++i) s.colour[i] = r.v4(h + 0x060 + 16 * i);
    for (std::size_t i = 0; i < 16; ++i) s.colour_life[i] = r.v4(h + 0x0E0 + 16 * i);
    for (std::size_t i = 0; i < 8; ++i) s.size[i] = r.v4(h + 0x210 + 16 * i);
    for (std::size_t i = 0; i < 16; ++i) s.size_life[i] = r.v4(h + 0x290 + 16 * i);
    s.size_bias = r.v4(h + 0x390);
    for (std::size_t i = 0; i < 8; ++i) s.rotation[i] = r.v4(h + 0x3C0 + 16 * i);
    for (std::size_t i = 0; i < 8; ++i) s.frame[i] = r.v4(h + 0x440 + 16 * i);
    for (std::size_t i = 0; i < 6; ++i) s.jitter_block[i] = r.v4(h + 0x4C0 + 16 * i);
    s.copies = r.f32(h + 0x520);
    s.field524 = r.f32(h + 0x524);
    s.time_offset = r.f32(h + 0x528);
    s.time_scale = r.f32(h + 0x52C);
    s.angle_factor = r.f32(h + 0x53C);
}

bool printable_name(const std::uint8_t* d, std::size_t size, std::size_t& p, std::string& out) {
    const std::size_t start = p;
    while (p < size && d[p] != 0) {
        if (d[p] < 0x21 || d[p] > 0x7E) return false;
        ++p;
    }
    if (p >= size || p == start) return false;
    out.assign(reinterpret_cast<const char*>(d + start), p - start);
    ++p;
    return true;
}

}  // namespace

const char* class_tag(std::uint32_t cls) noexcept {
    return cls < 55 ? kTags[cls] : nullptr;
}

bool parse_system(const std::uint8_t* data, std::size_t size, std::uint32_t offset, System& out) {
    out = System{};
    if (data == nullptr || offset >= size) return false;
    Reader r{data, size, offset};
    const std::size_t m = r.read(0x90, 0x10);  // 0x4F03B0: 0x74CD50(0x90, 0x10)
    if (!r.ok) return false;
    out.model_offset = static_cast<std::uint32_t>(m);
    // Model +0x00: vector of emitter pointers (0x750D60 reads each as 0x1C).
    const auto emitters = r.pointers(m);
    if (!r.ok) return false;
    for (const std::uint32_t ep : emitters) {
        if (ep == 0) return false;  // every corpus system has all emitters
        Emitter em;
        const std::size_t e = r.read(0x1C, 4);
        if (!r.ok) return false;
        em.offset = static_cast<std::uint32_t>(e);
        em.capacity = r.u32(e);
        em.start = r.f32(e + 0x04);
        em.end = r.f32(e + 0x08);
        em.local = r.u32(e + 0x10) != 0;
        // Emitter +0x14 -> shader (0x7506B0): 0xC header, class, vt+0x24 size.
        if (r.u32(e + 0x14) != 0) {
            const std::size_t h = r.read(0x0C, 0);
            const std::uint32_t cls = r.u32(h);
            if (!r.ok || cls > kShaderParticle) return false;
            r.p += kShaderSize[cls] - 0x0C;
            if (r.p > size) return false;
            em.shader_class = cls;
            if (cls == kShaderParticle) {
                em.has_particle_shader = true;
                read_particle_shader(r, h, em.particle);
                em.blend = r.u32(h + 0x530);  // 0x7638FF -> 0x774A90
                em.same_depth = r.u32(h + 4) != 0;
            } else {
                em.has_particle_shader = false;
                const std::uint32_t mode = r.u32(h + 0x0C);  // 0x769820: 1 additive, 2 subtractive, else blend
                em.blend = mode == 1 ? 3 : mode == 2 ? 4 : 2;
                em.same_depth = r.u32(h + 4) != 0;
                if (cls == 3) {  // 0x7571D0 hands both to the draw at 0x7573C0
                    em.frame_columns = r.f32(h + 0x10);
                    em.last_frame = r.f32(h + 0x14);
                }
            }
        } else {
            return false;  // a shader-less emitter is not a corpus system
        }
        // Emitter +0x18 -> 0x14-byte op list (0x7523D0 / 0x7525C0).
        if (r.u32(e + 0x18) != 0) {
            const std::size_t ol = r.read(0x14, 4);
            const auto ops = r.pointers(ol);
            if (!r.ok) return false;
            for (const std::uint32_t q : ops) {
                if (q == 0) continue;
                Op op;
                if (!read_op(r, op)) return false;
                em.ops.push_back(std::move(op));
            }
        }
        out.emitters.push_back(std::move(em));
    }
    if (out.emitters.empty()) return false;
    // Model +0x14: vector of 0x2C plain objects (0x750DF0). None in the corpus.
    const auto extra = r.pointers(m + 0x14);
    if (!r.ok) return false;
    for (const std::uint32_t q : extra) {
        if (q == 0) continue;
        r.read(0x2C, 4);
        if (!r.ok) return false;
        ++out.extra_objects;
    }
    out.end_offset = static_cast<std::uint32_t>(r.p);
    // 0x4CDC90: one material name per emitter follows the model.
    std::size_t p = r.p;
    for (Emitter& em : out.emitters) {
        if (!printable_name(data, size, p, em.material)) return false;
    }
    return true;
}

std::vector<System> find_systems(const std::uint8_t* data, std::size_t size) {
    std::vector<System> out;
    if (data == nullptr || size <= 0x90) return out;
    for (std::size_t st = 0; st + 0x90 < size; st += 16) {
        std::uint32_t count, cap;
        std::memcpy(&count, data + st + 4, 4);
        std::memcpy(&cap, data + st + 12, 4);
        if (count < 1 || count > 64 || cap != count) continue;
        System s;
        if (parse_system(data, size, static_cast<std::uint32_t>(st), s)) out.push_back(std::move(s));
    }
    return out;
}

}  // namespace openusm::format::aeps
