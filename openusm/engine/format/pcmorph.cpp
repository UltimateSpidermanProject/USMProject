#include "format/pcmorph.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>

#include "core/retail_string_hash.h"

namespace openusm::format {
namespace {

// Reader caps (not format facts): the corpus maximum is far below them.
constexpr std::size_t kMaxSets = 256, kMaxFrames = 1024, kMaxSections = 256, kMaxVertices = 1u << 20;
constexpr std::size_t kSectionRecord = 136;  // morph section record stride

struct Bytes {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;
    [[nodiscard]] std::uint32_t u32(std::size_t at) const {
        if (at > size || size-at < 4) throw Error::TruncatedInput;
        std::uint32_t value = 0;
        std::memcpy(&value,data+at,sizeof(value));
        return value;
    }
    [[nodiscard]] float f32(std::size_t at) const {
        const auto raw = u32(at);
        float value = 0;
        std::memcpy(&value,&raw,sizeof(value));
        if (!std::isfinite(value)) throw Error::ValidationFailed;
        return value;
    }
    [[nodiscard]] std::array<float, 3> vec3(std::size_t at) const { return {f32(at), f32(at+4), f32(at+8)}; }
};

void require(bool condition, Error error = Error::ValidationFailed) {
    if (!condition) throw error;
}

PcmorphSection read_section(const Bytes& bytes, std::size_t at, std::uint32_t kind) {
    PcmorphSection section;
    section.vertex_count = bytes.u32(at);
    section.mask = bytes.u32(at+4);
    const std::size_t data = bytes.u32(at+8);
    require(section.vertex_count <= kMaxVertices);
    // CORPUS: 318 sets, masks are only 0 and 1.
    require((section.mask & ~1u) == 0, Error::UnknownClassId);
    if (!(section.mask & 1u)) return section;
    require(data != 0 && data < bytes.size, Error::OffsetOutOfRange);
    if (kind == 2) {
        const std::size_t count = bytes.u32(data);
        require(count == section.vertex_count && count <= (bytes.size-data-4)/12, Error::TruncatedInput);
        section.absolute.reserve(count);
        for (std::size_t i = 0; i < count; ++i) section.absolute.push_back(bytes.vec3(data+4+i*12));
        return section;
    }
    // 0x412DD0: a u32 run header (low 16 bits: vertices to apply, high 16
    // bits: vertices to skip after them), then a float3 per applied vertex.
    // The section ends at the first run whose skip is zero.
    std::size_t cursor = data, vertex = 0;
    for (;;) {
        const auto header = bytes.u32(cursor);
        cursor += 4;
        const std::size_t apply = header & 0xffffu, skip = header >> 16;
        require(apply <= section.vertex_count-vertex, Error::OffsetOutOfRange);
        for (std::size_t k = 0; k < apply; ++k, cursor += 12)
            section.deltas.emplace_back(static_cast<std::uint32_t>(vertex++),bytes.vec3(cursor));
        if (!skip) break;
        require(skip <= section.vertex_count-vertex, Error::OffsetOutOfRange);
        vertex += skip;
    }
    return section;
}

}  // namespace

Result<Pcmorph> parse_pcmorph(const std::uint8_t* data, std::size_t size) noexcept {
    try {
        require(data != nullptr && size >= 16, Error::TruncatedInput);
        const Bytes bytes{data,size};
        if (bytes.u32(0) != kPcmorphMagic) return Error::BadMagic;
        if (bytes.u32(4) != kPcmorphVersion) return Error::BadVersion;
        const std::size_t count = bytes.u32(8), directory = bytes.u32(12);
        require(count <= kMaxSets && directory <= size && count <= (size-directory)/12, Error::TruncatedInput);
        Pcmorph morph;
        for (std::size_t i = 0; i < count; ++i) {
            const auto entry = directory+12*i;
            if (bytes.u32(entry) >> 24 != 3) continue;
            const std::size_t record = bytes.u32(entry+4), name = bytes.u32(entry+8);
            PcmorphSet set;
            set.name_hash = bytes.u32(name);
            for (std::size_t at = name+4;; ++at) {
                require(at < size, Error::TruncatedInput);
                if (!data[at]) break;
                set.name.push_back(static_cast<char>(data[at]));
                require(set.name.size() <= 64);
            }
            const std::size_t frames = bytes.u32(record+4), table = bytes.u32(record+8);
            require(frames > 0 && frames <= kMaxFrames && table <= size && frames <= (size-table)/12,
                    Error::TruncatedInput);
            for (std::size_t f = 0; f < frames; ++f) {
                const auto row = table+12*f;
                PcmorphFrame frame;
                frame.kind = bytes.u32(row);
                const std::size_t sections = bytes.u32(row+4), first = bytes.u32(row+8);
                require(frame.kind == 1 || frame.kind == 2, Error::UnknownClassId);
                require(sections <= kMaxSections && first <= size && sections <= (size-first)/kSectionRecord,
                        Error::TruncatedInput);
                for (std::size_t s = 0; s < sections; ++s)
                    frame.sections.push_back(read_section(bytes,first+s*kSectionRecord,frame.kind));
                set.frames.push_back(std::move(frame));
            }
            morph.sets.push_back(std::move(set));
        }
        return morph;
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

const PcmorphSet* find_pcmorph_set(const Pcmorph& morph, std::uint32_t name_hash) noexcept {
    for (const auto& set : morph.sets)
        if (set.name_hash == name_hash) return &set;
    return nullptr;
}

Result<PcmorphBinding> bind_pcmorph(const PcmorphSet& set, const DecodedPcMesh& mesh) noexcept {
    try {
        PcmorphBinding binding;
        binding.vertex_count = mesh.vertices.size();
        std::vector<const DecodedPcMeshSection*> by_source;
        for (const auto& section : mesh.sections) {
            if (section.source_section_index >= by_source.size()) by_source.resize(section.source_section_index+1);
            by_source[section.source_section_index] = &section;
        }
        std::vector<bool> moved(mesh.vertices.size());
        for (const auto& frame : set.frames) {
            if (binding.first_vertex.empty()) binding.first_vertex.assign(frame.sections.size(),0);
            require(frame.sections.size() == binding.first_vertex.size() && frame.sections.size() <= by_source.size());
            for (std::size_t s = 0; s < frame.sections.size(); ++s) {
                const auto& section = frame.sections[s];
                if (!(section.mask & 1u)) continue;
                const auto* target = by_source[s];
                require(target && target->vertex_count == section.vertex_count &&
                        target->first_vertex <= mesh.vertices.size() &&
                        target->vertex_count <= mesh.vertices.size()-target->first_vertex);
                binding.first_vertex[s] = target->first_vertex;
                for (std::size_t i = 0; i < section.absolute.size(); ++i)
                    require(section.absolute[i] == mesh.vertices[target->first_vertex+i].position);
                for (const auto& [vertex, delta] : section.deltas) {
                    require(vertex < section.vertex_count);
                    if (delta != std::array<float, 3>{}) moved[target->first_vertex+vertex] = true;
                }
            }
        }
        binding.morphed_vertices = static_cast<std::size_t>(std::count(moved.begin(),moved.end(),true));
        return binding;
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

void blend_pcmorph(const PcmorphSet& set, const PcmorphBinding& binding, const std::vector<MorphWeight>& weights,
                   std::vector<std::array<float, 3>>& offsets) noexcept {
    if (offsets.size() != binding.vertex_count) return;
    for (const auto& entry : weights) {
        if (entry.frame >= set.frames.size() || entry.weight == 0) continue;
        const auto& frame = set.frames[entry.frame];
        if (frame.kind != 1) continue;
        for (std::size_t s = 0; s < frame.sections.size() && s < binding.first_vertex.size(); ++s) {
            const auto& section = frame.sections[s];
            if (!(section.mask & 1u)) continue;
            for (const auto& [vertex, delta] : section.deltas) {
                const auto index = binding.first_vertex[s]+vertex;
                if (index >= offsets.size()) continue;
                for (std::size_t axis = 0; axis < 3; ++axis) offsets[index][axis] += entry.weight*delta[axis];
            }
        }
    }
}

Result<std::vector<MorphSliderPose>> decode_morph_slider(const std::uint8_t* clip, std::size_t size,
                                                         std::size_t tracks) noexcept {
    try {
        require(clip != nullptr && size >= 0x84 && tracks > 0 && tracks <= 32, Error::TruncatedInput);
        const Bytes bytes{clip,size};
        const std::size_t frames = bytes.u32(0x44), blocks = bytes.u32(0x64), block_frames = bytes.u32(0x68);
        require(frames > 0 && frames <= 65536 && block_frames > 0 && block_frames <= 4096 &&
                blocks == (frames-1)/block_frames+1, Error::BadSize);
        const std::size_t alignment = bytes.u32(0x58);
        require(alignment && alignment <= 16 && !(alignment & (alignment-1)));
        // Same walk as the generic pose clips (0x7939C0): mask, aligned
        // constants, a 4-aligned block offset table, then block data.
        const std::size_t mask = 0x80, mask_size = ((tracks+31)/32)*4;
        require((bytes.u32(mask) & 1u) != 0, Error::UnknownClassId);  // the pose track is animated
        std::size_t cursor = mask+mask_size;
        cursor += (alignment-cursor%alignment)%alignment;
        const std::size_t constants = bytes.u32(0x54);
        require(cursor <= size && constants <= size-cursor, Error::TruncatedInput);
        cursor = (cursor+constants+3) & ~std::size_t{3};
        require(cursor <= size && blocks <= (size-cursor)/4, Error::TruncatedInput);
        const std::size_t table = cursor, block_data = table+blocks*4;
        std::vector<MorphSliderPose> poses;
        poses.reserve(frames);
        for (std::size_t b = 0; b < blocks; ++b) {
            const std::size_t begin = bytes.u32(table+b*4);
            const std::size_t end = b+1 == blocks ? size-block_data : bytes.u32(table+(b+1)*4);
            const std::size_t count = std::min(block_frames,frames-b*block_frames);
            require(begin <= end && end <= size-block_data && end-begin >= count*12, Error::TruncatedInput);
            if (b+1 < blocks) require(end-begin == count*12, Error::BadSize);
            for (std::size_t f = 0; f < count; ++f) {
                MorphSliderPose pose{};
                std::memcpy(pose.data(),clip+block_data+begin+f*12,pose.size());
                poses.push_back(pose);
            }
        }
        return poses;
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

bool morph_slider_targets(std::uint32_t slider_instance, std::uint32_t entity_instance) noexcept {
    const auto prefix = retail_hash("slider");
    std::uint32_t scale = 1;
    for (int length = 1; length <= 64; ++length) {
        scale *= 33u;
        if (prefix*scale+entity_instance == slider_instance) return true;
    }
    return false;
}

std::vector<MorphWeight> morph_slider_weights(const MorphSliderPose& pose, std::size_t set_frames) {
    std::vector<MorphWeight> weights;
    for (std::size_t i = 0; i < 6; ++i) {
        if (pose[i] == 0xff) break;
        if (pose[i] >= set_frames) return {};
        weights.push_back({pose[i], static_cast<float>(pose[6+i])*(1.0f/255.0f)});
    }
    return weights;
}

Result<Viseme> parse_viseme(const std::uint8_t* data, std::size_t size) noexcept {
    try {
        require(data != nullptr && size >= 24, Error::TruncatedInput);
        const Bytes bytes{data,size};
        Viseme viseme;
        viseme.count = bytes.u32(0);
        viseme.word1 = bytes.u32(4);
        viseme.frames = bytes.u32(8);
        viseme.fps = bytes.u32(12);
        viseme.threshold = bytes.f32(16);
        // +0x14 is a pointer slot the loader overwrites (0x6C0A60 sets it to
        // the payload +0x18); the shipped bytes are stale.
        require(viseme.count > 0 && viseme.count <= 64 && viseme.fps > 0 && viseme.fps <= 240);
        require(viseme.frames <= (size-24)/4/viseme.count && size == 24+std::size_t{viseme.frames}*viseme.count*4,
                Error::BadSize);
        viseme.weights.reserve(std::size_t{viseme.frames}*viseme.count);
        for (std::size_t i = 0; i < std::size_t{viseme.frames}*viseme.count; ++i)
            viseme.weights.push_back(bytes.f32(24+i*4));
        return viseme;
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

std::vector<MorphWeight> viseme_weights(const Viseme& viseme, float seconds, bool* done) {
    if (done) *done = false;
    if (!(seconds >= 0)) return {};
    // ftol truncates toward zero.
    const auto frame = static_cast<std::size_t>(static_cast<double>(viseme.fps)*static_cast<double>(seconds));
    if (frame >= viseme.frames) {
        if (done) *done = true;
        return {};
    }
    std::vector<MorphWeight> weights;
    const auto* row = viseme.weights.data()+frame*viseme.count;
    for (std::uint32_t i = 0; i < viseme.count; ++i)
        if (row[i] != 0) weights.push_back({i+1, row[i]});
    return weights;
}

}  // namespace openusm::format
