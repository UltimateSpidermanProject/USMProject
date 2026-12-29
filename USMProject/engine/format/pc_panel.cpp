#include "format/pc_panel.h"

#include "core/byte_reader.h"

#include <cmath>
#include <cstring>
#include <new>

namespace openusm::format {

Result<PcPanel> parse_pc_panel(PcmeshBytes data, bool read_text, bool read_animations) noexcept {
    try {
        const auto word = [&](std::size_t offset) {
            const auto value = ByteReader(data.data,data.size).u32_at(offset);
            if (!value) throw value.error();
            return *value;
        };
        const auto number = [&](std::size_t offset) {
            const auto bits = word(offset);
            float value;
            std::memcpy(&value,&bits,sizeof(value));
            if (!std::isfinite(value)) throw Error::ValidationFailed;
            return value;
        };
        const auto advanced = [&](std::size_t offset, std::size_t count) {
            if (offset > data.size || count > data.size-offset) throw Error::TruncatedInput;
            return offset+count;
        };
        const auto aligned = [&](std::size_t offset, std::size_t alignment) {
            return advanced(offset,(alignment-offset%alignment)%alignment);
        };
        const auto string = [&](std::size_t& offset, std::size_t length) -> std::string {
            if (!length) return {};
            if (offset >= data.size || length >= data.size-offset) throw Error::TruncatedInput;
            const auto* bytes = reinterpret_cast<const char*>(data.data+offset);
            if (bytes[length] != 0 || std::memchr(bytes,0,length)) throw Error::ValidationFailed;
            offset = aligned(offset+length+1,4);
            return {bytes,length};
        };
        const std::size_t count = word(4);
        if (count > 1024) return Error::BadSize;
        // PanelFile::unmash consumes the pointer array, then each PanelQuad.
        std::size_t offset = aligned(0x3c+count*4,4);
        PcPanel result;
        result.quads.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            const auto after_quad = advanced(offset,0x4c);
            PcPanelQuad quad{};
            quad.center = {number(offset+0x14),number(offset+0x18)};
            {
                // Not validated like the geometry: a non-finite depth reads 0.
                const auto bits = word(offset+0x08);
                float depth;
                std::memcpy(&depth,&bits,sizeof(depth));
                quad.depth = std::isfinite(depth) ? depth : 0.0f;
            }
            const std::size_t sections = word(offset+0x20);
            const bool has_mesh = word(offset+0x30) != 0;
            const std::size_t name_length = word(offset+0x40);
            // The pause options include a quad with 170 sections. Each
            // section needs a pointer and a fixed-size record before strings.
            if (sections > (data.size-after_quad)/(4+0x8c) || !name_length ||
                (has_mesh && sections != 0)) return Error::BadSize;
            offset = aligned(advanced(after_quad,sections*4),4);
            quad.sections.reserve(sections);
            for (std::size_t j = 0; j < sections; ++j) {
                const auto after_section = advanced(offset,0x8c);
                PcPanelSection section{};
                for (std::size_t k = 0; k < 4; ++k) {
                    const auto v = offset+0x14+k*20;
                    section.vertices[k] = {number(v),number(v+4),number(v+8),number(v+12),word(v+16)};
                    const auto corner = [&](std::size_t at) {
                        const auto pair = word(at & ~std::size_t{3});
                        return static_cast<float>(static_cast<std::int16_t>((at & 2) ? pair >> 16 : pair & 0xffffu));
                    };
                    section.local[k] = {corner(offset+k*2),corner(offset+8+k*2)};
                }
                const std::size_t length = word(offset+0x80);
                offset = aligned(after_section,4);
                section.texture = string(offset,length);
                quad.sections.push_back(std::move(section));
            }
            quad.name = string(offset,name_length);
            if (has_mesh) {
                offset = aligned(offset,16);
                const auto after_mesh = advanced(offset,0x50);
                auto& transform = quad.mesh_transform.emplace();
                for (std::size_t j = 0; j < transform.size(); ++j) transform[j] = number(offset+j*4);
                offset = aligned(after_mesh,4);
            }
            result.quads.push_back(std::move(quad));
        }
        if (read_text || read_animations) {
            const std::size_t texts = word(0x18);
            if (texts > 1024) return Error::BadSize;
            offset = aligned(advanced(offset,texts*4),4);
            result.texts.reserve(texts);
            for (std::size_t i = 0; i < texts; ++i) {
                const auto type = word(offset) & 0xffffu;
                if (type != 0x21f && type != 0x220) return Error::UnknownClassId;
                const bool multiline = type == 0x21f;
                const auto after_text = advanced(offset,multiline ? 0xa0 : 0x68);
                PcPanelText entry{};
                entry.font = word(offset+0x18);
                entry.x = number(offset+0x34);
                entry.y = number(offset+0x38);
                entry.scale_x = number(offset+0x3c);
                entry.scale_y = number(offset+0x40);
                entry.color = word(offset+0x4c);
                entry.flags = word(offset+0x64) & 255u;
                entry.anim_offset_x = number(offset+0x2c);
                entry.anim_offset_y = number(offset+0x30);
                if (multiline) {
                    entry.button_scale = number(offset+0x6c);
                    entry.line_height = number(offset+0x74);
                    entry.button_offset = number(offset+0x78);
                    entry.max_width = word(offset+0x7c);
                    entry.max_lines = word(offset+0x84);
                    entry.scroll_height = word(offset+0x8c);
                    entry.scroll_lines = word(offset+0x94);
                    entry.scroll = (word(offset+0x9c) & 0xffu) != 0;
                }
                const std::size_t text_length = word(offset+0x20);
                const std::size_t name_length = word(offset+0x54);
                offset = aligned(after_text,4);
                string(offset,text_length);
                entry.name = string(offset,name_length);
                result.texts.push_back(std::move(entry));
            }
        }
        if (read_animations) {
            // PanelFile::unmash reads the PanelAnimFile vector after quads and
            // text. Each group and track has its own in-place pointer vector.
            const std::size_t groups = word(0x2c);
            const auto pointers = [&](std::size_t entries, std::size_t size) {
                if (entries > (data.size-offset)/(4+size)) throw Error::BadSize;
                offset = advanced(offset,entries*4);
            };
            pointers(groups,0x30);
            for (std::size_t i = 0; i < groups; ++i) {
                const std::size_t tracks = word(offset+4);
                PcPanelAnimation group{number(offset+0x14),{}};
                if (group.duration < 0) return Error::ValidationFailed;
                offset = advanced(offset,0x30);
                pointers(tracks,0x1c);
                for (std::size_t j = 0; j < tracks; ++j) {
                    const std::size_t keys = word(offset+4);
                    const std::size_t target = word(offset+0x14);
                    const auto kind = word(offset+0x18)&0xffu;
                    if (kind > 1 || target >= (kind ? result.quads.size() : result.texts.size()))
                        return Error::OffsetOutOfRange;
                    PcPanelTrack track{target,kind == 1,{}};
                    offset = advanced(offset,0x1c);
                    pointers(keys,0x1c);
                    for (std::size_t k = 0; k < keys; ++k) {
                        PcPanelKeyframe key{number(offset),number(offset+4),number(offset+8),number(offset+12),
                                            number(offset+16),number(offset+20),number(offset+24)};
                        if (key.seconds < 0 || (!track.keys.empty() && key.seconds < track.keys.back().seconds))
                            return Error::ValidationFailed;
                        track.keys.push_back(key);
                        offset = advanced(offset,0x1c);
                    }
                    group.tracks.push_back(std::move(track));
                }
                result.animations.push_back(std::move(group));
            }
        }
        return result;
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

} // namespace openusm::format
