#include "format/scene_stream.h"

#include <algorithm>
#include <cstring>

#include "format/pcanim.h"

namespace openusm::format {
namespace {

// Reader caps (not format facts): the corpus maximum is far below them.
constexpr std::size_t kMaxRigs = 1024, kMaxPackets = 4096, kMaxClips = 4096;

std::uint32_t word(const std::uint8_t* data, std::size_t size, std::size_t at) noexcept {
    std::uint32_t value = 0;
    if (at <= size && size-at >= sizeof(value)) std::memcpy(&value,data+at,sizeof(value));
    return value;
}

}  // namespace

std::uint32_t ScenePacket::character_frames() const noexcept {
    std::uint32_t frames = 0;
    for (const auto& clip : clips) frames = std::max(frames,clip.frames);
    return frames;
}

Result<SceneStream> parse_scene_stream(const std::uint8_t* data, std::size_t size) noexcept {
    if (!data || size < 0x50) return Error::TruncatedInput;
    const auto read = [&](std::size_t at) { return word(data,size,at); };
    if (read(0) != kPcanimMagic) return Error::BadMagic;
    const std::size_t rigs = read(12), count = read(0x30);
    std::size_t packet = read(0x34);
    if (!rigs || rigs > kMaxRigs || read(8) != rigs*32 || packet != 0x50+rigs*32 || !count || count > kMaxPackets)
        return Error::ValidationFailed;
    if (0x50+rigs*32 > size) return Error::TruncatedInput;
    SceneStream stream;
    stream.rigs.reserve(rigs);
    for (std::size_t i = 0; i < rigs; ++i) stream.rigs.push_back(read(0x50+i*32));
    for (std::size_t i = 0; i < count; ++i) {
        if (packet > size || size-packet < 16) return Error::TruncatedInput;
        const std::size_t link = read(packet), clips = read(packet+4), first = read(packet+8);
        // Every link but the last must leave room for a packet header.
        if ((i+1 < count && link < 16) || link > size-packet) return Error::ValidationFailed;
        if ((first != 12 && first != 16) || !clips || clips > kMaxClips) return Error::ValidationFailed;
        const auto end = link ? packet+link : size;
        ScenePacket result;
        result.offset = packet;
        auto offset = packet+first;
        for (std::size_t j = 0; j < clips; ++j) {
            if (offset > end || end-offset < 0x40) return Error::TruncatedInput;
            const std::size_t stride = read(offset+4), rig = read(offset+0x28);
            if (rig >= rigs || stride > end-offset || (stride && (stride < 0x40 || stride%4)) || (j+1 < clips && !stride))
                return Error::ValidationFailed;
            SceneClip clip;
            clip.offset = offset;
            clip.size = stride ? stride : end-offset;
            clip.instance = read(offset+8);
            clip.rig_index = rig;
            clip.rig = stream.rigs[rig];
            clip.kind = read(offset+0x2c);
            if (clip.kind == kSceneClipCharacter) {
                if (clip.size < 0x54) return Error::TruncatedInput;
                clip.frames = read(offset+0x50);
            }
            result.clips.push_back(clip);
            offset += stride;
        }
        stream.packets.push_back(std::move(result));
        packet = end;
    }
    return stream;
}

}  // namespace openusm::format
