#include "world/save_game.h"

#include <algorithm>
#include <cstring>

namespace openusm::world::save {

namespace {

void put_u16(std::uint8_t* out, std::uint16_t value) noexcept { std::memcpy(out, &value, 2); }
void put_i32(std::uint8_t* out, std::int32_t value) noexcept { std::memcpy(out, &value, 4); }
std::uint16_t get_u16(const std::uint8_t* in) noexcept {
    std::uint16_t value = 0;
    std::memcpy(&value, in, 2);
    return value;
}
std::int32_t get_i32(const std::uint8_t* in) noexcept {
    std::int32_t value = 0;
    std::memcpy(&value, in, 4);
    return value;
}

// strncpy(dst, src, n): copies up to n bytes, zero-filling the rest; no
// terminator when src is n bytes or longer (0x57D49E / 0x57D4B0).
void put_strncpy(std::uint8_t* out, std::string_view value, std::size_t n) noexcept {
    std::fill(out, out + n, std::uint8_t{0});
    std::memcpy(out, value.data(), std::min(n, value.size()));
}
std::string get_bounded(const std::uint8_t* in, std::size_t n) {
    const auto* end = static_cast<const std::uint8_t*>(std::memchr(in, 0, n));
    return std::string(reinterpret_cast<const char*>(in), end ? static_cast<std::size_t>(end - in) : n);
}

}  // namespace

std::string slot_file_name(int slot) { return std::string(kContainerName) + std::to_string(slot); }

std::size_t game_size(std::size_t script_buffer_size) noexcept {
    return std::max(2 * script_buffer_size + kHeaderSize, kMinGameSize);
}

SystemDate clamp_system_date(std::uint16_t year, std::uint16_t month, std::uint16_t day, std::uint16_t hour,
                             std::uint16_t minute, std::uint16_t second) noexcept {
    // 0x573520..0x5735DD. The comparisons are signed (cmp ax / jge).
    SystemDate d{year, month, day, hour, minute, second};
    const auto s = [](std::uint16_t v) { return static_cast<std::int16_t>(v); };
    if (s(month) < 1) d.month = 1;
    else if (s(month) > 12) d.month = 12;
    if (s(day) < 1) d.month = 1;         // 0x57357D writes +0xA (the month)
    if (s(day) > 31) d.month = 31;       // 0x57358A writes +0xA (the month)
    if (s(hour) < 0) d.hour = 0;
    else if (s(hour) > 23) d.hour = 23;
    if (s(minute) < 0) d.minute = 0;
    else if (s(minute) > 59) d.minute = 59;
    if (s(second) < 0) d.second = 0;
    else if (s(second) > 59) d.second = 59;
    return d;
}

void Essentials::write(std::uint8_t* out) const noexcept {
    std::fill(out, out + kEssentialsSize, std::uint8_t{0});
    put_u16(out + 0x0, date.year);
    put_u16(out + 0x2, date.month);
    put_u16(out + 0x4, date.day);
    put_u16(out + 0x6, date.hour);
    put_u16(out + 0x8, date.minute);
    put_u16(out + 0xA, date.second);
    put_i32(out + 0xC, play_seconds);
    put_i32(out + 0x10, script_buffer_size);
    put_strncpy(out + 0x14, time_text, 25);   // push 0x19
    put_strncpy(out + 0x2E, save_name, 12);   // push 0xC
}

Essentials Essentials::read(const std::uint8_t* in) noexcept {
    Essentials e;
    e.date = {get_u16(in), get_u16(in + 2), get_u16(in + 4), get_u16(in + 6), get_u16(in + 8), get_u16(in + 0xA)};
    e.play_seconds = get_i32(in + 0xC);
    e.script_buffer_size = get_i32(in + 0x10);
    e.time_text = get_bounded(in + 0x14, 25);
    e.save_name = get_bounded(in + 0x2E, 12);
    return e;
}

Meat Meat::new_game(std::int32_t difficulty, bool show_style_points, std::string_view hero_name) {
    Meat m;  // every field not written below is 0
    m.set_i32(0x1C, 1000);   // 0x579445 hero meter level 1
    m.set_i32(0x20, 3000);   // 0x57944C
    m.set_i32(0x24, 7000);   // 0x579453
    m.set_u8(0x30, 1);
    m.set_u8(0x31, 1);
    m.set_i32(0x34, 1);
    m.set_f32(0x38, 1.0f);              // 0x57946B 0x3F800000
    m.set_i32(0x3C, 0x3F19999A);        // 0x579472 (0.6f)
    for (const std::size_t at : {0x44u, 0x45u, 0x46u, 0x48u, 0x4Cu, 0x4Du, 0x4Eu, 0x4Fu, 0x50u, 0x51u, 0x52u})
        m.set_u8(at, 1);                // 0x57947C..0x5794B0
    m.set_i32(kDifficulty, difficulty);                      // 0x5794C0
    m.set_i32(kRunSensitivity, 0x3F666666);                  // 0x5794C3 (0.9f)
    m.set_u8(kShowStylePoints, show_style_points ? 1 : 0);   // 0x5794DD
    m.set_i32(kHeroHealth, 0x43480000);                      // 0x5794E0 (200.0f)
    m.set_i32(kHeroType, 1);                                 // 0x5794E7
    m.set_i32(kSwingSpeed, 2);                               // 0x5794EA
    for (const std::size_t at : {0xD8u, 0xE0u, 0xE4u, 0xE8u, 0xECu, 0xF0u, 0xF8u}) m.set_i32(at, 0x2A);  // 0x579554
    m.set_i32(0xD4, 0x29);   // 0x5795E1
    m.set_i32(0xDC, 0x29);   // 0x5795E7
    m.set_i32(0xFC, 0x53);   // 0x5795F3
    for (const std::size_t at : {0x100u, 0x104u, 0x108u, 0x10Cu, 0x110u}) m.set_i32(at, 0x54);  // 0x5795FD
    m.set_fixed_string(kHeroName, hero_name);   // 0x579621..0x5796B5 (8 dwords)
    m.set_fixed_string(kDistrictName, "KG");    // 0x5796C7 word 0x88C178
    return m;
}

Meat Meat::from_bytes(const std::uint8_t* in) noexcept {
    Meat m;
    std::copy(in, in + kMeatSize, m.bytes_.begin());
    return m;
}

std::int32_t Meat::i32(std::size_t offset) const noexcept { return get_i32(bytes_.data() + offset); }
float Meat::f32(std::size_t offset) const noexcept {
    float value = 0;
    std::memcpy(&value, bytes_.data() + offset, 4);
    return value;
}
void Meat::set_i32(std::size_t offset, std::int32_t value) noexcept { put_i32(bytes_.data() + offset, value); }
void Meat::set_f32(std::size_t offset, float value) noexcept { std::memcpy(bytes_.data() + offset, &value, 4); }

void Meat::set_fixed_string(std::size_t offset, std::string_view value) noexcept {
    // fixedstring<8>: 32 bytes, the text copied without its terminator over
    // a zeroed buffer (0x57963E..0x579669). Longer text is cut (retail asserts).
    put_strncpy(bytes_.data() + offset, value, kFixedStringSize);
}
std::string Meat::fixed_string(std::size_t offset) const { return get_bounded(bytes_.data() + offset, kFixedStringSize); }

std::vector<std::uint8_t> SaveFile::serialize() const {
    const auto n = game_vars.size();
    std::vector<std::uint8_t> out(game_size(n), 0);  // 0x57D5BD: rep stos
    auto e = essentials;
    e.script_buffer_size = static_cast<std::int32_t>(n);
    e.write(out.data());
    meat.write(out.data() + kEssentialsSize);
    std::copy(game_vars.begin(), game_vars.end(), out.begin() + static_cast<std::ptrdiff_t>(kHeaderSize));
    const auto soft_at = static_cast<std::ptrdiff_t>(kHeaderSize + n);
    for (std::size_t i = 0; i < n; ++i)
        out[static_cast<std::size_t>(soft_at) + i] = i < game_vars_soft.size() ? game_vars_soft[i] : 0;
    const auto tail_at = kHeaderSize + 2 * n;
    if (!native_tail.empty()) {
        if (out.size() < tail_at + native_tail.size()) out.resize(tail_at + native_tail.size(), 0);
        std::copy(native_tail.begin(), native_tail.end(), out.begin() + static_cast<std::ptrdiff_t>(tail_at));
    }
    return out;
}

std::optional<SaveFile> SaveFile::parse(const std::uint8_t* data, std::size_t size, std::size_t script_buffer_size) {
    const auto n = script_buffer_size;
    if (!data || size < kHeaderSize || n > (size - kHeaderSize) / 2) return std::nullopt;
    SaveFile file;
    file.essentials = Essentials::read(data);
    file.meat = Meat::from_bytes(data + kEssentialsSize);
    file.game_vars.assign(data + kHeaderSize, data + kHeaderSize + n);
    file.game_vars_soft.assign(data + kHeaderSize + n, data + kHeaderSize + 2 * n);
    file.native_tail.assign(data + kHeaderSize + 2 * n, data + size);
    // Trailing zero padding is not part of the tail.
    while (!file.native_tail.empty() && file.native_tail.back() == 0) file.native_tail.pop_back();
    return file;
}

std::string zero_padded(std::int32_t value, int digits) {
    // 0x6117C0: for each of `digits` passes compare against 0, 10, 20, ...
    // (not powers of ten) and prepend "0" when the value is below it. Kept
    // as retail: a 4-digit 2026 prints "2026", but 25 prints "025".
    std::string out;
    for (int i = 0, threshold = 0; i < digits; ++i, threshold += 10)
        if (value < threshold) out += '0';
    return out + std::to_string(value);  // 0x420FD0 "%d"
}

std::string slot_left_text(int slot, const Essentials* essentials, std::string_view empty_text) {
    // 0x62C07B / 0x62C163: "%d" of slot+1, then ". " (0x895508).
    const auto prefix = std::to_string(slot + 1) + ". ";
    if (essentials && essentials->date.year != 0) return prefix + essentials->save_name;
    return prefix + std::string(empty_text);
}

bool date_later(const SystemDate& a, const SystemDate& b) noexcept {
    const std::int16_t x[] = {static_cast<std::int16_t>(a.year), static_cast<std::int16_t>(a.month),
                              static_cast<std::int16_t>(a.day), static_cast<std::int16_t>(a.hour),
                              static_cast<std::int16_t>(a.minute), static_cast<std::int16_t>(a.second)};
    const std::int16_t y[] = {static_cast<std::int16_t>(b.year), static_cast<std::int16_t>(b.month),
                              static_cast<std::int16_t>(b.day), static_cast<std::int16_t>(b.hour),
                              static_cast<std::int16_t>(b.minute), static_cast<std::int16_t>(b.second)};
    for (int i = 0; i < 6; ++i) {
        if (x[i] < y[i]) return false;
        if (x[i] > y[i]) return true;
    }
    return false;  // equal is not later (0x5732E8 setg)
}

int most_recent_slot(const std::array<const Essentials*, kSlotCount>& slots) noexcept {
    SystemDate best{1990, 1, 1, 0, 0, 0};
    int index = -1;
    for (int i = 0; i < kSlotCount; ++i) {
        const auto* e = slots[static_cast<std::size_t>(i)];
        if (!e || !date_later(e->date, best)) continue;
        best = e->date;
        index = i;
    }
    return index;
}

}  // namespace openusm::world::save
