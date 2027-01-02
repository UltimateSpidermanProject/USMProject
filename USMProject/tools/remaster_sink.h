#pragma once

// What the retail HUD drawing functions would show, collected for the
// remastered painter. The viewer's draw_* functions decide everything (which
// box, which text, when); with a sink on the canvas they fill `view` instead
// of drawing the retail panels. Visual layer only.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cwctype>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "remaster_ui_win32.h"
#include "world/control_texts.h"

struct RemasterSink {
    openusm::remaster::Hud view;
    bool venom = false;
    openusm::remaster::Theme boss_theme = openusm::remaster::Theme::Rival;
    const openusm::format::DdsImage* hero_portrait = nullptr;
    const openusm::format::DdsImage* boss_portrait = nullptr;
    const openusm::format::DdsImage* third_portrait = nullptr;
    // Labels of the retail button tokens on the device in use.
    std::vector<std::pair<std::wstring,std::wstring>> buttons;
    std::wstring accept = L"A";
    bool gamepad = false;
    std::wstring last_objective;
    std::vector<std::wstring> log;  // latest texts first
    bool map_left = true;
    float map_space = 0;            // available width beside the map, as a share of the window
    bool retail_subtitle = false;   // the retail box is up, on its own canvas

    // After a hit the lost part stays for kHitMillis, then drains.
    static constexpr std::uint64_t kHitMillis = 450;
    static constexpr float kDrainPerSecond = 0.55f;
    struct Bar { float value = -1, before = 0; std::uint64_t hit = 0, seen = 0; } hero_bar, boss_bar, third_bar;
    std::uint64_t now = 0;

    void start(std::uint64_t tick) {
        view = {};
        map_space = 0;
        now = tick;
    }

    [[nodiscard]] std::wstring text(std::string_view retail) const {
        auto out = openusm::remaster::latin(openusm::world::control_texts(retail,{gamepad,map_left}));
        const auto replace_all = [&](std::wstring_view from, const std::wstring& to) {
            for (auto at = out.find(from); at != std::wstring::npos; at = out.find(from,at+to.size())) out.replace(at,from.size(),to);
        };
        replace_all(L"\\n",L"\n");
        // The tokens become private characters while the case is settled.
        const auto mark = [](std::size_t i) { return std::wstring(1,static_cast<wchar_t>(0xE000+i)); };
        for (std::size_t i = 0; i < buttons.size(); ++i) replace_all(buttons[i].first,mark(i));
        out = openusm::remaster::sentence(std::move(out));
        for (std::size_t i = 0; i < buttons.size(); ++i) replace_all(mark(i),L"["+buttons[i].second+L"]");
        if (out.find(L'*') == std::wstring::npos) highlight(out);
        return out;
    }

    void health(float percent, bool boss) { gauge(percent,boss,false); }
    void third(float percent) { gauge(percent,false,true); }
    float hero_length = 1;  // of his bar: the level's against the longest
    void gauge(float percent, bool boss, bool ally) {
        auto& bar = ally ? third_bar : boss ? boss_bar : hero_bar;
        const float value = std::clamp(percent,0.0f,100.0f)*0.01f;
        if (value < bar.value-0.001f) {
            if (bar.before <= value) bar.before = bar.value;
            bar.hit = now;
        }
        if (now-bar.hit > kHitMillis) bar.before -= kDrainPerSecond*static_cast<float>(std::min<std::uint64_t>(now-bar.seen,100))*0.001f;
        if (bar.before <= value) bar.before = 0;
        bar.seen = now;
        bar.value = value;
        openusm::remaster::Health health;
        health.value = value;
        health.recent = bar.before;
        if (!boss && !ally) health.length = hero_length;
        // Two beats per second and a half, in steps the bar is repainted for.
        if (!boss && value <= 0.30f && value > 0) {
            const auto beat = static_cast<float>(now%900)/900;
            health.pulse = std::round(std::max(0.0f,1-beat*2.4f)*8)/8;
        }
        health.theme = ally ? openusm::remaster::Theme::Spider : boss ? boss_theme : venom ? openusm::remaster::Theme::Venom : openusm::remaster::Theme::Spider;
        health.portrait = ally ? third_portrait : boss ? boss_portrait : hero_portrait;
        (ally ? view.third : boss ? view.boss : view.hero) = std::move(health);
    }

    // An objective stays in its corner; anything else is a tip.
    void hint(std::string_view retail, bool objective) {
        if (retail.empty()) return;
        const auto body = text(retail);
        if (objective) {
            view.objective = openusm::remaster::Note{L"Objetivo",body,{},openusm::remaster::Sign::Goal};
            last_objective = body;
        } else view.tip = openusm::remaster::Tip{L"Consejo",body,openusm::remaster::Sign::Info};
        remember(body);
    }
    void tutorial(std::string_view title, std::string_view body) {
        view.tip = openusm::remaster::Tip{sentence_of(title),text(body),openusm::remaster::Sign::Info};
        remember(view.tip->body);
    }
    void dialog(std::string_view title, std::string_view body, std::string_view left, std::string_view right, bool left_selected,
                bool failure) {
        openusm::remaster::Dialog out;
        out.title = openusm::remaster::latin(title);
        out.body = text(body);
        out.left = openusm::remaster::sentence(openusm::remaster::latin(left));
        out.right = openusm::remaster::sentence(openusm::remaster::latin(right));
        out.left_selected = left_selected;
        out.sign = failure ? openusm::remaster::Sign::Warning : openusm::remaster::Sign::Info;
        view.dialog = std::move(out);
    }
    void race(float hero, float other, std::string_view hero_icon,
              const openusm::format::DdsImage* hero_portrait, const openusm::format::DdsImage* rival_portrait) {
        const bool dark = hero_icon.find("venom") != std::string_view::npos;
        view.track = openusm::remaster::Track{hero,other,theme(dark),hero_portrait,rival_portrait};
    }
    void chase(float progress, float slide, bool dark, const openusm::format::DdsImage* hero,
               const openusm::format::DdsImage* quarry, bool unknown_quarry) {
        view.chase = openusm::remaster::ChaseTrack{progress,slide,theme(dark),hero,quarry,unknown_quarry};
    }

    static std::wstring sentence_of(std::string_view retail) { return openusm::remaster::sentence(openusm::remaster::latin(retail)); }

    void remember(const std::wstring& body) {
        if (!log.empty() && log.front() == body) return;
        log.erase(std::remove(log.begin(),log.end(),body),log.end());
        log.insert(log.begin(),body);
        if (log.size() > 6) log.pop_back();
    }

private:
    static openusm::remaster::Theme theme(bool dark) {
        return dark ? openusm::remaster::Theme::Venom : openusm::remaster::Theme::Spider;
    }
    // The characters' names in yellow, as the design does with key words.
    static void highlight(std::wstring& text) {
        static constexpr std::wstring_view names[]{L"Spider-Man",L"Veneno",L"Venom",L"Rino",L"Escarabajo",L"Electro",L"Duende Verde",
            L"Matanza",L"Lobezno",L"Shocker",L"Johnny Storm",L"Antorcha Humana",L"Nick Furia",L"Mary Jane",L"Marta Plateada",L"Eddie"};
        const auto same = [](wchar_t a, wchar_t b) { return std::towlower(static_cast<wint_t>(a)) == std::towlower(static_cast<wint_t>(b)); };
        const auto letter = [](wchar_t c) { return std::iswalpha(static_cast<wint_t>(c)) || c >= 0xC0; };
        for (const auto name : names)
            for (auto from = text.begin(); ; ) {
                const auto at = std::search(from,text.end(),name.begin(),name.end(),same);
                if (at == text.end()) break;
                const auto start = at-text.begin(), stop = start+static_cast<std::ptrdiff_t>(name.size());
                const bool whole = (at == text.begin() || !letter(*(at-1))) &&
                                   (stop == static_cast<std::ptrdiff_t>(text.size()) || !letter(text[static_cast<std::size_t>(stop)]));
                if (whole) {
                    text.replace(static_cast<std::size_t>(start),name.size(),name);
                    text.insert(static_cast<std::size_t>(stop),1,L'*');
                    text.insert(static_cast<std::size_t>(start),1,L'*');
                }
                from = text.begin()+stop+(whole ? 2 : 0);
            }
    }
};
