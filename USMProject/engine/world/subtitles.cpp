#include "world/subtitles.h"

#include <algorithm>
#include <cctype>
#include <cstring>

#include "format/pc_script.h"
#include "world/mission_natives.h"

namespace openusm::world {

namespace {

std::uint32_t read_u32(const std::uint8_t* p) noexcept {
    std::uint32_t v = 0;
    std::memcpy(&v, p, 4);
    return v;
}

}  // namespace

const char* game_language_name(GameLanguage language) noexcept {
    // 0x937768: globaltext_ENGLISH, _FRENCH, _GERMAN, _SPANISH, _ITALIAN.
    switch (language) {
        case GameLanguage::English: return "ENGLISH";
        case GameLanguage::French: return "FRENCH";
        case GameLanguage::German: return "GERMAN";
        case GameLanguage::Spanish: return "SPANISH";
        case GameLanguage::Italian: return "ITALIAN";
        case GameLanguage::PortugueseBrazil: return "PT-BR";
    }
    return "ENGLISH";
}

const char* game_pack_name(GameLanguage language) noexcept {
    return game_language_name(language == GameLanguage::PortugueseBrazil ? GameLanguage::English : language);
}

std::optional<GameLanguage> parse_game_language(std::string_view name) noexcept {
    for (const auto language : {GameLanguage::English, GameLanguage::French, GameLanguage::German,
                                GameLanguage::Spanish, GameLanguage::Italian, GameLanguage::PortugueseBrazil}) {
        const std::string_view upper = game_language_name(language);
        if (upper.size() != name.size()) continue;
        bool same = true;
        for (std::size_t i = 0; i < name.size() && same; ++i)
            same = std::toupper(static_cast<unsigned char>(name[i])) == upper[i];
        if (same) return language;
    }
    return std::nullopt;
}

SubtitleCue subtitle_cue_from_script(const std::array<float, 6>& args) noexcept {
    // 0x673900: fld [esi+0xC] -> _ftol, fld [esi] -> _ftol; [esi+4], [esi+8],
    // [esi+0x10], [esi+0x14] are pushed as raw float dwords.
    SubtitleCue cue;
    cue.text_id = retail_ftol(args[0]);
    cue.show_at = args[1];
    cue.hide_at = args[2];
    cue.next_text_id = retail_ftol(args[3]);
    cue.next_show_at = args[4];
    cue.next_hide_at = args[5];
    return cue;
}

void Subtitles::init() noexcept {
    initialized_ = true;  // 0x5BC69B
    enabled_ = false;     // 0x5BC6A2
    state_ = State::Idle; // 0x5BC6A8
}

void Subtitles::enable() noexcept {
    enabled_ = true;      // 0x5BC980
    state_ = State::Idle; // 0x5BC987
}

void Subtitles::show(const SubtitleCue& cue) noexcept {
    if (!enabled_) return;  // 0x5BC8CD
    text_id_ = cue.text_id; // 0x5BC8E2 .. 0x5BC914 (set_text)
    cue_ = cue;             // 0x5BC926 .. 0x5BC95D
    timer_ = 0;             // 0x5BC943
    state_ = State::Waiting;// 0x5BC94D
}

void Subtitles::advance(float seconds) noexcept {
    // 0x5C7360: fld timer; fadd dt; fstp timer -- before any test.
    timer_ = static_cast<float>(static_cast<double>(timer_) + static_cast<double>(seconds));
    if (!initialized_ || !enabled_) return;
    if (state_ == State::Waiting) {
        // fcomp [0x9680D0]; test ah,1 (C0: timer < show_at) -> stay.
        if (!(timer_ < cue_.show_at)) state_ = State::Showing;
        return;
    }
    if (state_ != State::Showing || timer_ < cue_.hide_at) return;
    if (cue_.next_text_id != 0) {
        // 0x5C73D7: show(next_id, next_show, next_hide, 0, 0, 0).
        show(SubtitleCue{cue_.next_text_id, cue_.next_show_at, cue_.next_hide_at, 0, 0, 0});
        return;
    }
    state_ = State::Idle;  // 0x5C73E9
}

bool Subtitles::drawn(GameLanguage language) const noexcept {
    // 0x5BC870: enabled, language (0x96B430) != 0, widget, state == 2. The
    // widget exists while the system is initialized (0x5BC711 / 0x5BC850).
    return language != GameLanguage::English && visible();
}

bool Subtitles::visible() const noexcept {
    return initialized_ && enabled_ && state_ == State::Showing;
}

std::optional<std::string> globaltext_entry(const std::uint8_t* data, std::size_t size, std::uint32_t index,
                                            GameLanguage language) {
    if (!data || size < 16) return std::nullopt;
    const std::size_t table = read_u32(data), count = read_u32(data + 4), base = read_u32(data + 8),
                      script_count = read_u32(data + 12);
    if (script_count > count || table < 16 || table > base || base >= size || count > (base - table) / 4 ||
        index >= count)
        return std::nullopt;
    const std::size_t offset = read_u32(data + table + std::size_t{index} * 4);
    if (!offset || offset >= size - base) return std::nullopt;
    const auto* text = reinterpret_cast<const char*>(data + base + offset);
    const auto* end = static_cast<const char*>(std::memchr(text, 0, size - base - offset));
    if (!end) return std::nullopt;
    if (language == GameLanguage::PortugueseBrazil) {
        // Only overlay the known PC table. Keep original tokens, proper names and unknown layouts.
        static constexpr std::wstring_view pt_br[] = {
#include "world/globaltext_pt_br.inl"
        };
        if (count == std::size(pt_br) && count - script_count == kSubtitleTextBase && !pt_br[index].empty()) {
            // Retail fonts use one byte per Latin-1 character.
            std::string result;
            for (const wchar_t ch : pt_br[index]) result += static_cast<char>(ch);
            return result;
        }
    }
    return std::string(text, end);
}

std::optional<std::string> subtitle_text(const std::uint8_t* data, std::size_t size, std::int32_t text_id,
                                         GameLanguage language) {
    if (text_id < 0) return std::nullopt;
    return globaltext_entry(data, size, kSubtitleTextBase + static_cast<std::uint32_t>(text_id), language);
}

namespace {
std::string_view trim_caption(std::string_view value) {
    const auto first = value.find_first_not_of(" \t\r");
    if (first == std::string_view::npos) return {};
    return value.substr(first,value.find_last_not_of(" \t\r")-first+1);
}

std::optional<std::uint32_t> srt_time(std::string_view value) {
    value = trim_caption(value);
    if (value.size() < 12 || value[2] != ':' || value[5] != ':' ||
        (value[8] != ',' && value[8] != '.')) return std::nullopt;
    for (auto i : {0u,1u,3u,4u,6u,7u,9u,10u,11u})
        if (value[i] < '0' || value[i] > '9') return std::nullopt;
    const auto digit = [&](std::size_t i) { return static_cast<unsigned>(value[i]-'0'); };
    const auto two = [&](std::size_t i) { return 10u*digit(i)+digit(i+1); };
    const auto minutes = two(3), seconds = two(6);
    if (minutes >= 60 || seconds >= 60) return std::nullopt;
    return ((two(0)*60+minutes)*60+seconds)*1000+two(9)*10+digit(11);
}
} // namespace

std::vector<TimedCaption> parse_srt(std::string_view file) {
    if (file.substr(0,3) == "\xEF\xBB\xBF") file.remove_prefix(3);
    std::vector<TimedCaption> track;
    TimedCaption cue;
    const auto flush = [&] {
        if (cue.end_ms > cue.start_ms && !cue.text.empty()) track.push_back(std::move(cue));
        cue = {};
    };
    while (!file.empty()) {
        const auto next = file.find('\n');
        const auto line = trim_caption(file.substr(0,next));
        file.remove_prefix(next == std::string_view::npos ? file.size() : next+1);
        if (line.empty()) { flush(); continue; }
        if (!cue.end_ms) {
            const auto arrow = line.find("-->");
            if (arrow == std::string_view::npos) continue; // optional sequence number
            const auto start = srt_time(line.substr(0,arrow)), end = srt_time(line.substr(arrow+3));
            if (start && end && *end > *start) cue = {*start,*end,{}};
        } else {
            if (!cue.text.empty()) cue.text += '\n';
            cue.text += line;
        }
    }
    flush();
    std::stable_sort(track.begin(),track.end(),
        [](const auto& a, const auto& b) { return a.start_ms < b.start_ms; });
    return track;
}

std::string_view caption_at(const std::vector<TimedCaption>& track, double seconds) noexcept {
    const double ms = seconds*1000;
    if (!(ms >= 0)) return {};
    auto next = std::upper_bound(track.begin(),track.end(),ms,
        [](double time, const TimedCaption& cue) { return time < cue.start_ms; });
    while (next != track.begin()) {
        --next;
        if (ms < next->end_ms) return next->text;
    }
    return {};
}

std::string script_path_leaf(std::string_view path) {
    const auto slash = path.find_last_of("\\/");
    if (slash != std::string_view::npos) path.remove_prefix(slash + 1);
    std::string out(path);
    for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::vector<ScriptSubtitleCall> find_script_subtitle_calls(const format::PcScriptExecutable& script) {
    // Bytecode as tools/script_report reads it: PSH (29) num (1) / str (3)
    // literals, BSL (4) with an LFR (10) operand = (library class, slot),
    // BSR (5) script calls.
    constexpr std::uint8_t kBsl = 4, kBsr = 5, kPsh = 29, kArgNum = 1, kArgStr = 3, kArgLfr = 10;
    constexpr std::uint16_t kSubtitleSlot = 414, kDisableSlot = 110;
    std::vector<ScriptSubtitleCall> out;
    for (const auto& function : script.functions) {
        const auto code = format::decode_pc_script_function(script, function);
        if (!code) continue;
        struct Literal { bool number; float value; std::string text; };
        std::vector<Literal> pending;
        std::string last_string;
        std::optional<std::size_t> open;  // index in `out` waiting for its movie
        for (const auto& in : *code) {
            if (in.opcode == kPsh && in.argument_type == kArgNum) {
                const auto bits = (std::uint32_t{in.arguments[0]} << 16) | in.arguments[1];
                float value = 0;
                std::memcpy(&value, &bits, sizeof(value));
                pending.push_back({true, value, {}});
                continue;
            }
            if (in.opcode == kPsh && in.argument_type == kArgStr) {
                const auto i = in.arguments[0];
                std::string text = i < script.strings.size() ? script.strings[i] : std::string{};
                last_string = text;
                pending.push_back({false, 0, std::move(text)});
                continue;
            }
            if (in.opcode == kBsl && in.argument_type == kArgLfr) {
                const auto cls = in.arguments[0], slot = in.arguments[1];
                if (cls == native_slot::kGlobal && slot == kSubtitleSlot && pending.size() >= 6) {
                    std::array<float, 6> args{};
                    bool literal = true;
                    for (std::size_t k = 0; k < 6; ++k) {
                        const auto& l = pending[pending.size() - 6 + k];
                        literal = literal && l.number;
                        args[k] = l.value;
                    }
                    if (literal) {
                        ScriptSubtitleCall call;
                        call.word = in.word;
                        call.cue = subtitle_cue_from_script(args);
                        // The string pushed before the six nums (the cut path).
                        for (std::size_t k = pending.size() - 6; k-- > 0;)
                            if (!pending[k].number) { call.preceding_string = pending[k].text; break; }
                        if (call.preceding_string.empty()) call.preceding_string = last_string;
                        out.push_back(std::move(call));
                        open = out.size() - 1;
                    }
                } else if (cls == native_slot::kGlobal && slot == native_slot::kPlayPrerender && open &&
                           !pending.empty() && !pending.back().number) {
                    out[*open].movie = pending.back().text;
                    open.reset();
                } else if (cls == native_slot::kGlobal && slot == kDisableSlot) {
                    open.reset();
                }
                pending.clear();
                continue;
            }
            if (in.opcode == kBsr) pending.clear();
        }
    }
    return out;
}

}  // namespace openusm::world
