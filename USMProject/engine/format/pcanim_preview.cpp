#include "format/pcanim_preview.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>
#include <numeric>
#include <utility>

#include "core/byte_reader.h"
#include "core/retail_string_hash.h"
#include "format/pcanim.h"
#include "format/pcanim_channels.h"

namespace openusm::format {
namespace {

using Vec = std::array<float, 3>;
using Quat = std::array<float, 4>;
using Matrix = std::array<float, 16>;
constexpr std::size_t kNone = 0xffff;
constexpr std::uint32_t kArbitraryPO = 0xc5e45dcfu;
constexpr std::uint32_t kTorsoOneNeck = 0x70ea5df2u;
constexpr std::uint32_t kTorsoTwoNeck = 0x7e916d6au;
constexpr std::uint32_t kFkArms = 0xe01f4f4du;
constexpr std::uint32_t kArmsIk = 0xf0ad5c8eu;
constexpr std::uint32_t kLegsIk = 0xa556994fu;
constexpr auto kFingerCurl = retail_hash("Five Finger Top 2 Knuckle Curl Entropy Compressed");
constexpr std::uint32_t kFakeroot = 0xb916e121u;
// VENOM_SPIDER keeps the playable Venom's clip bank, but its own PCSKEL
// also emits 31 controls beyond the 60 mesh bones, including the tongue.
constexpr bool venom_rig(std::uint32_t identity) noexcept {
    return identity == retail_hash("venom") || identity == retail_hash("venom_spider");
}
constexpr auto kBeetle = retail_hash("beetle");
constexpr std::uint32_t kVenomTentacleScalars = 0x464a04d8u;
constexpr std::array kVenomTentacleRoots{retail_hash("UpLeftTent_1"),retail_hash("UpRightTent_1"),
    retail_hash("LowLeftTent_1"),retail_hash("LowRightTent_1"),retail_hash("Tongue_1")};
constexpr std::uint32_t kClassicSpiderMan = 0x1189ab87u;
constexpr std::uint32_t kBlackSuit = 0xe9216c56u;
constexpr std::uint32_t kCarnage = 0xaf56c911u;
constexpr std::uint32_t kNickFury = 0xb9c7600au;
constexpr std::uint32_t kSpideyV08 = 0x43366c2fu;
constexpr auto kSkinGang = retail_hash("gang_skin_base");
constexpr auto kSkinGangCutscene = retail_hash("gang_skin_base_igc");

// A mesh lists its bones in its own order; the entity's child records pair
// each one (+0x40) with its skeleton output (+0x42, one based: 0x4D0EA4).
// These are the character files of the PC packs where the two orders differ,
// read from their entities (corpus test CutSceneCastCorpus.moved_mesh_bones):
// bones first..last go to output bone + shift, the rest keep their number.
struct MovedBones {
    struct Run { std::size_t first = 0, last = 0; std::ptrdiff_t shift = 0; };
    std::uint32_t model;
    std::size_t bones;
    std::array<Run,11> runs;
    std::size_t follower = kNone;  // an output no component drives: it follows the head
};
constexpr std::array<MovedBones,12> kMovedBones{{
    {kCarnage,48,{{{7,7,32},{8,39,-1}}}},
    {retail_hash("sable"),72,{{{12,13,56},{14,14,-2},{15,16,55},{17,71,-4}}}},
    {kNickFury,59,{{{26,26,33},{27,47,-1},{48,48,10},{49,58,-2}}}},
    // The entity numbers the gang's extra head joint 49 on a 48-output rig.
    {kSkinGang,49,{{{8,8,40},{9,48,-1}}},48},
    {kSkinGangCutscene,49,{{{8,8,40},{9,48,-1}}},48},
    {retail_hash("sharon_carter"),71,{{{8,8,60},{9,10,-1},{11,12,55},{13,31,-3},{32,32,37},{33,53,-4},
                                      {54,54,16},{55,56,-5},{57,57,8},{58,58,6},{59,70,-7}}}},
    {retail_hash("green_goblin"),75,{{{26,26,47},{27,47,-1},{48,48,26},{49,74,-2}}}},
    {retail_hash("gmu_businessman"),59,{{{42,47,1},{48,48,-6}}}},
    {retail_hash("gmu_cop_fat"),56,{{{40,45,1},{46,46,-6}}}},
    {retail_hash("gmu_cop_thin"),59,{{{42,47,1},{48,48,-6}}}},
    {retail_hash("gmu_cop_thin_igc"),59,{{{42,47,1},{48,48,-6}}}},
    {retail_hash("gmu_child_male"),59,{{{42,47,1},{48,48,-6}}}},
}};
const MovedBones* find_moved_bones(std::uint32_t model, std::size_t bones) noexcept {
    for (const auto& moved : kMovedBones)
        if (moved.model == model && moved.bones == bones) return &moved;
    return nullptr;
}
std::vector<std::size_t> bone_outputs(const MovedBones& moved) {
    std::vector<std::size_t> outputs(moved.bones);
    std::iota(outputs.begin(),outputs.end(),std::size_t{0});
    for (const auto& run : moved.runs)
        for (std::size_t i = run.first; i <= run.last && run.last; ++i)
            outputs[i] = static_cast<std::size_t>(static_cast<std::ptrdiff_t>(i)+run.shift);
    return outputs;
}
constexpr auto kPedShared = retail_hash("ped_shared");
constexpr auto kPedMale = retail_hash("ped_male");
constexpr auto kPedFemale = retail_hash("ped_fem");

template<class T> T take(Result<T> result) {
    if (!result) throw result.error();
    return std::move(*result);
}

void require(bool condition, Error error = Error::ValidationFailed) {
    if (!condition) throw error;
}

PcmeshBytes slice(PcmeshBytes bytes, std::size_t at, std::size_t size) {
    return take(PcmeshSpan{at, size}.slice(bytes.data, bytes.size));
}

std::uint32_t u32(PcmeshBytes bytes, std::size_t at) {
    return take(ByteReader(bytes.data, bytes.size).u32_at(at));
}

std::size_t u16(PcmeshBytes bytes, std::size_t at) {
    ByteReader reader(bytes.data, bytes.size);
    reader.seek(at);
    return take(reader.u16());
}

template<std::size_t N> std::array<float, N> floats(PcmeshBytes bytes, std::size_t at) {
    const auto field = slice(bytes, at, N * 4);
    std::array<float, N> result{};
    for (std::size_t i = 0; i < N; ++i) {
        const auto bits = u32(field, i * 4);
        std::memcpy(&result[i], &bits, 4);
        require(std::isfinite(result[i]));
    }
    return result;
}

bool close(const Matrix& a, const Matrix& b, float tolerance = 0.001f) {
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (!(std::abs(a[i] - b[i]) <= tolerance)) return false;
    }
    return true;
}

Matrix multiply(const Matrix& a, const Matrix& b) {
    Matrix out{};
    for (std::size_t i = 0; i < 4; ++i)
        for (std::size_t j = 0; j < 4; ++j)
            for (std::size_t k = 0; k < 4; ++k) out[i*4+j] += a[i*4+k] * b[k*4+j];
    return out;
}

// The PC component's basis convention (0x5FC820), checked against the
// serialized PCMESH bind matrices with the PCSKEL parent transform applied.
Matrix local_matrix(const Quat& q, const Vec& p) {
    const auto x = q[0], y = q[1], z = q[2], w = q[3];
    return {1-2*(y*y+z*z), 2*(x*y-z*w), 2*(x*z+y*w), 0,
            2*(x*y+z*w), 1-2*(x*x+z*z), 2*(y*z-x*w), 0,
            2*(x*z-y*w), 2*(y*z+x*w), 1-2*(x*x+y*y), 0,
            p[0], p[1], p[2], 1};
}

Vec direction(const Vec& p, const Matrix& m) {
    Vec out{};
    for (std::size_t i = 0; i < 3; ++i)
        out[i] = p[0]*m[i] + p[1]*m[i+4] + p[2]*m[i+8];
    return out;
}

Vec point(const Vec& p, const Matrix& m) {
    auto out = direction(p,m);
    for (std::size_t i = 0; i < 3; ++i) out[i] += m[i+12];
    return out;
}

Vec cross(const Vec& a, const Vec& b) {
    return {a[1]*b[2] - a[2]*b[1], a[2]*b[0] - a[0]*b[2], a[0]*b[1] - a[1]*b[0]};
}

float dot(const Vec& a, const Vec& b) {
    return a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
}

Matrix inverse_rigid(const Matrix& m) {
    Matrix inverse{m[0],m[4],m[8],0, m[1],m[5],m[9],0, m[2],m[6],m[10],0, 0,0,0,1};
    const auto p = point({-m[12],-m[13],-m[14]}, inverse);
    std::copy(p.begin(), p.end(), inverse.begin()+12);
    require(close(multiply(m, inverse), local_matrix({0,0,0,1}, {})));
    return inverse;
}

Matrix inverse_bind_matrix(const Matrix& m) {
    // PCANIM_REAL_CORPUS: Sable's PCMESH has scaled bind bases. Invert the
    // serialized affine basis before composing it with the sampled pose.
    const Vec x{m[0], m[1], m[2]}, y{m[4], m[5], m[6]}, z{m[8], m[9], m[10]};
    const auto a = cross(y,z), b = cross(z,x), c = cross(x,y);
    const auto determinant = dot(x,a);
    require(std::isfinite(determinant) && std::abs(determinant) > 1e-6f);
    Matrix inverse{a[0]/determinant,b[0]/determinant,c[0]/determinant,0,
                   a[1]/determinant,b[1]/determinant,c[1]/determinant,0,
                   a[2]/determinant,b[2]/determinant,c[2]/determinant,0,0,0,0,1};
    const auto p = direction({-m[12],-m[13],-m[14]}, inverse);
    std::copy(p.begin(), p.end(), inverse.begin()+12);
    require(close(multiply(m, inverse), local_matrix({0,0,0,1}, {})));
    return inverse;
}

Quat expand(const Vec& p) {
    return {p[0],p[1],p[2],std::sqrt(std::abs(1-p[0]*p[0]-p[1]*p[1]-p[2]*p[2]))};
}

// PC 0x5F2C80/0x5F29A0: normalize the delta, left-multiply, keep XYZ
// with positive W. The next sample reconstructs W from the stored XYZ.
Vec rotate_step(const Vec& position, const Vec& velocity) {
    auto a = expand(velocity);
    const auto b = expand(position);
    const float norm = std::sqrt(a[0]*a[0]+a[1]*a[1]+a[2]*a[2]+a[3]*a[3]);
    require(std::isfinite(norm) && norm > 0);
    for (auto& value : a) value /= norm;
    const float w = a[3]*b[3]-a[0]*b[0]-a[1]*b[1]-a[2]*b[2];
    const float sign = w < 0 ? -1.0f : 1.0f;
    return {sign*(a[3]*b[0]+a[0]*b[3]+a[1]*b[2]-a[2]*b[1]),
            sign*(a[3]*b[1]+a[1]*b[3]+a[2]*b[0]-a[0]*b[2]),
            sign*(a[3]*b[2]+a[2]*b[3]+a[0]*b[1]-a[1]*b[0])};
}

void advance_track(Vec& value, Vec& velocity, const Vec& sample, std::size_t frame, bool rotation) {
    if (frame == 0) {
        value = sample;
        return;
    }
    for (std::size_t i = 0; i < 3; ++i) velocity[i] += sample[i];
    if (rotation) value = rotate_step(value, velocity);
    else for (std::size_t i = 0; i < 3; ++i) value[i] += velocity[i];
}

float sample_units(std::int32_t sample, float scale, std::size_t frame) {
    return static_cast<float>(static_cast<double>(sample) * static_cast<double>(scale) /
                              (frame == 0 ? 4096.0 : 1024.0));
}

PcmeshBytes directory_item(PcmeshBytes directory, std::size_t index, std::size_t expected) {
    const std::size_t count = u32(directory, 0);
    require(count == expected && count <= 128 && index < count);
    const std::size_t start = u32(directory, 4+index*4);
    require(start >= 4+count*4 && start < directory.size);
    std::size_t end = directory.size;
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t off = u32(directory, 4+i*4);
        require(off >= 4+count*4 && off < directory.size && (i == index || off != start));
        if (off > start) end = std::min(end, off);
    }
    return slice(directory, start, end-start);
}

struct Bone {
    std::size_t index, parent, rotation, translation;
    Quat rest_q;
    Vec rest_p;
    Matrix rest_local;
    std::size_t twist_wrist = kNone;
    std::size_t twist_forearm = kNone;
    float bind_wrist_roll = 0;
    std::size_t finger_lane = kNone;
};

struct SkeletonComponent {
    std::uint32_t type;
    PcmeshBytes shape;
};

struct ComponentOrdinal {
    std::size_t slot = kNone, shape = 0, rest = 0;
};

struct PoseTracks {
    std::size_t base, rotation_count;
    std::vector<std::size_t> active;
    PcanimChannelSamples samples;
};

constexpr std::size_t finger_width(std::size_t lane) {
    return lane < 2 ? 3 : (lane < 10 ? 2 : 1);
}

struct FingerTracks {
    std::uint32_t mask = 0;
    std::size_t channels = 0;
    PcanimChannelSamples samples;
    std::array<Vec, 20> pose{}, velocity{};

    void advance(std::size_t frame, float scale) {
        auto cursor = frame*channels;
        for (std::size_t lane = 0; lane < pose.size(); ++lane) {
            if (!(mask & (1u << lane))) continue;
            Vec value{};
            for (std::size_t i = 0; i < finger_width(lane); ++i)
                value[i] = sample_units(samples.values[cursor++], scale, frame);
            advance_track(pose[lane], velocity[lane], value, frame, lane < 2);
        }
    }
};

Matrix finger_matrix(std::size_t lane, const Vec& p, const FingerTracks& tracks) {
    if (lane < 2) return local_matrix(expand(tracks.pose[lane]), p);
    // 0x5F4170 combines a Y and a Z angle for the proximal joint.
    // 0x5F3080 uses Y for the two distal knuckles. The thumb tips
    // double the middle-knuckle angle, limited by 0x5F42D0.
    if (lane < 10) {
        const auto y = tracks.pose[lane][0]*0.5f;
        const auto z = tracks.pose[lane][1]*0.5f;
        const auto sy = std::sin(y), cy = std::cos(y);
        const auto sz = std::sin(z), cz = std::cos(z);
        return local_matrix({sy*sz,sy*cz,cy*sz,cy*cz},p);
    }
    auto angle = tracks.pose[lane < 20 ? lane : lane-10][0];
    if (lane == 20 || lane == 21) angle = std::clamp(angle*2.0f, -1.570795f, 1.570795f);
    const auto half = angle*0.5f;
    return local_matrix({0,std::sin(half),0,std::cos(half)},p);
}

struct SkinVertex {
    Vec base;
    std::array<std::size_t, 4> bones{};
    std::array<float, 4> weights{};
};

void add_pose_bone(std::vector<Bone>& bones, const std::vector<Matrix>& bind,
                   std::size_t index, std::size_t parent, std::size_t rotation,
                   std::size_t translation, const Quat& q, const Vec& p,
                   bool match_bind = true) {
    require(index < bind.size() && (parent == kNone || parent < bind.size()) && parent != index);
    const auto local = local_matrix(q, p);
    // The standard character builders use PCSKEL pose locals. PCMESH bind
    // matrices are independent inputs to skinning and can have other rotations.
    if (match_bind) require(close(parent == kNone ? local : multiply(local, bind[parent]), bind[index]));
    else (void)inverse_rigid(local);
    bones.push_back({index, parent, rotation, translation, q, p, local});
}

void add_bind_bone(std::vector<Bone>& bones, const std::vector<Matrix>& bind,
                   std::size_t index, std::size_t parent) {
    if (index == kNone || index == 0xffffffffu) return;
    require(index < bind.size() && (parent == kNone || parent < bind.size()) && parent != index);
    const auto local = parent == kNone ? bind[index] : multiply(bind[index], inverse_bind_matrix(bind[parent]));
    bones.push_back({index, parent, kNone, kNone, {}, {}, local});
}

float wrist_roll(const Matrix& hand, const Matrix& inverse_forearm) {
    const auto local = multiply(hand, inverse_forearm);
    return std::atan2(local[6]-local[9], local[5]+local[10]);
}

void add_twist_bone(std::vector<Bone>& bones, const std::vector<Matrix>& bind,
                    std::size_t index, std::size_t parent, std::size_t wrist, std::size_t forearm) {
    add_bind_bone(bones, bind, index, parent);
    auto& bone = bones.back();
    bone.twist_wrist = wrist;
    bone.twist_forearm = forearm;
    bone.bind_wrist_roll = wrist_roll(bind[wrist], inverse_bind_matrix(bind[forearm]));
}

Vec normalized(Vec v) {
    const float length = std::sqrt(dot(v, v));
    require(std::isfinite(length) && length > 0.000001f);
    for (auto& axis : v) axis /= length;
    return v;
}

Vec row(const Matrix& m, std::size_t i) {
    return {m[4*i], m[4*i+1], m[4*i+2]};
}

Matrix ik_basis(const Vec& origin, const Matrix& target, float& distance, const Matrix* clavicle = nullptr,
                bool right = false) {
    const Vec difference{target[12]-origin[0], target[13]-origin[1], target[14]-origin[2]};
    distance = std::sqrt(dot(difference, difference));
    const auto x = normalized(difference);
    // 0x5EF340 uses the foot's Y axis. The two arm callbacks at 0x5EEEE0
    // and 0x5EF100 instead blend directions from the clavicle basis.
    auto hint = cross(x, row(clavicle ? *clavicle : target, 1));
    if (clavicle) {
        const float amount = dot(x, row(*clavicle, 1)) * (right ? -1.0f : 1.0f);
        for (std::size_t i = 0; i < 3; ++i)
            hint[i] = hint[i]*(1-std::abs(amount)) - (*clavicle)[i]*std::abs(amount) + (*clavicle)[8+i]*amount;
    }
    const auto z = normalized(cross(x, hint));
    const auto y = cross(z, x);
    return {x[0],x[1],x[2],0, y[0],y[1],y[2],0, z[0],z[1],z[2],0, origin[0],origin[1],origin[2],1};
}

Matrix leg_segment(const Matrix& basis, float cosine, float sine, float roll, const Vec& origin) {
    const float c = std::cos(roll), s = std::sin(roll);
    const Matrix local{cosine,sine*c,sine*s,0, -sine,cosine*c,cosine*s,0,
                       0,-s,c,0, origin[0],origin[1],origin[2],1};
    const auto m = multiply(local, basis);
    // The leg wrapper at 0x5F16E0 changes the solver's axes before skinning.
    return {-m[0],-m[1],-m[2],0, -m[8],-m[9],-m[10],0,
            -m[4],-m[5],-m[6],0, m[12],m[13],m[14],1};
}

std::array<Matrix, 2> solve_ik(const Vec& origin, const std::array<float, 5>& coefficients,
                              const Matrix& target, float roll, const Matrix* clavicle = nullptr,
                              bool right = false) {
    float distance = 0;
    const auto basis = ik_basis(origin, target, distance, clavicle, right);
    const auto cosine = [&](std::size_t i) {
        const float v = coefficients[2*i]*distance + coefficients[2*i+1]/distance;
        require(std::isfinite(v));
        return std::clamp(v, -1.0f, 1.0f);
    };
    const float upper = cosine(0), lower = cosine(1);
    const float rise = std::sqrt(1-upper*upper);
    const float length = coefficients[4];
    const Vec knee{length*upper, length*rise*std::cos(roll), length*rise*std::sin(roll)};
    return {leg_segment(basis, upper, rise, roll, {}),
            leg_segment(basis, lower, -std::sqrt(1-lower*lower), roll, knee)};
}

struct LegRest {
    std::array<std::size_t, 4> indices;
    Vec hip, toe_position;
    std::array<float, 5> coefficients;
    float roll, roll_adjustment;
};

struct LegPreview {
    std::vector<Bone> bones;
    std::vector<std::array<Matrix, 8>> locals;
    std::array<bool, 8> driven{};
};

struct IkTrack {
    std::uint32_t mask = 0;
    std::size_t channels = 0;
    PcanimChannelSamples samples;
};

IkTrack read_ik_track(PcmeshBytes descriptor, PcmeshBytes stream, std::size_t frames, bool wide) {
    IkTrack track;
    track.mask = u32(descriptor, 0);
    require(track.mask != 0 && track.mask <= 0xf);
    for (std::size_t bit = 0; bit < 4; ++bit)
        if (track.mask & (1u << bit)) track.channels += bit < 2 ? 3 : 7;
    const auto desc = slice(descriptor, 4, track.channels);
    track.samples = take(decode_pcanim_channels(stream.data, stream.size, desc.data, track.channels, frames, wide));
    return track;
}

void advance_ik(const IkTrack& track, std::array<Vec,8>& current, std::array<Vec,8>& velocity,
                std::size_t frame, float scale) {
    std::size_t cursor = frame*track.channels;
    const auto update = [&](std::size_t lane, std::size_t width, bool rotation) {
        Vec values{};
        for (std::size_t i = 0; i < width; ++i)
            values[i] = sample_units(track.samples.values[cursor++], scale, frame);
        advance_track(current[lane], velocity[lane], values, frame, rotation);
    };
    // 0x600060 supplies the common four-lane stream. For each endpoint,
    // 0x600540 and 0x5FFE50 consume rotation XYZ, target XYZ and one roll.
    for (std::size_t side = 0; side < 2; ++side)
        if (track.mask & (1u << side)) update(side, 3, true);
    for (std::size_t side = 0; side < 2; ++side) {
        if (!(track.mask & (4u << side))) continue;
        update(2+side, 3, true);
        update(4+side, 3, false);
        update(6+side, 1, false);
    }
}

LegPreview build_legs(PcmeshBytes shape, PcmeshBytes rest, PcmeshBytes descriptor, PcmeshBytes stream,
                      const std::vector<Matrix>& bind, std::size_t frames, float scale, bool wide,
                      bool match_bind) {
    const auto track = read_ik_track(descriptor, stream, frames, wide);
    const auto pelvis = u32(shape, 0xb0);
    require(pelvis < bind.size());
    const auto inverse_pelvis = inverse_rigid(bind[pelvis]);
    LegPreview legs;
    std::array<LegRest, 2> sides{};
    for (std::size_t side = 0; side < sides.size(); ++side) {
        auto& data = sides[side];
        data.indices = {u32(shape,0xa0+side*8), u32(shape,0xa4+side*8),
                        u32(shape,0x98+side*4), u32(shape,0x90+side*4)};
        for (const auto index : data.indices) require(index < bind.size());
        data.hip = floats<3>(shape,0x30+side*24);
        data.coefficients = floats<5>(shape,0x60+side*24);
        require(data.coefficients[0] > 0 && data.coefficients[2] > 0 && data.coefficients[4] > 0);
        data.toe_position = floats<3>(shape,side*12);
        data.roll = floats<1>(rest,0x58+side*4)[0];
        auto foot = multiply(bind[data.indices[2]], inverse_pelvis);
        if (match_bind) {
            foot = local_matrix(floats<4>(rest,0x20+side*16), floats<3>(rest,0x40+side*12));
            const auto toe = local_matrix(floats<4>(rest,side*16), data.toe_position);
            require(close(multiply(foot, bind[pelvis]), bind[data.indices[2]]) &&
                    close(multiply(toe, bind[data.indices[2]]), bind[data.indices[3]]));
        }

        // Fit the bend plane to the serialized render bind pose. The unadjusted
        // default roll leaves a measured offset in the hip/knee matrices.
        float distance = 0;
        const auto basis = ik_basis(data.hip, foot, distance);
        const auto thigh_y = row(multiply(bind[data.indices[0]], inverse_pelvis), 1);
        data.roll_adjustment = std::atan2(dot(thigh_y,row(basis,1)), -dot(thigh_y,row(basis,2))) - data.roll;
        const auto joints = solve_ik(data.hip, data.coefficients, foot, data.roll+data.roll_adjustment);
        // Green Goblin's skeleton keeps his hips 0.16 m below those of his mesh,
        // and Beetle's thighs are turned: there is no bind pose to fit, so the
        // stored roll stands (U37). The game solves the leg either way.
        for (std::size_t i = 0; i < 2; ++i)
            if (!close(multiply(joints[i], bind[pelvis]), bind[data.indices[i]])) data.roll_adjustment = 0;
        for (std::size_t i = 0; i < 4; ++i) {
            const bool toe_joint = i == 3;
            add_bind_bone(legs.bones, bind, data.indices[i], toe_joint ? data.indices[2] : pelvis);
            legs.driven[side*4+i] = (track.mask & (1u << (toe_joint ? side : side+2))) != 0;
        }
    }

    legs.locals.resize(frames);
    std::array<Vec, 8> current{}, velocity{};
    for (std::size_t frame = 0; frame < frames; ++frame) {
        advance_ik(track, current, velocity, frame, scale);
        for (std::size_t side = 0; side < sides.size(); ++side) {
            const auto& data = sides[side];
            const auto first = side*4;
            auto& local = legs.locals[frame];
            if (legs.driven[first]) {
                local[first+2] = local_matrix(expand(current[2+side]), current[4+side]);
                const auto joints = solve_ik(data.hip, data.coefficients, local[first+2],
                                              current[6+side][0]+data.roll_adjustment);
                local[first] = joints[0];
                local[first+1] = joints[1];
            }
            if (legs.driven[first+3]) local[first+3] = local_matrix(expand(current[side]), data.toe_position);
            for (std::size_t i = first; i < first+4; ++i)
                if (legs.driven[i]) for (const auto value : local[i]) require(std::isfinite(value));
        }
    }
    return legs;
}

struct ArmSide {
    std::array<std::size_t,4> indices{};
    Vec clavicle_position{}, shoulder_offset{}, hand_target{};
    Quat clavicle_rotation{}, hand_rotation{};
    std::array<float,5> coefficients{};
    float roll = 0;
};

struct ArmIkPreview {
    std::size_t root = kNone, chest = kNone;
    std::array<ArmSide,2> sides{};
    std::vector<Bone> bones;
    IkTrack track;
};

bool arm_rest_matches_bind(PcmeshBytes shape, PcmeshBytes rest, const std::vector<Matrix>& bind) {
    const auto chest = u32(shape,0xf0), root = u32(shape,0xf4);
    require(chest < bind.size() && root < bind.size());
    for (std::size_t side = 0; side < 2; ++side) {
        const auto clavicle = u32(shape,0xc0+4*side), hand = u32(shape,0xc8+4*side);
        require(clavicle < bind.size() && hand < bind.size());
        if (!close(multiply(local_matrix(floats<4>(rest,side*16),floats<3>(shape,side*12)),
                            bind[chest]),bind[clavicle]) ||
            !close(multiply(local_matrix(floats<4>(rest,0x20+side*16),floats<3>(rest,0x40+side*12)),
                            bind[root]),bind[hand])) return false;
    }
    return true;
}

// U37: which skeleton output each bind matrix of a mesh belongs to. A mesh keeps
// its bones as the hierarchy is walked; the skeleton numbers the helpers it adds
// (hair, coat, the hand an item hangs from) after everybody else. So each helper
// at the end of the outputs goes behind the last bone below its parent.
// DIFFERENTIAL: Green Goblin, Kong, Sharon Carter and Silver Sable (75, 55, 71
// and 72 bones): their helpers' stored places then agree with the bind pose.
// Empty when the plain order leaves them nearer.
std::vector<std::size_t> hierarchy_palette(PcmeshBytes torso, bool two_neck, PcmeshBytes arm, PcmeshBytes leg,
                                           PcmeshBytes finger, PcmeshBytes helper, PcmeshBytes helper_rest,
                                           const std::vector<Matrix>& bind) {
    const auto count = bind.size();
    const std::size_t nq = u32(helper,4), np = u32(helper,8), joints = u32(helper,0);
    require(nq <= 4096 && np <= 4096 && joints <= 4096);
    const auto records = slice(helper,u32(helper,0x18),joints*48);
    std::vector<std::size_t> parent(count,kNone);
    const auto hang = [&](std::size_t bone, std::size_t from) { if (bone < count && from < count) parent[bone] = from; };
    for (std::size_t i = 0; i < 5; ++i) hang(u32(torso,0x5c+i*4),u32(torso,0x58+i*4));
    if (two_neck) hang(u32(torso,0x70),u32(torso,0x64));
    for (std::size_t side = 0; side < 2; ++side) {
        const std::size_t clavicle = u32(arm,0xc0+4*side), upper = u32(arm,0xd0+4*side), fore = u32(arm,0xd8+4*side);
        hang(clavicle,u32(arm,0xf0));
        hang(upper,clavicle);
        hang(fore,upper);
        hang(u32(arm,0xc8+4*side),fore);
        for (std::size_t twist = 0; twist < 2; ++twist) hang(u32(arm,0xe0+side*8+twist*4),fore);
        if (leg.data) {  // thigh, calf, foot, toe
            const std::size_t thigh = u32(leg,0xa0+side*8), calf = u32(leg,0xa4+side*8), foot = u32(leg,0x98+side*4);
            hang(thigh,u32(leg,0xb0));
            hang(calf,thigh);
            hang(foot,calf);
            hang(u32(leg,0x90+side*4),foot);
        }
    }
    if (finger.data && finger.size >= 0x1e8)
        for (std::size_t lane = 0; lane < 10; ++lane)
            for (std::size_t joint = 0; joint < 3; ++joint)
                hang(u32(finger,0x168+(10*joint+lane)*4),u32(finger,lane == 1 || lane >= 6 ? 0x1e4 : 0x1e0));
    std::vector<std::size_t> record_of(count,kNone);
    for (std::size_t i = 0; i < joints; ++i) {
        const std::size_t output = u16(records,i*48+0x24);
        if (output >= count) continue;
        record_of[output] = i;
        hang(output,u16(records,i*48+0x26));
    }
    auto tail = count;
    while (tail > 0 && record_of[tail-1] != kNone) --tail;
    std::vector<std::size_t> order(tail);
    for (std::size_t i = 0; i < tail; ++i) order[i] = i;
    for (std::size_t output = tail; output < count; ++output) {
        auto at = order.end();
        for (auto it = order.begin(); it != order.end(); ++it) {
            auto up = *it;
            for (std::size_t step = 0; step < count && up != kNone && up != parent[output]; ++step) up = parent[up];
            if (parent[output] != kNone && up == parent[output]) at = it+1;
        }
        order.insert(at,output);
    }
    // How far the helpers' stored places are from the bind pose, in each order.
    const auto misfit = [&](const std::vector<std::size_t>& slots) {
        std::vector<std::size_t> slot_of(count);
        for (std::size_t slot = 0; slot < count; ++slot) slot_of[slots[slot]] = slot;
        float sum = 0;
        for (std::size_t output = 0; output < count; ++output) {
            if (record_of[output] == kNone || parent[output] == kNone) continue;
            const auto record = slice(records,record_of[output]*48,48);
            const std::size_t p = u16(record,0x22);
            const auto place = point(floats<3>(u16(record,0x2a) ? slice(helper_rest,16+nq*16,np*12)
                : slice(helper,u32(helper,0x14),u16(helper,0xe)*12),p*12),bind[slot_of[parent[output]]]);
            for (std::size_t k = 0; k < 3; ++k) sum += std::abs(place[k]-bind[slot_of[output]][12+k]);
        }
        return sum;
    };
    std::vector<std::size_t> plain(count);
    for (std::size_t i = 0; i < count; ++i) plain[i] = i;
    if (order == plain || !(misfit(order) < misfit(plain))) return {};
    return order;
}

ArmIkPreview read_ik_arms(PcmeshBytes shape, PcmeshBytes rest, PcmeshBytes descriptor,
                         PcmeshBytes stream, const std::vector<Matrix>& bind,
                         std::size_t frames, bool wide) {
    ArmIkPreview arms;
    arms.track = read_ik_track(descriptor,stream,frames,wide);
    // 0x5F7760 works in the reference bone's space, composing the two
    // clavicles from their local offsets and the current chest transform.
    arms.chest = u32(shape,0xf0);
    arms.root = u32(shape,0xf4);
    require(arms.chest < bind.size() && arms.root < bind.size());
    for (std::size_t side = 0; side < arms.sides.size(); ++side) {
        auto& arm = arms.sides[side];
        arm.indices = {u32(shape,0xc0+4*side),u32(shape,0xd0+4*side),
                       u32(shape,0xd8+4*side),u32(shape,0xc8+4*side)};
        arm.clavicle_position = floats<3>(shape,side*12);
        arm.shoulder_offset = floats<3>(shape,0x30+side*12);
        arm.coefficients = floats<5>(shape,0x90+side*24);
        require(arm.coefficients[0] > 0 && arm.coefficients[2] > 0 && arm.coefficients[4] > 0);
        arm.clavicle_rotation = floats<4>(rest,side*16);
        arm.hand_rotation = floats<4>(rest,0x20+side*16);
        arm.hand_target = floats<3>(rest,0x40+side*12);
        arm.roll = floats<1>(rest,0x58+side*4)[0];
        for (const auto index : arm.indices) {
            require(index < bind.size());
            add_bind_bone(arms.bones,bind,index,arms.root);
        }
        auto parent = arm.indices[2];
        for (std::size_t helper = 0; helper < 2; ++helper) {
            const auto index = u32(shape,0xe0+side*8+helper*4);
            if (index == 0xffffffffu || index == kNone) continue;
            add_twist_bone(arms.bones,bind,index,parent,arm.indices[3],arm.indices[2]);
            parent = index;
        }
    }
    return arms;
}

std::array<Matrix,4> solve_arm(const ArmSide& arm, const Matrix& chest, const std::array<Vec,8>& pose,
                               std::uint32_t mask, std::size_t side) {
    const auto clav_q = (mask & (1u << side)) ? expand(pose[side]) : arm.clavicle_rotation;
    const bool driven = (mask & (4u << side)) != 0;
    const auto hand = local_matrix(driven ? expand(pose[2+side]) : arm.hand_rotation,
                                   driven ? pose[4+side] : arm.hand_target);
    const auto clavicle = multiply(local_matrix(clav_q,arm.clavicle_position),chest);
    const auto joints = solve_ik(point(arm.shoulder_offset,clavicle),arm.coefficients,hand,
                                 driven ? pose[6+side][0] : arm.roll,&clavicle,side != 0);
    return {clavicle,joints[0],joints[1],hand};
}

PcmeshBytes arbitrary_order(PcmeshBytes shape) {
    const std::size_t joints = u32(shape, 0);
    require(joints <= 4096);
    return slice(shape, u32(shape, 0x1c), joints * 4);
}

std::vector<Bone> arbitrary_bones(PcmeshBytes shape, PcmeshBytes rest,
                                  std::size_t nq, std::size_t np, const std::vector<Matrix>& bind,
                                  bool match_bind, std::size_t lane_base = 0,
                                  std::size_t mesh_bind_count = 0) {
    require(u32(rest, 0) == nq && u32(rest, 4) == nq + np);
    const auto default_q = slice(rest, 16, nq * 16);
    const auto default_p = slice(rest, 16 + nq * 16, np * 12);
    const auto fixed_q = slice(shape, u32(shape, 0x10), u16(shape, 0xc) * 16);
    const auto fixed_p = slice(shape, u32(shape, 0x14), u16(shape, 0xe) * 12);
    const auto order = arbitrary_order(shape);
    const std::size_t joints = order.size / 4;
    const auto records = slice(shape, u32(shape, 0x18), joints * 48);
    std::vector<Bone> bones;
    std::vector<bool> visited(joints);
    for (std::size_t i = 0; i < joints; ++i) {
        const std::size_t record = u32(order, i * 4);
        require(record < joints && !visited[record]);
        visited[record] = true;
        const auto bytes = slice(records, record * 48, 48);
        const auto index = u16(bytes, 0x24), parent = u16(bytes, 0x26);
        if (index == kNone) continue;
        // Carry clips can emit an extra actor/root past the selected
        // character's mesh palette. Rendered joints still require a valid parent.
        if (index >= bind.size()) continue;
        const auto q = u16(bytes, 0x20), p = u16(bytes, 0x22);
        const auto q_pose = u16(bytes, 0x28), p_pose = u16(bytes, 0x2a);
        require(q_pose <= 1 && p_pose <= 1);
        add_pose_bone(bones, bind, index, parent, q_pose ? lane_base+q : kNone,
                      p_pose ? lane_base+nq+p : kNone,
                      floats<4>(q_pose ? default_q : fixed_q, q * 16),
                      floats<3>(p_pose ? default_p : fixed_p, p * 12),
                      match_bind && (!mesh_bind_count || index < mesh_bind_count));
    }
    return bones;
}

// The position lane (retail 0x4981E0) of one named ArbitraryPO helper, frame
// by frame. The parent is not applied, as in the original. Without samples the
// skeleton's default pose stands.
std::vector<Vec> helper_track(PcmeshBytes shape, PcmeshBytes rest, std::uint32_t name, std::size_t frames,
                              const std::vector<std::size_t>* active, const PcanimChannelSamples* samples,
                              float scale) {
    const std::size_t nq = u32(shape,4), np = u32(shape,8), joints = u32(shape,0);
    require(nq <= 4096 && np <= 4096 && joints <= 4096);
    const auto records = slice(shape,u32(shape,0x18),joints*48);
    for (std::size_t i = 0; i < joints; ++i) {
        if (u32(records,i*48) != name) continue;
        const std::size_t p = u16(records,i*48+0x22);
        const bool posed = u16(records,i*48+0x2a) != 0;
        const auto base = posed ? floats<3>(slice(rest,16+nq*16,np*12),p*12)
                                : floats<3>(slice(shape,u32(shape,0x14),u16(shape,0xe)*12),p*12);
        std::vector<Vec> track(frames,base);
        if (!posed || !active || !samples) return track;
        const auto found = std::find(active->begin(),active->end(),nq+p);
        if (found == active->end()) return track;
        const auto lane = static_cast<std::size_t>(found-active->begin());
        Vec position{}, velocity{};
        for (std::size_t frame = 0; frame < frames; ++frame) {
            Vec value{};
            for (std::size_t k = 0; k < 3; ++k)
                value[k] = sample_units(samples->values[(frame*active->size()+lane)*3+k],scale,frame);
            advance_track(position,velocity,value,frame,false);
            track[frame] = position;
        }
        return track;
    }
    return {};
}

// One named ArbitraryPO node: its parent's output slot and its local matrix,
// frame by frame. Channels that are not stored keep the skeleton's pose.
struct NodeTrack {
    std::size_t parent = kNone;
    std::vector<Matrix> local;
};

NodeTrack node_track(PcmeshBytes shape, PcmeshBytes rest, std::uint32_t name, std::size_t frames,
                     const std::vector<std::size_t>* active, const PcanimChannelSamples* samples, float scale) {
    const std::size_t nq = u32(shape,4), np = u32(shape,8), joints = u32(shape,0);
    require(nq <= 4096 && np <= 4096 && joints <= 4096);
    const auto records = slice(shape,u32(shape,0x18),joints*48);
    NodeTrack out;
    for (std::size_t i = 0; i < joints; ++i) {
        const auto record = slice(records,i*48,48);
        if (u32(record,0) != name) continue;
        const std::size_t q = u16(record,0x20), p = u16(record,0x22);
        const bool q_posed = u16(record,0x28) != 0, p_posed = u16(record,0x2a) != 0;
        const auto rest_q = floats<4>(q_posed ? slice(rest,16,nq*16) : slice(shape,u32(shape,0x10),u16(shape,0xc)*16),q*16);
        const auto rest_p = floats<3>(p_posed ? slice(rest,16+nq*16,np*12) : slice(shape,u32(shape,0x14),u16(shape,0xe)*12),p*12);
        const auto lane_of = [&](bool posed, std::size_t channel) {
            if (!posed || !active || !samples) return kNone;
            const auto found = std::find(active->begin(),active->end(),channel);
            return found == active->end() ? kNone : static_cast<std::size_t>(found-active->begin());
        };
        const auto q_lane = lane_of(q_posed,q), p_lane = lane_of(p_posed,nq+p);
        std::array<Vec,2> value{}, velocity{};
        out.parent = u16(record,0x26);
        for (std::size_t frame = 0; frame < frames; ++frame) {
            for (std::size_t k = 0; k < 2; ++k) {
                const auto lane = k == 0 ? q_lane : p_lane;
                if (lane == kNone) continue;
                Vec sample{};
                for (std::size_t axis = 0; axis < 3; ++axis)
                    sample[axis] = sample_units(samples->values[(frame*active->size()+lane)*3+axis],scale,frame);
                advance_track(value[k],velocity[k],sample,frame,k == 0);
            }
            out.local.push_back(local_matrix(q_lane == kNone ? rest_q : expand(value[0]),
                                             p_lane == kNone ? rest_p : value[1]));
        }
        break;
    }
    return out;
}

// A clip made on another skeleton numbers its ArbitraryPO channels as that one
// does: the shared cast clips of the SHIELD agent and the mercenaries come from
// a skeleton with two pony tail channels before the prop hands. Gives every
// active channel the number the same named node has in `to` and drops the
// samples of nodes `to` lacks. INFERENCE: by node name.
void rename_channels(PcmeshBytes from, PcmeshBytes to, std::size_t frames, std::vector<std::size_t>& active,
                     PcanimChannelSamples& samples) {
    const std::size_t from_nq = u32(from,4), to_nq = u32(to,4);
    const auto from_nodes = slice(from,u32(from,0x18),std::size_t{u32(from,0)}*48);
    const auto to_nodes = slice(to,u32(to,0x18),std::size_t{u32(to,0)}*48);
    std::vector<std::size_t> names(active.size(),kNone);
    for (std::size_t i = 0; i < from_nodes.size; i += 48)
        for (std::size_t k = 0; k < to_nodes.size; k += 48) {
            if (u32(from_nodes,i) != u32(to_nodes,k)) continue;
            for (const bool position : {false,true}) {
                const std::size_t posed = position ? 0x2a : 0x28, lane = position ? 0x22 : 0x20;
                if (!u16(from_nodes,i+posed) || !u16(to_nodes,k+posed)) continue;
                const auto at = std::find(active.begin(),active.end(),(position ? from_nq : 0)+u16(from_nodes,i+lane));
                if (at != active.end())
                    names[static_cast<std::size_t>(at-active.begin())] = (position ? to_nq : 0)+u16(to_nodes,k+lane);
            }
            break;
        }
    const auto before = active.size();
    require(samples.values.size() >= frames*before*3);
    std::vector<std::int32_t> kept;
    for (std::size_t frame = 0; frame < frames; ++frame)
        for (std::size_t i = 0; i < before; ++i)
            if (names[i] != kNone)
                for (std::size_t k = 0; k < 3; ++k) kept.push_back(samples.values[(frame*before+i)*3+k]);
    samples.values = std::move(kept);
    active.clear();
    for (const auto name : names)
        if (name != kNone) active.push_back(name);
}

using TentacleOutputs = std::array<std::array<std::size_t,6>,kVenomTentacleRoots.size()>;

// The tube records in the ENTITY resource name five tongue controls for Venom
// and six (Tongue_1..6) for Carnage.
TentacleOutputs venom_tentacle_outputs(PcmeshBytes shape, std::size_t bone_count, std::size_t tongue_controls) {
    TentacleOutputs result;
    for (auto& chain : result) chain.fill(kNone);
    const auto count = arbitrary_order(shape).size/4;
    const auto records = slice(shape,u32(shape,0x18),count*48);
    for (std::size_t i = 0; i < count; ++i) {
        const auto hash = u32(records,i*48);
        const std::size_t output = u16(records,i*48+0x24);
        for (std::size_t chain = 0; chain < result.size(); ++chain) {
            const auto first = kVenomTentacleRoots[chain];
            if (hash < first || hash-first >= (chain+1 == result.size() ? tongue_controls : 6u)) continue;
            auto& control = result[chain][hash-first];
            require(output < bone_count && control == kNone);
            control = output;
        }
    }
    for (std::size_t chain = 0; chain < result.size(); ++chain)
        for (std::size_t i = 0; i < (chain+1 == result.size() ? tongue_controls : 6u); ++i)
            require(result[chain][i] != kNone);
    return result;
}

std::vector<Bone> fk_arm_bones(PcmeshBytes shape, PcmeshBytes rest, std::size_t base,
                               const std::vector<Matrix>& bind, bool match_bind) {
    // 0x5F7160 emits two four-joint chains from eight quaternions and eight
    // fixed positions, then attaches them to the torso slot at shape +0xc0.
    const auto root = u32(shape, 0xc0);
    std::vector<Bone> bones;
    for (std::size_t side = 0; side < 2; ++side) {
        std::size_t parent = root;
        for (std::size_t joint = 0; joint < 4; ++joint) {
            const auto i = side * 4 + joint;
            const auto index = u32(shape, 0x90 + i * 4);
            add_pose_bone(bones, bind, index, parent, base+i, kNone,
                          floats<4>(rest, i * 16), floats<3>(shape, i * 12), match_bind);
            parent = index;
        }
        const auto wrist = u32(shape, 0x9c + side * 16);
        const auto forearm = u32(shape, 0x98 + side * 16);
        parent = forearm;
        for (std::size_t helper = 0; helper < 2; ++helper) {
            const auto index = u32(shape, 0xb0 + (side * 2 + helper) * 4);
            if (index == kNone || index == 0xffffffffu) {
                parent = kNone;
                continue;
            }
            require(parent != kNone);
            add_twist_bone(bones, bind, index, parent, wrist, forearm);
            parent = index;
        }
    }
    return bones;
}

std::vector<Bone> torso_bones(PcmeshBytes shape, PcmeshBytes rest, bool two_neck,
                              const std::vector<SkeletonComponent>& components,
                              const std::vector<Matrix>& bind, const std::vector<Bone>& arms,
                              const std::vector<Bone>& ik_arms,
                              const std::vector<Bone>& leg_bones, const std::vector<Bone>& auxiliary,
                              bool match_bind, std::uint32_t finger_mask) {
    // The torso builder (0x5F6610) writes pelvis then a chain of five joints.
    // Its optional fixed neck helper branches from spine2 independently.
    std::vector<Bone> bones;
    auto parent = static_cast<std::size_t>(u32(shape, 0x58));
    add_pose_bone(bones, bind, parent, kNone, 5, 6,
                  floats<4>(rest, 0x50), floats<3>(rest, 0x60), match_bind);
    for (std::size_t i = 0; i < 5; ++i) {
        const auto index = u32(shape, 0x5c + i * 4);
        add_pose_bone(bones, bind, index, parent, i, kNone,
                      floats<4>(rest, i * 16), floats<3>(shape, 0x1c + i * 12), match_bind);
        parent = index;
    }
    if (two_neck) {
        add_pose_bone(bones, bind, u32(shape, 0x70), u32(shape, 0x64), kNone, kNone,
                      floats<4>(shape, 0), floats<3>(shape, 0x10), match_bind);
    }

    // Undecoded limb and finger tracks follow their attachments in bind pose.
    for (const auto& component : components) {
        if (component.type == kFkArms && !arms.empty()) {
            bones.insert(bones.end(), arms.begin(), arms.end());
            continue;
        }
        if (component.type == kArmsIk && !ik_arms.empty()) {
            bones.insert(bones.end(), ik_arms.begin(), ik_arms.end());
            continue;
        }
        const bool legs = component.type == kLegsIk;
        if (legs && !leg_bones.empty()) {
            bones.insert(bones.end(), leg_bones.begin(), leg_bones.end());
            continue;
        }
        const bool arm_ik = component.type == kArmsIk;
        if (!legs && !arm_ik && component.type != kFkArms) continue;
        const std::size_t start = arm_ik ? 0xc0 : 0x90;
        const std::size_t count = legs ? 8 : 12;
        const auto attachment = u32(component.shape, start + count * 4);
        for (std::size_t i = 0; i < count; ++i) {
            add_bind_bone(bones, bind, u32(component.shape, start + i * 4), attachment);
        }
    }
    for (const auto& component : components) {
        if (component.type != kFingerCurl) continue;
        for (std::size_t lane = 0; lane < 10; ++lane) {
            auto attachment = u32(component.shape, lane == 1 || lane >= 6 ? 0x1e4 : 0x1e0);
            for (std::size_t joint = 0; joint < 3; ++joint) {
                const auto slot = 10*joint+lane;
                const auto index = u32(component.shape, 0x168 + slot*4);
                if (index == 0xffffffffu || index == kNone) continue;
                add_bind_bone(bones, bind, index, attachment);
                if (finger_mask) {
                    const auto active_slot = slot < 20 ? slot : slot-10;
                    if (finger_mask & (1u << active_slot)) {
                        bones.back().finger_lane = slot;
                        bones.back().rest_p = floats<3>(component.shape, slot*12);
                    }
                    attachment = index;
                }
            }
        }
    }
    for (const auto& component : components) {
        if (component.type != kArbitraryPO) continue;
        if (!auxiliary.empty()) {
            bones.insert(bones.end(), auxiliary.begin(), auxiliary.end());
            continue;
        }
        const auto order = arbitrary_order(component.shape);
        const std::size_t count = order.size / 4;
        const auto records = slice(component.shape, u32(component.shape, 0x18), count * 48);
        for (std::size_t i = 0; i < count; ++i) {
            const auto record = u32(order, i * 4);
            require(record < count);
            const auto joint = slice(records, record * 48, 48);
            const auto index = u16(joint, 0x24);
            if (index >= bind.size()) continue;  // Includes non-render helpers and absent outputs.
            add_bind_bone(bones, bind, index, u16(joint, 0x26));
        }
    }
    return bones;
}

PcmeshBytes character_records(PcmeshBytes skeleton) {
    require(u32(skeleton,4) == 0x10003u, Error::BadVersion);
    const std::size_t count = u32(skeleton,0x64), table = u32(skeleton,0x70);
    const std::size_t end = u32(skeleton,0x74);
    require(count > 0 && count <= 128 && table >= 0x84 && end >= table &&
            count*12 <= end-table);
    return slice(skeleton,table,count*12);
}

std::pair<std::vector<SkinVertex>, std::size_t> read_skin(
    PcmeshBytes mesh_bytes, const PcmeshMesh& mesh, const DecodedPcMesh& geometry,
    const std::vector<bool>& mapped, const std::vector<bool>& touched, bool strict,
    const std::vector<std::size_t>& palette_order = {}) {
    const auto bone_count = touched.size();
    std::vector<SkinVertex> skin(geometry.vertices.size());
    for (std::size_t i = 0; i < skin.size(); ++i) skin[i].base = geometry.vertices[i].position;
    std::size_t influences = 0;
    for (const auto& section : geometry.sections) {
        require(section.source_section_index < mesh.sections.size() && section.first_vertex <= skin.size() &&
                section.vertex_count <= skin.size()-section.first_vertex);
        const auto& source = mesh.sections[section.source_section_index];
        if (!source.palette_count()) continue;
        const auto* layout = source.known_layout();
        require(layout && section.vertex_count == source.vertex_count() && layout->stride > 0);
        const auto verts = take(source.vertices.slice(mesh_bytes.data,mesh_bytes.size));
        const auto palette = take(source.palette.slice(mesh_bytes.data,mesh_bytes.size));
        require(section.vertex_count <= verts.size/layout->stride);
        for (std::size_t i = 0; i < section.vertex_count; ++i) {
            auto& target = skin[section.first_vertex+i];
            const auto* vertex = verts.data+i*layout->stride;
            const auto indices = take(vertex_bone_indices(vertex,*layout));
            const auto weights = take(vertex_bone_weights(vertex,*layout));
            float sum = 0;
            bool moves = false;
            for (std::size_t j = 0; j < weights.size(); ++j) {
                const float weight = weights[j];
                require(std::isfinite(weight) && weight >= 0);
                sum += weight;
                if (weight == 0) continue;
                require(indices[j] >= 0 && static_cast<std::size_t>(indices[j]) < source.palette_count());
                auto bone = u16(palette,static_cast<std::size_t>(indices[j])*2);
                require(bone < mesh.bone_count());
                if (!palette_order.empty()) bone = palette_order[bone];
                require(bone < bone_count);
                if (strict) require(mapped[bone]);
                if (touched[bone]) {
                    target.bones[j] = bone;
                    target.weights[j] = weight;
                    moves = true;
                }
            }
            require(std::abs(sum-1) <= 0.001f);
            if (moves) ++influences;
        }
    }
    require(influences > 0);
    return {std::move(skin), influences};
}

void append_skin_frame(PcanimPreview& out, const std::vector<SkinVertex>& skin,
                       const DecodedPcMesh& geometry, const std::vector<Matrix>& deformation,
                       bool include_normals, bool keep_skin = false) {
    if (keep_skin) {
        // The linear skin, kept so a caller can deform bind-space offsets.
        if (out.skin_bones.empty()) {
            out.skin_slots = deformation.size();
            for (const auto& vertex : skin) {
                out.skin_base.push_back(vertex.base);
                out.skin_normal.push_back(geometry.vertices[out.skin_normal.size()].normal.value_or(Vec{}));
                std::array<std::uint16_t,4> bones{};
                for (std::size_t j = 0; j < bones.size(); ++j)
                    bones[j] = static_cast<std::uint16_t>(vertex.weights[j] == 0 ? 0 : vertex.bones[j]);
                out.skin_bones.push_back(bones);
                out.skin_weights.push_back(vertex.weights);
            }
        }
        require(out.skin_slots == deformation.size());
        out.skin_deformation.insert(out.skin_deformation.end(),deformation.begin(),deformation.end());
    }
    for (std::size_t i = 0; i < skin.size(); ++i) {
        const auto& vertex = skin[i];
        const auto& normal = geometry.vertices[i].normal;
        auto p = vertex.base;
        auto n = normal.value_or(Vec{});
        for (std::size_t j = 0; j < vertex.weights.size(); ++j) {
            if (vertex.weights[j] == 0) continue;
            const auto& transform = deformation[vertex.bones[j]];
            const auto posed = point(vertex.base,transform);
            for (std::size_t k = 0; k < 3; ++k) p[k] += vertex.weights[j]*(posed[k]-vertex.base[k]);
            if (include_normals && normal) {
                const auto rotated = direction(*normal,transform);
                for (std::size_t k = 0; k < 3; ++k) n[k] += vertex.weights[j]*(rotated[k]-(*normal)[k]);
            }
        }
        for (const auto v : p) require(std::isfinite(v));
        out.positions.push_back(p);
        if (include_normals) {
            for (const auto v : n) require(std::isfinite(v));
            out.normals.push_back(n);
        }
    }
}

struct GenericInstruction {
    enum class Operation { kPosition, kRotation, kPose, kCompose };
    Operation operation;
    std::size_t output;
    std::size_t input;
    bool fixed = false;
};

struct GenericRig {
    std::vector<GenericInstruction> instructions;
    std::size_t bones = 0;
    std::size_t tracks = 0;
    std::size_t pose_words = 0;
    PcmeshBytes components, rest, fixed, scales;
};

std::size_t aligned_offset(PcmeshBytes bytes, std::size_t cursor, std::size_t alignment) {
    require(alignment && alignment <= 16 && !(alignment & (alignment-1)));
    const auto padding = (alignment-cursor%alignment)%alignment;
    require(cursor <= bytes.size && padding <= bytes.size-cursor, Error::TruncatedInput);
    return cursor+padding;
}

GenericRig generic_rig(PcmeshBytes skeleton) {
    GenericRig rig;
    rig.bones = u32(skeleton,0x60);
    rig.tracks = u32(skeleton,0x80);
    require(rig.bones <= 256 && rig.tracks > 0 && rig.tracks <= 4096);
    const auto take_at = [&](std::size_t& cursor, std::size_t size) {
        const auto bytes = slice(skeleton,cursor,size);
        cursor += size;
        return bytes;
    };
    // PC 0x793610 rebases this sequential image. The two programs have
    // no alignment between them, only before the following name table.
    std::size_t cursor = 0xe0;
    const auto program = take_at(cursor,u32(skeleton,0x64));
    take_at(cursor,u32(skeleton,0x6c));
    cursor = aligned_offset(skeleton,cursor,4);
    const auto records = u32(skeleton,0x74), track_records = u32(skeleton,0x7c);
    const auto components = u32(skeleton,0x88), fixed_components = u32(skeleton,0xa4);
    require(records >= rig.bones && records <= 4096 && track_records <= 4096 &&
            components > 0 && components <= 128 && fixed_components <= 128);
    take_at(cursor,records*48);
    take_at(cursor,track_records*40);
    rig.components = take_at(cursor,components*48);
    cursor = aligned_offset(skeleton,cursor,u32(skeleton,0x94));
    rig.rest = take_at(cursor,u32(skeleton,0x90));
    cursor = aligned_offset(skeleton,cursor,4);
    take_at(cursor,u32(skeleton,0x9c));
    cursor = aligned_offset(skeleton,cursor,4);
    take_at(cursor,fixed_components*48);
    cursor = aligned_offset(skeleton,cursor,u32(skeleton,0xb0));
    rig.fixed = take_at(cursor,u32(skeleton,0xac));
    cursor = aligned_offset(skeleton,cursor,4);
    take_at(cursor,u32(skeleton,0xb8));
    cursor = aligned_offset(skeleton,cursor,u32(skeleton,0xc4));
    rig.scales = take_at(cursor,u32(skeleton,0xc0));
    if (rig.bones == 0 && program.size == 0) {
        const auto name = u32(skeleton,8);
        if (name == retail_hash("page_camera")) {
            rig.pose_words = rig.rest.size/4;
            return rig;
        }
        const bool entity = name == retail_hash("entity") && rig.rest.size == 28 && rig.components.size == 48;
        const bool event = name == retail_hash("entity_event") && rig.rest.size == 32 && rig.components.size == 96 &&
                           u32(rig.components,48) == 0x9427fdf7u && u32(rig.components,48+0x2c) == 28;
        if ((entity || event) && u32(rig.components,0) == 0x07ffcaf3u &&
            u32(rig.components,0x28) == 1 && u32(rig.components,0x2c) == 0) {
            rig.pose_words = 7;
            return rig;
        }
    }
    require(rig.bones > 0);

    // PC 0x794CF0 consumes position (0), quaternion (1), quaternion+position
    // (2), parent/child composition (12), and byte skips (14). Bit 7 selects
    // the skeleton's fixed pose stream. Record order does not drive this VM.
    using Op = GenericInstruction::Operation;
    std::vector<bool> positions(rig.bones), rotations(rig.bones), composed(rig.bones);
    std::array<std::size_t,2> streams{};
    for (std::size_t i = 0; i < program.size;) {
        require(program.size-i >= 2);
        const auto opcode = program.data[i++];
        const auto operand = program.data[i++];
        const auto op = opcode & 0x7f;
        const bool fixed = (opcode & 0x80) != 0;
        const auto source = fixed ? rig.fixed : rig.rest;
        auto& offset = streams[fixed ? 1 : 0];
        if (op == 14) {
            slice(source,offset,operand);
            offset += operand;
            continue;
        }
        require(operand < rig.bones);
        if (op == 12) {
            require(!fixed && i < program.size);
            const auto child = program.data[i++];
            require(child < rig.bones && child != operand && !composed[child] &&
                    positions[child] && rotations[child] && positions[operand] && rotations[operand]);
            composed[child] = true;
            rig.instructions.push_back({Op::kCompose,child,operand});
            continue;
        }
        require(op <= 2, Error::UnknownClassId);
        const bool has_position = op != 1, has_rotation = op != 0;
        require(!composed[operand] && (!has_position || !positions[operand]) &&
                (!has_rotation || !rotations[operand]) && offset%4 == 0);
        positions[operand] = positions[operand] || has_position;
        rotations[operand] = rotations[operand] || has_rotation;
        rig.instructions.push_back({op == 0 ? Op::kPosition : op == 1 ? Op::kRotation : Op::kPose,
                                    operand,offset/4,fixed});
        const std::size_t bytes = (has_position ? 12u : 0u)+(has_rotation ? 16u : 0u);
        slice(source,offset,bytes);
        offset += bytes;
    }
    require(std::count(positions.begin(),positions.end(),true) == static_cast<std::ptrdiff_t>(rig.bones) &&
            std::count(rotations.begin(),rotations.end(),true) == static_cast<std::ptrdiff_t>(rig.bones));
    rig.pose_words = (streams[0]+3)/4;
    require(rig.pose_words > 0 && rig.pose_words <= 4096);
    return rig;
}

// What the pose program of a generic skeleton does not read: the trajectory
// (component 0x07FFCAF3) and the height over the floor.
struct GenericTail {
    std::vector<Matrix> trajectory;
    std::optional<Matrix> end;  // the clip's constants: the pose at its end
    std::vector<float> floor;
};

std::vector<float> decode_generic_block(const GenericRig& rig, PcmeshBytes block, PcmeshBytes mask,
                                        PcmeshBytes constants, std::size_t frames, GenericTail* tail = nullptr) {
    constexpr auto float1 = 0x6359b212u, float3 = 0x6359b214u, quat16 = 0xd4d958c0u;
    constexpr auto pose = 0xad61b94cu, trajectory = 0x07ffcaf3u;
    std::vector<float> output(rig.pose_words*frames);
    for (std::size_t i = 0; i < rig.pose_words; ++i) output[i] = floats<1>(rig.rest,i*4)[0];
    for (std::size_t f = 1; f < frames; ++f)
        std::copy_n(output.data(),rig.pose_words,output.data()+f*rig.pose_words);

    std::size_t cursor = 0, scale_at = 0, constant_at = 0, covered = 0;
    const auto next_stream = [&]() {
        const auto length = slice(block,cursor,1).data[0];
        const auto data = slice(block,++cursor,length);
        cursor += length;
        return data;
    };
    for (std::size_t at = 0; at < rig.components.size; at += 48) {
        const auto type = u32(rig.components,at);
        const std::size_t track = u32(rig.components,at+0x24), count = u32(rig.components,at+0x28);
        const std::size_t output_at = u32(rig.components,at+0x2c);
        if (covered == rig.pose_words*4) {
            // Trailing tracks can be events or helpers. The one float is the
            // actor's height over its floor (see PcanimPreview::fakeroot_scalar);
            // a trajectory the pose program does not read can stand before it.
            if (!tail || count != 1 || track >= rig.tracks || output_at+4 > rig.rest.size) break;
            const bool stored = (mask.data[track/8] & (1u<<(track%8))) != 0;
            if (type == trajectory) {
                const float units = floats<1>(constants,constant_at)[0];
                constant_at += 4;
                if (stored) {
                    std::vector<Vec> position(frames);
                    for (std::size_t lane = 0; lane < 3; ++lane) {
                        const auto data = next_stream();
                        const auto samples = take(decode_generic_scalar(data.data,data.size,frames,
                                                                        floats<1>(rig.scales,scale_at)[0]*units));
                        for (std::size_t f = 0; f < frames; ++f) position[f][lane] = samples[f];
                    }
                    const auto data = next_stream();
                    const auto turned = take(decode_generic_rotation(data.data,data.size,frames,
                                                                     floats<1>(rig.scales,scale_at+4)[0]*units));
                    for (std::size_t f = 0; f < frames; ++f)
                        tail->trajectory.push_back(local_matrix(turned[f],position[f]));
                    tail->end = local_matrix(floats<4>(constants,constant_at),floats<3>(constants,constant_at+16));
                    constant_at += 28;
                }
                scale_at += 8;
                continue;
            }
            if (type != float1) break;
            if (!stored) {
                tail->floor.insert(tail->floor.end(),frames,floats<1>(rig.rest,output_at)[0]);
                break;
            }
            const auto data = next_stream();
            const auto samples = take(decode_generic_scalar(data.data,data.size,frames,
                floats<1>(rig.scales,scale_at)[0]*floats<1>(constants,constant_at)[0]));
            tail->floor.insert(tail->floor.end(),samples.begin(),samples.end());
            break;
        }
        require(output_at == covered && track <= rig.tracks && count <= rig.tracks-track);
        require(type == float3 || type == quat16 || type == pose || type == trajectory, Error::UnknownClassId);
        const bool position = type != quat16, rotation = type != float3;
        const std::size_t width = (position ? 3u : 0u)+(rotation ? 4u : 0u);
        const std::size_t scale_stride = position && rotation ? 8u : 4u;
        const auto component_scale = floats<1>(constants,constant_at)[0];
        constant_at += 4;
        for (std::size_t channel = 0; channel < count; ++channel) {
            if (covered == rig.pose_words*4) {
                // A helper past the last bone (the 0x74th track on Rhino) has
                // its own streams, which stand before the trailing tracks'.
                if (!tail) break;
                scale_at += scale_stride;
                const auto helper = track+channel;
                if (mask.data[helper/8] & (1u<<(helper%8)))
                    for (std::size_t i = 0; i < (position ? 3u : 0u)+(rotation ? 1u : 0u); ++i) next_stream();
                continue;
            }
            const auto offset = covered/4;
            require(width <= rig.pose_words-offset);
            covered += width*4;
            const auto scale = floats<1>(rig.scales,scale_at)[0]*component_scale;
            scale_at += scale_stride;
            const auto index = track+channel;
            if (!(mask.data[index/8] & (1u<<(index%8)))) continue;
            if (position) {
                for (std::size_t lane = 0; lane < 3; ++lane) {
                    const auto data = next_stream();
                    const auto samples = take(decode_generic_scalar(data.data,data.size,frames,scale));
                    for (std::size_t f = 0; f < frames; ++f)
                        output[f*rig.pose_words+offset+(rotation ? 4u : 0u)+lane] = samples[f];
                }
            }
            if (rotation) {
                const auto data = next_stream();
                const auto rotation_scale = position
                    ? floats<1>(rig.scales,scale_at-4)[0]*component_scale : scale;
                const auto samples = take(decode_generic_rotation(data.data,data.size,frames,rotation_scale));
                for (std::size_t f = 0; f < frames; ++f)
                    std::copy(samples[f].begin(),samples[f].end(),output.data()+f*rig.pose_words+offset);
            }
            // PC 0x788CB0 consumes one transform per active trajectory.
            if (type == trajectory) {
                slice(constants,constant_at,28);
                constant_at += 28;
            }
        }
    }
    require(covered == rig.pose_words*4);
    return output;
}

constexpr float kPedHalfPi = 1.5707963267948966f;

Matrix axis_rotation(std::size_t axis, float angle, const Vec& position = {}) {
    Quat q{0,0,0,std::cos(angle/2)};
    q[axis] = std::sin(angle/2);
    return local_matrix(q, position);
}

std::int32_t sign_extend(std::uint32_t value, unsigned bits) {
    const auto sign = std::uint32_t{1} << (bits-1);
    return static_cast<std::int32_t>(value ^ sign) - static_cast<std::int32_t>(sign);
}

Quat ped_hand_rotation(PcmeshBytes record, std::size_t offset) {
    const auto packed = u32(record, offset);
    return expand({static_cast<float>(sign_extend(packed >> 21,11))/1023.0f,
                   static_cast<float>(sign_extend((packed >> 11)&0x3ffu,10))/511.0f,
                   static_cast<float>(sign_extend(packed&0x7ffu,11))/1023.0f});
}

std::array<Matrix, 21> pedestrian_pose(PcmeshBytes record, PcmeshBytes skeleton,
                                       const std::array<float, 4>& proportions) {
    // PC 0x5F4DA0 expands a 48-byte frame. 0x5F52C0 composes the
    // result in logical joint order before scattering via the palette table.
    const auto signed_word = [&](std::size_t offset) {
        return static_cast<float>(sign_extend(static_cast<std::uint32_t>(u16(record,offset)),16));
    };
    const auto millimeters = [&](std::size_t offset) { return signed_word(offset)*0.001f; };
    const auto byte_angle = [&](std::size_t offset) {
        return (static_cast<float>(record.data[offset])/255.0f - 0.5f)*kPedHalfPi;
    };
    const auto nibble_angle = [&](std::size_t offset, std::size_t lane) {
        const auto value = lane == 0 ? record.data[offset] >> 4 : record.data[offset] & 0xf;
        return (static_cast<float>(value)/15.0f - 0.5f)*kPedHalfPi;
    };
    const auto offset = [&](std::size_t joint) { return floats<3>(skeleton,0x120+(joint-1)*12); };
    const auto r = expand({signed_word(0)/32767.0f, signed_word(2)/32767.0f, signed_word(4)/32767.0f});
    constexpr float h = 0.7071067811865475f;
    // Root quaternion is post-multiplied by the pedestrian basis.
    const Quat root{h*r[3]+h*r[2], -h*r[3]+h*r[2], -h*(r[0]+r[1]), h*(r[1]-r[0])};
    std::array<Matrix, 21> joints{};
    joints[0] = local_matrix(root, {millimeters(0x10),millimeters(0x12),millimeters(0x14)});
    for (std::size_t i = 1; i <= 4; ++i) {
        const auto x = i <= 2 ? byte_angle(8+(i-1)*2) : nibble_angle(6+(i-3),0);
        const auto y = i <= 2 ? byte_angle(9+(i-1)*2) : nibble_angle(6+(i-3),1);
        joints[i] = multiply(multiply(axis_rotation(0,x),axis_rotation(1,y,offset(i))),joints[i-1]);
    }
    constexpr std::array<Quat, 2> clavicle_base{{
        {0.73692399f,-0.67320901f,0.021265f,0.057266f},
        {0.73692399f, 0.67320901f,0.021265f,-0.057266f}}};
    const auto identity = local_matrix({0,0,0,1},{});
    for (std::size_t side = 0; side < 2; ++side) {
        const auto arm = 5+side*4, leg = 13+side*4;
        const auto arm_coefficients = floats<5>(skeleton,0x270+side*24);
        const auto leg_coefficients = floats<5>(skeleton,0x2a0+side*24);
        const auto clavicle = multiply(axis_rotation(1,byte_angle(12+side*2)),
                                       axis_rotation(2,byte_angle(13+side*2)));
        joints[arm] = multiply(multiply(clavicle, local_matrix(clavicle_base[side],offset(arm))),joints[2]);
        const auto hand_at = 0x20+side*6;
        const auto hand_position = Vec{millimeters(hand_at)*proportions[side],
                                       millimeters(hand_at+2)*proportions[side],
                                       millimeters(hand_at+4)*proportions[side]};
        const auto hand = local_matrix(ped_hand_rotation(record,0x18+side*4),hand_position);
        const auto arm_segments = solve_ik(offset(arm+1),arm_coefficients,hand,0,&identity,side == 1);
        joints[arm+1] = multiply(arm_segments[0],joints[arm]);
        joints[arm+2] = multiply(arm_segments[1],joints[arm]);
        joints[arm+3] = multiply(hand,joints[arm]);

        const auto foot_at = 0x2c+side*2;
        const auto foot_x = static_cast<float>(sign_extend(record.data[foot_at],8))*(2.0f/127.0f);
        const auto foot_z = static_cast<float>(sign_extend(record.data[foot_at+1],8))*(2.0f/127.0f);
        const auto foot = local_matrix({0,0,1,0},
            {foot_x*proportions[2+side],side == 0 ? 0.1f : -0.1f,foot_z*proportions[2+side]});
        const auto leg_segments = solve_ik(offset(leg),leg_coefficients,foot,0);
        joints[leg] = multiply(leg_segments[0],joints[0]);
        joints[leg+1] = multiply(leg_segments[1],joints[0]);
        joints[leg+2] = multiply(axis_rotation(1,nibble_angle(0x16,side),offset(leg+2)),joints[leg+1]);
        joints[leg+3] = multiply(axis_rotation(1,kPedHalfPi,offset(leg+3)),joints[leg+2]);
    }
    return joints;
}

constexpr std::size_t kPedestrianBones = 21;

std::array<std::size_t, kPedestrianBones> pedestrian_palette(PcmeshBytes skeleton) {
    require(u32(skeleton,4) == 0x500u && u32(skeleton,0x60) == 0, Error::BadVersion);
    std::array<std::size_t, kPedestrianBones> palette{};
    std::array<bool, kPedestrianBones> used{};
    for (std::size_t joint = 0; joint < palette.size(); ++joint) {
        const auto output = u32(skeleton,0x210+joint*4);
        require(output < palette.size() && !used[output]);
        used[output] = true;
        palette[joint] = output;
    }
    return palette;
}

PcanimPreview build_pedestrian(PcmeshBytes bank_data, const PcanimClip& clip, std::uint32_t identity,
                               PcmeshBytes skeleton, PcmeshBytes source, PcmeshBytes mesh_bytes,
                               const PcmeshMesh& mesh, const DecodedPcMesh& geometry, bool include_normals,
                               bool keep_skin = false) {
    const auto target = u32(skeleton,8);
    const auto palette = pedestrian_palette(skeleton);
    (void)slice(skeleton,0,0x2d0);
    std::array<float, 4> proportions{1,1,1,1};
    if (target != identity) {
        // The source is the clip's own skeleton, whichever it is (0x5FB740 ->
        // 0x5FB7B0, [clip+0x30]): ped_fem also plays clips made on ped_male.
        require((identity == kPedShared || identity == kPedMale || identity == kPedFemale) &&
                (target == kPedMale || target == kPedFemale) &&
                source.data && u32(source,8) == identity && u32(source,4) == 0x500u);
        // 0x5FB7B0 takes target/source chain lengths for each limb.
        for (std::size_t i = 0; i < proportions.size(); ++i) {
            const auto from = floats<2>(source,0x280+i*24), to = floats<2>(skeleton,0x280+i*24);
            require(from[0]+from[1] > 0 && to[0]+to[1] > 0);
            proportions[i] = (to[0]+to[1])/(from[0]+from[1]);
        }
    }
    const auto data = slice(bank_data,clip.range.offset,clip.range.size);
    const std::size_t frames = clip.frame_count;
    require(data.size >= 0x70 && u32(data,0x6c) == 0 && frames > 0 &&
            (data.size-0x70)/48 == frames && (data.size-0x70)%48 == 0, Error::BadSize);
    require(!geometry.vertices.empty() && geometry.vertices.size() <= (4u*1024u*1024u)/frames, Error::BadSize);
    constexpr auto bone_count = kPedestrianBones;
    require(mesh.bone_count() == bone_count);
    const auto bind = take(mesh.bones.slice(mesh_bytes.data,mesh_bytes.size));
    std::vector<Matrix> inverse(bone_count), deformation(bone_count);
    const std::vector<bool> mapped(bone_count, true);
    for (const auto output : palette) {
        inverse[output] = inverse_bind_matrix(floats<16>(bind,output*64));
    }
    auto [skin, influences] = read_skin(mesh_bytes,mesh,geometry,mapped,mapped,true);
    PcanimPreview out;
    out.frames = frames;
    out.duration = clip.duration;
    out.clip_name = clip.name.text();
    out.pedestrian = true;
    out.animated_bones = bone_count;
    out.influenced_vertices = influences;
    out.upper_spine.reserve(frames);
    out.positions.reserve(frames*skin.size());
    if (include_normals) out.normals.reserve(frames*skin.size());
    for (std::size_t frame = 0; frame < frames; ++frame) {
        const auto joints = pedestrian_pose(slice(data,0x70+frame*48,48),skeleton,proportions);
        for (std::size_t joint = 0; joint < bone_count; ++joint) {
            const auto output = palette[joint];
            deformation[output] = multiply(inverse[output],joints[joint]);
        }
        out.upper_spine.push_back(row(joints[2],3));
        append_skin_frame(out,skin,geometry,deformation,include_normals,keep_skin);
    }
    return out;
}

void evaluate_generic_pose(const GenericRig& rig, const float* values, std::vector<Matrix>& matrices) {
    std::fill(matrices.begin(),matrices.end(),local_matrix({0,0,0,1},{}));
    if (rig.bones == 0)
        matrices.front() = local_matrix({values[0],values[1],values[2],values[3]},
                                        {values[4],values[5],values[6]});
    for (const auto& instruction : rig.instructions) {
        using Op = GenericInstruction::Operation;
        auto& matrix = matrices[instruction.output];
        const auto at = instruction.input;
        if (instruction.operation == Op::kCompose) {
            matrix = multiply(matrix,matrices[at]);
            continue;
        }
        const auto p = [&](std::size_t offset) -> Vec {
            return instruction.fixed ? floats<3>(rig.fixed,offset*4)
                : Vec{values[offset],values[offset+1],values[offset+2]};
        };
        if (instruction.operation == Op::kPosition) {
            const auto v = p(at);
            std::copy(v.begin(),v.end(),matrix.begin()+12);
            continue;
        }
        const auto q = instruction.fixed ? floats<4>(rig.fixed,at*4)
            : Quat{values[at],values[at+1],values[at+2],values[at+3]};
        matrix = local_matrix(q,instruction.operation == Op::kPose ? p(at+4) : row(matrix,3));
    }
}

template<class Consume>
void for_each_generic_pose(PcmeshBytes data, const GenericRig& rig, const Consume& consume,
                           GenericTail* tail = nullptr) {
    const std::size_t frames = u32(data,0x44), blocks = u32(data,0x64), block_frames = u32(data,0x68);
    require(frames > 0 && frames <= 65536 && block_frames > 0 && block_frames <= 4096 &&
            blocks == (frames-1)/block_frames+1 && u32(data,0x48) != 0, Error::BadSize);
    // PC 0x7939C0 locates the mask from skeleton track count and rebases
    // each block offset relative to the end of the block offset table.
    const auto mask = slice(data,0x80,((rig.tracks+31)/32)*4);
    const auto static_start = aligned_offset(data,0x80+mask.size,u32(data,0x58));
    const auto constants = slice(data,static_start,u32(data,0x54));
    const auto offsets = aligned_offset(data,static_start+constants.size,4);
    const auto table = slice(data,offsets,blocks*4);
    const auto block_data = slice(data,offsets+table.size,data.size-offsets-table.size);

    std::vector<Matrix> matrices(std::max<std::size_t>(rig.bones,1));
    for (std::size_t b = 0; b < blocks; ++b) {
        const std::size_t begin = u32(table,b*4);
        const std::size_t end = b+1 == blocks ? block_data.size : u32(table,(b+1)*4);
        require(end > begin);
        const auto count = std::min(block_frames,frames-b*block_frames);
        const auto samples = decode_generic_block(rig,slice(block_data,begin,end-begin),mask,constants,count,tail);
        for (std::size_t f = 0; f < count; ++f) {
            evaluate_generic_pose(rig,samples.data()+f*rig.pose_words,matrices);
            consume(matrices);
        }
    }
}

std::vector<PcanimEvent> read_generic_events(PcmeshBytes data, const GenericRig& rig, std::size_t frames);

// The pose matrix of a named bone. A record's +0x28 is the end of its rotation
// (0x10 bytes) or of its whole pose (0x1C) in the frame; the program's
// instruction that reads it says which matrix that is. VERIFIED on Rhino: the
// parents of the 62 records are those the program composes.
std::size_t generic_bone(PcmeshBytes skeleton, const GenericRig& rig, std::uint32_t name) {
    using Op = GenericInstruction::Operation;
    auto at = aligned_offset(skeleton,0xe0u+u32(skeleton,0x64)+u32(skeleton,0x6c),4);
    for (std::uint32_t i = 0; i < u32(skeleton,0x74); ++i, at += 48) {
        if (u32(skeleton,at) != name || u32(skeleton,at+0x20) != 0) continue;
        for (const auto& step : rig.instructions)
            if (!step.fixed && ((step.operation == Op::kRotation && step.input*4+0x10 == u32(skeleton,at+0x28)) ||
                                (step.operation == Op::kPose && step.input*4+0x1c == u32(skeleton,at+0x28)))) return step.output;
    }
    return kNone;
}

// Joint of every mesh bone. Two orders occur: the skeleton's own (Rhino,
// Venom Eddie) and a walk of its tree, parents first and children by index
// (Eddie Brock). The bone lengths of the bind pose tell which. The retail
// table is in the entity (conglomerate child: +0x40 bone, joint
// +0x42 - 1; 0x4D0EA4 reads the second); most cut packs carry no entity.
std::vector<std::size_t> generic_mesh_bones(const GenericRig& rig, const std::vector<Matrix>& bind) {
    std::vector<float> values(rig.pose_words);
    for (std::size_t i = 0; i < values.size(); ++i) values[i] = floats<1>(rig.rest,i*4)[0];
    std::vector<Matrix> rest(rig.bones);
    evaluate_generic_pose(rig,values.data(),rest);
    std::vector<std::size_t> parent(rig.bones,kNone);
    for (const auto& instruction : rig.instructions)
        if (instruction.operation == GenericInstruction::Operation::kCompose)
            parent[instruction.output] = instruction.input;
    const auto length = [](const Matrix& a, const Matrix& b) {
        return std::hypot(a[12]-b[12],a[13]-b[13],a[14]-b[14]);
    };
    const auto error = [&](const std::vector<std::size_t>& joints) {
        std::vector<std::size_t> bone(rig.bones,kNone);
        for (std::size_t i = 0; i < bind.size(); ++i) bone[joints[i]] = i;
        float worst = 0;
        for (std::size_t i = 0; i < bind.size(); ++i) {
            const auto up = parent[joints[i]];
            if (up == kNone || bone[up] == kNone) continue;
            worst = std::max(worst,std::abs(length(bind[i],bind[bone[up]])-length(rest[joints[i]],rest[up])));
        }
        return worst;
    };
    std::vector<std::size_t> own(bind.size()), walk, open;
    std::iota(own.begin(),own.end(),std::size_t{0});
    for (std::size_t i = rig.bones; i-- > 0;) if (parent[i] == kNone) open.push_back(i);
    while (!open.empty()) {
        const auto joint = open.back();
        open.pop_back();
        walk.push_back(joint);
        for (std::size_t i = rig.bones; i-- > 0;) if (parent[i] == joint) open.push_back(i);
    }
    require(walk.size() == rig.bones);
    walk.resize(bind.size());
    return error(walk) < error(own) ? walk : own;
}

PcanimPreview build_generic(PcmeshBytes bank_data, const PcanimClip& clip, PcmeshBytes skeleton,
                            PcmeshBytes mesh_bytes, const PcmeshMesh& mesh, const DecodedPcMesh& geometry,
                            bool include_normals, bool keep_skin = false) {
    require(u32(skeleton,4) == clip.version, Error::BadVersion);
    const auto data = slice(bank_data,clip.range.offset,clip.range.size);
    const std::size_t frames = clip.frame_count;
    require(frames && frames == u32(data,0x44) && !geometry.vertices.empty() &&
            geometry.vertices.size() <= (4u*1024u*1024u)/frames, Error::BadSize);
    const auto rig = generic_rig(skeleton);
    const std::size_t bone_count = mesh.bone_count();
    require(bone_count > 0 && bone_count <= rig.bones);
    const auto bind = take(mesh.bones.slice(mesh_bytes.data,mesh_bytes.size));
    std::vector<Matrix> own_bind, inverse_bind;
    for (std::size_t i = 0; i < bone_count; ++i) own_bind.push_back(floats<16>(bind,i*64));
    for (const auto& bone : own_bind) inverse_bind.push_back(inverse_bind_matrix(bone));
    const auto mesh_joints = generic_mesh_bones(rig,own_bind);
    const std::vector<bool> mapped(bone_count,true);
    auto [skin, influences] = read_skin(mesh_bytes,mesh,geometry,mapped,mapped,true);
    PcanimPreview out;
    out.frames = frames;
    out.duration = clip.duration;
    out.clip_name = clip.name.text();
    out.generic = true;
    out.events = read_generic_events(data,rig,frames);
    out.animated_bones = bone_count;
    out.influenced_vertices = influences;
    out.positions.reserve(frames*skin.size());
    if (include_normals) out.normals.reserve(frames*skin.size());

    const std::array<std::size_t,3> told{generic_bone(skeleton,rig,retail_hash("bip01 pelvis")),
        generic_bone(skeleton,rig,retail_hash("bip01 head")),generic_bone(skeleton,rig,retail_hash("bip01 spine2"))};
    const bool tells = std::none_of(told.begin(),told.end(),[](auto bone) { return bone == kNone; });
    if (tells) out.bone_rows.reserve(frames*PcanimPreview::kBoneRows);
    std::vector<std::size_t> joint_bones;
    for (const auto* name : {"BIP01 L HAND","BIP01 R HAND","BIP01 L THIGH","BIP01 R THIGH","BIP01 L CALF","BIP01 R CALF",
                             "BIP01 L FOOT","BIP01 R FOOT","BIP01 NECK3"})
        if (const auto bone = generic_bone(skeleton,rig,retail_hash(name)); bone != kNone) {
            joint_bones.push_back(bone);
            out.joints.push_back({retail_hash(name),{}});
        }
    if (u32(skeleton,8) == retail_hash("JOHNNY_STORM"))
        for (const char* name : {"Bip01 Spine","Bip01 L Toe0","Bip01 R Toe0","Bip01 L Clavicle","Bip01 R Clavicle",
                                 "Bip01 L UpperArm","Bip01 R UpperArm","Bip01 L ForeTwist1","Bip01 R ForeTwist1"})
            if (const auto bone = generic_bone(skeleton,rig,retail_hash(name)); bone != kNone) {
                joint_bones.push_back(bone);
                out.joints.push_back({retail_hash(name),{}});
            }
    std::vector<Matrix> deformation(bone_count);
    GenericTail tail;
    for_each_generic_pose(data,rig,[&](const auto& matrices) {
        for (std::size_t i = 0; i < joint_bones.size(); ++i) out.joints[i].at.push_back(row(matrices[joint_bones[i]],3));
        if (tells)
            for (const auto bone : told)
                for (std::size_t r = 0; r < 4; ++r) out.bone_rows.push_back(row(matrices[bone],r));
        for (std::size_t i = 0; i < bone_count; ++i)
            deformation[i] = multiply(inverse_bind[i],matrices[mesh_joints[i]]);
        append_skin_frame(out,skin,geometry,deformation,include_normals,keep_skin);
    },&tail);
    out.fakeroot_scalar = std::move(tail.floor);
    if (tail.trajectory.size() == frames) {
        out.fakeroot = std::move(tail.trajectory);
        out.fakeroot_end = tail.end;
    }
    return out;
}

std::vector<PcanimEvent> read_event_records(PcmeshBytes table, std::size_t count, std::size_t frames) {
    std::size_t cursor = 0;
    std::vector<PcanimEvent> events;
    for (std::size_t ordinal = 0; ordinal < count; ++ordinal) {
        const auto record = slice(table, cursor, 12);
        const auto frame = u16(record, 0);
        require(frame <= frames && record.data[2] == ordinal);
        const auto length = 12u + 4u*record.data[3];
        const auto bytes = slice(table, cursor, length);
        PcanimEvent event{frame,u32(record,4),u32(record,8),{}};
        for (std::size_t i = 0; i < record.data[3]; ++i)
            event.arguments.push_back(u32(bytes,12+4*i));
        events.push_back(std::move(event));
        cursor += length;
    }
    return events;
}

// Signals of a generic skeleton's clip (Rhino, Eddie Brock, vehicles, doors).
// Their track is component 0x9427FDF7. When the clip's track mask has it, the
// clip constants hold, after one word per earlier component (a trajectory in
// the mask has seven more), u16 frames, u16 count and the same records as a fakeroot.
// VERIFIED on every generic clip of the PC packs that has such a skeleton;
// a looping clip stores its frame count plus one.
std::vector<PcanimEvent> read_generic_events(PcmeshBytes data, const GenericRig& rig, std::size_t frames) {
    const auto mask = slice(data,0x80,((rig.tracks+31)/32)*4);
    std::size_t before = 0;
    for (std::size_t at = 0; at < rig.components.size; at += 48) {
        const auto type = u32(rig.components,at);
        const std::size_t track = u32(rig.components,at+0x24);
        require(track < rig.tracks);
        const bool stored_track = (mask.data[track/8] & (1u<<(track%8))) != 0;
        if (type != 0x9427fdf7u) {
            before += type == 0x07ffcaf3u && stored_track ? 32u : 4u;
            continue;
        }
        if (!stored_track) return {};
        const auto start = aligned_offset(data,0x80+mask.size,u32(data,0x58));
        const auto constants = slice(data,start,u32(data,0x54));
        const auto stored = u16(constants,before);
        const std::size_t count = u16(constants,before+2);
        require(stored == frames || stored == frames+1);
        return read_event_records(slice(constants,before+4,constants.size-before-4),count,stored);
    }
    return {};
}

std::vector<PcanimEvent> read_fakeroot_events(PcmeshBytes data, std::size_t frames) {
    // PC 0x5F3E30/0x5F3E70: each record starts with its frame, ordinal,
    // and argument word count. The next record is 12 + 4*arguments bytes on.
    const auto count = u32(data, 0x20);
    if (count == 0) return {};
    const auto size = u32(data, 0x24);
    require(count <= 256 && size >= 0x30 && size <= data.size);
    return read_event_records(slice(data, 0x30, size-0x30),count,frames);
}

struct FakerootTrack {
    std::vector<Matrix> frames;
    std::optional<Matrix> end;
    std::vector<float> scalar;
};

// FakerootEntCompDecomp<FakerootPoseDesc> (component vtable 0x8921C0).
// PerAnimData is the directory-0 component: +0x00 end quaternion XYZW,
// +0x10 end position, +0x1C flags, +0x20 event count, +0x24 offset of the
// channel descriptors (GetPose 0x5FE98E). Flags bit 0 adds six channels
// (rotation XYZ, position XYZ) and bit 1 one scalar after them
// (RetrievePoseFromInst 0x5FF0E0). The directory-1 component is the stream.
// Each frame goes through the shared channel decoder 0x5F15D0 (0x5FF1E0):
// frame 0 absolute, frame 1 first difference, later frames second
// differences; the rotation steps through 0x5F2C80/0x5F29A0 (0x5FF206,
// 0x5FF250) and W is rebuilt as sqrt(|1 - xyz.xyz|) (0x5FC520).
FakerootTrack read_fakeroot_track(PcmeshBytes desc, PcmeshBytes stream, std::size_t frames,
                                  bool wide, float scale) {
    require(desc.size >= 0x30);
    const auto flags = u32(desc, 0x1c);
    const std::size_t channels = ((flags & 1) ? 6u : 0u) + ((flags & 2) ? 1u : 0u);
    FakerootTrack out;
    if (channels == 0) return out;
    const std::size_t at = u32(desc, 0x24);
    require(at >= 0x30 && at <= desc.size && channels <= desc.size-at);
    const auto widths = slice(desc, at, channels);
    const auto samples = take(decode_pcanim_channels(stream.data, stream.size, widths.data, channels,
                                                     frames, wide));
    require(samples.values.size() >= frames*channels);
    Vec rotation{}, rotation_velocity{}, position{}, position_velocity{};
    float value = 0, velocity = 0;
    if (flags & 1) out.frames.reserve(frames);
    if (flags & 2) out.scalar.reserve(frames);
    for (std::size_t frame = 0; frame < frames; ++frame) {
        const auto sample = [&](std::size_t channel) {
            return sample_units(samples.values[frame*channels+channel], scale, frame);
        };
        std::size_t next = 0;
        if (flags & 1) {
            advance_track(rotation, rotation_velocity, {sample(0), sample(1), sample(2)}, frame, true);
            advance_track(position, position_velocity, {sample(3), sample(4), sample(5)}, frame, false);
            out.frames.push_back(local_matrix(expand(rotation), position));
            next = 6;
        }
        if (flags & 2) {
            // 0x5FF22E / 0x5FF28A: the same first/second difference as a position.
            const auto delta = sample(next);
            if (frame == 0) value = delta;
            else {
                velocity += delta;
                value += velocity;
            }
            out.scalar.push_back(value);
        }
    }
    if (flags & 1) {
        // GetPose 0x5FEF3A: the pose at the end of the clip, used when a
        // looping clip wraps (see pcanim_root_wrap_delta).
        out.end = local_matrix(floats<4>(desc, 0), floats<3>(desc, 0x10));
    }
    return out;
}

PcanimPreview build(PcmeshBytes bank_data, const PcanimBank& bank, std::size_t clip_index, PcmeshBytes skeleton,
                   PcmeshBytes mesh_bytes, const PcmeshMesh& mesh, const DecodedPcMesh& geometry,
                   bool torso, PcmeshBytes source_skeleton, bool include_normals,
                   bool independent_rest = false, bool arm_only = false, bool keep_skin = false) {
    const auto& clip = bank.clips[clip_index];
    require(clip.version == 0x10003u && u32(skeleton,4) == clip.version, Error::BadVersion);
    const auto identity = bank.skeletons[clip.skeleton_index].hash;
    const auto target_identity = u32(skeleton,8);
    const bool shared = target_identity != identity;
    if (shared) {
        // The shared torso stream has the same channel order on the two rigs.
        // Do not reinterpret an ArbitraryPO stream with a foreign bone program.
        require(torso && source_skeleton.data && u32(source_skeleton,8) == identity &&
                pcanim_character_layout_matches(source_skeleton,skeleton));
    }
    // The classic and costume poses have independent pose locals and bind
    // rotations. Other exact rigs try the original bind check first.
    const bool match_bind = !independent_rest && !shared &&
                            identity != kClassicSpiderMan && identity != kBlackSuit;
    const auto clip_data = slice(bank_data,clip.range.offset,clip.range.size);
    const std::size_t frames = clip.frame_count;
    const float scale = floats<1>(clip_data,0x54)[0];
    require(frames > 0 && frames <= 65536 && scale > 0 && !geometry.vertices.empty());
    require(geometry.vertices.size() <= (4u*1024u*1024u)/frames, Error::BadSize);

    // PCSKEL component/table contract from mod_pcskel_source.h and the
    // 0x5F5E60 bone matrix consumer. All offsets here are serialized ranges.
    const std::size_t per_skel = u32(skeleton,0x74), default_pose = u32(skeleton,0x78);
    require(default_pose > per_skel);
    const auto records = character_records(skeleton);
    const auto count = records.size/12;
    std::size_t component = kNone, skel_count = 0, pose_count = 0, skel_ord = 0, pose_ord = 0;
    ComponentOrdinal arm, arm_ik, leg, auxiliary, finger;
    std::size_t tentacle_scalar_slot = kNone;
    bool ambiguous_auxiliary = false;
    std::uint32_t type = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const auto flags = u32(records,i*12+8);
        const auto candidate = u32(records,i*12+4);
        require(flags <= 7);
        if (torso ? candidate == kTorsoOneNeck || candidate == kTorsoTwoNeck : candidate == kArbitraryPO) {
            require(component == kNone && (flags & 4) && !(flags & 1));
            component = i; skel_ord = skel_count; pose_ord = pose_count; type = candidate;
        }
        if (torso && (candidate == kFkArms || candidate == kArmsIk || candidate == kLegsIk) &&
            (flags & 4) && !(flags & 1)) {
            auto& channel = candidate == kFkArms ? arm : candidate == kArmsIk ? arm_ik : leg;
            require(channel.slot == kNone);
            channel = {i, skel_count, pose_count};
        }
        if (torso && candidate == kArbitraryPO && (flags & 4) && !(flags & 1)) {
            ambiguous_auxiliary = ambiguous_auxiliary || auxiliary.slot != kNone;
            auxiliary = {i, skel_count, pose_count};
        }
        if (torso && candidate == kFingerCurl && (flags & 4)) {
            require(finger.slot == kNone);
            finger = {i, skel_count, pose_count};
        }
        if (torso && (venom_rig(target_identity) || target_identity == kCarnage) && candidate == kVenomTentacleScalars && flags == 0)
            tentacle_scalar_slot = i;
        if (flags & 4) ++skel_count;
        if (!(flags & 1)) ++pose_count;
    }
    require(component != kNone, Error::UnknownClassId);
    const auto shapes = slice(skeleton,per_skel,default_pose-per_skel);
    const auto shape = directory_item(shapes,skel_ord,skel_count);
    const auto default_poses = slice(skeleton,default_pose,u32(skeleton,0x6c));
    const auto rest = directory_item(default_poses,pose_ord,pose_count);
    const std::size_t nq = torso ? 6 : u32(shape,4), np = torso ? 1 : u32(shape,8);
    require(nq <= 4096 && np <= 4096 && nq+np <= 4096);

    const std::size_t clip_flags = u32(clip_data,0x40);
    const auto flags = slice(clip_data,clip_flags,count*4);
    if (arm_only) {
        require(torso && !shared && u32(flags,component*4) == 0 &&
                ((arm.slot != kNone && u32(flags,arm.slot*4) == 3) ||
                 (arm_ik.slot != kNone && u32(flags,arm_ik.slot*4) == 3)));
    } else {
        require((u32(flags,component*4)&3) == 3);
    }
    std::array<std::size_t,2> total{};
    for (std::size_t i = 0; i < count; ++i) {
        const auto bits = u32(flags,i*4);
        require(bits <= 3);
        for (std::size_t j = 0; j < 2; ++j) {
            if (bits & (2u >> j)) ++total[j];
        }
    }
    std::vector<std::size_t> fences{clip.range.offset+clip.range.size, clip.range.offset+clip_flags};
    for (std::size_t i = 0; i < 2; ++i) {
        const auto& d = clip.directories[i];
        require(d.components.size() == total[i]);
        fences.push_back(d.table.offset);
        for (const auto& c : d.components) fences.push_back(c.bounds.offset);
    }
    const auto component_bytes = [&](std::size_t slot, std::size_t dir) {
        const auto bit = 2u >> dir;
        std::size_t ordinal = 0;
        for (std::size_t i = 0; i < slot; ++i)
            if (u32(flags, i * 4) & bit) ++ordinal;
        const auto start = clip.directories[dir].components[ordinal].bounds.offset;
        auto end = clip.range.offset+clip.range.size;
        for (const auto fence : fences) if (fence > start) end = std::min(end,fence);
        return slice(bank_data,start,end-start);
    };
    const bool wide = (u32(clip_data,0x34)&(1u<<17)) != 0;
    const bool venom_tentacles = tentacle_scalar_slot != kNone && !ambiguous_auxiliary &&
                                 auxiliary.slot != kNone && u32(flags,tentacle_scalar_slot*4) == 3 &&
                                 u32(flags,auxiliary.slot*4) == 3;
    std::vector<PoseTracks> tracks;
    if (!arm_only) {
        const auto desc = component_bytes(component, 0), stream = component_bytes(component, 1);
        const std::size_t mask_bytes = ((nq+np+31)/32)*4;
        const auto mask = slice(desc,0,mask_bytes);
        std::vector<std::size_t> active;
        if (torso) {
            // 0x5FD500 and 0x5FF870: bits 0..4 carry one rotation each. Bit 5
            // carries pelvis rotation followed by its position.
            const auto flags_word = u32(mask, 0);
            require(flags_word <= 0x3f);
            for (std::size_t i = 0; i < nq; ++i)
                if (flags_word & (1u << i)) active.push_back(i);
            if (flags_word & 0x20) active.push_back(nq);
        } else {
            for (std::size_t i = 0; i < nq+np; ++i)
                if (mask.data[i/8] & (1u << (i%8))) active.push_back(i);
        }
        require(!active.empty());
        const auto channel_desc = slice(desc,mask_bytes,active.size()*3);
        auto samples = take(decode_pcanim_channels(stream.data, stream.size, channel_desc.data,
                                                   channel_desc.size, frames, wide));
        tracks.push_back({0, nq, std::move(active), std::move(samples)});
    }
    std::size_t lane_count = nq+np;

    const std::size_t mesh_bones = mesh.bone_count();
    require(mesh_bones > 0 && mesh_bones <= 4096);
    const auto bind_data = take(mesh.bones.slice(mesh_bytes.data,mesh_bytes.size));
    std::vector<Matrix> bind;
    for (std::size_t i = 0; i < mesh_bones; ++i) bind.push_back(floats<16>(bind_data,i*64));
    std::vector<std::size_t> palette_order;
    const auto* moved_bones = find_moved_bones(target_identity,mesh_bones);
    const bool skin_gang = moved_bones && moved_bones->follower != kNone;
    if (arm_ik.slot != kNone && moved_bones) {
        palette_order = bone_outputs(*moved_bones);
        const auto outputs = std::max(mesh_bones,*std::max_element(palette_order.begin(),palette_order.end())+1);
        const auto original = std::move(bind);
        bind.assign(outputs, local_matrix({0,0,0,1}, {}));
        for (std::size_t i = 0; i < mesh_bones; ++i) bind[palette_order[i]] = original[i];
    } else if (torso && arm_ik.slot != kNone && auxiliary.slot != kNone && !ambiguous_auxiliary &&
               u32(skeleton,0x60) == mesh_bones && !venom_rig(target_identity) && target_identity != kCarnage) {
        const auto part = [&](const ComponentOrdinal& of) {
            return of.slot == kNone ? PcmeshBytes{} : directory_item(shapes,of.shape,skel_count);
        };
        palette_order = hierarchy_palette(shape,type == kTorsoTwoNeck,part(arm_ik),part(leg),part(finger),part(auxiliary),
                                          directory_item(default_poses,auxiliary.rest,pose_count),bind);
        const auto original = bind;
        for (std::size_t i = 0; i < palette_order.size(); ++i) bind[palette_order[i]] = original[i];
    }
    if (torso && target_identity == kSpideyV08 && mesh_bones == 58 && u32(skeleton,0x60) == 59) {
        // DIFFERENTIAL: V08's Spider-Man has no render slot for output 28, the
        // helper after his left arm. From there on the skeleton's arm (29..32,
        // 49, 50) and leg (51..58) numbers are one over the mirrored bind bones.
        palette_order.resize(mesh_bones);
        for (std::size_t i = 0; i < mesh_bones; ++i) palette_order[i] = i < 28 ? i : i+1;
        const auto original = std::move(bind);
        bind.assign(59,local_matrix({0,0,0,1},{}));
        for (std::size_t i = 0; i < mesh_bones; ++i) bind[palette_order[i]] = original[i];
        bind[28] = bind[9];
    }
    if (venom_tentacles) {
        const std::size_t outputs = u32(skeleton,0x60);
        require(outputs <= 4096);
        if (outputs > bind.size()) bind.resize(outputs,local_matrix({0,0,0,1},{}));
    }
    const auto bone_count = bind.size();
    std::vector<Matrix> inverse_bind(bone_count);
    std::vector<Bone> bones;
    std::vector<Bone> arms;
    std::vector<Bone> helpers;
    std::vector<Vec> camera_root, shake_root;
    std::array<NodeTrack,2> props;
    std::vector<std::pair<std::uint32_t,NodeTrack>> whips;
    FingerTracks fingers;
    std::optional<TentacleOutputs> tentacle_outputs;
    std::vector<std::size_t> tentacle_channels;
    PcanimChannelSamples tentacle_scalars;
    ArmIkPreview ik_arms;
    LegPreview legs;
    if (torso) {
        std::vector<SkeletonComponent> components;
        for (std::size_t i = 0; i < count; ++i) {
            if (u32(records, i * 12 + 8) & 4) {
                const auto data = directory_item(shapes, components.size(), skel_count);
                components.push_back({u32(records, i * 12 + 4), data});
            }
        }
        if (arm.slot != kNone && u32(flags, arm.slot * 4) == 3) {
            try {
                const auto arm_desc = component_bytes(arm.slot, 0);
                const auto arm_stream = component_bytes(arm.slot, 1);
                const auto arm_mask = u32(arm_desc, 0);
                require(arm_mask > 0 && arm_mask <= 0xff);
                // 0x5FD800 counts one XYZ triplet for each set mask bit.
                constexpr std::size_t arm_rotations = 8;
                std::vector<std::size_t> arm_active;
                for (std::size_t lane = 0; lane < arm_rotations; ++lane)
                    if (arm_mask & (1u << lane)) arm_active.push_back(lane);
                const auto desc_bytes = slice(arm_desc, 4, arm_active.size() * 3);
                auto arm_samples = take(decode_pcanim_channels(arm_stream.data, arm_stream.size,
                                        desc_bytes.data, desc_bytes.size, frames, wide));
                arms = fk_arm_bones(directory_item(shapes, arm.shape, skel_count),
                                   directory_item(default_poses, arm.rest, pose_count), lane_count, bind,
                                   match_bind);
                tracks.push_back({lane_count, arm_rotations, std::move(arm_active), std::move(arm_samples)});
                lane_count += arm_rotations;
            } catch (Error error) {
                if (error == Error::OutOfMemory) throw;
            }
        }
        if (leg.slot != kNone && u32(flags, leg.slot * 4) == 3) {
            try {
                legs = build_legs(directory_item(shapes, leg.shape, skel_count),
                                  directory_item(default_poses, leg.rest, pose_count),
                                  component_bytes(leg.slot, 0), component_bytes(leg.slot, 1),
                                  bind, frames, scale, wide, match_bind);
            } catch (Error error) {
                if (error == Error::OutOfMemory) throw;
            }
        }
        if (arm_ik.slot != kNone && u32(flags, arm_ik.slot*4) == 3) {
            try {
                ik_arms = read_ik_arms(directory_item(shapes,arm_ik.shape,skel_count),
                                       directory_item(default_poses,arm_ik.rest,pose_count),
                                       component_bytes(arm_ik.slot,0),component_bytes(arm_ik.slot,1),
                                       bind,frames,wide);
            } catch (Error error) {
                if (error == Error::OutOfMemory) throw;
            }
        }
        if (arm_only) require(!arms.empty() || !ik_arms.bones.empty());
        if (!ambiguous_auxiliary && auxiliary.slot != kNone) {
            try {
                const auto helper_shape = directory_item(shapes, auxiliary.shape, skel_count);
                const auto helper_rest = directory_item(default_poses, auxiliary.rest, pose_count);
                camera_root = helper_track(helper_shape,helper_rest,retail_hash("camera_root"),frames,nullptr,nullptr,scale);
                shake_root = helper_track(helper_shape,helper_rest,retail_hash("shake_root"),frames,nullptr,nullptr,scale);
                props = {node_track(helper_shape,helper_rest,retail_hash("bip01_l_prop_hand"),frames,nullptr,nullptr,scale),
                         node_track(helper_shape,helper_rest,retail_hash("bip01_r_prop_hand"),frames,nullptr,nullptr,scale)};
            } catch (Error error) {
                if (error == Error::OutOfMemory) throw;
            }
        }
        if (!ambiguous_auxiliary && auxiliary.slot != kNone && u32(flags, auxiliary.slot*4) == 3) {
            try {
                const auto helper_shape = directory_item(shapes, auxiliary.shape, skel_count);
                const auto helper_rest = directory_item(default_poses, auxiliary.rest, pose_count);
                const auto rotations = u32(helper_shape, 4), positions = u32(helper_shape, 8);
                require(rotations <= 4096 && positions <= 4096 && rotations+positions <= 4096);
                const auto lanes = rotations+positions;
                // The stream is numbered as in the skeleton the clip was made on.
                const auto stream_shape = !shared ? helper_shape
                    : directory_item(slice(source_skeleton,u32(source_skeleton,0x74),
                                           u32(source_skeleton,0x78)-u32(source_skeleton,0x74)),auxiliary.shape,skel_count);
                const std::size_t stream_lanes = std::size_t{u32(stream_shape,4)}+u32(stream_shape,8);
                require(stream_lanes <= 4096);
                const auto mask_bytes = ((stream_lanes+31)/32)*4;
                const auto desc = component_bytes(auxiliary.slot, 0);
                const auto stream = component_bytes(auxiliary.slot, 1);
                const auto mask = slice(desc, 0, mask_bytes);
                std::vector<std::size_t> active;
                for (std::size_t i = 0; i < stream_lanes; ++i)
                    if (mask.data[i/8] & (1u << (i%8))) active.push_back(i);
                require(!active.empty());
                const auto widths = slice(desc, mask_bytes, active.size()*3);
                auto samples = take(decode_pcanim_channels(stream.data, stream.size, widths.data, widths.size,
                                                           frames, wide));
                if (shared) rename_channels(stream_shape,helper_shape,frames,active,samples);
                camera_root = helper_track(helper_shape,helper_rest,retail_hash("camera_root"),frames,&active,&samples,scale);
                shake_root = helper_track(helper_shape,helper_rest,retail_hash("shake_root"),frames,&active,&samples,scale);
                props = {node_track(helper_shape,helper_rest,retail_hash("bip01_l_prop_hand"),frames,&active,&samples,scale),
                         node_track(helper_shape,helper_rest,retail_hash("bip01_r_prop_hand"),frames,&active,&samples,scale)};
                // Carnage's tentacles, which his blows name (Venom's are the
                // outputs below): six joints on one root each, in the model's space.
                if (!venom_tentacles || target_identity == kCarnage) {
                    const auto nodes = slice(helper_shape,u32(helper_shape,0x18),std::size_t{u32(helper_shape,0)}*48);
                    for (const auto first : {retail_hash("UPLEFTTENT_1"),retail_hash("UPRIGHTTENT_1"),retail_hash("LOWLEFTTENT_1"),
                                             retail_hash("LOWRIGHTTENT_1")})
                        for (std::uint32_t i = 0; i < 6; ++i) {
                            auto node = node_track(helper_shape,helper_rest,first+i,frames,&active,&samples,scale);
                            for (std::size_t k = 0; k < nodes.size && !node.local.empty(); k += 48) {
                                if (u16(nodes,k+0x24) != node.parent) continue;
                                const auto base = node_track(helper_shape,helper_rest,u32(nodes,k),frames,&active,&samples,scale);
                                for (std::size_t f = 0; f < frames; ++f) node.local[f] = multiply(node.local[f],base.local[f]);
                                node.parent = base.parent;
                                break;
                            }
                            if (!node.local.empty()) whips.emplace_back(first+i,std::move(node));
                        }
                }
                helpers = arbitrary_bones(helper_shape, helper_rest, rotations, positions, bind,
                                          match_bind, lane_count, venom_tentacles ? mesh_bones : 0);
                if (!helpers.empty()) {
                    tracks.push_back({lane_count, rotations, std::move(active), std::move(samples)});
                    lane_count += lanes;
                }
                if (venom_tentacles && !helpers.empty()) {
                    const auto scalar_desc = component_bytes(tentacle_scalar_slot,0);
                    const auto scalar_stream = component_bytes(tentacle_scalar_slot,1);
                    const auto scalar_mask = u32(scalar_desc,0);
                    require((scalar_mask & ~0x7fffu) == 0 && scalar_mask);
                    for (std::size_t i = 0; i < 15; ++i)
                        if (scalar_mask & (1u<<i)) tentacle_channels.push_back(i);
                    const auto descriptors = slice(scalar_desc,4,tentacle_channels.size());
                    tentacle_scalars = take(decode_pcanim_channels(scalar_stream.data,scalar_stream.size,
                        descriptors.data,descriptors.size,frames,wide));
                    tentacle_outputs = venom_tentacle_outputs(helper_shape,bone_count,target_identity == kCarnage ? 6 : 5);
                }
            } catch (Error error) {
                if (error == Error::OutOfMemory) throw;
            }
        }
        if (finger.slot != kNone && u32(flags, finger.slot*4) == 3) {
            try {
                const auto desc = component_bytes(finger.slot, 0);
                const auto stream = component_bytes(finger.slot, 1);
                const auto mask = u32(desc, 0);
                require(mask && mask <= 0xfffff);
                // 0x600940 consumes 20 mask lanes, ordered as two triples,
                // eight pairs and ten scalars.
                for (std::size_t lane = 0; lane < 20; ++lane)
                    if (mask & (1u << lane)) fingers.channels += finger_width(lane);
                const auto widths = slice(desc, 4, fingers.channels);
                fingers.samples = take(decode_pcanim_channels(stream.data, stream.size, widths.data,
                                                               widths.size, frames, wide));
                fingers.mask = mask;
            } catch (Error error) {
                if (error == Error::OutOfMemory) throw;
            }
        }
        bones = torso_bones(shape, rest, type == kTorsoTwoNeck, components, bind, arms, ik_arms.bones,
                            legs.bones, helpers, match_bind, fingers.mask);
        if (skin_gang && !palette_order.empty()) add_bind_bone(bones, bind, moved_bones->follower, u32(shape, 0x6c));
    } else {
        bones = arbitrary_bones(shape, rest, nq, np, bind, !independent_rest);
    }
    std::vector<bool> mapped(bone_count), touched(bone_count);
    std::vector<std::size_t> leg_slots(bone_count, kNone);
    for (std::size_t i = 0; i < legs.bones.size(); ++i)
        if (legs.driven[i]) leg_slots[legs.bones[i].index] = i;
    std::vector<std::size_t> arm_slots(bone_count, kNone);
    if (!ik_arms.bones.empty()) {
        for (std::size_t side = 0; side < ik_arms.sides.size(); ++side)
            for (std::size_t joint = 0; joint < 4; ++joint)
                arm_slots[ik_arms.sides[side].indices[joint]] = side*4+joint;
    }
    std::vector<bool> driven(lane_count);
    for (const auto& group : tracks)
        for (const auto lane : group.active) driven[group.base+lane] = true;
    for (const auto& bone : bones) {
        require(!mapped[bone.index]);
        mapped[bone.index] = true;
    }
    std::vector<bool> built(bone_count);
    for (const auto& bone : bones) {
        require(bone.parent == kNone || !mapped[bone.parent] || built[bone.parent]);
        if (torso && bone.parent != kNone) require(mapped[bone.parent]);
        if (arm_slots[bone.index] != kNone) require(built[ik_arms.chest] && built[ik_arms.root]);
        if (bone.twist_wrist != kNone) require(built[bone.twist_wrist] && built[bone.twist_forearm]);
        built[bone.index] = true;
        touched[bone.index] = (!torso && independent_rest) ||
            (venom_tentacles && bone.index >= mesh_bones) ||
            leg_slots[bone.index] != kNone || arm_slots[bone.index] != kNone ||
            (bone.rotation != kNone && driven[bone.rotation]) ||
            (bone.translation != kNone && driven[bone.translation]) ||
            bone.finger_lane != kNone ||
            (bone.twist_wrist != kNone && touched[bone.twist_wrist]) ||
            (bone.parent != kNone && touched[bone.parent]);
        if (touched[bone.index]) inverse_bind[bone.index] = inverse_bind_matrix(bind[bone.index]);
    }

    auto [skin, influences] = read_skin(mesh_bytes,mesh,geometry,mapped,touched,torso,palette_order);

    PcanimPreview out;
    out.frames = frames;
    out.duration = clip.duration;
    out.torso_head = torso && !arm_only;
    out.partial_pose = arm_only;
    out.fk_arms = !arms.empty();
    out.ik_arms = !ik_arms.bones.empty();
    out.ik_legs = !legs.bones.empty();
    out.auxiliary_pose = !helpers.empty();
    out.camera_root = std::move(camera_root);
    out.shake_root = std::move(shake_root);
    out.finger_curls = std::any_of(bones.begin(), bones.end(), [](const Bone& bone) {
        return bone.finger_lane != kNone;
    });
    out.clip_name = clip.name.text();
    // Clip header word 13 (+0x34) bit 0: the clip loops (0x497E50, 0x5F06C4).
    out.looping = (u32(clip_data, 0x34) & 1u) != 0;
    for (std::size_t i = 0; i < count; ++i) {
        if (u32(records, i*12+4) != kFakeroot || !(u32(flags, i*4) & 2)) continue;
        try {
            out.events = read_fakeroot_events(component_bytes(i, 0), frames);
        } catch (Error error) {
            if (error == Error::OutOfMemory) throw;
        }
        if (u32(flags, i*4) & 1) {
            try {
                auto track = read_fakeroot_track(component_bytes(i, 0), component_bytes(i, 1), frames, wide, scale);
                out.fakeroot = std::move(track.frames);
                out.fakeroot_end = track.end;
                out.fakeroot_scalar = std::move(track.scalar);
            } catch (Error error) {
                if (error == Error::OutOfMemory) throw;
                out.fakeroot.clear();
                out.fakeroot_end.reset();
                out.fakeroot_scalar.clear();
            }
        }
        break;
    }
    // A rig can append helper outputs beyond the mesh's skinning palette.
    // Resolve any palette remapping before counting the skinned mesh slots.
    const auto palette_end = touched.begin()+static_cast<std::ptrdiff_t>(mesh_bones);
    out.animated_bones = palette_order.empty() ?
        static_cast<std::size_t>(std::count(touched.begin(),palette_end,true)) :
        static_cast<std::size_t>(std::count_if(palette_order.begin(),palette_order.end(),
            [&](std::size_t index) { return touched[index]; }));
    const auto animated_outputs = static_cast<std::size_t>(std::count(touched.begin(),touched.end(),true));
    out.animated_auxiliary_bones = animated_outputs-out.animated_bones;
    out.influenced_vertices = influences;
    out.positions.reserve(frames*skin.size());
    if (include_normals) out.normals.reserve(frames*skin.size());
    const auto spine = torso ? u32(shape,0x64) : kNone, mid_spine = torso ? u32(shape,0x60) : kNone;
    if (keep_skin) out.skin_order = palette_order;
    const auto head = torso ? u32(shape,0x6c) : kNone;
    if (spine != kNone) out.upper_spine.reserve(frames), out.mid_spine.reserve(frames);
    if (head != kNone) out.head.reserve(frames), out.bone_rows.reserve(frames*PcanimPreview::kBoneRows);
    auto left_hand = kNone, right_hand = kNone;
    if (finger.slot != kNone) {
        const auto finger_shape = directory_item(shapes,finger.shape,skel_count);
        if (finger_shape.size >= 0x1e8) {
            // Same left/right parent pair used to attach the finger chains.
            const auto wrist = [&](std::size_t offset) {
                const auto index = u32(finger_shape,offset);
                return index < mapped.size() && mapped[index] ? index : kNone;
            };
            left_hand = wrist(0x1e0);
            right_hand = wrist(0x1e4);
        }
    }
    const auto parent_of = [&](std::size_t index) {
        const auto it = std::find_if(bones.begin(),bones.end(),[&](const auto& bone) { return bone.index == index; });
        return index == kNone || it == bones.end() ? kNone : static_cast<std::size_t>(it->parent);
    };
    const auto left_forearm = parent_of(left_hand), right_forearm = parent_of(right_hand);
    if (left_hand != kNone) out.left_hand.reserve(frames);
    if (right_hand != kNone) out.right_hand.reserve(frames);
    if (tentacle_outputs) out.tentacles.reserve(frames);
    std::vector<std::size_t> joint_bones;
    const auto tell = [&](const char* name, std::size_t bone) {
        joint_bones.push_back(bone);
        out.joints.push_back({retail_hash(name),{}});
    };
    if (legs.bones.size() == 8) {  // thigh, calf, foot and toe of each side
        constexpr const char* kLeg[]{"BIP01 L THIGH","BIP01 L CALF","BIP01 L FOOT","","BIP01 R THIGH","BIP01 R CALF","BIP01 R FOOT",""};
        for (std::size_t i = 0; i < 8; ++i) if (i%4 != 3) tell(kLeg[i],legs.bones[i].index);
    }
    if (torso)  // pelvis, spine, spine1, spine2, neck, head
        if (const auto low = u32(shape,0x5c); low < mapped.size() && mapped[low]) tell("BIP01 SPINE",low);
    if (target_identity == retail_hash("JOHNNY_STORM")) {
        if (legs.bones.size() == 8) {
            tell("Bip01 L Toe0",legs.bones[3].index);
            tell("Bip01 R Toe0",legs.bones[7].index);
        }
        if (arm_ik.slot != kNone) {
            const auto info = directory_item(shapes,arm_ik.shape,skel_count);
            for (std::size_t side = 0; side < 2; ++side) {
                const auto tell_joint = [&](const char* name, std::size_t offset) {
                    const auto index = u32(info,offset);
                    if (index < mapped.size() && mapped[index]) tell(name,index);
                };
                tell_joint(side ? "Bip01 R Clavicle" : "Bip01 L Clavicle",0xc0+side*4);
                tell_joint(side ? "Bip01 R UpperArm" : "Bip01 L UpperArm",0xd0+side*4);
                tell_joint(side ? "Bip01 R ForeTwist1" : "Bip01 L ForeTwist1",0xe0+side*8);
            }
        } else if (arm.slot != kNone) {
            const auto info = directory_item(shapes,arm.shape,skel_count);
            for (std::size_t side = 0; side < 2; ++side) {
                const auto tell_joint = [&](const char* name, std::size_t offset) {
                    const auto index = u32(info,offset);
                    if (index < mapped.size() && mapped[index]) tell(name,index);
                };
                tell_joint(side ? "Bip01 R Clavicle" : "Bip01 L Clavicle",0x90+side*16);
                tell_joint(side ? "Bip01 R UpperArm" : "Bip01 L UpperArm",0x94+side*16);
                tell_joint(side ? "Bip01 R ForeTwist1" : "Bip01 L ForeTwist1",0xb0+side*8);
            }
        }
    }
    for (const auto& whip : whips) out.joints.push_back({whip.first,{}});
    std::array<std::size_t,12> tube_bones{};
    bool has_tube_bones = false;
    if (torso && target_identity == kCarnage && arm_ik.slot != kNone && leg.slot != kNone) {
        const auto arms_shape = directory_item(shapes,arm_ik.shape,skel_count);
        const auto legs_shape = directory_item(shapes,leg.shape,skel_count);
        const std::size_t right = left_hand == u32(arms_shape,0xc8) ? 1 : 0, left = 1-right;
        const auto joint = [&](std::size_t at, std::size_t side) { return u32(arms_shape,at+4*side); };
        tube_bones = {u32(legs_shape,0xa4+right*8),u32(legs_shape,0xa4+left*8),joint(0xc8,right),joint(0xc8,left),
                      joint(0xc0,right),joint(0xc0,left),u32(shape,0x64),u32(shape,0x60),u32(shape,0x5c),
                      joint(0xd0,right),joint(0xd0,left),u32(shape,0x6c)};
        has_tube_bones = std::all_of(tube_bones.begin(),tube_bones.end(),
                                     [&](std::size_t index) { return index < bone_count; });
    }
    std::array<float,15> tentacle_pose{}, tentacle_velocity{};
    std::vector<Vec> current(lane_count), velocity(lane_count);
    auto animated = bind;
    std::vector<Matrix> deformation(bone_count);
    std::array<Vec,8> arm_pose{}, arm_velocity{};
    for (std::size_t frame = 0; frame < frames; ++frame) {
        for (const auto& group : tracks) {
            for (std::size_t i = 0; i < group.active.size(); ++i) {
                const auto lane = group.base+group.active[i];
                Vec value{};
                for (std::size_t k = 0; k < 3; ++k) {
                    const auto sample = group.samples.values[(frame*group.active.size()+i)*3+k];
                    value[k] = sample_units(sample, scale, frame);
                }
                advance_track(current[lane], velocity[lane], value, frame, group.active[i] < group.rotation_count);
            }
        }
        if (out.ik_arms) advance_ik(ik_arms.track,arm_pose,arm_velocity,frame,scale);
        if (fingers.mask) fingers.advance(frame, scale);
        std::array<std::array<Matrix,4>,2> arm_matrices{};
        for (const auto& bone : bones) {
            if (!touched[bone.index]) continue;
            const bool rotates = bone.rotation != kNone && driven[bone.rotation];
            const bool translates = bone.translation != kNone && driven[bone.translation];
            auto matrix = bone.rest_local;
            if (leg_slots[bone.index] != kNone) {
                matrix = legs.locals[frame][leg_slots[bone.index]];
            } else if (arm_slots[bone.index] != kNone) {
                const auto slot = arm_slots[bone.index], side = slot/4, joint = slot%4;
                if (joint == 0) {
                    const auto chest = multiply(animated[ik_arms.chest],inverse_rigid(animated[ik_arms.root]));
                    arm_matrices[side] = solve_arm(ik_arms.sides[side],chest,arm_pose,ik_arms.track.mask,side);
                }
                matrix = arm_matrices[side][joint];
            } else if (bone.finger_lane != kNone) {
                matrix = finger_matrix(bone.finger_lane,bone.rest_p,fingers);
            } else if (bone.twist_wrist != kNone) {
                // PC 0x5F7160 and 0x5F7760 put 0.33 of the wrist roll in
                // each of two X-axis helpers. This preview extracts roll
                // relative to the mesh bind wrist, which also supports skins
                // with a different bind pose from the animation bank.
                const auto roll = wrist_roll(animated[bone.twist_wrist],
                                              inverse_bind_matrix(animated[bone.twist_forearm]));
                constexpr float turn = 6.28318530718f;
                const auto half_angle = 0.165f * std::remainder(roll-bone.bind_wrist_roll, turn);
                matrix = multiply(local_matrix({-std::sin(half_angle),0,0,std::cos(half_angle)}, {}),
                                  bone.rest_local);
            } else if (rotates || translates) {
                matrix = local_matrix(rotates ? expand(current[bone.rotation]) : bone.rest_q,
                                      translates ? current[bone.translation] : bone.rest_p);
            }
            if (bone.parent != kNone) matrix = multiply(matrix,animated[bone.parent]);
            animated[bone.index] = matrix;
            deformation[bone.index] = multiply(inverse_bind[bone.index],matrix);
        }
        if (spine != kNone) out.upper_spine.push_back(row(animated[spine],3)), out.mid_spine.push_back(row(animated[mid_spine],3));
        if (head != kNone) {
            out.head.push_back(row(animated[head],3));
            for (std::size_t r = 0; r < 4; ++r) out.bone_rows.push_back(row(animated[bones.front().index],r));
            for (std::size_t r = 0; r < 4; ++r) out.bone_rows.push_back(row(animated[head],r));
            for (std::size_t r = 0; r < 4; ++r) out.bone_rows.push_back(row(animated[spine != kNone ? spine : head],r));
        }
        for (std::size_t i = 0; i < joint_bones.size(); ++i)
            out.joints[i].at.push_back(row(animated[joint_bones[i]],3));
        for (std::size_t i = 0; i < whips.size(); ++i) {
            const auto& [parent,local] = whips[i].second;
            out.joints[joint_bones.size()+i].at.push_back(
                row(parent < mapped.size() && mapped[parent] ? multiply(local[frame],animated[parent]) : local[frame],3));
        }
        if (left_hand != kNone) out.left_hand.push_back(row(animated[left_hand],3));
        if (right_hand != kNone) out.right_hand.push_back(row(animated[right_hand],3));
        if (left_forearm != kNone) out.left_forearm.push_back(row(animated[left_forearm],3));
        if (right_forearm != kNone) out.right_forearm.push_back(row(animated[right_forearm],3));
        for (std::size_t side = 0; side < props.size(); ++side) {
            auto& track = side ? out.right_prop : out.left_prop;
            const auto hand = side ? right_hand : left_hand;
            if (const auto& prop = props[side]; !prop.local.empty()) {
                if (prop.parent < mapped.size() && mapped[prop.parent])
                    track.push_back(multiply(prop.local[frame],animated[prop.parent]));
            } else if (hand != kNone) track.push_back(animated[hand]);  // her weapons name the hand itself
        }
        if (has_tube_bones) {
            auto& set = out.script_tube_bones.emplace_back();
            for (std::size_t i = 0; i < set.size(); ++i) set[i] = animated[tube_bones[i]];
        }
        if (tentacle_outputs) {
            // SOURCE_CODE: TentaclesPoseDesc uses five triples in this order,
            // with diameter at the start of each triple.
            for (std::size_t i = 0; i < tentacle_channels.size(); ++i) {
                const auto lane = tentacle_channels[i];
                const auto value = sample_units(tentacle_scalars.values[frame*tentacle_channels.size()+i],scale,frame);
                if (frame == 0) tentacle_pose[lane] = value;
                else {
                    tentacle_velocity[lane] += value;
                    tentacle_pose[lane] += tentacle_velocity[lane];
                }
            }
            auto& tendrils = out.tentacles.emplace_back();
            for (std::size_t i = 0; i < tendrils.size(); ++i) {
                tendrils[i].diameter = std::max(0.0f,tentacle_pose[i*3]);
                for (std::size_t j = 0; j < tendrils[i].points.size(); ++j) {
                    const auto output = (*tentacle_outputs)[i][j];
                    if (output != kNone) tendrils[i].points[j] = row(animated[output],3);
                }
            }
        }
        append_skin_frame(out,skin,geometry,deformation,include_normals,keep_skin);
    }
    if (torso) out.final_pelvis = animated[bones.front().index];
    return out;
}

}  // namespace

const char* pcanim_shared_npc_rig(std::uint32_t identity) noexcept {
    // CROSS_BANK: the model's own TL2/TL11 and this source TL11 coexist in
    // its CH_VWR or CITY_GMU pack. A matching component layout alone is
    // insufficient to choose between these animation families.
    using openusm::retail_hash;
    switch (identity) {
    case kPedMale:
    case kPedFemale: return "ped_shared";
    case retail_hash("gang_ftb_lt"):
    case retail_hash("gang_mercs_base"):
    case retail_hash("gang_mercs_boss"):
    case retail_hash("gang_skin_boss"):
    case retail_hash("gang_skin_lt"):
    case retail_hash("gang_srk_boss"):
    case retail_hash("gang_srk_lt"):
    case retail_hash("gmu_sable_merc"):
    case retail_hash("shocker"): return "gang_bs";
    case retail_hash("boomerang"):
    case retail_hash("gang_ftb_base"):
    case retail_hash("gang_ftb_boss"):
    case retail_hash("gang_mercs_lt"):
    case retail_hash("gang_skin_base"):
    case retail_hash("gang_srk_base"):
    case retail_hash("shield_agent"): return "gang_ss";
    case retail_hash("gmu_businessman"):
    case retail_hash("gmu_man"):
    case retail_hash("gmu_utilityworker_male"): return "gmu_mns";
    case retail_hash("gmu_child_male"): return "gmu_chs";
    case retail_hash("gmu_jogger_fem"):
    case retail_hash("gmu_storeowner"):
    case retail_hash("gmu_street_vendor"):
    case retail_hash("gmu_student_female"):
    case retail_hash("gmu_student_male"): return "gmu_shs";
    case retail_hash("gmu_medic_fem"):
    case retail_hash("gmu_woman"): return "gmu_wms";
    default: return nullptr;
    }
}

Result<std::uint32_t> pcanim_camera_channels(PcmeshBytes clip) noexcept {
    try {
        // See decode_pcanim_camera: +0x2C is the type gate, +0 is not read.
        require(u32(clip,0x2c) == 0x10000u,Error::BadVersion);
        // PC 0x5F20C0 / 0x5F3990 / 0x5F3B30 / 0x5F5C60 read only the
        // low byte at +0x40, testing bits 0..3.
        return u32(clip,0x40) & 0xfu;
    } catch (Error error) {
        return error;
    }
}

Result<std::vector<PcanimCameraSample>> decode_pcanim_camera(PcmeshBytes clip) noexcept {
    try {
        // The word at +0 is not a magic: the scene loader overwrites it with
        // the rig's class vtable without reading it (PC 0x78D97C), and the
        // corpus holds both 0x100C3010 and 0x100C3018 there (SCNANIMS_PC).
        // The class's own type test is +0x2C == 0x10000 (PC 0x5FB900).
        require(clip.size >= 0x50,Error::BadSize);
        require(u32(clip,0x2c) == 0x10000u,Error::BadVersion);
        const auto flags = u32(clip,0x40);
        // PC 0x5F1F70 reads the frame count as the u16 at +0x42.
        const std::size_t frames = flags>>16;
        // PC 0x5F20C0 sizes the state from the low byte at +0x40: bit 0 adds
        // six pose scalars (rotation XYZ, position XYZ), bits 1 and 2 add one
        // lens scalar each, 16 bytes per scalar. 0x5F3990 decodes them in that
        // order and 0x5F3B30 stores them at pose +0/+0x10, +0x20 and +0x24.
        // Bit 3 is not a stored channel (see pcanim_camera_channels).
        const bool pose = flags&1u, lens0 = flags&2u, lens1 = flags&4u;
        const std::size_t channels = (pose ? 6u : 0u)+(lens0 ? 1u : 0u)+(lens1 ? 1u : 0u);
        // INFERENCE: a clip that stores nothing has no camera to play.
        require(channels != 0 && frames && frames <= 65536);
        const std::size_t lens0_at = pose ? 6u : 0u, lens1_at = lens0_at+(lens0 ? 1u : 0u);
        // 0x5F3990 passes the wide quantizer and applies the common predictor.
        // VERIFIED: the scale at +0x44 is only multiplied in (0x5F3990,
        // 0x5F15D0); its sign is not tested, it just negates every sample.
        const float scale = floats<1>(clip,0x44)[0];
        const std::size_t relative = u32(clip,0x48);
        require(relative >= channels && clip.size >= 0x50 && relative <= clip.size-0x50,Error::BadSize);
        const auto offset = 0x50+relative;
        const auto samples = take(decode_pcanim_channels(clip.data+offset,clip.size-offset,clip.data+0x50,
                                                         channels,frames,true));
        Vec rotation{}, angular_velocity{}, position{}, velocity{};
        std::array<float,2> lens{}, lens_velocity{};
        const std::array<bool,2> lens_present{lens0,lens1};
        const std::array<std::size_t,2> lens_channel{lens0_at,lens1_at};
        std::vector<PcanimCameraSample> result;
        result.reserve(frames);
        for (std::size_t frame = 0; frame < frames; ++frame) {
            const auto* row = samples.values.data()+frame*channels;
            PcanimCameraSample out{};
            if (pose) {
                Vec angles{}, translation{};
                for (std::size_t axis = 0; axis < angles.size(); ++axis) {
                    angles[axis] = sample_units(row[axis],scale,frame);
                    translation[axis] = sample_units(row[3+axis],scale,frame);
                }
                advance_track(rotation,angular_velocity,angles,frame,true);
                advance_track(position,velocity,translation,frame,false);
                require(std::all_of(position.begin(),position.end(),[](float v) { return std::isfinite(v); }));
                require(std::all_of(rotation.begin(),rotation.end(),[](float v) { return std::isfinite(v); }));
                out.position = position;
                out.rotation = expand(rotation);
            }
            for (std::size_t i = 0; i < lens.size(); ++i) {
                if (!lens_present[i]) continue;
                const auto scalar = sample_units(row[lens_channel[i]],scale,frame);
                if (frame == 0) lens[i] = scalar;
                else {
                    lens_velocity[i] += scalar;
                    lens[i] += lens_velocity[i];
                }
                require(std::isfinite(lens[i]));
            }
            // An undriven field keeps the default; the retail update leaves it
            // to the caller's incoming pose (0x5F5C60 copies arg 4 first).
            out.field_of_view = lens[0];
            out.far_plane = lens[1];
            result.push_back(out);
        }
        return result;
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

Result<PcanimPanel> decode_pcanim_panel(PcmeshBytes clip) noexcept {
    try {
        require(u32(clip,0x2c) == 0x300u,Error::BadVersion);
        constexpr std::size_t slot_count = 12;
        const std::size_t flags_at = u32(clip,0x40);
        const std::size_t public_at = u32(clip,0x44);
        const std::size_t tracks_at = u32(clip,0x48);
        require(flags_at >= 0x60 && public_at >= flags_at && public_at-flags_at >= slot_count*4 &&
                tracks_at > public_at && tracks_at <= clip.size,Error::BadSize);
        const auto flags = slice(clip,flags_at,slot_count*4);
        const auto components = slice(clip,public_at,tracks_at-public_at);
        const std::size_t count = u32(components,0);
        require(count >= 2 && count <= slot_count+1);
        const std::size_t directory_size = (count+1)*4;
        require(directory_size <= components.size,Error::BadSize);

        PcanimPanel panel{};
        panel.name = u32(clip,8);
        panel.frame_count = u32(clip,0x54);
        require(panel.frame_count != 0 && panel.frame_count <= 4096 && (u32(flags,0)&3u) == 3u);
        std::size_t index = 0;
        std::vector<std::uint8_t> present;
        for (std::size_t slot = 0; slot < slot_count; ++slot)
            if (u32(flags,slot*4)) {  // 0x7362D2
                present.push_back(static_cast<std::uint8_t>(slot));
                panel.slots |= 1u<<slot;
            }
        // PC 0x731DB0 indexes the public directory by flag bit 1.
        // Its final entry is the component order table (0x731DF0).
        for (std::size_t slot = 0; slot < slot_count; ++slot) {
            if (!(u32(flags,slot*4)&2u)) continue;
            require(++index < count);
            const std::size_t start = u32(components,index*4);
            const std::size_t end = u32(components,(index+1)*4);
            require(start >= directory_size && end >= start && end <= components.size,Error::BadSize);
            const auto data = slice(components,start,end-start);
            if (slot == 0) {
                // PC 0x7365B3 initializes the interval checked at 0x736683.
                panel.first_frame = u32(data,0);
                panel.last_frame = u32(data,4);
            } else if (slot == 5 || slot == 6) {
                // Both camera component slots use the counted C strings at
                // payload +8 (PC 0x735A80). This stores names, not handles.
                const std::size_t cameras = u32(data,0);
                require(data.size >= 8 && cameras <= panel.cameras.size()-panel.camera_count);
                panel.camera_first[slot-5] = panel.camera_count;
                std::size_t cursor = 8;
                for (std::size_t i = 0; i < cameras; ++i) {
                    require(cursor < data.size,Error::BadSize);
                    const auto* name = reinterpret_cast<const char*>(data.data+cursor);
                    const auto* terminator = static_cast<const char*>(std::memchr(name,0,data.size-cursor));
                    require(terminator != nullptr,Error::BadSize);
                    const auto length = static_cast<std::size_t>(terminator-name);
                    panel.cameras[panel.camera_count++] = retail_hash_bytes(name,length);
                    cursor += length+1;
                }
            } else if (slot == 3 || slot == 4) {
                auto& names = panel.images[slot-3].names;  // 0x7356D9
                const std::size_t textures = std::min<std::size_t>(u32(data,0),4);
                std::size_t cursor = 4;
                for (std::size_t i = 0; i < textures; ++i) {
                    require(cursor < data.size,Error::BadSize);
                    const auto* name = reinterpret_cast<const char*>(data.data+cursor);
                    const auto* terminator = static_cast<const char*>(std::memchr(name,0,data.size-cursor));
                    require(terminator != nullptr,Error::BadSize);
                    names.emplace_back(name,static_cast<std::size_t>(terminator-name));
                    cursor += names.back().size()+1;
                }
            } else if (slot == 9) {  // 0x735D60: one name at most
                panel.grade.technique = u32(data,0);
                if (u32(data,4)) {
                    const auto* name = reinterpret_cast<const char*>(slice(data,8,1).data);
                    const auto* terminator = static_cast<const char*>(std::memchr(name,0,data.size-8));
                    require(terminator != nullptr,Error::BadSize);
                    panel.grade.texture.assign(name,terminator);
                }
            }
        }
        require(index+1 == count);
        const std::size_t order_at = u32(components,count*4);
        for (std::size_t i = 0; i < present.size(); ++i) {
            const auto entry = u32(components,order_at+i*4);
            require(entry < present.size());
            panel.order.push_back(present[entry]);
        }

        // PC 0x731E00 indexes animated records by flag bit 0. PanelBase
        // is slot zero, and 0x7488B0 dispatches its five child tracks.
        const auto tracks = slice(clip,tracks_at,clip.size-tracks_at);
        const std::size_t track_count = u32(clip,0x50);
        require(track_count > 0 && track_count <= slot_count);
        const auto subtrack = [](PcmeshBytes directory, std::size_t entries,
                                 std::size_t lane, bool has_count) {
            const auto header = (has_count ? entries+1 : entries-1)*4;
            if (has_count) require(u32(directory,0) == entries);
            const auto boundary = [&](std::size_t i) -> std::size_t {
                if (i == entries) return directory.size;
                if (has_count) return u32(directory,(i+1)*4);
                return i == 0 ? header : u32(directory,(i-1)*4);
            };
            const auto start = boundary(lane), end = boundary(lane+1);
            require(start >= header && end > start && end <= directory.size,Error::BadSize);
            return slice(directory,start,end-start);
        };
        const auto base = subtrack(tracks,track_count,0,true);
        const auto rotation = subtrack(base,5,0,true);
        constexpr float scale = 1.0f/256.0f;
        const auto rotations = take(decode_generic_rotation(rotation.data,rotation.size,panel.frame_count,scale));
        panel.samples.resize(panel.frame_count);
        for (std::size_t i = 0; i < panel.samples.size(); ++i) panel.samples[i].rotation = rotations[i];
        const auto position = subtrack(base,5,1,true);
        const auto size = subtrack(base,5,2,true);
        for (std::size_t lane = 0; lane < 3; ++lane) {
            const auto data = subtrack(position,3,lane,false);
            const auto samples = take(decode_generic_scalar(data.data,data.size,panel.frame_count,scale));
            for (std::size_t i = 0; i < samples.size(); ++i) panel.samples[i].position[lane] = samples[i];
        }
        for (std::size_t lane = 0; lane < 2; ++lane) {
            const auto data = subtrack(size,2,lane,false);
            const auto samples = take(decode_generic_scalar(data.data,data.size,panel.frame_count,scale));
            for (std::size_t i = 0; i < samples.size(); ++i) panel.samples[i].size[lane] = samples[i];
        }
        const auto opacity = subtrack(base,5,3,true);
        const auto samples = take(decode_generic_scalar(opacity.data,opacity.size,panel.frame_count,scale));
        for (std::size_t i = 0; i < samples.size(); ++i) panel.samples[i].opacity = samples[i];
        const auto visibility = subtrack(base,5,4,true);
        std::size_t frame = 0;
        // PC 0x78E3D0 repeats the next LE word for an 8-bit run count.
        for (std::size_t at = 0; frame < panel.samples.size(); at += 5) {
            const auto count_byte = slice(visibility,at,1).data[0];
            const auto value = u32(visibility,at+1);
            const auto run = std::min<std::size_t>(count_byte ? count_byte : 256u,panel.samples.size()-frame);
            for (std::size_t i = 0; i < run; ++i) panel.samples[frame++].flags = value;
        }
        // The other animated components, in slot order (0x731E00); each one is
        // a directory of its fields: 0x748490, 0x747B60, 0x748020.
        const auto runs = [&](PcmeshBytes data, const auto& put) {
            std::size_t at_frame = 0;
            for (std::size_t at = 0; at_frame < panel.frame_count; at += 5) {
                const auto count_byte = slice(data,at,1).data[0];
                const auto value = u32(data,at+1);
                const auto run = std::min<std::size_t>(count_byte ? count_byte : 256u,panel.frame_count-at_frame);
                for (std::size_t i = 0; i < run; ++i) put(at_frame++,value);
            }
        };
        const auto rects = [&](PcmeshBytes data, const auto& put) {
            for (std::size_t lane = 0; lane < 4; ++lane) {
                const auto one = subtrack(data,4,lane,false);
                const auto values = take(decode_generic_scalar(one.data,one.size,panel.frame_count,scale));
                for (std::size_t i = 0; i < values.size(); ++i) put(i,lane,values[i]);
            }
        };
        std::size_t lane_index = 0;
        for (std::size_t slot = 1; slot < slot_count; ++slot) {
            if (!(u32(flags,slot*4)&1u)) continue;
            ++lane_index;
            const auto data = subtrack(tracks,track_count,lane_index,true);
            if (slot >= 3 && slot <= 6) {
                auto& out = slot < 5 ? panel.images[slot-3].samples : panel.views[slot-5];
                out.resize(panel.frame_count);
                rects(subtrack(data,4,0,true),[&](std::size_t i, std::size_t lane, float v) { out[i].rect[lane] = v; });
                runs(subtrack(data,4,1,true),[&](std::size_t i, std::uint32_t v) { out[i].index = v; });
                const auto fade = subtrack(data,4,2,true);
                const auto values = take(decode_generic_scalar(fade.data,fade.size,panel.frame_count,scale));
                for (std::size_t i = 0; i < values.size(); ++i) out[i].opacity = values[i];
                runs(subtrack(data,4,3,true),[&](std::size_t i, std::uint32_t v) { out[i].flags = v; });
            } else if (slot == 2 || slot == 7 || slot == 8) {
                auto& out = (slot == 2 ? panel.gutter : panel.colours[slot-7]).samples;
                out.resize(panel.frame_count);
                rects(subtrack(data,2,0,true),[&](std::size_t i, std::size_t lane, float v) { out[i].value[lane] = v; });
                runs(subtrack(data,2,1,true),[&](std::size_t i, std::uint32_t v) { out[i].flags = v; });
            } else if (slot == 1) {
                auto& out = panel.scissor.samples;
                out.resize(panel.frame_count);
                rects(subtrack(data,3,0,true),[&](std::size_t i, std::size_t lane, float v) { out[i].rect[lane] = v; });
                rects(subtrack(data,3,1,true),[&](std::size_t i, std::size_t lane, float v) { out[i].inner[lane] = v; });
                runs(subtrack(data,3,2,true),[&](std::size_t i, std::uint32_t v) { out[i].flags = v; });
            } else if (slot == 9) {  // 0x748510; the third field is not read by the drawing
                auto& out = panel.grade.samples;
                out.resize(panel.frame_count);
                runs(subtrack(data,4,0,true),[&](std::size_t i, std::uint32_t v) { out[i].index = v; });
                const auto fade = subtrack(data,4,1,true);
                const auto values = take(decode_generic_scalar(fade.data,fade.size,panel.frame_count,scale));
                for (std::size_t i = 0; i < values.size(); ++i) out[i].opacity = values[i];
                runs(subtrack(data,4,3,true),[&](std::size_t i, std::uint32_t v) { out[i].flags = v; });
            } else {  // 10, 11: 0x7485C0
                auto& out = panel.casts[slot-10].samples;
                out.resize(panel.frame_count);
                const auto colour = [&](std::size_t child, const auto& put) {
                    const auto three = subtrack(data,4,child,true);
                    for (std::size_t lane = 0; lane < 3; ++lane) {
                        const auto one = subtrack(three,3,lane,false);
                        const auto values = take(decode_generic_scalar(one.data,one.size,panel.frame_count,scale));
                        for (std::size_t i = 0; i < values.size(); ++i) put(out[i])[lane] = values[i];
                    }
                };
                colour(0,[](auto& sample) -> auto& { return sample.outline; });
                colour(1,[](auto& sample) -> auto& { return sample.fill; });
                const auto width = subtrack(data,4,2,true);
                const auto values = take(decode_generic_scalar(width.data,width.size,panel.frame_count,scale));
                for (std::size_t i = 0; i < values.size(); ++i) out[i].outline_width = values[i];
                runs(subtrack(data,4,3,true),[&](std::size_t i, std::uint32_t v) { out[i].flags = v; });
            }
        }
        return panel;
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

Result<std::vector<std::array<float,16>>> decode_pcanim_rig_rest(PcmeshBytes skeleton) noexcept {
    try {
        const auto rig = generic_rig(skeleton);
        require(rig.bones > 0,Error::BadSize);
        std::vector<float> values(rig.pose_words);
        for (std::size_t i = 0; i < values.size(); ++i) values[i] = floats<1>(rig.rest,i*4)[0];
        std::vector<Matrix> matrices(rig.bones);
        evaluate_generic_pose(rig,values.data(),matrices);
        return matrices;
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

Result<std::size_t> pcanim_rigid_matrices(PcmeshBytes skeleton) noexcept {
    try {
        require(u32(skeleton,4) == 0x10200u,Error::BadVersion);
        return std::max<std::size_t>(generic_rig(skeleton).bones,1);
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

Result<PcanimRigidTrack> decode_pcanim_rigid_track(
    PcmeshBytes clip, PcmeshBytes skeleton) noexcept {
    try {
        require(u32(clip,0x2c) == 0x10200u && u32(skeleton,4) == 0x10200u,Error::BadVersion);
        const auto rig = generic_rig(skeleton);
        const std::size_t frames = u32(clip,0x44);
        PcanimRigidTrack track;
        track.bones = std::max<std::size_t>(rig.bones,1);
        require((rig.bones > 0 || rig.pose_words == 7) && frames <= (1024u*1024u)/track.bones,Error::BadSize);
        track.poses.reserve(frames*track.bones);
        for_each_generic_pose(clip,rig,[&](const auto& pose) {
            track.poses.insert(track.poses.end(),pose.begin(),pose.end());
        });
        if (u32(skeleton,8) == retail_hash("entity_event")) {
            const auto mask = u32(clip,0x80);
            const auto start = aligned_offset(clip,0x84,u32(clip,0x58));
            const auto constants = slice(clip,start,u32(clip,0x54));
            // The trajectory scale and optional constant transform precede
            // the event table. Each 12-byte entry carries a frame and two hashes.
            if (mask & 2u) {
                const auto base = (mask & 1u) ? 32u : 4u;
                require(u16(constants,base) == frames);
                const auto count = u16(constants,base+2);
                slice(constants,base+4,12u*count);
                for (std::size_t i = 0; i < count; ++i) {
                    const auto at = base+4+12*i;
                    const auto frame = u16(constants,at);
                    require(frame < frames);
                    track.events.push_back({static_cast<std::uint16_t>(frame),u32(constants,at+4),u32(constants,at+8)});
                    if (u32(constants,at+4) == retail_hash("anim_action") &&
                        u32(constants,at+8) == retail_hash("fakeroot"))
                        track.action_frames.push_back(static_cast<std::uint16_t>(frame));
                }
            }
        }
        return track;
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

Result<std::vector<PcanimPageSample>> decode_pcanim_page(PcmeshBytes clip, PcmeshBytes skeleton) noexcept {
    try {
        require(u32(clip,0x2c) == 0x10200u && u32(skeleton,4) == 0x10200u &&
                u32(skeleton,8) == retail_hash("page_camera"),Error::BadVersion);
        const auto rig = generic_rig(skeleton);
        constexpr std::array<std::uint32_t,5> types{
            0xefce74f1u,0x6359b214u,0x6359b212u,0x1e023ed1u,0x6359b214u};
        constexpr std::array<std::uint32_t,5> outputs{0,16,28,44,48};
        constexpr std::array<std::uint32_t,5> tracks{0,1,2,6,7};
        require(rig.bones == 0 && rig.tracks == 8 && rig.pose_words == 15 &&
                rig.components.size == types.size()*48 && rig.scales.size == 28);
        for (std::size_t i = 0; i < types.size(); ++i)
            require(u32(rig.components,i*48) == types[i] &&
                    u32(rig.components,i*48+0x24) == tracks[i] &&
                    u32(rig.components,i*48+0x2c) == outputs[i],Error::UnknownClassId);
        const std::size_t frames = u32(clip,0x44), blocks = u32(clip,0x64), block_frames = u32(clip,0x68);
        require(frames && frames <= 4096 && block_frames && block_frames <= 4096 &&
                blocks == (frames-1)/block_frames+1 && (u32(clip,0x80)&255u) == 255u);
        const auto static_at = aligned_offset(clip,0x84,u32(clip,0x58));
        const auto constants = slice(clip,static_at,u32(clip,0x54));
        require(constants.size == 16);
        const auto table_at = aligned_offset(clip,static_at+constants.size,4);
        const auto table = slice(clip,table_at,blocks*4);
        const auto data_at = table_at+table.size;
        const auto payload = slice(clip,data_at,clip.size-data_at);
        const auto scales = floats<7>(rig.scales,0);
        const auto multipliers = floats<4>(constants,0);
        std::vector<PcanimPageSample> output(frames);
        for (std::size_t b = 0; b < blocks; ++b) {
            const std::size_t start = u32(table,b*4);
            const std::size_t end = b+1 < blocks ? u32(table,(b+1)*4) : payload.size;
            require(end > start && end <= payload.size,Error::BadSize);
            const auto count = std::min(block_frames,frames-b*block_frames);
            auto* first = output.data()+b*block_frames;
            std::size_t cursor = data_at+start;
            const auto bounded = slice(clip,0,data_at+end);
            const auto next = [&] {
                const auto length = slice(bounded,cursor,1).data[0];
                const auto bytes = slice(bounded,++cursor,length);
                cursor += length;
                return bytes;
            };
            const auto rotation = next();
            const auto rotations = take(decode_generic_rotation(rotation.data,rotation.size,count,scales[0]*multipliers[0]));
            for (std::size_t f = 0; f < count; ++f) first[f].rotation = rotations[f];
            const auto scalar = [&](float scale, auto set) {
                const auto data = next();
                const auto values = take(decode_generic_scalar(data.data,data.size,count,scale));
                for (std::size_t f = 0; f < count; ++f) set(first[f],values[f]);
            };
            for (std::size_t lane = 0; lane < 3; ++lane)
                scalar(scales[1]*multipliers[1],[=](auto& frame,float v) { frame.position[lane] = v; });
            constexpr std::array lenses{&PcanimPageSample::field_of_view,&PcanimPageSample::aspect,
                                        &PcanimPageSample::near_plane,&PcanimPageSample::far_plane};
            for (std::size_t lane = 0; lane < lenses.size(); ++lane)
                scalar(scales[2+lane]*multipliers[2],[=](auto& frame,float v) { frame.*lenses[lane] = v; });
            // PageCamera's integer channel has a word-aligned run stream.
            // The S01 blocks each carry one word with an 8-bit count and
            // the orthographic flag above it.
            cursor = aligned_offset(bounded,cursor,4);
            const auto run = u32(bounded,cursor+4);
            require(u32(bounded,cursor) == 4 && (run&255u) == count && (run>>8) <= 1);
            for (std::size_t f = 0; f < count; ++f) first[f].orthographic = (run>>8) != 0;
            cursor += 8;
            for (std::size_t lane = 0; lane < 3; ++lane)
                scalar(scales[6]*multipliers[3],[=](auto& frame,float v) { frame.background[lane] = v; });
        }
        return output;
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

Result<std::vector<PcrigJoint>> export_classic_pc_rig(
    PcmeshBytes skeleton, PcmeshBytes mesh_bytes, const PcmeshMesh& mesh) noexcept {
    try {
        const auto count = mesh.bone_count();
        const auto identity = u32(skeleton, 8);
        if (identity == kPedShared || identity == kPedMale || identity == kPedFemale) {
            require(count == kPedestrianBones);
            const auto palette = pedestrian_palette(skeleton);
            auto joints = take(export_pcmesh_bind_rig(mesh_bytes, mesh));
            // SOURCE_CODE: pedestrian_pose() composes the spine and limb chains
            // in this order. PCSKEL maps each of those outputs to a PCMESH slot.
            constexpr std::array parents{-1, 0, 1, 2, 3, 2, 5, 6, 7, 2, 9, 10, 11,
                                         0, 13, 14, 15, 0, 17, 18, 19};
            constexpr std::array names{"PELVIS", "SPINE", "SPINE1", "NECK", "HEAD",
                "L_CLAVICLE", "L_UPPERARM", "L_FOREARM", "L_HAND",
                "R_CLAVICLE", "R_UPPERARM", "R_FOREARM", "R_HAND",
                "L_THIGH", "L_CALF", "L_FOOT", "L_TOE", "R_THIGH", "R_CALF", "R_FOOT", "R_TOE"};
            static_assert(parents.size() == kPedestrianBones && names.size() == kPedestrianBones);
            for (std::size_t i = 0; i < palette.size(); ++i) {
                auto& joint = joints[palette[i]];
                joint.name = names[i];
                if (parents[i] < 0) continue;
                const auto parent = palette[static_cast<std::size_t>(parents[i])];
                joint.parent = static_cast<int>(parent);
                joint.local = multiply(joint.bind, joints[parent].inverse_bind);
            }
            return joints;
        }
        const auto records = character_records(skeleton);
        const auto outputs = u32(skeleton, 0x60);
        // The Venom PCSKEL also emits non-render tentacle controls.
        const bool venom = venom_rig(identity) && count == 60 && outputs == 91;
        // PCPACK_DIRECTORY: Beetle's 55 render outputs use the same IK arm
        // component as Venom. Other IK rigs can reorder their render palette.
        const bool beetle = identity == kBeetle && count == 55 && outputs == count;
        // PCPACK_DIRECTORY: both Electro skeletons have zero in the output
        // count field, but their components enumerate all 59 PCMESH slots.
        const bool electro = (identity == retail_hash("electro_suit") ||
                              identity == retail_hash("electro_nosuit")) && count == 59 && outputs == 0;
        require(count > 0 && count <= 4096 && (outputs == count || venom || electro));
        const auto shapes_start = u32(skeleton, 0x74), shapes_end = u32(skeleton, 0x78);
        require(shapes_end > shapes_start);
        const auto shapes = slice(skeleton, shapes_start, shapes_end - shapes_start);
        std::size_t shape_count = 0, rest_count = 0;
        for (std::size_t i = 0; i < records.size; i += 12) {
            const auto flags = u32(records, i + 8);
            require(flags <= 7);
            if (flags & 4) ++shape_count;
            if (!(flags & 1)) ++rest_count;
        }
        const auto bind = take(mesh.bones.slice(mesh_bytes.data, mesh_bytes.size));
        std::vector<PcrigJoint> joints(count);
        const auto attach = [&](std::size_t index, std::size_t parent, std::string name) {
            require(index < count && (parent == kNone || parent < count) && index != parent);
            require(joints[index].name.empty() && !name.empty());
            joints[index].name = std::move(name);
            joints[index].parent = parent == kNone ? -1 : static_cast<int>(parent);
        };
        std::size_t ordinal = 0, rest_ordinal = 0;
        for (std::size_t i = 0; i < records.size; i += 12) {
            const auto flags = u32(records, i + 8);
            const auto rest_item = rest_ordinal;
            if (!(flags & 1)) ++rest_ordinal;
            if (!(flags & 4)) continue;
            const auto shape = directory_item(shapes, ordinal++, shape_count);
            const auto type = u32(records, i + 4);
            if (type == kTorsoOneNeck || type == kTorsoTwoNeck) {
                constexpr std::array<const char*, 6> names{"PELVIS", "SPINE", "SPINE1", "SPINE2", "NECK", "HEAD"};
                auto parent = kNone;
                for (std::size_t j = 0; j < names.size(); ++j) {
                    const auto bone = u32(shape, 0x58 + 4*j);
                    attach(bone, parent, names[j]);
                    parent = bone;
                }
                if (type == kTorsoTwoNeck) attach(u32(shape, 0x70), u32(shape, 0x64), "NECK_AUX");
            } else if (type == kLegsIk || type == kFkArms || type == kArmsIk) {
                if (type == kArmsIk && !(venom || beetle || electro)) {
                    require(!(flags & 1), Error::UnknownClassId);
                    const auto rests = slice(skeleton, shapes_end, u32(skeleton, 0x6c));
                    const auto rest = directory_item(rests, rest_item, rest_count);
                    std::vector<Matrix> matrices(count);
                    for (std::size_t slot = 0; slot < count; ++slot) matrices[slot] = floats<16>(bind, slot * 64);
                    require(arm_rest_matches_bind(shape, rest, matrices), Error::UnknownClassId);
                }
                // SOURCE_CODE: the classic PCSKEL component output slots.
                // Export the anatomical IK leg hierarchy for DCC editing.
                // The game solves the leg chain procedurally in pelvis space.
                for (std::size_t side = 0; side < 2; ++side) {
                    const std::string prefix = side ? "R_" : "L_";
                    if (type == kLegsIk) {
                        const std::array indices{u32(shape, 0xa0 + side*8), u32(shape, 0xa4 + side*8),
                            u32(shape, 0x98 + side*4), u32(shape, 0x90 + side*4)};
                        constexpr std::array<const char*, 4> names{"THIGH", "CALF", "FOOT", "TOE"};
                        auto parent = u32(shape, 0xb0);
                        for (std::size_t j = 0; j < indices.size(); ++j) {
                            attach(indices[j], parent, prefix + names[j]);
                            parent = indices[j];
                        }
                    } else {
                        constexpr std::array<const char*, 4> names{"CLAVICLE", "UPPERARM", "FOREARM", "HAND"};
                        const bool ik = type == kArmsIk;
                        std::array<std::uint32_t, 4> indices{};
                        if (ik) {
                            indices = {u32(shape, 0xc0 + side*4), u32(shape, 0xd0 + side*4),
                                       u32(shape, 0xd8 + side*4), u32(shape, 0xc8 + side*4)};
                        } else {
                            for (std::size_t j = 0; j < indices.size(); ++j)
                                indices[j] = u32(shape, 0x90 + (side*4+j)*4);
                        }
                        auto parent = u32(shape, ik ? 0xf0 : 0xc0);
                        for (std::size_t j = 0; j < indices.size(); ++j) {
                            attach(indices[j], parent, prefix + names[j]);
                            parent = indices[j];
                        }
                        parent = indices[2];
                        for (std::size_t j = 0; j < 2; ++j) {
                            const auto bone = u32(shape, (ik ? 0xe0 : 0xb0) + (side*2+j)*4);
                            if (bone == kNone || bone == 0xffffffffu) continue;
                            attach(bone, parent, prefix + "FORE_TWIST_" + std::to_string(j));
                            parent = bone;
                        }
                    }
                }
            } else if (type == kFingerCurl) {
                for (std::size_t lane = 0; lane < 10; ++lane) {
                    const bool right = lane == 1 || lane >= 6;
                    const auto finger = lane < 2 ? 0 : right ? lane - 5 : lane - 1;
                    auto parent = u32(shape, right ? 0x1e4 : 0x1e0);
                    for (std::size_t joint = 0; joint < 3; ++joint) {
                        const auto bone = u32(shape, 0x168 + (10*joint+lane)*4);
                        if (bone == kNone || bone == 0xffffffffu) continue;
                        attach(bone, parent, std::string(right ? "R_FINGER_" : "L_FINGER_") +
                            std::to_string(finger) + (joint ? std::to_string(joint) : ""));
                        parent = bone;
                    }
                }
            } else if (type == kArbitraryPO) {
                const auto order = arbitrary_order(shape);
                const auto items = slice(shape, u32(shape, 0x18), order.size/4*48);
                for (std::size_t j = 0; j < items.size; j += 48) {
                    const auto bone = u16(items, j + 0x24);
                    if (bone >= count) continue;
                    const auto name = slice(items, j + 4, 28);
                    const auto end = std::find(name.data, name.data + name.size, std::uint8_t{0});
                    require(end != name.data + name.size);
                    attach(bone, u16(items, j + 0x26), std::string(
                        reinterpret_cast<const char*>(name.data), static_cast<std::size_t>(end - name.data)));
                }
            } else {
                return Error::UnknownClassId;
            }
        }
        std::size_t roots = 0;
        for (std::size_t i = 0; i < joints.size(); ++i) {
            auto& joint = joints[i];
            require(!joint.name.empty());
            joint.bind = floats<16>(bind, i*64);
            joint.inverse_bind = inverse_bind_matrix(joint.bind);
            if (joint.parent < 0) ++roots;
            auto parent = joint.parent;
            for (std::size_t steps = 0; parent >= 0; ++steps) {
                require(steps < joints.size());
                parent = joints[static_cast<std::size_t>(parent)].parent;
            }
        }
        require(roots == 1);
        for (auto& joint : joints) {
            joint.local = joint.parent < 0 ? joint.bind : multiply(joint.bind,
                joints[static_cast<std::size_t>(joint.parent)].inverse_bind);
        }
        return joints;
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

Result<std::vector<PcrigJoint>> export_pcmesh_bind_rig(
    PcmeshBytes bytes, const PcmeshMesh& mesh) noexcept {
    try {
        const auto count = mesh.bone_count();
        require(count > 0 && count <= 4096);
        const auto data = take(mesh.bones.slice(bytes.data, bytes.size));
        std::vector<PcrigJoint> joints(count);
        for (std::size_t slot = 0; slot < count; ++slot) {
            auto& joint = joints[slot];
            joint.name = "bone_" + std::to_string(slot);
            joint.bind = floats<16>(data, slot * 64);
            joint.inverse_bind = inverse_bind_matrix(joint.bind);
            joint.local = joint.bind;
        }
        return joints;
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

Result<std::vector<std::size_t>> decode_pcanim_mesh_bones(PcmeshBytes skeleton, PcmeshBytes mesh_bytes,
                                                          const PcmeshMesh& mesh) noexcept {
    try {
        const auto rig = generic_rig(skeleton);
        require(mesh.bone_count() > 0 && mesh.bone_count() <= rig.bones);
        const auto bind = take(mesh.bones.slice(mesh_bytes.data,mesh_bytes.size));
        std::vector<Matrix> bones;
        for (std::size_t i = 0; i < mesh.bone_count(); ++i) bones.push_back(floats<16>(bind,i*64));
        return generic_mesh_bones(rig,bones);
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

std::vector<std::size_t> pcanim_moved_mesh_bones(std::uint32_t model, std::size_t bones) {
    const auto* moved = find_moved_bones(model,bones);
    return moved ? bone_outputs(*moved) : std::vector<std::size_t>{};
}

bool pcanim_character_layout_matches(PcmeshBytes source, PcmeshBytes target) noexcept {
    try {
        const auto from = character_records(source);
        const auto to = character_records(target);
        if (from.size != to.size) return false;
        for (std::size_t at = 0; at < from.size; at += 12) {
            const auto from_type = u32(from,at+4), to_type = u32(to,at+4);
            // Both TorsoHead variants use the same entropy stream. The second
            // variant adds a fixed neck joint in the target's matrix builder.
            const bool same_torso =
                (from_type == kTorsoOneNeck || from_type == kTorsoTwoNeck) &&
                (to_type == kTorsoOneNeck || to_type == kTorsoTwoNeck);
            const auto flags = u32(from,at+8);
            if (u32(from,at) != u32(to,at) || flags > 7 || flags != u32(to,at+8) ||
                (from_type != to_type && !same_torso)) return false;
        }
        return true;
    } catch (Error) {
        return false;
    }
}

Result<PcanimPreview> build_pcanim_preview(PcmeshBytes bank, std::size_t clip_index, PcmeshBytes skeleton,
                                          PcmeshBytes mesh_bytes, const PcmeshMesh& mesh,
                                          const DecodedPcMesh& geometry,
                                          PcmeshBytes source_skeleton, bool include_normals, bool keep_skin) noexcept {
    try {
        const auto parsed = take(parse_pcanim(bank.data,bank.size));
        require(clip_index < parsed.clips.size(), Error::OffsetOutOfRange);
        const auto& clip = parsed.clips[clip_index];
        if (clip.form == PcanimClipForm::kPedestrian) {
            return build_pedestrian(bank,clip,parsed.skeletons[clip.skeleton_index].hash,
                                    skeleton,source_skeleton,mesh_bytes,mesh,geometry,include_normals,keep_skin);
        }
        if (clip.form == PcanimClipForm::kGeneric) {
            require(parsed.skeletons[clip.skeleton_index].hash == u32(skeleton,8));
            return build_generic(bank,clip,skeleton,mesh_bytes,mesh,geometry,include_normals,keep_skin);
        }
        try {
            return build(bank,parsed,clip_index,skeleton,mesh_bytes,mesh,geometry,true,source_skeleton,include_normals,false,false,keep_skin);
        } catch (Error error) {
            if (error != Error::ValidationFailed && error != Error::UnknownClassId) throw;
        }
        // Venom's VenCarry (S11): his arms over the run, with helpers of its own
        // beside them, which are no pose of the body.
        try {
            return build(bank,parsed,clip_index,skeleton,mesh_bytes,mesh,geometry,true,source_skeleton,include_normals,true,true,keep_skin);
        } catch (Error error) {
            if (error != Error::ValidationFailed && error != Error::UnknownClassId) throw;
        }
        // Beetle's default pose is not his bind pose (U37): the whole body on the
        // stored locals, before a clip read as its few helpers alone.
        try {
            return build(bank,parsed,clip_index,skeleton,mesh_bytes,mesh,geometry,true,source_skeleton,include_normals,true,false,keep_skin);
        } catch (Error error) {
            if (error != Error::ValidationFailed && error != Error::UnknownClassId) throw;
        }
        try {
            return build(bank,parsed,clip_index,skeleton,mesh_bytes,mesh,geometry,false,source_skeleton,include_normals,false,false,keep_skin);
        } catch (Error error) {
            if (error != Error::ValidationFailed && error != Error::UnknownClassId) throw;
        }
        try {
            return build(bank,parsed,clip_index,skeleton,mesh_bytes,mesh,geometry,false,source_skeleton,include_normals,true,false,keep_skin);
        } catch (Error error) {
            if (error != Error::ValidationFailed && error != Error::UnknownClassId) throw;
        }
        // Some clips layer an authored FK arm pose over a separate body pose.
        return build(bank,parsed,clip_index,skeleton,mesh_bytes,mesh,geometry,true,source_skeleton,include_normals,true,true,keep_skin);
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

namespace {

// Inverse of a rigid row-vector transform (basis transposed, -p * R^T),
// as 0x5FF2B0 builds it from the conjugate quaternion.
Matrix inverse_rigid_unchecked(const Matrix& m) noexcept {
    Matrix inverse{m[0],m[4],m[8],0, m[1],m[5],m[9],0, m[2],m[6],m[10],0, 0,0,0,1};
    for (std::size_t i = 0; i < 3; ++i)
        inverse[12+i] = -(m[12]*inverse[i] + m[13]*inverse[4+i] + m[14]*inverse[8+i]);
    return inverse;
}

}  // namespace

std::optional<float> clip_floor_offset(const PcanimPreview& clip, float cursor) noexcept {
    const auto& at = clip.fakeroot_scalar;
    if (at.empty() || at.size() != clip.frames) return std::nullopt;
    const auto a = std::min(at.size()-1,static_cast<std::size_t>(std::max(0.0f,cursor)));
    const auto b = std::min(at.size()-1,a+1);
    return at[a]+(at[b]-at[a])*std::clamp(cursor-static_cast<float>(a),0.0f,1.0f);
}

std::array<float,3> pcanim_skin_offset(const PcanimPreview& preview, std::size_t frame, std::size_t vertex,
                                       const std::array<float,3>& offset) noexcept {
    // append_skin_frame is linear in the bind position: the posed offset is
    // offset + sum_j w_j (L_j offset - offset), L_j the 3x3 of slot j.
    if (!preview.skin_slots || vertex >= preview.skin_bones.size() || frame >= preview.frames ||
        preview.skin_deformation.size() < (frame+1)*preview.skin_slots) return offset;
    auto result = offset;
    const auto& bones = preview.skin_bones[vertex];
    const auto& weights = preview.skin_weights[vertex];
    for (std::size_t j = 0; j < bones.size(); ++j) {
        if (weights[j] == 0 || bones[j] >= preview.skin_slots) continue;
        const auto& m = preview.skin_deformation[frame*preview.skin_slots+bones[j]];
        const auto turned = direction(offset,m);
        for (std::size_t k = 0; k < 3; ++k) result[k] += weights[j]*(turned[k]-offset[k]);
    }
    return result;
}

std::array<float,16> pcanim_root_delta(const std::array<float,16>& previous,
                                       const std::array<float,16>& current) noexcept {
    // 0x5FF018..0x5FF037: delta = compose(current, inverse(previous)).
    // 0x5FF490 composes a then b (position = a.p * R(b) + b.p), which is
    // the row-vector product a * b.
    return multiply(current, inverse_rigid_unchecked(previous));
}

std::array<float,16> pcanim_root_wrap_delta(const std::array<float,16>& previous,
                                            const std::array<float,16>& end,
                                            const std::array<float,16>& current) noexcept {
    // 0x5FEF3A..0x5FEFA8: current * (end * inverse(previous)). The clip's
    // start pose is taken as identity, which holds for every fakeroot
    // track measured (frame 0 decodes to identity in all 195 clips of
    // ULTIMATE_SPIDERMAN.PCPACK).
    return multiply(current, multiply(end, inverse_rigid_unchecked(previous)));
}

}  // namespace openusm::format
