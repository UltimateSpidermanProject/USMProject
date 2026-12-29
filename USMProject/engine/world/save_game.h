#pragma once

// N18: the retail PC save game (game_settings, vtable 0x88B234) and the
// progression levels it carries, ported from USM.exe (PC, image base
// 0x400000). Every layout fact carries the address it was read at; a value
// without one is tagged INFERENCE / UNKNOWN / NATIVE.
//
// File layout (game_settings::save 0x57D460, load_game 0x57F410):
//   0x000  game_data_essentials  0x3C bytes   (copy of game_settings+0x28C+slot*0x3C)
//   0x03C  game_data_meat        0x154 bytes  (copy of game_settings+0x340)
//   0x190  script game vars, soft-save buffer 0   (N bytes, 0x58F4C0)
//   0x190+N script game vars, soft-save buffer 1  (N bytes)
//   zero padding up to max(2N + 0x190, 0x4000) (0x57D58E..0x57D5A7; the
//   buffer is cleared first, 0x57D5BD).
// N is the size of the script_gv "master" game-variable block (0x965EEC,
// read by get_game_var_address 0x5A09B0 and copied whole by 0x58F4C0).
// There is no header, magic, version or checksum: MemoryUnitManager writes
// the buffer with one WriteFile (Service 0x7B1EE0) and reads it with one
// ReadFile.
//
// Where the PC game writes it (MemoryUnitManager, 0x7B11C0 / 0x81BE00):
//   SHGetFolderPathA(CSIDL_PERSONAL=5) + "\" + "Activision\Ultimate Spider-Man\"
//   (falls back to the relative "Save\" when the shell call fails), then the
//   container name "Save" (0x88B23C, set by reset_container 0x579790), "\"
//   (0x883D78) and one file per slot named "" + "Save" + "%d" (0x87AE44):
//   Save0, Save1, Save2. The prefix 0x9847D0 is BSS that nothing writes
//   (its setter 0x7B0BF0 has no caller), so it is empty.
//   Files are opened OPEN_ALWAYS for writing (0x7B1B9D, no truncation) and
//   OPEN_EXISTING for reading (0x7B1C3C).

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace openusm::world::save {

inline constexpr std::size_t kEssentialsSize = 0x3C;  // 0x57D5CD: 0xF dwords
inline constexpr std::size_t kMeatSize = 0x154;       // 0x57D5E4: 0x55 dwords
inline constexpr std::size_t kHeaderSize = 0x190;     // 0x57D603: add edi,0x190
inline constexpr std::size_t kMinGameSize = 0x4000;   // 0x57D59B: cmp eax,0x4000
inline constexpr int kSlotCount = 3;                  // 0x579904: cmp ebp,3

inline constexpr std::string_view kRetailFolder = "Activision\\Ultimate Spider-Man\\";  // 0x8C0A50
inline constexpr std::string_view kRetailFallbackFolder = "Save\\";                    // 0x8C0A70
inline constexpr std::string_view kContainerName = "Save";                              // 0x88B23C
inline constexpr std::string_view kTimeText = "02:29:05";                               // 0x88B228

// "Save" + "%d": the slot's file name inside the container directory.
[[nodiscard]] std::string slot_file_name(int slot);

// game_settings::get_game_size (0x5737A0, inlined at 0x57D58E):
// max(2 * script_buffer_size + 0x190, 0x4000).
[[nodiscard]] std::size_t game_size(std::size_t script_buffer_size) noexcept;

// GetSystemDate 0x573510: GetLocalTime, then clamped. Retail quirk kept: the
// "day < 1" and "day > 31" checks write the MONTH field (0x57357D, 0x57358A),
// so a day outside 1..31 leaves the day unchanged and sets the month.
struct SystemDate {
    std::uint16_t year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
};
[[nodiscard]] SystemDate clamp_system_date(std::uint16_t year, std::uint16_t month, std::uint16_t day,
                                           std::uint16_t hour, std::uint16_t minute, std::uint16_t second) noexcept;

// game_data_essentials (ctor 0x580DD0, filled by save 0x57D460).
struct Essentials {
    SystemDate date;                     // +0x00 six shorts (0x57D52B..0x57D536)
    std::int32_t play_seconds = 0;       // +0x0C (int)real_world_timer (0x57D511, string 0x888BF0)
    std::int32_t script_buffer_size = 0; // +0x10 game_settings+0x4B4 (0x57D53F)
    std::string time_text{kTimeText};    // +0x14 char[25], always "02:29:05" (0x57D49E)
    std::string save_name;               // +0x2E char[12], game_settings+0x4A8 (0x57D4B0)

    // The ctor's state: zero date / counters, the fixed time text.
    [[nodiscard]] static Essentials constructed() { return {}; }
    void write(std::uint8_t* out) const noexcept;  // exactly kEssentialsSize bytes
    [[nodiscard]] static Essentials read(const std::uint8_t* in) noexcept;
};

// game_data_meat (init 0x579420). Kept as raw bytes so that every field the
// port does not name survives a load/save byte for byte; the named ones
// have accessors.
class Meat {
public:
    // 0x579420 defaults. difficulty is os_developer_options int 0
    // (0x5794BB), show_style_points the flag 0x58 (0x5794D8) and hero_name
    // the HERO_NAME string (0x579621); their compiled-in defaults are
    // UNKNOWN here, so the caller supplies them.
    [[nodiscard]] static Meat new_game(std::int32_t difficulty, bool show_style_points, std::string_view hero_name);
    [[nodiscard]] static Meat from_bytes(const std::uint8_t* in) noexcept;
    void write(std::uint8_t* out) const noexcept { std::copy(bytes_.begin(), bytes_.end(), out); }
    [[nodiscard]] const std::array<std::uint8_t, kMeatSize>& bytes() const noexcept { return bytes_; }

    [[nodiscard]] std::int32_t i32(std::size_t offset) const noexcept;
    [[nodiscard]] float f32(std::size_t offset) const noexcept;
    [[nodiscard]] std::uint8_t u8(std::size_t offset) const noexcept { return bytes_.at(offset); }
    void set_i32(std::size_t offset, std::int32_t value) noexcept;
    void set_f32(std::size_t offset, float value) noexcept;
    void set_u8(std::size_t offset, std::uint8_t value) noexcept { bytes_.at(offset) = value; }

    // Named fields (offsets VERIFIED in 0x579420 and their readers).
    static constexpr std::size_t kHeroPoints = 0x00;
    static constexpr std::size_t kHeroMeterLevel1 = 0x1C, kHeroMeterLevel2 = 0x20, kHeroMeterLevel3 = 0x24;
    static constexpr std::size_t kDifficulty = 0x54;
    static constexpr std::size_t kRunSensitivity = 0x58;
    static constexpr std::size_t kShowStylePoints = 0x5E;
    static constexpr std::size_t kHeroHealth = 0x60;   // collect_game_settings 0x579B90
    static constexpr std::size_t kHeroType = 0x64;
    // SWING_SPEED (set_num 0x574845 / get_num 0x5764AD), read by
    // setup_for_swing 0x694B86 through game+0xC0 -> +0x3A8 (= 0x340 + 0x68).
    static constexpr std::size_t kSwingSpeed = 0x68;
    static constexpr std::size_t kHeroName = 0x114, kDistrictName = 0x134;  // fixedstring<8>, 32 bytes
    static constexpr std::size_t kFixedStringSize = 0x20;

    [[nodiscard]] std::int32_t swing_speed() const noexcept { return i32(kSwingSpeed); }
    void set_swing_speed(std::int32_t level) noexcept { set_i32(kSwingSpeed, level); }
    [[nodiscard]] std::string hero_name() const { return fixed_string(kHeroName); }
    [[nodiscard]] std::string district_name() const { return fixed_string(kDistrictName); }
    void set_fixed_string(std::size_t offset, std::string_view value) noexcept;

private:
    [[nodiscard]] std::string fixed_string(std::size_t offset) const;
    std::array<std::uint8_t, kMeatSize> bytes_{};
};

// One slot file as game_settings::save writes it.
struct SaveFile {
    Essentials essentials;
    Meat meat;
    std::vector<std::uint8_t> game_vars;       // soft-save buffer 0
    std::vector<std::uint8_t> game_vars_soft;  // soft-save buffer 1 (same size)
    // NATIVE: bytes the viewer stores in the zero padding after 2N + 0x190.
    // The retail loader never reads past 2N + 0x190 (0x57F4F5), so a retail
    // build ignores them.
    std::vector<std::uint8_t> native_tail;

    // essentials.script_buffer_size is forced to game_vars.size() (0x57D53F).
    [[nodiscard]] std::vector<std::uint8_t> serialize() const;
    // load_game 0x57F410 with a known N (the master block size). Fails on a
    // file shorter than 2N + 0x190 or buffers of different sizes.
    [[nodiscard]] static std::optional<SaveFile> parse(const std::uint8_t* data, std::size_t size,
                                                       std::size_t script_buffer_size);
};

// The pause-menu save/load rows (pause_menu_save_load_hookup, strings filled
// by 0x62C000 over game_settings::get_essentials 0x573730):
//   left:  "N. " + essentials.save_name when the slot is valid and its year
//          is not 0 (0x62C163), else "N. " + global text 55 (hookup +0xB8,
//          loaded from text table offset 0xDC at 0x61F465).
//   right: 0x6118B0(date, play_seconds): "DD MON YYYY - HH:MM:SS" where MON
//          is global text 436 + month (month clamped to 1..12, 0x611960);
//          year 0 gives the literal "00 000 0000" (0x8943C8). Hours above
//          99 print "99:59:59" (0x8943B8). An invalid slot formats year 0,
//          month 1, day 1 and 0 seconds (0x62C01E / 0x62C157).
inline constexpr unsigned kEmptySlotText = 55;    // "NOMBRE VACIO" (SPANISH)
inline constexpr unsigned kSaveHeaderText = 57;   // hookup +0x98 (0x61F42B), header when +0x14 == 0
inline constexpr unsigned kLoadHeaderText = 58;   // hookup +0xA8 (0x61F448)
inline constexpr unsigned kMonthTextBase = 436;   // 0x611981: add eax,0x1B4
[[nodiscard]] std::string zero_padded(std::int32_t value, int digits);  // 0x6117C0
// `month_name(m)` returns global text kMonthTextBase + m.
template <typename MonthName>
[[nodiscard]] std::string date_text(const SystemDate& date, std::int32_t play_seconds, MonthName&& month_name) {
    std::string out;
    if (date.year == 0) {
        out = "00 000 0000";
    } else {
        int month = static_cast<std::int16_t>(date.month);
        if (month < 1 || month > 12) month = 1;
        out = zero_padded(static_cast<std::int16_t>(date.day), 2) + " " + month_name(month) + " " +
              zero_padded(static_cast<std::int16_t>(date.year), 4);
    }
    out += " - ";
    const auto seconds = static_cast<std::uint32_t>(play_seconds);
    const auto hours = seconds / 3600u;  // 0x6119F9: mul 0x91A2B3C5, shr 11
    if (hours > 99) return out + "99:59:59";
    const auto rest = static_cast<std::int32_t>(seconds - hours * 3600u);
    return out + zero_padded(static_cast<std::int32_t>(hours), 2) + ":" + zero_padded(rest / 60, 2) + ":" +
           zero_padded(rest % 60, 2);
}
[[nodiscard]] std::string slot_left_text(int slot, const Essentials* essentials, std::string_view empty_text);

// load_most_recent_game's slot pick (0x573640 over 0x573280): start from
// 1990-01-01 00:00:00 (0x573661 push 0x7C6) and keep the valid slot whose
// date is strictly later (signed shorts, year..second). -1 when none is.
// `slots[i]` is null for a slot that is not valid (game_settings+0x4BC).
[[nodiscard]] int most_recent_slot(const std::array<const Essentials*, kSlotCount>& slots) noexcept;
[[nodiscard]] bool date_later(const SystemDate& a, const SystemDate& b) noexcept;  // 0x573280

}  // namespace openusm::world::save
