#include "world/mission_text.h"

#include <cstdio>
#include <cstring>

#include "world/mission_natives.h"

namespace openusm::world::mission_text {
namespace {

float cell_num(std::uint32_t cell) noexcept {
    float f = 0.0f;
    std::memcpy(&f, &cell, sizeof f);
    return f;
}

}  // namespace

std::string format(std::string_view text, const std::vector<std::uint32_t>& args, const ScriptText& script_text,
                   const CellString& cell_string) {
    std::string out;
    std::size_t next_arg = 0;
    const auto arg = [&]() -> std::uint32_t { return next_arg < args.size() ? args[next_arg++] : (++next_arg, 0u); };
    std::size_t copied = 0;  // first character not yet appended
    std::size_t at = text.find('%');
    while (at != std::string_view::npos) {
        out.append(text.substr(copied, at - copied));
        const char spec = at + 1 < text.size() ? text[at + 1] : '\0';
        char buffer[64];
        switch (spec) {
            case '%': out += '%'; break;
            case 'd':
                std::snprintf(buffer, sizeof buffer, "%d", retail_ftol(cell_num(arg())));  // 0x420FD0 "%d"
                out += buffer;
                break;
            case 'f':
                std::snprintf(buffer, sizeof buffer, "%0.3f", static_cast<double>(cell_num(arg())));  // 0x421090
                out += buffer;
                break;
            case 's':
                if (script_text) out += script_text(retail_ftol(cell_num(arg())));
                else arg();
                break;
            case 'z': {
                const auto cell = arg();
                if (cell_string)
                    if (auto s = cell_string(cell)) out += *s;
                break;
            }
            default: break;  // 0x672DD6: both characters dropped, no argument
        }
        copied = at + 2;
        if (copied >= text.size()) break;  // 0x672DDD `jge`: nothing left to scan
        at = text.find('%', copied);
    }
    if (copied < text.size()) out.append(text.substr(copied));
    return out;
}

std::string expand_newlines(std::string text) {
    // 0x60A3E0: find("\\n", 0); while the position is > 0, write ' ', '\n'
    // over the two characters and search again from pos + 2.
    auto pos = text.find("\\n");
    while (pos != std::string::npos && pos > 0) {
        text[pos] = ' ';
        text[pos + 1] = '\n';
        pos = text.find("\\n", pos + 2);
    }
    return text;
}

std::string mission_text(const std::vector<std::uint32_t>& cells, const ScriptText& script_text,
                         const CellString& cell_string) {
    if (cells.empty()) return {};
    const auto templ = script_text ? script_text(retail_ftol(cell_num(cells[0]))) : std::string{};
    return expand_newlines(format(templ, {cells.begin() + 1, cells.end()}, script_text, cell_string));
}

DialogRequest dialog_request(const std::vector<std::uint32_t>& cells, int dialog_flavor) {
    DialogRequest r;
    const auto at = [&](std::size_t i) { return i < cells.size() ? cell_num(cells[i]) : 0.0f; };
    r.body = retail_ftol(at(0));
    const float b = at(1);
    r.title = r.body == 23 ? kCongratulationsText : retail_ftol(at(2));
    r.yes_no = b == 0.0f;                              // 0x67337E fucompp, `test ah,0x44; jp`
    r.records_hint = b == 1.0f && dialog_flavor == 1;  // 0x6733A8 [0x86F840], +0x9C == 1
    if (cells.size() > 3) r.format_args.assign(cells.begin() + 3, cells.end());
    return r;
}

int dialog_answer(bool yes_no, bool left_selected) noexcept {
    if (!yes_no) return 2;
    return left_selected ? 0 : 1;
}

std::optional<std::int32_t> failure_dialog_body(float num, float game_var_40) noexcept {
    if (game_var_40 == 1.0f || game_var_40 == 2.0f) return std::nullopt;
    return num == -1.0f ? kRetryMissionText : retail_ftol(num);
}

FailureChoice failure_choice(int answer) noexcept {
    return answer == 0 ? FailureChoice::Retry : FailureChoice::QuitToCity;
}

}  // namespace openusm::world::mission_text
