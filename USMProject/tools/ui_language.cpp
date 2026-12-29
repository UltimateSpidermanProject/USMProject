#include "ui_language.h"

#include <array>
#include <atomic>
#include <unordered_map>
#include <vector>

namespace openusm::ui {
namespace {

struct Wide { const wchar_t* text[6]; };
struct Narrow { const char* text[6]; };
#include "ui_language_table.inl"

std::atomic<world::GameLanguage> chosen{world::GameLanguage::Spanish};

std::size_t column() noexcept {
    switch (chosen.load(std::memory_order_relaxed)) {
        case world::GameLanguage::English: return 1;
        case world::GameLanguage::French: return 2;
        case world::GameLanguage::German: return 3;
        case world::GameLanguage::Italian: return 4;
        case world::GameLanguage::PortugueseBrazil: return 5;
        default: return 0;
    }
}

// Rows with a '%' take whatever stands there from the sentence.
struct Pattern { std::vector<std::wstring> parts; const Wide* row; };

std::vector<std::wstring> split(const std::wstring& text) {
    std::vector<std::wstring> out(1);
    for (const auto c : text) {
        if (c == L'%') out.emplace_back();
        else out.back() += c;
    }
    return out;
}

const std::unordered_map<std::wstring,const Wide*>& pages() {
    static const auto map = [] {
        std::unordered_map<std::wstring,const Wide*> out;
        for (const auto& row : kPages) out.emplace(row.text[0],&row);
        return out;
    }();
    return map;
}

const std::vector<Pattern>& patterns() {
    static const auto list = [] {
        std::vector<Pattern> out;
        for (const auto& row : kPages)
            if (auto parts = split(row.text[0]); parts.size() > 1) out.push_back({std::move(parts),&row});
        return out;
    }();
    return list;
}

// What the gaps of a pattern hold in `text`, or nothing when it is another sentence.
bool match(const Pattern& pattern, const std::wstring& text, std::vector<std::wstring>& gaps) {
    const auto& parts = pattern.parts;
    if (text.compare(0,parts.front().size(),parts.front()) != 0) return false;
    std::size_t at = parts.front().size();
    gaps.clear();
    for (std::size_t i = 1; i < parts.size(); ++i) {
        const bool last = i+1 == parts.size();
        if (last && text.size() < at+parts[i].size()) return false;
        const auto next = last ? text.size()-parts[i].size() : text.find(parts[i],at);
        if (next == std::wstring::npos || text.compare(next,parts[i].size(),parts[i]) != 0) return false;
        gaps.push_back(text.substr(at,next-at));
        at = next+parts[i].size();
    }
    return true;
}

const std::unordered_map<std::string,const Narrow*>& menus() {
    static const auto map = [] {
        std::unordered_map<std::string,const Narrow*> out;
        for (const auto& row : kMenus) out.emplace(row.text[0],&row);
        return out;
    }();
    return map;
}

std::string menu_word(const std::string& spanish, std::size_t to) {
    const auto found = menus().find(spanish);
    return found == menus().end() ? spanish : std::string(found->second->text[to]);
}

}  // namespace

void set_language(world::GameLanguage language) noexcept { chosen.store(language,std::memory_order_relaxed); }
world::GameLanguage language() noexcept { return chosen.load(std::memory_order_relaxed); }

std::wstring tr(const std::wstring& spanish) {
    const auto to = column();
    // The PC text packs contain two console memory-card prompts. Only replace
    // those prompts, leaving mod-authored messages and other trademarks alone.
    if (spanish.find(L"PlayStation~registered2")!=std::wstring::npos) {
        if (spanish.find(L"ULTIMATE")!=std::wstring::npos) {
            static const Wide empty{{L"No hay partidas guardadas.",L"No saved games found.",L"Aucune partie sauvegard\u00e9e.",L"Keine Spielst\u00e4nde gefunden.",L"Nessun salvataggio trovato.",L"Nenhum jogo salvo encontrado."}};
            static const Wide full{{L"No hay espacio suficiente para guardar.",L"Not enough disk space to save.",L"Espace disque insuffisant pour sauvegarder.",L"Nicht genug Speicherplatz zum Speichern.",L"Spazio su disco insufficiente per salvare.",L"Não há espaço em disco para salvar."}};
            for (auto prefix : {L"NO HAY DATOS",L"NO ULTIMATE",L"PAS DE DONNEES",L"KEINE GESPEICHERTEN",L"NESSUN DATO"})
                if (spanish.find(prefix)!=std::wstring::npos) return empty.text[to];
            for (auto prefix : {L"NO HAY ESPACIO",L"INSUFFICIENT",L"ESPACE INSUFFISANT",L"UNGEN\u00dcGEND",L"SPAZIO INSUFFICIENTE"})
                if (spanish.find(prefix)!=std::wstring::npos) return full.text[to];
        }
        auto t = spanish;
        for (auto pos=t.find(L"~registered"); pos!=std::wstring::npos; pos=t.find(L"~registered"))
            t.replace(pos,11,L"\u00ae");
        return t;
    }
    if (!to || spanish.empty()) return spanish;
    if (const auto found = pages().find(spanish); found != pages().end()) return found->second->text[to];
    std::vector<std::wstring> gaps;
    for (const auto& pattern : patterns()) {
        if (!match(pattern,spanish,gaps)) continue;
        const auto parts = split(pattern.row->text[to]);
        std::wstring out = parts.front();
        for (std::size_t i = 1; i < parts.size(); ++i) out += (i <= gaps.size() ? tr(gaps[i-1]) : std::wstring{})+parts[i];
        return out;
    }
    return spanish;
}

std::string tr_menu(const std::string& spanish) {
    const auto to = column();
    if (!to || spanish.empty()) return spanish;
    // Keep a mod author's costume name verbatim after the localized notice.
    constexpr char wearing[] = "Equipado - ";
    if (spanish.rfind(wearing,0) == 0)
        return menu_word("Traje equipado",to)+" - "+spanish.substr(sizeof(wearing)-1);
    if (const auto whole = menu_word(spanish,to); whole != spanish) return whole;
    const auto gap = spanish.find("   ");
    if (gap == std::string::npos) return spanish;
    const auto value = spanish.find_first_not_of(' ',gap);
    if (value == std::string::npos) return spanish;
    return menu_word(spanish.substr(0,gap),to)+spanish.substr(gap,value-gap)+menu_word(spanish.substr(value),to);
}

}  // namespace openusm::ui
