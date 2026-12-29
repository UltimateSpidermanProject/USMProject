// ---------------------------------------------------------------------------
// openusm - district (region) lock state and the script natives that drive it
//
// N17. Retail enters and leaves interiors through the mission script, never
// through a door entity: the script fades the screen (blackscreen_on), moves
// the hero with malor(vector3d,num) into the interior's OBB, locks the
// districts it does not want (lock_all_districts / lock_district) and unlocks
// the interior (unlock_district / district::unlock), then waits for it
// (district::wait_for_load) and fades back. The streamer
// (terrain::find_ideal_terrain_packs_internal 0x54EC50, ported in
// world/district_streaming) only ever ranks regions that are not locked and
// carry 0x4000, so the lock bits ARE the interior switch.
//
// Everything below was read in USM.exe (PC 2005):
//
//   region ctor              0x519800  region+0x50 (flags) = 0, +0xC0 (id) = 0
//   setup_world              0x55BDCC..0x55BE3B  SIN district image +0x1C ->
//                                       region flags (region_flags_from_sin)
//   terrain::lock_district   0x514820  first region with +0xC0 == id: |= 1
//   terrain::unlock_district 0x5148A0  first region with +0xC0 == id: &= ~1
//   terrain::lock_all        0x514920  every region |= 1
//   unlock_all_exterior      0x523FB0  &= ~1 unless the region is interior
//                                       (0x100 or 0x40000) and the developer
//                                       flag LOCK_INTERIORS (index 0x91) is set
//   force_streamer_refresh   0x514670  terrain+0x18..+0x20 = FLT_MAX (the last
//                                       streaming point), i.e. re-rank now
//   set_max_streaming_dist   0x5146B0  stores the raw float at 0x921DA4
//   unload_district_immediate 0x5571B0 (purge_district): flush the district
//                                       and strip streamers, drop the ready
//                                       slot holding the district, refresh.
//                                       The lock bit is NOT touched.
//   find_innermost_region    0x534890  among the regions containing a point,
//                                       the first with 0x100 or 0x40000, else
//                                       the first
//   lock/unlock/refresh all end with the FLT_MAX store of 0x514670.
//
// The developer flag table: names at 0x936420 (150 entries, LOCK_INTERIORS is
// entry 145 = 0x91), defaults at 0x936678 (copied to options+4 by 0x5B8700);
// 0x9368BC (default of 0x91) = 1. VERIFIED.
// ---------------------------------------------------------------------------
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "format/pc_scene.h"

namespace openusm::world {

struct LibraryCall;

// region+0x50 bits named by what reads or writes them.
inline constexpr std::uint32_t kRegionLocked = 0x1;          // 0x514820 / 0x5148A0
inline constexpr std::uint32_t kRegionForced = 0x2;          // cleared by 0x534830 (terrain forced list)
inline constexpr std::uint32_t kRegionLoaded = 0x10;         // is_district_loaded (+0x50 >> 4) & 1, 0x676AB0
inline constexpr std::uint32_t kRegionSin4 = 0x20;           // setup_world: SIN 0x4 (only with 0x4000)
inline constexpr std::uint32_t kRegionInterior = 0x100;      // setup_world: SIN 0x2
inline constexpr std::uint32_t kRegionStreamable = 0x4000;   // setup_world: always; 0x54ED10 eligibility
inline constexpr std::uint32_t kRegionSin10 = 0x8000;        // setup_world: SIN 0x10
inline constexpr std::uint32_t kRegionVariantSwitch = 0x20000;  // 0x54EE01: not a direct neighbour
inline constexpr std::uint32_t kRegionInteriorAlt = 0x40000;    // setup_world: SIN 0x20 (no 0x2)

// os_developer_options LOCK_INTERIORS (flag 0x91), default 1 (0x9368BC).
inline constexpr std::uint32_t kLockInteriorsFlag = 0x91;
inline constexpr bool kLockInteriorsDefault = true;

// setup_world 0x55BDCC..0x55BE3B applied to a freshly constructed region
// (flags 0, 0x519800). SIN image +0x1C:
//   0x02 -> 0x100, else 0x20 -> 0x40000; 0x08 -> 0x1 (locked); 0x10 -> 0x8000;
//   always 0x4000; then 0x04 -> 0x20 (0x4000 is set by then).
// The shipped SIN has no 0x08 district, so every region boots unlocked.
[[nodiscard]] std::uint32_t region_flags_from_sin(std::uint32_t sin_flags) noexcept;
// 0x523FDC / 0x534890 / 0x479CBC: an interior is a region with 0x100 OR 0x40000.
[[nodiscard]] constexpr bool region_is_interior(std::uint32_t flags) noexcept {
    return (flags & (kRegionInterior | kRegionInteriorAlt)) != 0;
}

struct DistrictRecord {
    std::string name;
    std::uint32_t district_id = 0;  // SIN image +4 -> region+0xC0
    std::uint32_t sin_flags = 0;    // SIN image +0x1C
};

class DistrictLocks {
public:
    DistrictLocks() = default;
    explicit DistrictLocks(const std::vector<DistrictRecord>& records);

    [[nodiscard]] std::size_t size() const noexcept { return records_.size(); }
    [[nodiscard]] const DistrictRecord& record(std::size_t index) const { return records_.at(index); }
    [[nodiscard]] std::uint32_t flags(std::size_t index) const { return flags_.at(index); }
    // terrain 0x534920: region by name hash (string_hash of the name).
    [[nodiscard]] std::optional<std::size_t> index_of_name_hash(std::uint32_t name_hash) const noexcept;
    // 0x514820 / 0x5148A0 walk: the FIRST region whose +0xC0 equals id.
    [[nodiscard]] std::optional<std::size_t> index_of_id(std::int32_t id) const noexcept;

    void lock_district(std::int32_t id);    // 0x514820
    void unlock_district(std::int32_t id);  // 0x5148A0
    void lock_all();                        // 0x514920
    void unlock_all_exterior(bool lock_interiors = kLockInteriorsDefault);  // 0x523FB0
    // 0x5571B0: queue the district for an immediate unload (not a lock).
    void purge_district(std::int32_t id);
    // 0x557480 (district::set_variant 0x678A40): the version of a district,
    // 0 the normal one, N its pack "%s_v%d" (0x519E20, region+0xC4). One
    // that is loaded is unloaded at once and comes back as the new one; the
    // same version again does nothing. Loading a saved game puts every
    // district back to 0 (0x57EAB0, from 0x57F47B).
    void set_variant(std::size_t index, std::int32_t variant);
    [[nodiscard]] std::int32_t variant(std::size_t index) const { return variants_.at(index); }
    void force_streamer_refresh() noexcept { refresh_ = true; }  // 0x514670
    // 0x5146B0: the raw cell is stored, NaN included.
    void set_max_streaming_distance(float meters) noexcept { max_distance_ = meters; }
    [[nodiscard]] float max_streaming_distance() const noexcept { return max_distance_; }

    // The FLT_MAX invalidation is consumed by the streamer on its next pass.
    [[nodiscard]] bool take_refresh() noexcept;
    [[nodiscard]] std::vector<std::size_t> take_purges();
    [[nodiscard]] bool refresh_pending() const noexcept { return refresh_; }

    [[nodiscard]] bool locked(std::size_t index) const { return (flags_.at(index) & kRegionLocked) != 0; }
    [[nodiscard]] bool interior(std::size_t index) const { return region_is_interior(flags_.at(index)); }
    [[nodiscard]] bool loaded(std::size_t index) const { return (flags_.at(index) & kRegionLoaded) != 0; }
    // 0x54ED03..0x54ED16: the centre may load when not locked and 0x4000.
    [[nodiscard]] bool center_eligible(std::size_t index) const;
    // 0x54EDE2..0x54EE06: a neighbour additionally needs 0x20000 clear.
    [[nodiscard]] bool neighbor_eligible(std::size_t index) const;
    // The eligibility vector world/district_streaming takes.
    [[nodiscard]] std::vector<bool> streaming_eligibility() const;
    // The district streamer's construct / destruct callbacks set and clear
    // +0x50 bit 4 (VERIFIED: 0x550010 writes it; 0x676AB0 / 0x6787A0 /
    // 0x678880 read it).
    void set_loaded(std::size_t index, bool loaded);
    void set_resident(const std::vector<std::size_t>& resident);
    // For a pack that is absent: update_region_pack_info clears 0x4000.
    void set_streamable(std::size_t index, bool streamable);

private:
    std::vector<DistrictRecord> records_;
    std::vector<std::uint32_t> hashes_;
    std::vector<std::uint32_t> flags_;
    std::vector<std::size_t> purges_;
    std::vector<std::int32_t> variants_;
    bool refresh_ = false;
    float max_distance_ = 600.0f;  // 0x921DA4
};

// find_innermost_region 0x534890 over the regions that contain `point`
// (PcDistrict::contains, the OBB test). nullopt when none contains it.
[[nodiscard]] std::optional<std::size_t> innermost_district(const std::vector<format::PcDistrict>& districts,
                                                          const DistrictLocks& locks,
                                                          const format::PcWorldPoint& point);

// The region a malor lands the hero in. Retail re-finds the hero's region
// with 0x52DFF0 (the first region of the terrain's region-map traversal
// whose OBB holds the point); that traversal order is UNKNOWN. INFERENCE:
// among the regions holding the point, an unlocked interior is taken first
// (a locked one never streams, so the hero cannot be standing in it), then
// the first exterior, then the first region. nullopt when none holds it.
// INFERENCE: an interior over more than half of its street (KG_INT_A: the whole
// block up to 136 m, roofs and road included) is no room to land in.
[[nodiscard]] std::optional<std::size_t> landing_district(const std::vector<format::PcDistrict>& districts,
                                                        const DistrictLocks& locks,
                                                        const format::PcWorldPoint& point);

// The open room somebody who leaves the room `from` is in now, by the same
// rule: V02's script puts the fight in DG_INT_B, beside the bar DG_INT_A, with
// set_rel_position and not with a malor, and the street DG around both is open
// too. nullopt when `from` is no interior, or when no other open room holds him.
[[nodiscard]] std::optional<std::size_t> room_after(const std::vector<format::PcDistrict>& districts,
                                                  const DistrictLocks& locks, std::size_t from,
                                                  const format::PcWorldPoint& point);

// What the district natives asked the engine to do this call, besides the
// lock table itself.
struct DistrictNativeEffects {
    // malor(vector3d,num) 0x664180 -> 0x64D280(pos, num != 0.0) -> world
    // 0x530460(pos, player 0, flag): the hero's abs po translation becomes
    // `pos` (orientation kept, 0x4F9070 -> 0x4F3890), its region is re-found
    // (0x52DFF0 -> 0x4F5510), then force_streamer_refresh. Before that
    // 0x64D280 resets the hero (+0x110/+0x114 byte +0x34 cleared, ALS reset
    // 0x6B5D30, controller reset). The meaning of the flag is UNKNOWN.
    std::optional<std::array<float, 3>> malor;
    bool malor_flag = false;
};

// 0x664180 flag rule: `fucompp` against 0.0 with `test ah,0x44; jnp` takes
// the "false" path only when ordered and equal, so NaN passes true.
[[nodiscard]] bool malor_flag_argument(float value) noexcept;

// The district / streamer natives of engine_natives() acted on `locks`:
//   district_id(str) 0x6769B0, is_district_loaded(num) 0x676AB0,
//   lock_district(num) 0x676A70, unlock_district(num) 0x676A30,
//   lock_all_districts() 0x676C10, unlock_all_exterior_districts() 0x676C30,
//   purge_district(num) 0x676BD0, force_streamer_refresh() 0x676B70,
//   set_max_streaming_distance(num) 0x676B90, malor(vector3d,num) 0x664180,
//   district::lock() 0x678620 / unlock() 0x678680 / purge() 0x6786E0 /
//   get_id() 0x678740 / is_loaded() 0x6787A0 / is_locked() 0x678810 /
//   set_variant(num) 0x678A40 / wait_for_load() 0x678880 /
//   contains_point(vector3d) 0x6788D0 (needs
//   `geometry`, the DSG OBBs in the same order as `locks`).
// A district value (class 42 `this`) is the name hash of the region, 0 for
// none (retail: the region pointer; MissionHost::district hands it out).
// Returns false when `call` is not one of these natives; otherwise true,
// with `done` = false for a wait_for_load that must yield.
bool district_library_call(DistrictLocks& locks, const LibraryCall& call, std::vector<std::uint32_t>& results,
                           DistrictNativeEffects& effects, bool& done,
                           bool lock_interiors = kLockInteriorsDefault,
                           const std::vector<format::PcDistrict>* geometry = nullptr);

}  // namespace openusm::world
