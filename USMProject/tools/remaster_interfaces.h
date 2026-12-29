#pragma once

// The interfaces of the Remaster edition a player may put back to the retail
// one, each on its own (Options > Interfaces). NATIVE: retail has no such page.
// Names are Latin-1 capitals like the other rows of the viewer; the texts are
// Spanish keys of ui_language_table.inl.

#include <array>
#include <cstddef>
#include <ostream>
#include <string_view>

namespace openusm::remaster {

enum class Part : unsigned {
    Menus,      // title, main menu, options, profiles, missions, credits, and the city behind them
    Pause,      // the pause and its own pages
    Gallery,    // the unlockables, from the main menu or the pause
    Loading,    // the loading page and the shadow between screens, which waits for it
    Hero,       // his health bar and the ally's under it
    Boss,
    Minimap,
    Map,        // the whole city's (M)
    Messages,   // objective, tips and questions
    Markers,    // timer, score, pursuit, chase and race
    Subtitles,
    Count
};

struct PartInfo {
    const char* key;      // in graphics.txt
    const char* name;
    const wchar_t* help;  // new options page
    const char* hint;     // original options page
};
inline constexpr std::array<PartInfo,static_cast<std::size_t>(Part::Count)> kParts{{
    {"ui_menus","MEN\xDAS Y OPCIONES",
     L"Portada, *men\u00fa principal*, opciones, perfiles y cr\u00e9ditos. Con *Original* se va tambi\u00e9n la ciudad del fondo.",
     "PORTADA, MEN\xDA PRINCIPAL, OPCIONES, PERFILES Y CR\xC9" "DITOS"},
    {"ui_pause","MEN\xDA DE PAUSA",
     L"La *pausa* y sus p\u00e1ginas: objetivos, mensajes, guardar y cargar.",
     "LA PAUSA, LOS OBJETIVOS, LOS MENSAJES, GUARDAR Y CARGAR"},
    {"ui_gallery","DESBLOQUEABLES",
     L"Personajes, *trajes*, portadas, lugares e ilustraciones.",
     "PERSONAJES, TRAJES, PORTADAS, LUGARES E ILUSTRACIONES"},
    {"ui_loading","PANTALLAS DE CARGA",
     L"La *pantalla de carga* y la *sombra* que pasa entre una pantalla y otra.",
     "LA PANTALLA DE CARGA Y LA SOMBRA ENTRE PANTALLAS"},
    {"ui_hero","VIDA DEL H\xC9ROE",
     L"La *barra de vida* de tu personaje y la del aliado que lo acompa\u00f1a.",
     "LA BARRA DE VIDA DE TU PERSONAJE Y LA DEL ALIADO"},
    {"ui_boss","VIDA DE LOS JEFES",
     L"La barra de vida de los *jefes*, arriba a la derecha.",
     "LA BARRA DE VIDA DE LOS JEFES"},
    {"ui_minimap","MINIMAPA",
     L"El *mapa peque\u00f1o* de la esquina y sus iconos.",
     "EL MAPA PEQUE\xD1O DE LA ESQUINA Y SUS ICONOS"},
    {"ui_map","MAPA DE LA CIUDAD",
     L"El *mapa grande* que se abre con la tecla del mapa, sus filtros y su reloj.",
     "EL MAPA GRANDE QUE SE ABRE CON LA TECLA DEL MAPA"},
    {"ui_messages","AVISOS Y DI\xC1LOGOS",
     L"Objetivo, *consejos* y preguntas. En la versi\u00f3n *Original*, los consejos *detienen el juego* hasta que los cierras.",
     "OBJETIVO, CONSEJOS Y PREGUNTAS. LOS ORIGINALES DETIENEN EL JUEGO"},
    {"ui_markers","TIEMPO, PUNTOS Y CARRERAS",
     L"El *reloj* de las misiones, los puntos, las persecuciones y las *carreras*.",
     "EL RELOJ, LOS PUNTOS, LAS PERSECUCIONES Y LAS CARRERAS"},
    {"ui_subtitles","DISE\xD1O DE SUBT\xCDTULOS",
     L"C\u00f3mo se dibujan los *subt\u00edtulos* del juego y de las escenas. Los v\u00eddeos llevan siempre los originales.",
     "C\xD3MO SE DIBUJAN LOS SUBT\xCDTULOS DEL JUEGO Y LAS ESCENAS"}}};

struct Interfaces {
    static constexpr unsigned kAll = (1u << static_cast<unsigned>(Part::Count))-1;
    unsigned bits = kAll;    // set: the new one
    unsigned named = 0;      // read from the file one by one

    [[nodiscard]] constexpr bool on(Part part) const { return (bits >> static_cast<unsigned>(part) & 1u) != 0; }
    [[nodiscard]] constexpr bool any() const { return bits != 0; }
    [[nodiscard]] constexpr bool all() const { return bits == kAll; }
    constexpr void set(Part part, bool is_new) {
        const auto bit = 1u << static_cast<unsigned>(part);
        bits = is_new ? bits | bit : bits & ~bit;
    }
    // `remaster_ui` was the only switch: files with it alone read as all or none.
    // Older programs still find it.
    void write(std::ostream& out) const {
        out << "remaster_ui " << (any() ? 1 : 0) << '\n';
        for (std::size_t i = 0; i < kParts.size(); ++i) out << kParts[i].key << ' ' << (on(static_cast<Part>(i)) ? 1 : 0) << '\n';
    }
    // True when the key is one of these. In any order. `old_switch` false: that key is passed over.
    bool read(std::string_view key, unsigned value, bool old_switch = true) {
        if (key == "remaster_ui") {
            if (old_switch && value <= 1) bits = (bits & named) | (value ? kAll & ~named : 0u);
            return true;
        }
        for (std::size_t i = 0; i < kParts.size(); ++i)
            if (key == kParts[i].key) {
                if (value <= 1) {
                    set(static_cast<Part>(i),value == 1);
                    named |= 1u << i;
                }
                return true;
            }
        return false;
    }
};

}  // namespace openusm::remaster
