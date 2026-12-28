#include "world/district_locks.h"

#include <cmath>
#include <cstring>

#include "core/retail_string_hash.h"
#include "world/hero_vitals.h"
#include "world/mission_natives.h"

namespace openusm::world {
namespace {

float cell_num(std::uint32_t bits) noexcept {
    float value = 0;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}

std::uint32_t num_cell(float value) noexcept {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof bits);
    return bits;
}

}  // namespace

std::uint32_t region_flags_from_sin(std::uint32_t sin) noexcept {
    std::uint32_t flags = 0;  // region ctor 0x519800 (+0x50 = 0)
    // 0x55BDCC: `test cl,2` -> or 0x100; else 0x55BDDC `test cl,0x20` -> or 0x40000.
    if (sin & 0x02u) flags |= kRegionInterior;
    else if (sin & 0x20u) flags |= kRegionInteriorAlt;
    if (sin & 0x08u) flags |= kRegionLocked;     // 0x55BDF4
    if (sin & 0x10u) flags |= kRegionSin10;      // 0x55BE06
    flags |= kRegionStreamable;                  // 0x55BE17, unconditional
    // 0x55BE27: SIN 0x4 and (flags >> 14) & 1 -> or 0x20.
    if ((sin & 0x04u) && (flags & kRegionStreamable)) flags |= kRegionSin4;
    return flags;
}

DistrictLocks::DistrictLocks(const std::vector<DistrictRecord>& records) : records_(records) {
    hashes_.reserve(records_.size());
    flags_.reserve(records_.size());
    for (const auto& record : records_) {
        hashes_.push_back(retail_hash(record.name));
        flags_.push_back(region_flags_from_sin(record.sin_flags));
    }
    variants_.assign(records_.size(), 0);
}

std::optional<std::size_t> DistrictLocks::index_of_name_hash(std::uint32_t name_hash) const noexcept {
    if (name_hash == 0) return std::nullopt;
    for (std::size_t i = 0; i < hashes_.size(); ++i)
        if (hashes_[i] == name_hash) return i;
    return std::nullopt;
}

std::optional<std::size_t> DistrictLocks::index_of_id(std::int32_t id) const noexcept {
    for (std::size_t i = 0; i < records_.size(); ++i)
        if (static_cast<std::int32_t>(records_[i].district_id) == id) return i;
    return std::nullopt;
}

void DistrictLocks::lock_district(std::int32_t id) {
    // 0x514820: nothing (not even the refresh) when no region has the id.
    const auto index = index_of_id(id);
    if (!index) return;
    flags_[*index] |= kRegionLocked;
    refresh_ = true;
}

void DistrictLocks::unlock_district(std::int32_t id) {
    const auto index = index_of_id(id);  // 0x5148A0
    if (!index) return;
    flags_[*index] &= ~kRegionLocked;
    refresh_ = true;
}

void DistrictLocks::lock_all() {
    for (auto& flags : flags_) flags |= kRegionLocked;  // 0x514920
    refresh_ = true;
}

void DistrictLocks::unlock_all_exterior(bool lock_interiors) {
    // 0x523FB0: al = options flag 0x91; a region is left alone only when it
    // is an interior (0x100 / 0x40000) AND the flag is set.
    for (auto& flags : flags_)
        if (!(region_is_interior(flags) && lock_interiors)) flags &= ~kRegionLocked;
    refresh_ = true;
}

void DistrictLocks::purge_district(std::int32_t id) {
    // 0x5571B0 matches the slot's region +0xC0 against the id; the region's
    // lock bit is untouched, and the FLT_MAX refresh follows the unload.
    if (const auto index = index_of_id(id)) purges_.push_back(*index);
    refresh_ = true;
}

void DistrictLocks::set_variant(std::size_t index, std::int32_t variant) {
    if (variants_.at(index) == variant) return;
    variants_[index] = variant;
    if (!loaded(index)) return;
    purges_.push_back(index);
    refresh_ = true;
}

bool DistrictLocks::take_refresh() noexcept {
    const bool pending = refresh_;
    refresh_ = false;
    return pending;
}

std::vector<std::size_t> DistrictLocks::take_purges() {
    std::vector<std::size_t> out;
    out.swap(purges_);
    return out;
}

bool DistrictLocks::center_eligible(std::size_t index) const {
    const auto flags = flags_.at(index);
    return !(flags & kRegionLocked) && (flags & kRegionStreamable);
}

bool DistrictLocks::neighbor_eligible(std::size_t index) const {
    return center_eligible(index) && !(flags_.at(index) & kRegionVariantSwitch);
}

std::vector<bool> DistrictLocks::streaming_eligibility() const {
    std::vector<bool> eligible(flags_.size());
    for (std::size_t i = 0; i < flags_.size(); ++i) eligible[i] = neighbor_eligible(i);
    return eligible;
}

void DistrictLocks::set_loaded(std::size_t index, bool loaded) {
    if (loaded) flags_.at(index) |= kRegionLoaded;
    else flags_.at(index) &= ~kRegionLoaded;
}

void DistrictLocks::set_resident(const std::vector<std::size_t>& resident) {
    for (auto& flags : flags_) flags &= ~kRegionLoaded;
    for (const auto index : resident)
        if (index < flags_.size()) flags_[index] |= kRegionLoaded;
}

void DistrictLocks::set_streamable(std::size_t index, bool streamable) {
    if (streamable) flags_.at(index) |= kRegionStreamable;
    else flags_.at(index) &= ~kRegionStreamable;
}

std::optional<std::size_t> innermost_district(const std::vector<format::PcDistrict>& districts,
                                              const DistrictLocks& locks, const format::PcWorldPoint& point) {
    std::optional<std::size_t> first;
    for (std::size_t i = 0; i < districts.size() && i < locks.size(); ++i) {
        if (!districts[i].contains(point)) continue;
        // 0x5348F0..0x534902: the first interior wins.
        if (locks.interior(i)) return i;
        if (!first) first = i;
    }
    return first;
}

std::optional<std::size_t> landing_district(const std::vector<format::PcDistrict>& districts,
                                            const DistrictLocks& locks, const format::PcWorldPoint& point) {
    std::optional<std::size_t> first, exterior, room;
    const auto footprint = [&](std::size_t i) {
        float x = 0, z = 0;
        for (const auto& axis : districts[i].half_axes) x += std::fabs(axis[0]), z += std::fabs(axis[2]);
        return x * z;
    };
    for (std::size_t i = 0; i < districts.size() && i < locks.size(); ++i) {
        if (!districts[i].contains(point)) continue;
        if (!room && locks.interior(i) && !locks.locked(i)) room = i;
        if (!first) first = i;
        if (!exterior && !locks.interior(i)) exterior = i;
    }
    if (room && !(exterior && footprint(*room) > 0.5f * footprint(*exterior))) return room;
    return exterior ? exterior : first;
}

std::optional<std::size_t> room_after(const std::vector<format::PcDistrict>& districts, const DistrictLocks& locks,
                                      std::size_t from, const format::PcWorldPoint& point) {
    if (from >= locks.size() || !locks.interior(from)) return std::nullopt;
    const auto at = landing_district(districts, locks, point);
    if (!at || *at == from || !locks.interior(*at) || locks.locked(*at)) return std::nullopt;
    return at;
}

bool malor_flag_argument(float value) noexcept {
    // 0x66419C: fucompp(num, 0.0); `test ah,0x44; jnp` -> false path only
    // for "ordered and equal".
    return !(value == 0.0f);
}

bool district_library_call(DistrictLocks& locks, const LibraryCall& call, std::vector<std::uint32_t>& results,
                           DistrictNativeEffects& effects, bool& done, bool lock_interiors,
                           const std::vector<format::PcDistrict>* geometry) {
    done = true;
    const auto is = [&call](const char* signature) { return std::strcmp(call.signature, signature) == 0; };
    const auto arg = [&call](std::size_t i) -> std::uint32_t { return i < call.args.size() ? call.args[i] : 0u; };
    const auto id_arg = [&](std::size_t i) { return retail_ftol(cell_num(arg(i))); };
    const auto answer = [&results](float value) {
        if (!results.empty()) results[0] = num_cell(value);
    };
    const auto self = [&]() { return locks.index_of_name_hash(arg(0)); };

    if (call.library_class == native_slot::kGlobal) {
        if (is("district_id(str)")) {
            // 0x6769B0: float(region+0xC0) for a known name, else 0.0.
            const auto hash = script_string_hash(call.strings.empty() ? std::nullopt : call.strings[0]);
            const auto index = locks.index_of_name_hash(hash);
            answer(index ? static_cast<float>(static_cast<std::int32_t>(locks.record(*index).district_id)) : 0.0f);
            return true;
        }
        if (is("is_district_loaded(num)")) {
            // 0x676AB0 -> 0x524030 (no null check in retail; an unknown id
            // answers 0 here).
            const auto index = locks.index_of_id(id_arg(0));
            answer(index && locks.loaded(*index) ? 1.0f : 0.0f);
            return true;
        }
        if (is("lock_district(num)")) { locks.lock_district(id_arg(0)); return true; }
        if (is("unlock_district(num)")) { locks.unlock_district(id_arg(0)); return true; }
        if (is("lock_all_districts()")) { locks.lock_all(); return true; }
        if (is("unlock_all_exterior_districts()")) { locks.unlock_all_exterior(lock_interiors); return true; }
        if (is("purge_district(num)")) { locks.purge_district(id_arg(0)); return true; }
        if (is("force_streamer_refresh()")) { locks.force_streamer_refresh(); return true; }
        if (is("set_max_streaming_distance(num)")) {
            locks.set_max_streaming_distance(cell_num(arg(0)));
            return true;
        }
        if (is("find_district_for_point(vector3d)") || is("find_innermost_district(vector3d)")) {
            // 0x663560 -> 0x52DFF0(point, null): the first region of the
            // terrain's region-map traversal whose OBB holds the point (the
            // traversal order is UNKNOWN; DSG order here is an INFERENCE).
            // 0x6635A0 -> 0x534890: the innermost one.
            if (!results.empty()) results[0] = 0;
            if (!geometry) return true;
            const format::PcWorldPoint point{cell_num(arg(0)), cell_num(arg(1)), cell_num(arg(2))};
            std::optional<std::size_t> index;
            if (is("find_innermost_district(vector3d)")) index = innermost_district(*geometry, locks, point);
            else
                for (std::size_t i = 0; i < geometry->size() && i < locks.size() && !index; ++i)
                    if ((*geometry)[i].contains(point)) index = i;
            if (index && !results.empty()) results[0] = retail_hash(locks.record(*index).name);
            return true;
        }
        if (is("malor(vector3d,num)")) {
            effects.malor = std::array<float, 3>{cell_num(arg(0)), cell_num(arg(1)), cell_num(arg(2))};
            effects.malor_flag = malor_flag_argument(cell_num(arg(3)));
            locks.force_streamer_refresh();  // 0x64D3AB
            return true;
        }
        return false;
    }
    if (call.library_class != native_slot::kDistrict) return false;
    if (is("lock()")) {  // 0x678620: a null district does nothing
        if (const auto i = self()) locks.lock_district(static_cast<std::int32_t>(locks.record(*i).district_id));
        return true;
    }
    if (is("unlock()")) {  // 0x678680
        if (const auto i = self()) locks.unlock_district(static_cast<std::int32_t>(locks.record(*i).district_id));
        return true;
    }
    if (is("purge()")) {  // 0x6786E0
        if (const auto i = self()) locks.purge_district(static_cast<std::int32_t>(locks.record(*i).district_id));
        return true;
    }
    if (is("set_variant(num)")) {  // 0x678A40: a null district does nothing
        if (const auto i = self()) locks.set_variant(*i, retail_ftol(cell_num(arg(1))));
        return true;
    }
    if (is("get_id()")) {  // 0x678740: -1.0 for a null district
        const auto i = self();
        answer(i ? static_cast<float>(static_cast<std::int32_t>(locks.record(*i).district_id)) : -1.0f);
        return true;
    }
    if (is("is_loaded()")) {  // 0x6787A0
        const auto i = self();
        answer(i && locks.loaded(*i) ? 1.0f : 0.0f);
        return true;
    }
    if (is("is_locked()")) {  // 0x678810
        const auto i = self();
        answer(i && locks.locked(*i) ? 1.0f : 0.0f);
        return true;
    }
    if (is("contains_point(vector3d)")) {  // 0x6788D0: the region's OBB test
        const auto i = self();
        const format::PcWorldPoint point{cell_num(arg(1)), cell_num(arg(2)), cell_num(arg(3))};
        answer(i && geometry && *i < geometry->size() && (*geometry)[*i].contains(point) ? 1.0f : 0.0f);
        return true;
    }
    if (is("get_neighborhood()")) {  // 0x678B30: 0x5E1000(region+0xC0, or -1 for null)
        const auto i = self();
        answer(static_cast<float>(vitals::neighborhood_of_district(i ? locks.record(*i).district_id : 0xFFFFFFFFu)));
        return true;
    }
    if (is("wait_for_load()")) {  // 0x678880: null or loaded completes, else yields
        const auto i = self();
        done = !i || locks.loaded(*i);
        return true;
    }
    return false;
}

}  // namespace openusm::world
