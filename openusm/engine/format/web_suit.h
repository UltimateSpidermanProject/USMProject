#pragma once
// The web suit of a tied character. The entity of every actor that can be tied
// carries a web interface (actor+0x88; script native create_web_ifc(str,num,num)
// 0x66F1F0, class update 0x4F2AC0) whose entries (0x20 bytes, constructor
// 0x4BF680) name a second skinned entity, fx_websuit in every gang pack:
//   +0x04 seconds shown so far, +0x08 fade length, +0x0C fade delay,
//   +0x10 share of the fade, +0x18 name hash of the entity.
// The suit has no animation of its own: 0x4ED710 gives each of its bones the
// matrix of the wearer's bone of the same name. VERIFIED.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "format/pcanim_preview.h"

namespace openusm::format {

// One bone of a skinned ENTITY image: records of 0x50 bytes (0x7ACE5BAD mark,
// +0x10 name hash, +0x3C 0xFFFF, +0x40 u16 the slot of its matrix = its PCMESH
// bone). VERIFIED PCPACK (gang_ftb_base: 23 named bones, fx_websuit: 12).
struct EntityBone {
    std::uint32_t name = 0;
    std::uint16_t slot = 0;
};
[[nodiscard]] std::vector<EntityBone> entity_bones(const std::uint8_t* data, std::size_t size);

// The web interface entry of an actor's ENTITY that names `suit`.
struct WebSuitEntry {
    float fade = 0;   // +0x08
    float delay = 0;  // +0x0C
};
[[nodiscard]] std::optional<WebSuitEntry> find_web_suit_entry(const std::uint8_t* data, std::size_t size,
                                                             std::uint32_t suit) noexcept;

struct WebSuit {
    struct Vertex {
        std::array<float, 3> position{};
        std::array<float, 2> uv{};
        std::array<std::uint16_t, 4> bones{};  // the suit's own slots
        std::array<float, 4> weights{};
    };
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;  // triangle list
    std::vector<std::array<float, 16>> bind;
    std::vector<EntityBone> bones;
};
// Mesh 0 of the suit's PCMESH and the bones of its ENTITY.
[[nodiscard]] std::optional<WebSuit> read_web_suit(PcmeshBytes mesh, PcmeshBytes entity);

// Where each bone of the suit hangs on a wearer.
struct WebSuitFit {
    struct Bone {
        std::size_t slot = 0;             // of the wearer's kept skin
        std::array<float, 16> to_wearer{};  // inverse(suit bind) * wearer bind
        bool found = false;
    };
    std::vector<Bone> bones;
    [[nodiscard]] bool complete() const noexcept;
};
// `order` is PcanimPreview::skin_order of the wearer's clips (empty: the
// slots of the kept skin are the mesh's bones).
[[nodiscard]] WebSuitFit fit_web_suit(const WebSuit& suit, const std::vector<std::array<float, 16>>& wearer_bind,
                                      const std::vector<EntityBone>& wearer_bones,
                                      const std::vector<std::size_t>& order);

// The suit's vertices at a cursor of a wearer's clip built with keep_skin.
// Empty when the clip keeps no skin that fits.
[[nodiscard]] std::vector<std::array<float, 3>> pose_web_suit(const WebSuit& suit, const WebSuitFit& fit,
                                                              const PcanimPreview& clip, float cursor);

// 0x4F29B0 / 0x4ED8C0 / 0x4F2A10: shown from the moment the reaction starts
// with subdual left, faded in over the entry's length, gone when the reaction
// ends. The clock is not reset between two ties.
struct WebSuitState {
    bool shown = false;
    float seconds = 0;
    void step(bool wanted, float dt) noexcept;
    [[nodiscard]] float alpha(const WebSuitEntry& entry) const noexcept;
};

}  // namespace openusm::format
