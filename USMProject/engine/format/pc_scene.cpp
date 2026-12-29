#include "format/pc_scene.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/byte_reader.h"
#include "core/retail_string_hash.h"
#include "format/generic_mash_header.h"

namespace openusm::format {
namespace {

template<class T>
T take(Result<T> result) {
    if (!result) throw result.error();
    return std::move(*result);
}

void require(bool condition, Error error = Error::ValidationFailed) {
    if (!condition) throw error;
}

void align(ByteReader& reader, std::size_t alignment) {
    take(reader.bytes((alignment - reader.offset() % alignment) % alignment));
}

void skip_records(ByteReader& reader, std::size_t count, std::size_t width) {
    require(count <= reader.remaining() / width, Error::TruncatedInput);
    take(reader.bytes(count * width));
}

float read_float(ByteReader& reader) {
    const auto bits = take(reader.u32());
    float value;
    std::memcpy(&value, &bits, sizeof(value));
    require(std::isfinite(value));
    return value;
}

float dot(const PcWorldPoint& a, const PcWorldPoint& b) noexcept {
    return a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
}

std::string read_mash_name(ByteReader& reader, std::size_t limit) {
    const auto length = take(reader.u32());
    require(length >= 2 && length <= limit);
    const auto* bytes = take(reader.bytes(length));
    require(bytes[length-1] == 0);
    for (std::size_t i = 0; i + 1 < length; ++i) require(bytes[i] >= 0x20 && bytes[i] <= 0x7e);
    align(reader, 4);
    return {reinterpret_cast<const char*>(bytes), length-1};
}

std::size_t mash_vector_count(std::uint32_t flags) {
    require((flags >> 16) == 0x100);
    return flags & 0xffffu;
}

std::array<float,16> read_pose(ByteReader& pose) {
    std::array<float,16> transform{};
    for (auto& value : transform) value = read_float(pose);
    require(transform[3] == 0 && transform[7] == 0 &&
            transform[11] == 0 && transform[15] == 1);
    return transform;
}

PcSceneLight read_light(ByteReader& properties, std::uint32_t name,
                       const std::array<float,16>& transform) {
    // light_source::_un_mash at PC 0x515E20 consumes a 0x68-byte
    // light_properties image. GetColors at 0x41D050 uses RGB at +4/+0x14.
    ByteReader fields(take(properties.bytes(0x68)),0x68);
    const auto type = take(fields.u32());
    require(type <= 2);
    PcSceneLight light;
    light.name_hash = name;
    light.type = static_cast<PcLightType>(type);
    light.position = {transform[12],transform[13],transform[14]};
    light.axis = {transform[4],transform[5],transform[6]};
    for (auto& value : light.color) value = read_float(fields);
    fields.seek(0x14);
    for (auto& value : light.ambient) value = read_float(fields);
    fields.seek(0x34);
    light.near_range = read_float(fields);
    light.cutoff_range = read_float(fields);
    light.range_scale = read_float(fields);
    light.near_hot = read_float(fields);
    light.cutoff_hot = read_float(fields);
    light.hot_scale = read_float(fields);
    light.contrast = read_float(fields);
    light.category = take(fields.u32());
    light.flags = take(fields.u32());
    return light;
}

// U08: the cg_mesh resource keys {hash, 24} of a group's first image. A key
// sits in the image's mash stream (PC 0x53B15E reads 8 bytes) followed by the
// same hash again. Class 3 images carry exactly one (363 corpus groups); two
// class-5 conglomerates carry two members with their own keys.
std::vector<std::uint32_t> collision_keys(const ByteReader& object) {
    std::vector<std::uint32_t> found;
    for (std::size_t at = 0; at + 12 <= object.size(); at += 4) {
        const auto hash = take(object.u32_at(at));
        if (!hash || take(object.u32_at(at+4)) != 24u || take(object.u32_at(at+8)) != hash) continue;
        if (std::find(found.begin(),found.end(),hash) == found.end()) found.push_back(hash);
    }
    return found;
}

// The mesh of a composite itself, not of a member: with bit 2 of the mash
// header (0x4FBEEF) its cg_mesh is the last thing un_mash reads, so the key is
// the last 8 bytes of the first image. PCPACK_DIRECTORY: ten groups of the 246
// scenes (V12's doors, V02's door and rubble, the limousines, QH's searchlights,
// a roof access), all of them there.
std::uint32_t own_collision_key(const std::uint8_t* image, std::size_t size, std::uint32_t header) {
    std::uint32_t key[2]{};
    if (!(header & 4u) || size < sizeof key) return 0;
    std::memcpy(key, image + size - sizeof key, sizeof key);
    return key[1] == 24u ? key[0] : 0;
}

// N28: traffic_light_interface value of an actor image (PC 0x4FC228: byte
// flag, pad to 4, u32 into +0xC, pad to 16). The flag byte follows the
// 0x5BADF00D,0 marker pair and the padded value is closed by 0x6BADF00D.
// The 20-byte conjunction must occur exactly once; the pose is the 64 bytes
// before it and is kept only when it is a rigid transform.
void read_traffic_light(const std::uint8_t* image, std::size_t size, PcSceneEntity& entry) noexcept {
    static constexpr std::uint8_t head[] = {0x0D,0xF0,0xAD,0x5B, 0,0,0,0, 1,0xE3,0xE3,0xE3};
    static constexpr std::uint8_t tail[] = {0x0D,0xF0,0xAD,0x6B};
    std::optional<std::size_t> found;
    for (std::size_t at = 64; at + 20 <= size; at += 4) {
        if (std::memcmp(image+at,head,sizeof(head)) != 0 || std::memcmp(image+at+16,tail,sizeof(tail)) != 0)
            continue;
        if (found) return;  // ambiguous: not accepted
        found = at;
    }
    if (!found) return;
    std::uint32_t value = 0;
    std::memcpy(&value,image+*found+12,4);
    std::array<float,16> pose{};
    std::memcpy(pose.data(),image+*found-64,64);
    for (const auto component : pose) if (!std::isfinite(component)) return;
    if (pose[3] != 0 || pose[7] != 0 || pose[11] != 0 || pose[15] != 1) return;
    for (std::size_t row = 0; row < 3; ++row) {
        const float length = std::sqrt(pose[row*4]*pose[row*4]+pose[row*4+1]*pose[row*4+1]+pose[row*4+2]*pose[row*4+2]);
        if (std::abs(length-1.0f) > 1e-3f) return;
    }
    entry.traffic_light = value;
    entry.traffic_light_transform = pose;
}

// These three rigid families have one collidable mesh member and one marker.
// The shared key is present in the first image. Each instance has its own
// world pose. The rest of the class-5 layouts can have several independent
// colliders (e.g. Wolverine's doors) and require their own member binding.
struct RigidSceneProp {
    std::uint32_t mesh;
    std::size_t world_pose;
};

std::optional<RigidSceneProp> rigid_scene_prop(const ByteReader& object,std::size_t shared_offset) {
    static constexpr struct {
        std::uint32_t member, mesh;
        std::size_t shared_offset;
    } families[]{
        {retail_hash("SKYLIGHTA"),retail_hash("SKYLIGHTA000"),0x4f0},
        {retail_hash("SKYLIGHTB"),retail_hash("SKYLIGHTB000"),0x4f0},
        {retail_hash("SMOKESTACKA"),retail_hash("SMOKESTACKA000"),0x480},
    };
    for (const auto& family : families) {
        const auto key = family.shared_offset+0x20;
        if (shared_offset == family.shared_offset && key+12 <= object.size() &&
            take(object.u32_at(key)) == family.mesh && take(object.u32_at(key+4)) == 24u &&
            take(object.u32_at(key+8)) == family.mesh && take(object.u32_at(0x290)) == family.member)
            return RigidSceneProp{family.mesh,family.shared_offset-0x80};
    }
    return std::nullopt;
}

std::optional<std::array<float,16>> rigid_scene_prop_pose(ByteReader fields,const RigidSceneProp& prop) {
    if (fields.size() < prop.world_pose+0x40 || take(fields.u32_at(0xc4)) != 0x01000002 ||
        take(fields.u32_at(0xd4)) != 0x01000002 || take(fields.u32_at(0xdc)) != 0x01000003 ||
        take(fields.u32_at(0xec)) != 0x01010002 || take(fields.u32_at(0x280)) != 0x7ace5badu ||
        (take(fields.u32_at(0x2c0))&0xffff00ffu) != 0x000100ffu)
        return std::nullopt;
    try {
        // all_rel_po follows member_abs_po (two poses). Member 0 uses
        // all_rel_po[1]. Its transform is relative to the conglom root.
        fields.seek(0x1f0);
        const auto local = read_pose(fields);
        fields.seek(prop.world_pose);
        const auto world = read_pose(fields);
        std::array<float,16> combined{};
        for (std::size_t row = 0; row < 4; ++row)
            for (std::size_t column = 0; column < 4; ++column)
                for (std::size_t k = 0; k < 4; ++k)
                    combined[row*4+column] += local[row*4+k]*world[k*4+column];
        if (std::all_of(combined.begin(),combined.end(),[](float v) { return std::isfinite(v); })) return combined;
    } catch (Error) {
    }
    return std::nullopt;
}

// The mesh keys of a group's first image, in member order: the hash, a
// collision key {24, hash} when it collides, and the mesh's own name, which
// must hash to it.
std::vector<std::uint32_t> named_meshes(const std::uint8_t* image, std::size_t size) {
    constexpr std::size_t kNameLetters = 27;
    std::vector<std::uint32_t> found;
    const auto word = [&](std::size_t at) {
        std::uint32_t value = 0;
        std::memcpy(&value, image + at, 4);
        return value;
    };
    for (std::size_t at = 0x100; at + 8 <= size; at += 4) {
        const auto hash = word(at);
        if (!hash) continue;
        const auto* text = reinterpret_cast<const char*>(image + at + 4);
        const auto room = size - at - 4;
        const auto length = static_cast<std::size_t>(std::find(text, text + room, '\0') - text);
        if (length < 3 || length == room || !std::all_of(text, text + length, [](char c) { return c > ' ' && c < 127; })) continue;
        // The text holds 27 letters and is cut there; the hash is of the whole
        // name (CH_DMGREPAIR_CONSTR_DMPSTR000, the only one of its kind). Then
        // its COLL key {hash, 24} before it answers for the name.
        const bool cut = length == kNameLetters && word(at - 8) == hash && word(at - 4) == 24u;
        if (cut || retail_hash(std::string_view(text, length)) == hash) found.push_back(hash);
    }
    return found;
}

std::optional<std::array<float, 16>> rigid_pose_at(const std::uint8_t* image, std::size_t size, std::size_t at) {
    std::array<float, 16> m{};
    if (at + sizeof m > size) return std::nullopt;
    std::memcpy(m.data(), image + at, sizeof m);
    for (std::size_t row = 0; row < 3; ++row) {
        const float length = m[row * 4] * m[row * 4] + m[row * 4 + 1] * m[row * 4 + 1] + m[row * 4 + 2] * m[row * 4 + 2];
        if (!(std::abs(length - 1.0f) < 0.02f) || m[row * 4 + 3] != 0) return std::nullopt;
    }
    if (m[15] != 1 || !std::isfinite(m[12]) || !std::isfinite(m[13]) || !std::isfinite(m[14])) return std::nullopt;
    return m;
}

// What the first image of a class-5 group holds for all of them: the mesh
// names, and the parent of each member, an index in the members and the bones
// or -1 for the root (conglomerate +0xE8, the first vector of the shared part).
struct CompositeShape {
    std::vector<std::uint32_t> meshes;
    std::vector<std::int8_t> parents;
};

CompositeShape composite_shape(const std::uint8_t* image, std::size_t size, std::size_t shared) {
    CompositeShape shape{named_meshes(image, size), {}};
    const auto word = [&](std::size_t at) {
        std::uint32_t value = 0;
        std::memcpy(&value, image + at, 4);
        return value;
    };
    if (size < 0x130 || shared < 0x10 || (word(0xec) & 0xffff0000u) != 0x01010000u) return shape;
    const std::size_t count = word(0xec) & 0xffffu;
    std::size_t first = shared - 0x10 + 4;
    // A tree over the members: somebody has no parent, nobody is his own.
    const auto tree = [&](std::size_t at) {
        bool root = false;
        for (std::size_t i = 0; i < count; ++i) {
            const auto parent = static_cast<std::int8_t>(image[at + i]);
            if (parent < -1 || parent == static_cast<std::ptrdiff_t>(i)) return false;
            root = root || parent == -1;
        }
        return root;
    };
    if (!count || first + count > size) return shape;
    // conglomerate::un_mash reads the script data of what has some (header +0xE
    // & 0x20: the parked limousines) before the vectors; the members' records
    // (E3E3 and a small number) come right after the parents.
    if (!tree(first)) {
        for (auto at = first; at + 4 <= size; at += 4) {
            const auto mark = word(at);
            const auto back = (count + 3) & ~std::size_t{3};
            if ((mark & 0xffffff00u) != 0xe3e30000u || at < first + back) continue;
            first = at - back;
            break;
        }
        if (first + count > size || !tree(first)) return shape;
    }
    shape.parents.resize(count);
    std::memcpy(shape.parents.data(), image + first, count);
    return shape;
}

// A composite (class 5): from +0x130 its poses, then one image per member and
// bone (+4 flags: 0x100 has a mesh, 0x200 shows; +0x42 the index of its pose
// relative to its parent), and its own pose shortly before the last 5BADF00D
// whose next byte is 0. The poses are three lists, their lengths in the
// vectors at +0xD0, +0xD8 and +0xE0: the absolute ones, the relative ones and
// the bones' (IL_V2's crane). Checked over every class-5 image of the packs:
// the members with a mesh are as many as the names that follow. `hidden` also
// gives the members that do not show.
std::vector<PcSceneEntity::Part> composite_parts(const std::uint8_t* image, std::size_t size,
                                                 const CompositeShape& shape, bool hidden = false,
                                                 PcSceneEntity* entity = nullptr) {
    std::vector<PcSceneEntity::Part> out;
    constexpr std::size_t kPoses = 0x130;
    const auto word = [&](std::size_t at) {
        std::uint32_t value = 0;
        std::memcpy(&value, image + at, 4);
        return value;
    };
    const auto counted = [&](std::size_t at) { return (word(at) & 0xffff0000u) == 0x01000000u; };
    if (size < kPoses || !counted(0xd4) || !counted(0xdc) || !counted(0xe4)) return out;
    const std::size_t absolute = word(0xd4) & 0xffffu, relatives = word(0xdc) & 0xffffu;
    const auto poses = absolute + relatives + (word(0xe4) & 0xffffu);
    for (std::size_t i = 0; i < poses; ++i)
        if (!rigid_pose_at(image, size, kPoses + i * 0x40)) return out;
    const auto relative = kPoses + absolute * 0x40, members = kPoses + poses * 0x40;
    std::size_t marker = 0;
    std::optional<std::array<float, 16>> world;
    // Between the pose and the marker lies what else it has: nothing, five
    // empty words (KG's signs), or both of them and a body (DG_INT_B's jukebox;
    // 0x58 bytes in V12's doors). The marker of the parked limousines (NE, QG,
    // QH) is followed by a 1, so it is only taken when the others give no place.
    for (const bool any : {false, true}) {
        if (world) break;
        for (std::size_t at = members; at + 8 <= size; at += 4)
            if (word(at) == 0x5badf00du && (any || (word(at + 4) & 0xffu) == 0)) marker = at;
        if (!marker) return out;
        for (auto at = (marker - 0x40) & ~std::size_t{15}; !world && at >= members && at + 0xA0 >= marker; at -= 0x10)
            world = rigid_pose_at(image, size, at);
    }
    if (!world) return out;
    struct Member {
        std::uint32_t flags = 0, name = 0;
        std::array<float, 16> local{};
    };
    std::vector<Member> list;
    for (std::size_t at = members; at + 0x44 <= marker; at += 4) {
        if (word(at) != 0x7ace5badu || (word(at + 0x40) & 0xff00ffffu) != 0xffu) continue;
        const auto index = word(at + 0x40) >> 16;
        const auto local = index < relatives ? rigid_pose_at(image, size, relative + index * 0x40) : std::nullopt;
        if (!local) {
            if (word(at + 4) & 0x100u) return {};
            list.push_back({word(at + 4), word(at + 0x10), {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}});
            continue;
        }
        list.push_back({word(at + 4), word(at + 0x10), *local});
    }
    const auto placed = [&](std::size_t at) {
        auto pose = list[at].local;
        for (std::size_t depth = 0; depth < list.size() && at < shape.parents.size() && shape.parents[at] >= 0 &&
                 static_cast<std::size_t>(shape.parents[at]) < list.size(); ++depth) {
            at = static_cast<std::size_t>(shape.parents[at]);
            pose = compose_poses(pose, list[at].local);
        }
        return compose_poses(pose, *world);
    };
    if (entity) {
        entity->composite_transform = world;
        for (std::size_t i = 0; i < list.size(); ++i) entity->members.push_back({list[i].name, placed(i)});
    }
    std::size_t next = 0;
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (!(list[i].flags & 0x100u)) continue;
        if (next == shape.meshes.size()) return {};
        const auto mesh = shape.meshes[next++];
        if (!hidden && !(list[i].flags & 0x200u)) continue;
        out.push_back({mesh, placed(i)});
    }
    return next == shape.meshes.size() ? out : std::vector<PcSceneEntity::Part>{};
}

void read_scene_prefix(ByteReader& reader, std::vector<PcSceneEntity>* result,
                       std::vector<PcSceneLight>* lights = nullptr,
                       std::vector<PcSceneCollisionEntity>* collision = nullptr) {
    const auto* data = reader.data();
    // SOURCE_CODE: world_dynamics_system::un_mash_scene_entities.
    require(take(reader.u32()) == 13, Error::BadMagic);
    const auto volumes = take(reader.u32());
    align(reader, 16);
    skip_records(reader, volumes, 0x30);
    require(take(reader.u32()) == 0, Error::BadMagic);
    take(reader.u32());  // Opaque scene header word.
    const auto groups = take(reader.u32());
    require(groups <= reader.remaining()/4, Error::TruncatedInput);
    for (std::uint32_t group = 0; group < groups; ++group) {
        const auto count = take(reader.u32());
        require(count <= reader.remaining()/0x24, Error::TruncatedInput);
        std::uint16_t class_id = 0;
        std::size_t shared_offset = 0;
        std::uint16_t class_flags = 0;
        std::uint32_t header_bits = 0;
        std::uint32_t placed_mesh = 0;
        std::vector<std::uint32_t> meshes;
        CompositeShape shape;
        std::uint32_t resource = 0;
        bool group_collision = false;
        std::uint32_t own_key = 0;
        std::size_t member_keys = 0;  // own_key comes after them
        std::optional<RigidSceneProp> rigid_prop;
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto length = take(reader.u32());
            align(reader, 16);
            const auto offset = reader.offset();
            const auto* image = take(reader.bytes(length));
            const std::size_t header_size = i == 0 ? 0x10 : 0;
            require(length >= header_size + 0x14, Error::TruncatedInput);
            if (i == 0) {
                const auto header = take(mash::parse_generic_mash_header(image, length, 0));
                require(header.is_flagged(mash::kFlagClassed));
                class_id = header.class_id;
                class_flags = header.field_E;
                header_bits = header.field_4;
                shared_offset = static_cast<std::size_t>(header.field_8);
            }
            const ByteReader object(image + header_size, length - header_size);
            require(take(object.u32_at(0)) == 0x7ace5badu, Error::BadMagic);
            if (i == 0 && class_id == 5 && class_flags == 0 && (result || collision))
                rigid_prop = rigid_scene_prop(object,shared_offset);
            const auto rigid_pose = rigid_prop ? rigid_scene_prop_pose(object,*rigid_prop) : std::nullopt;
            if (i == 0 && (result || collision) && (class_id == 3 || class_id == 5))
                meshes = (shape = composite_shape(image + header_size, object.size(), class_id == 5 ? shared_offset : 0)).meshes;
            if (result) {
                PcSceneEntity entry;
                entry.name_hash = take(object.u32_at(0x10));
                entry.class_id = class_id;
                if (class_id == 0x10 || class_id == kParkingMarkerClass || class_id == kWaterExitMarkerClass) {
                    // marker has a 0x68-byte image, followed by the aligned po
                    // read by entity_base::_un_mash. Row 3 is world position.
                    ByteReader pose(data, offset + length);
                    pose.seek(offset + header_size);
                    take(pose.bytes(0x68));
                    align(pose, 16);
                    entry.marker_transform = read_pose(pose);
                }
                // PCPACK_DIRECTORY: the first image carries the shared
                // PCMESH member hash. Each occurrence carries its own pose.
                // Flag 0x200 is on in what shows from the start; the broken walls
                // of S03 (HL_CRUSHEDWALL, 0x140) wait for their script.
                const auto drawn_class = (take(object.u32_at(4)) & ~0x200u) == 0x140u;
                entry.shown = (take(object.u32_at(4)) & 0x200u) != 0;
                if (take(object.u32_at(4)) & 0x200000u) entry.reach = static_cast<std::uint8_t>(take(object.u32_at(8)) & 0xfu);
                if (i == 0 && class_id == 3 && object.size() == 0x160 && drawn_class)
                    placed_mesh = take(object.u32_at(0x140));
                if (class_id == 3 && (object.size() == 0x130 || object.size() == 0x160) &&
                    placed_mesh && drawn_class) {
                    auto fields = object;
                    fields.seek(0xc0);
                    entry.placed_prop_transform = read_pose(fields);
                    entry.placed_prop_mesh = placed_mesh;
                }
                if (rigid_pose) {
                    entry.placed_prop_transform = *rigid_pose;
                    entry.placed_prop_mesh = rigid_prop->mesh;
                }
                read_traffic_light(image + header_size, length - header_size, entry);  // N28
                if (class_id == 3 || class_id == 5 || class_id == 6)
                    entry.breakable = find_breakable(image + header_size, length - header_size);  // U20
                const auto* bytes = image + header_size;
                if (class_id == 6) {
                    if (i == 0 && object.size() >= 0x158 && take(object.u32_at(0x154)) == 4u) resource = take(object.u32_at(0x150));
                    if (const auto pose = resource ? rigid_pose_at(bytes, object.size(), 0xd0) : std::nullopt) {
                        entry.entity_resource = resource;
                        entry.entity_transform = *pose;
                    }
                }
                if (!entry.placed_prop_mesh && !entry.traffic_light && !meshes.empty()) {
                    if (class_id == 5) entry.parts = composite_parts(bytes, object.size(), shape, false, &entry);
                    else if (class_id == 3 && (take(object.u32_at(4)) & 0x100u))
                        if (const auto pose = rigid_pose_at(bytes, object.size(), 0xc0)) entry.parts.push_back({meshes.front(), *pose});
                }
                result->push_back(entry);
            }
            if (collision) {
                if (i == 0) {
                    auto keys = collision_keys(object);
                    if (class_id == 5) own_key = own_collision_key(image + header_size, object.size(), header_bits);
                    member_keys = keys.size();
                    if (own_key) keys.push_back(own_key);
                    group_collision = !keys.empty();
                    if (group_collision)
                        collision->push_back({take(object.u32_at(0x10)), class_id, std::move(keys), {}, {}, {}, {}});
                }
                // entity_base pose at +0xC0 of every class-3 image (1218 of
                // 1218 corpus instances carry unit axes and a 0,0,0,1 column).
                const auto place = [&](const std::array<float, 16>& pose, std::uint32_t mesh) {
                    collision->back().poses.push_back(pose);
                    collision->back().pose_names.push_back(take(object.u32_at(0x10)));
                    collision->back().pose_meshes.push_back(mesh);
                    collision->back().pose_flags.push_back(take(object.u32_at(8)));
                };
                if (group_collision && class_id == 3) {
                    require(object.size() >= 0x100, Error::TruncatedInput);
                    auto fields = object;
                    fields.seek(0xc0);
                    place(read_pose(fields), 0);
                }
                if (group_collision && rigid_pose && collision->back().collision_meshes.size() == 1 &&
                    collision->back().collision_meshes.front() == rigid_prop->mesh) {
                    place(*rigid_pose, 0);
                } else if (group_collision && class_id == 5) {
                    // A member that does not show still collides: the two flags
                    // are separate, and actor::un_mash turns the collision on
                    // for every actor with a COLL (PC 0x4FC47C..0x4FC48B).
                    const auto& keys = collision->back().collision_meshes;
                    PcSceneEntity whole;
                    for (const auto& part : composite_parts(image + header_size, object.size(), shape, true, &whole))
                        if (const auto last = keys.begin() + static_cast<std::ptrdiff_t>(member_keys);
                            std::find(keys.begin(), last, part.mesh) != last)
                            place(part.transform, part.mesh);
                    if (own_key && whole.composite_transform) place(*whole.composite_transform, own_key);
                }
            }
            if (lights && class_id == 14) {
                ByteReader pose(data,offset+length);
                pose.seek(offset+header_size);
                take(pose.bytes(0x6c));
                align(pose,16);
                const auto transform = read_pose(pose);
                align(pose,4);
                lights->push_back(read_light(pose,take(object.u32_at(0x10)),transform));
            }
            align(reader, 4);
            const auto regions = take(reader.u32());
            align(reader, 8);
            skip_records(reader, regions, 32);
        }
    }
}

void read_terrain_boxes(ByteReader& reader, std::vector<PcTerrainBox>& boxes) {
    // PC 0x514310 aligns the root, rebases its offsets, and reads the
    // serialized span at +0x60 from the cursor immediately after the tag.
    const auto start = reader.offset();
    align(reader, 64);
    const auto padding = reader.offset() - start;
    const auto* image = take(reader.bytes(0x70));
    const ByteReader header(image, 0x70);
    const auto span = take(header.u32_at(0x60));
    require(span >= padding + 0x70);
    const auto size = span - padding;
    const auto end = take(header.u32_at(0x5c));
    require(end >= 0x70 && end <= size);
    take(reader.bytes(size - 0x70));
    ByteReader nodes(image, end);
    nodes.seek(0x70);
    // PC 0x512980 and 0x512880 convert half lengths and signed axes.
    constexpr float extent_scale = 0.0010681315f;
    constexpr std::size_t widths[]{0x1c, 0x24, 0x30, 0x48, 0x48};
    while (!nodes.at_end()) {
        const auto kind = take(nodes.u32_at(nodes.offset())) & 0x7fu;
        require(kind >= 4 && kind <= 8);
        const auto width = widths[kind - 4];
        ByteReader node(take(nodes.bytes(width)), width);
        PcTerrainBox box;
        const auto head = take(node.u32_at(0));
        for (std::size_t face = 0; face < box.terrain.size(); ++face)
            box.terrain[face] = static_cast<std::uint8_t>(head >> (8 + (face / 2) * 8 + (face % 2 ? 0 : 4)) & 0xfu);
        node.seek(4);
        for (auto& component : box.center) component = read_float(node);
        node.seek(0x14);
        box.flags = take(node.u16());
        if (kind == 4) {
            for (std::size_t axis = 0; axis < 3; ++axis)
                box.half_axes[axis][axis] = take(node.u16()) * extent_scale;
        } else if (kind == 5) {
            node.seek(0x18);
            for (std::size_t axis = 0; axis < 3; ++axis)
                box.half_axes[axis][axis] = read_float(node);
        } else if (kind == 6) {
            for (auto& axis : box.half_axes) {
                for (auto& component : axis) {
                    const int word = take(node.u16());
                    component = static_cast<float>(word < 32768 ? word : word - 65536) / 32768.0f;
                }
            }
            for (auto& axis : box.half_axes) {
                const auto extent = take(node.u16()) * extent_scale;
                for (auto& component : axis) component *= extent;
            }
        } else {
            node.seek(0x18);
            for (auto& axis : box.half_axes)
                for (auto& component : axis) component = read_float(node);
            for (auto& axis : box.half_axes) {
                const auto extent = read_float(node);
                for (auto& component : axis) component *= extent;
            }
        }
        boxes.push_back(box);
    }
}

void read_scene_props(ByteReader& reader, PcSceneTerrain& result) {
    // PC 0x54E5A0 resolves the 0x18-byte root, hash tables and 0x20-byte rows.
    align(reader, 8);
    const auto* data = take(reader.bytes(0x18));
    ByteReader header(data, 0x18);
    header.seek(0x10);
    const auto meshes = take(header.u16());
    const auto materials = take(header.u16());
    const auto instances = take(header.u16());
    const auto size = take(header.u16());
    require(size >= 0x18);
    take(reader.bytes(size - 0x18));
    ByteReader rows(data, size);
    rows.seek(0x18);
    skip_records(rows, static_cast<std::size_t>(meshes) + materials, 4);
    require(instances <= rows.remaining()/0x20, Error::TruncatedInput);
    const auto material_table = 0x18u + meshes*4u;
    const auto material_hash = [&](std::uint8_t index) {
        require(index < materials, Error::OffsetOutOfRange);
        return take(rows.u32_at(material_table + index*4u));
    };
    for (std::uint32_t i = 0; i < instances; ++i) {
        ByteReader row(take(rows.bytes(0x20)), 0x20);
        row.seek(0x10);
        if (take(row.u8()) & 0x10) {
            // PC 0x534240 selects 0x4D31D0. Its draw callback 0x408A70
            // reads nine material indices, including index zero, and three
            // dimension bytes instead of the ordinary mesh/material fields.
            PcSceneSpecialProp prop;
            row.seek(2);
            prop.yaw_degrees = take(row.u16());
            require(prop.yaw_degrees <= 360);
            for (auto& component : prop.position) component = read_float(row);
            row.seek(0x10);
            prop.reach = take(row.u8()) & 0xfu;
            prop.cluster = take(row.u8());
            row.seek(0x13);
            prop.render_flags = take(row.u8());
            for (auto& hash : prop.material_hashes) hash = material_hash(take(row.u8()));
            for (auto& dimension : prop.packed_dimensions) dimension = take(row.u8());
            result.special_props.push_back(prop);
            continue;
        }
        row.seek(0x18);
        const auto mesh = take(row.u16());
        require(mesh < meshes, Error::OffsetOutOfRange);
        PcSceneProp prop;
        prop.mesh_hash = take(rows.u32_at(0x18u + mesh*4u));
        row.seek(0x10);
        prop.reach = take(row.u8()) & 0xfu;
        prop.cluster = take(row.u8());
        // PC 0x4D7190 forwards the four indices and the district's
        // material table to the section material selector.
        row.seek(0x1c);
        for (auto& hash : prop.material_hashes) {
            const auto index = take(row.u8());
            if (!index) continue;
            hash = material_hash(index);
        }
        row.seek(2);
        prop.yaw_degrees = take(row.u16());
        require(prop.yaw_degrees <= 360);
        // PC 0x4C2C50 builds the yaw matrix and copies the translation.
        for (auto& component : prop.position) component = read_float(row);
        result.props.push_back(prop);
    }
}

}  // namespace

Result<std::optional<PcSceneLight>> parse_pc_sky_light(
    const std::uint8_t* data, std::size_t size) noexcept {
    try {
        const auto header = take(mash::parse_generic_mash_header(data,size,0));
        require(header.is_flagged(mash::kFlagClassed));
        if (header.class_id == 3) return std::optional<PcSceneLight>{};
        require(header.class_id == 5 && header.field_E == 0);
        const auto shared_offset = static_cast<std::size_t>(header.field_8);
        require(shared_offset >= 0x140 && shared_offset < size);
        ByteReader main(data,shared_offset);
        // PC 0x4FC830: members +0xc0, absolute poses +0xd0, relative
        // poses +0xd8. The two city sky conglomerates have this shape.
        require(take(main.u32_at(0xd4)) == 0x01000002 &&
                take(main.u32_at(0xe4)) == 0x01000002 &&
                take(main.u32_at(0xec)) == 0x01000003 &&
                take(main.u32_at(0xf4)) == 0x01000000);
        main.seek(0x140);
        skip_records(main,2,0x40);
        std::array<std::array<float,16>,3> poses{};
        for (auto& pose : poses) pose = read_pose(main);
        skip_records(main,2,4);
        align(main,16);

        // 0x4FCB20 reads the member class from the shared cursor, aligns
        // to four and reads the class again at +0x0c of the member header.
        // Confirm the sole class-14 member independently of the main cursor.
        std::size_t classes = 0;
        for (std::size_t i = shared_offset; i+20 <= size; i += 4)
            if ((ByteReader(data+i,2).u16().value_or(0)) == 14 &&
                ByteReader(data+i+16,2).u16().value_or(0) == 14) ++classes;
        require(classes == 1);
        std::optional<PcSceneLight> result;
        // The unrelated actor member varies in serialized span. Match the
        // light's aligned entity, root-parent sentinel and directional type.
        for (auto i = main.offset(); i+0x6c+0x68 <= shared_offset; i += 16) {
            if (take(main.u32_at(i)) != 0x7ace5badu || data[i+0x40] != 0xff ||
                data[i+0x42] >= poses.size() || take(main.u32_at(i+0x6c)) != 2) continue;
            require(!result);
            main.seek(i+0x6c);
            result = read_light(main,take(main.u32_at(i+0x10)),poses[data[i+0x42]]);
        }
        require(result.has_value());
        return result;
    } catch (Error error) {
        return error;
    }
}

float PcSceneLight::influence(const PcWorldPoint& point) const noexcept {
    const PcWorldPoint delta{point[0]-position[0],point[1]-position[1],point[2]-position[2]};
    const auto projection = dot(delta,axis);
    const auto distance = type == PcLightType::Directional ? -projection : std::sqrt(dot(delta,delta));
    float hot = type == PcLightType::Spot ? projection : -1000.0f;
    if (type == PcLightType::Directional) {
        const PcWorldPoint lateral{delta[1]*axis[2]-delta[2]*axis[1],
            delta[2]*axis[0]-delta[0]*axis[2],delta[0]*axis[1]-delta[1]*axis[0]};
        hot = std::sqrt(dot(lateral,lateral));
    }
    // PC 0x524960 uses the serialized reciprocal slopes.
    if (distance <= near_range && hot <= near_hot) return 1;
    if (distance < 0 || distance >= cutoff_range || hot >= cutoff_hot) return 0;
    return (1-range_scale*std::max(0.0f,distance-near_range))*
           (1-hot_scale*std::max(0.0f,hot-near_hot));
}

PcWorldPoint PcSceneLight::direction_to_light(const PcWorldPoint& point) const noexcept {
    if (type == PcLightType::Directional) return axis;
    PcWorldPoint delta{position[0]-point[0],position[1]-point[1],position[2]-point[2]};
    const auto distance = std::sqrt(dot(delta,delta));
    if (distance > 0) for (auto& value : delta) value /= distance;
    return delta;
}

Result<PcTerrainBox> parse_pc_mission_zone(
    const std::uint8_t* data, std::size_t size, std::uint32_t name_hash) noexcept {
    try {
        // PCPACK_DIRECTORY: S01_FIELD_FIGHT and S01_STREET_FIGHT contain
        // one 7-tagged volume with an identity basis and positive extents.
        require(size == 92,Error::BadSize);
        ByteReader reader(data,size);
        require(take(reader.u32()) == name_hash,Error::BadMagic);
        require(take(reader.u32()) == 0 && take(reader.u32()) == 1);
        reader.seek(0x10);
        require(take(reader.u32()) == 1 && take(reader.u32()) == 7);
        PcTerrainBox box;
        for (auto& component : box.center) component = read_float(reader);
        reader.seek(0x2c);
        for (std::size_t axis = 0; axis < 3; ++axis)
            for (std::size_t component = 0; component < 3; ++component)
                require(read_float(reader) == (axis == component ? 1.0f : 0.0f));
        for (std::size_t axis = 0; axis < 3; ++axis) {
            const auto extent = read_float(reader);
            require(extent > 0);
            box.half_axes[axis][axis] = extent;
        }
        return box;
    } catch (Error error) {
        return error;
    }
}

Result<std::vector<PcSceneCollisionEntity>> parse_pc_scene_collision_entities(
    const std::uint8_t* data, std::size_t size) noexcept {
    try {
        ByteReader reader(data, size);
        std::vector<PcSceneCollisionEntity> result;
        read_scene_prefix(reader, nullptr, nullptr, &result);
        return result;
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

Result<std::vector<PcSceneEntity>> parse_pc_scene_entities(
    const std::uint8_t* data, std::size_t size) noexcept {
    try {
        ByteReader reader(data, size);
        std::vector<PcSceneEntity> result;
        read_scene_prefix(reader, &result);
        return result;
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

Result<PcSceneTerrain> parse_pc_scene_terrain(
    const std::uint8_t* data, std::size_t size) noexcept {
    try {
        ByteReader reader(data, size);
        PcSceneTerrain result;
        read_scene_prefix(reader,nullptr,&result.lights);
        // PC dispatch at 0x55AD80. Other sections are walked to keep the
        // collision block bounded by the real scene rather than a byte scan.
        for (;;) {
            switch (take(reader.u32())) {
            case 3:
                read_terrain_boxes(reader, result.collision);
                break;
            case 6: {
                const auto count = take(reader.u32());
                require(count <= reader.remaining()/kMapTriggerRecord, Error::TruncatedInput);
                result.triggers.resize(count);
                for (auto& trigger : result.triggers)
                    require(read_map_trigger(take(reader.bytes(kMapTriggerRecord)),trigger));
                break;
            }
            case 11:
                read_scene_props(reader, result);
                break;
            case 15: {
                // PC 0x55AF8B / 0x55AF9F: district +0x44 and +0x48.
                const auto count = take(reader.u32());
                require(count <= reader.remaining()/4, Error::TruncatedInput);
                result.clusters.resize(count);
                for (auto& cluster : result.clusters) cluster.limit_squared = read_float(reader);
                if (count) align(reader, 16);
                for (auto& cluster : result.clusters) {
                    for (auto& component : cluster.centre) component = read_float(reader);
                    take(reader.bytes(4));
                }
                break;
            }
            case 16:
            case 17:
                take(reader.bytes(take(reader.u32())));
                align(reader, 4);
                break;
            case 18:
                require(reader.at_end(), Error::BadSize);
                return result;
            default:
                throw Error::ValidationFailed;
            }
        }
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

Result<std::vector<PcQuadPathCell>> parse_pc_quad_paths(
    const std::uint8_t* data, std::size_t size) noexcept {
    try {
        ByteReader reader(data, size);
        const auto tag = take(reader.u32());
        if (tag == 18 && reader.at_end()) return std::vector<PcQuadPathCell>{};
        require(tag == 10, Error::BadMagic);
        const auto* image = take(reader.bytes(0x40));
        require(std::memcmp(image, "RGNPTHS", 8) == 0, Error::BadMagic);
        const ByteReader header(image, 0x40);
        const auto paths = take(header.u32_at(0x14));
        const auto cells = take(header.u32_at(0x30));
        const auto vertices = take(header.u32_at(0x34));
        const auto links = take(header.u32_at(0x38));
        // SOURCE_CODE: ai_region_paths::un_mash and ai_quad_path::un_mash.
        skip_records(reader, paths, 0x34);
        const auto first_cell = reader.offset();
        skip_records(reader, cells, 0x50);
        skip_records(reader, vertices, 12);
        const auto first_link = reader.offset();
        skip_records(reader, links, 4);
        require(reader.at_end(), Error::BadSize);
        std::vector<PcQuadPathCell> result;
        result.reserve(cells);
        for (std::size_t i = 0; i < cells; ++i) {
            ByteReader cell(data+first_cell+i*0x50, 0x50);
            PcQuadPathCell parsed;
            for (auto& corner : parsed.corners)
                for (auto& coordinate : corner) coordinate = read_float(cell);
            cell.seek(0x4D);
            parsed.flags = take(cell.u8());
            cell.seek(0x30);
            // PC 0x452C60 resolves the four offset/count pairs to cell indices.
            for (std::size_t edge = 0; edge < parsed.neighbors.size(); ++edge) {
                const auto offset = take(cell.u32_at(0x30+edge*4));
                cell.seek(0x40+edge);
                const auto count = take(cell.u8());
                if (!count) continue;
                require(offset % 4 == 0 && offset/4 <= links && count <= links-offset/4,
                        Error::OffsetOutOfRange);
                for (std::size_t link = 0; link < count; ++link) {
                    const auto index = take(reader.u32_at(first_link+offset+link*4));
                    require(index < cells, Error::OffsetOutOfRange);
                    parsed.neighbors[edge].push_back(index);
                }
            }
            result.push_back(std::move(parsed));
        }
        return result;
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

Result<PcTrafficGraph> parse_pc_traffic_graph(const std::uint8_t* data, std::size_t size) noexcept {
    try {
        ByteReader reader(data,size);
        require(take(reader.u32()) == 7,Error::BadMagic);
        // PC 0x5C7E20 walks a 0x24-byte graph, the intersection manager,
        // then three sequential lane groups. The city uses the first two.
        // Lane type 0x5C0190 reads flags +0xE: bit 1 = type 0, a one-way car
        // lane; bits 0-1 clear = type 1, a sidewalk walked both ways (0x6B9894
        // starts a type 1 user at either end, 0x6D063C seeds pedestrians on
        // it). The first group is type 0, the second type 1; corpus check: the
        // first runs between two lanes of the second, never the reverse.
        const auto* graph = take(reader.bytes(0x24));
        const ByteReader header(graph,0x24);
        const auto vehicles = take(header.u32_at(4));
        const auto pedestrians = take(header.u32_at(12));
        require(take(header.u32_at(20)) == 0 && take(header.u32_at(24)) == 0);
        const auto* manager = take(reader.bytes(20));
        const auto intersections = take(ByteReader(manager,20).u32_at(4));
        require(intersections <= reader.remaining()/(24+4*32),Error::TruncatedInput);
        require(vehicles <= reader.remaining()/36 && pedestrians <= reader.remaining()/36,Error::TruncatedInput);
        skip_records(reader,intersections,4);
        PcTrafficGraph result;
        result.intersections = intersections;
        result.lanes.resize(vehicles);
        result.junctions.resize(intersections);
        result.walkways.resize(pedestrians);
        for (std::size_t junction = 0; junction < intersections; ++junction) {
            // PC 0x5C7B10 and 0x5C79C0: four road records per junction.
            take(reader.bytes(24));
            struct Road {
                std::vector<std::size_t> entering, leaving, walk_entering, walk_leaving, walkways, unused;
                bool vehicle_first = false;
                std::uint8_t flags = 0;
            };
            std::array<Road,4> roads;
            for (auto& road : roads) {
                const auto* bytes = take(reader.bytes(32));
                const ByteReader record(bytes,32);
                const auto entering = take(record.u32_at(4)), leaving = take(record.u32_at(12));
                road.flags = static_cast<std::uint8_t>(take(record.u32_at(20)) >> 16);
                require(entering <= 63 && leaving <= 63);
                const auto read_refs = [&](std::size_t count, std::vector<std::size_t>& cars, std::vector<std::size_t>& walks) {
                    for (std::size_t i = 0; i < count; ++i) {
                        // Signed one-based references select the lane group.
                        const auto index = take(reader.u32());
                        if (index & 0x80000000u) {
                            require(0u-index <= vehicles,Error::OffsetOutOfRange);
                            cars.push_back(0u-index-1);
                        } else if (index) {
                            require(index <= pedestrians,Error::OffsetOutOfRange);
                            walks.push_back(index-1);
                        } else {
                            require(false,Error::OffsetOutOfRange);
                        }
                    }
                };
                read_refs(entering,road.entering,road.walk_entering);
                read_refs(leaving,road.leaving,road.walk_leaving);
                if (entering+leaving) road.vehicle_first = (take(reader.u32_at(reader.offset())) & 0x80000000u) != 0;
                read_refs(entering+leaving,road.unused,road.walkways);
            }
            for (std::size_t road = 0; road < roads.size(); ++road) {
                result.junctions[junction].entering[road] = roads[road].entering;
                result.junctions[junction].leaving[road] = roads[road].leaving;
                result.junctions[junction].road_flags[road] = roads[road].flags;
                result.junctions[junction].vehicle_first[road] = roads[road].vehicle_first;
                result.junctions[junction].walkways[road] = roads[road].walkways;
                const auto attach = [&](const std::vector<std::size_t>& walks, bool at_end) {
                    for (const auto walk : walks) {
                        auto& link = result.walkways[walk].ends[at_end ? 1 : 0];
                        require(!link || link->junction == junction);
                        link = PcWalkwayEnd{junction,static_cast<std::uint8_t>(road)};
                    }
                };
                attach(roads[road].walk_leaving,false);
                attach(roads[road].walk_entering,true);
            }
            for (const auto& incoming : roads) {
                for (std::size_t slot = 0; slot < incoming.entering.size(); ++slot) {
                    const auto lane = incoming.entering[slot];
                    auto& incoming_lane = result.lanes[lane];
                    require(!incoming_lane.end_intersection || *incoming_lane.end_intersection == junction);
                    incoming_lane.end_intersection = junction;
                    incoming_lane.end_road = static_cast<std::uint8_t>(&incoming-roads.data());
                    incoming_lane.end_slot = static_cast<std::uint8_t>(slot);
                    auto& next = incoming_lane.next;
                    for (const auto& outgoing : roads) {
                        if (&incoming == &outgoing) continue;
                        for (const auto target : outgoing.leaving)
                            if (target != lane && std::find(next.begin(),next.end(),target) == next.end())
                                next.push_back(target);
                    }
                }
            }
        }
        const auto read_lanes = [&](std::size_t count, bool traffic) {
            skip_records(reader,count,4);
            for (std::size_t i = 0; i < count; ++i) {
                take(reader.bytes(12));
                const auto nodes = take(reader.u16()), flags = take(reader.u16());
                take(reader.u32());
                require(nodes > 0 && nodes < 64);
                if (!traffic) {
                    auto& walkway = result.walkways[i];
                    walkway.flags = flags;
                    require((flags & 3u) == 0);
                    walkway.nodes.resize(nodes);
                    for (auto& point : walkway.nodes)
                        for (auto& coordinate : point) coordinate = read_float(reader);
                    continue;
                }
                auto& lane = result.lanes[i];
                lane.flags = flags;
                require((flags & 3u) == 2);
                lane.nodes.resize(nodes);
                for (auto& point : lane.nodes)
                    for (auto& coordinate : point) coordinate = read_float(reader);
            }
        };
        read_lanes(vehicles,true);
        read_lanes(pedestrians,false);
        require(reader.at_end(),Error::BadSize);
        return result;
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

bool PcDistrict::contains(const PcWorldPoint& position) const noexcept {
    const PcWorldPoint relative{position[0]-center[0], position[1]-center[1], position[2]-center[2]};
    for (const auto& axis : half_axes) {
        const float extent = dot(axis, axis);
        if (!(extent > 0) || !(std::abs(dot(relative, axis)) <= extent)) return false;
    }
    return true;
}

Result<std::vector<PcDistrict>> parse_pc_district_graph(
    const std::uint8_t* data, std::size_t size) noexcept {
    try {
        const auto header = take(mash::parse_generic_mash_header(data, size, 0));
        require(static_cast<std::size_t>(header.field_8) == size, Error::BadSize);
        ByteReader root(data, size);
        const auto descriptor = take(root.u32_at(0x14));
        require((descriptor >> 16) == 0x100 && take(root.u32_at(0x1c)) == 0x01000000u);
        const auto count = descriptor & 0xffffu;
        // PC DSG has 0x54-byte region images and a sequential stream
        // of names and adjacency indices after all region images.
        constexpr std::size_t first = 0x24, stride = 0x54;
        root.seek(first);
        skip_records(root, count, stride);
        std::vector<PcDistrict> result;
        result.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            PcDistrict district;
            const auto length = take(root.u32());
            require(length >= 2 && length <= 32);
            const auto* name = take(root.bytes(length));
            require(name[length-1] == 0);
            for (std::size_t j = 0; j + 1 < length; ++j)
                require((name[j] >= 'A' && name[j] <= 'Z') ||
                        (name[j] >= '0' && name[j] <= '9') || name[j] == '_');
            district.name.assign(reinterpret_cast<const char*>(name), length - 1);
            align(root, 4);
            ByteReader image(data + first + i*stride, stride);
            image.seek(0x14);
            for (auto& value : district.center) value = read_float(image);
            for (auto& axis : district.half_axes)
                for (auto& value : axis) value = read_float(image);
            const auto adjacency = take(image.u32_at(0x4c));
            require((adjacency >> 16) == 0x100);
            const auto neighbors = adjacency & 0xffffu;
            require(neighbors <= root.remaining()/4, Error::TruncatedInput);
            district.neighbors.reserve(neighbors);
            for (std::uint32_t j = 0; j < neighbors; ++j) {
                const auto index = take(root.u32());
                require(index < count, Error::OffsetOutOfRange);
                district.neighbors.push_back(index);
            }
            result.push_back(std::move(district));
        }
        require(root.offset() == size, Error::BadSize);
        return result;
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

Result<PcSin> parse_pc_sin(const std::uint8_t* data, std::size_t size) noexcept {
    try {
        const auto header = take(mash::parse_generic_mash_header(data, size, 0));
        require(static_cast<std::size_t>(header.field_8) == size, Error::BadSize);
        ByteReader stream(data, size);
        // SOURCE_CODE: sin_container and the two nested mashable_vectors.
        // PC 0x55BB00 walks 0x10-byte strip and 0x20-byte district images.
        const auto strip_count = mash_vector_count(take(stream.u32_at(0x38)));
        stream.seek(0x40);
        PcSin result;
        result.master_script = read_mash_name(stream, 256);
        result.district_graph = read_mash_name(stream, 256);
        const auto strip_start = stream.offset();
        skip_records(stream, strip_count, 0x10);
        result.strips.reserve(strip_count);
        for (std::size_t i = 0; i < strip_count; ++i) {
            PcSinStrip strip;
            const auto count = mash_vector_count(take(stream.u32_at(strip_start + i*0x10 + 8)));
            strip.name = read_mash_name(stream, 32);
            const auto district_start = stream.offset();
            skip_records(stream, count, 0x20);
            strip.districts.reserve(count);
            for (std::size_t j = 0; j < count; ++j) {
                const auto image = district_start + j*0x20;
                // setup_world copies +4 to region+0xc0 and reads the
                // bitfield at +0x1c before setting region flags.
                strip.districts.push_back({read_mash_name(stream, 32),
                    take(stream.u32_at(image+4)), take(stream.u32_at(image+0x1c))});
            }
            result.strips.push_back(std::move(strip));
        }
        align(stream, 16);
        require(stream.offset() == size, Error::BadSize);
        return result;
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

std::array<float, 16> compose_poses(const std::array<float, 16>& a, const std::array<float, 16>& b) noexcept {
    std::array<float, 16> out{};
    for (std::size_t row = 0; row < 4; ++row)
        for (std::size_t column = 0; column < 4; ++column)
            for (std::size_t k = 0; k < 4; ++k) out[row * 4 + column] += a[row * 4 + k] * b[k * 4 + column];
    return out;
}

std::vector<PcSceneEntity::Part> parse_entity_parts(const std::uint8_t* data, std::size_t size) noexcept {
    try {
        const auto header = mash::parse_generic_mash_header(data, size, 0);
        if (!header || size < 0x110) return {};
        const auto meshes = named_meshes(data + 0x10, size - 0x10);
        if (header->class_id == 5)
            return composite_parts(data + 0x10, size - 0x10,
                                   composite_shape(data + 0x10, size - 0x10, static_cast<std::size_t>(header->field_8)));
        std::array<float, 16> still{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        if (header->class_id == 3 && !meshes.empty()) return {{meshes.front(), still}};
    } catch (...) {
    }
    return {};
}

}  // namespace openusm::format
