// ---------------------------------------------------------------------------
// openusm - which city districts are resident (terrain streaming priorities)
//
// Port of terrain::find_ideal_terrain_packs_internal (PC 0x54EC50) and of the
// distance it ranks regions by (PC 0x53A7A0), plus the district slot budget of
// the city memory map.
//
//   * The centre region gets priority 0 (0x54ED18..0x54ED2D).
//   * Every eligible direct neighbour is added with priority = its distance,
//     whatever that distance is (0x54EDBF..0x54EEB5: no range test).
//   * A breadth-first walk then adds eligible regions reached through those,
//     only while their distance stays below MAX_STREAMING_DISTANCE
//     (0x54EF90 'fcomp [0x921DA4]', 600.0). VERIFIED.
//   * 0x53A7A0: the distance from the point to where the segment from the
//     point to the region OBB centre (obb+4) meets the OBB (0x538D60), or 0
//     when there is no such crossing (0x871780 = 0.0, point inside).
//   * The amalga memory map record "city" gives partition 6
//     (RESOURCE_PARTITION_DISTRICT) eight slots of 0x1D2000 bytes, so the
//     eight best priorities are the ideal set. The list is sorted ascending
//     (qsort 0x547D80, comparator 0x50EC90) and 0x543190 marks its first
//     slot-count entries. VERIFIED.
//   * Every forced region (the camera's, 0x552D74, and terrain+0x80) that is
//     not locked gets priority 0 (0x54F050..0x54F08C). VERIFIED.
//
// DistrictStreamer ports what happens to that list: when it is made again and
// which slot is loaded or emptied each frame. The load itself is the caller's.
// ---------------------------------------------------------------------------
#pragma once

#include <cstddef>
#include <optional>
#include <vector>

#include "format/pc_scene.h"

namespace openusm::world {

// terrain::MAX_STREAMING_DISTANCE, 0x921DA4. VERIFIED.
inline constexpr float kMaxStreamingDistance = 600.0f;
// amalga_PC.PAK memory map record "city", partition 6 slot count. VERIFIED (data).
inline constexpr std::size_t kCityDistrictSlots = 8;
// terrain::frame_advance 0x556FF0 ranks again once the squared 3D distance
// from the last ranking point exceeds 0x921DA8 (16.0: 4 m). VERIFIED.
inline constexpr float kRankAgainDistanceSquared = 16.0f;
// NATIVE, DistrictStreamer::prefer_resident: the smallest margin of a scan
// (0, 12, 24, 32, 40...) with which going 12 m to each side of a border loads
// nothing again, for one border near each of the 195 exterior districts.
inline constexpr float kResidentMargin = 32.0f;

// 0x53A7A0 for one district OBB.
[[nodiscard]] float district_streaming_distance(const format::PcDistrict& district,
                                                const format::PcWorldPoint& point) noexcept;

struct DistrictPriority {
    std::size_t district = 0;
    float priority = 0;
};

// The ideal list of 0x54EC50, ascending priority (ties keep discovery order).
// `eligible[i]` stands for the region flag tests the retail walk makes
// (not locked, 0x4000 set, and 0x20000 clear for direct neighbours); a
// non-eligible region is neither listed nor walked through.
[[nodiscard]] std::vector<DistrictPriority> ideal_districts(
    const std::vector<format::PcDistrict>& districts, const std::vector<bool>& eligible,
    std::size_t center, const format::PcWorldPoint& point,
    float max_distance = kMaxStreamingDistance, const std::vector<std::size_t>& forced = {},
    const std::vector<bool>* unlocked = nullptr);  // forced regions only test the lock bit; null = eligible

// The first `slots` entries of ideal_districts: the resident set.
[[nodiscard]] std::vector<std::size_t> resident_districts(
    const std::vector<format::PcDistrict>& districts, const std::vector<bool>& eligible,
    std::size_t center, const format::PcWorldPoint& point,
    std::size_t slots = kCityDistrictSlots, float max_distance = kMaxStreamingDistance);

// The district category of the resource streamer (terrain::frame_advance
// 0x556FF0, prioritize 0x547D80 / 0x543190, category frame_advance 0x5513B0).
class DistrictStreamer {
public:
    // Retail slot states (+0xC): 0 empty, 1 loading, 2 constructing, 4 ready.
    // Loading covers 1 and 2; 3 (unloading) has no duration here.
    enum class State { Empty, Loading, Ready };
    struct Slot {
        State state = State::Empty;
        std::size_t district = 0;
    };
    struct Action {
        enum class Kind { None, Load, Evict, Cancel } kind = Kind::None;
        std::size_t district = 0;
    };

    explicit DistrictStreamer(std::size_t slots = kCityDistrictSlots) : slots_(slots) {}

    // 0x556FF0: a new ranking is due (moved more than 4 m, or invalidated by
    // force_streamer_refresh 0x514670, which stores FLT_MAX as the last point).
    [[nodiscard]] bool ranking_due(const format::PcWorldPoint& point) const noexcept;
    void invalidate() noexcept { ranked_at_.reset(); }
    // 0x547D80: `ideal` ascending; the first slot-count entries are ideal.
    void prioritize(const format::PcWorldPoint& point, const std::vector<DistrictPriority>& ideal);
    // NATIVE: the list with every eligible district that already has a slot
    // ranked `margin` metres nearer, also when the walk from the hero's region
    // no longer reaches it. Retail has no such rule: there, going back and
    // forth over a border can swap the eighth district at every ranking.
    [[nodiscard]] std::vector<DistrictPriority> prefer_resident(
        std::vector<DistrictPriority> ideal, const std::vector<format::PcDistrict>& districts,
        const std::vector<bool>& eligible, const format::PcWorldPoint& point, float margin) const;
    [[nodiscard]] const std::vector<std::size_t>& ideal() const noexcept { return ideal_; }
    [[nodiscard]] bool is_ideal(std::size_t district) const noexcept;

    // 0x5513B0, once per frame. With an empty slot and a non-empty list it
    // starts the first ideal district without a slot, one at a time and only
    // while the loader is idle. Otherwise it empties one slot: the ready one
    // of a district that is no longer ideal (0x538130, lowest slot first), or
    // it cancels the load of one (0x538200). So a district that stopped being
    // ideal stays until its slot is needed. The state changes here; the caller
    // carries the action out.
    Action advance(bool loader_idle);
    void finish(std::size_t district) noexcept;  // Loading -> Ready
    void drop(std::size_t district) noexcept;    // unload_district_immediate, or a load that was abandoned
    // A district the caller made resident by itself; false without a free slot.
    bool adopt(std::size_t district) noexcept;

    [[nodiscard]] const std::vector<Slot>& slots() const noexcept { return slots_; }
    [[nodiscard]] State state(std::size_t district) const noexcept;
    [[nodiscard]] bool settled() const noexcept;  // every ideal district is ready

private:
    [[nodiscard]] Slot* find(std::size_t district) noexcept;

    std::vector<Slot> slots_;
    std::vector<std::size_t> ideal_;
    std::optional<format::PcWorldPoint> ranked_at_;
};

}  // namespace openusm::world
