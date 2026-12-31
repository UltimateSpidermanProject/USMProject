#include "world/control_texts.h"

namespace openusm::world {
namespace {

struct Change { std::string_view from, to; };

// A phrase that holds another one comes before it.
constexpr Change kSticks[]{
    {"EL JOYSTICK ANAL\323GICO IZQUIERDO", "LAS TECLAS ~move"},
    {"EL JOYSTICK ANAL\323GICO DERECHO", "EL RAT\323N"},
    {"JOYSTICK ANAL\323GICO IZQUIERDO", "TECLAS ~move"},
    {"JOYSTICK ANAL\323GICO DERECHO", "RAT\323N"},
    {"THE LEFT ANALOG STICK", "THE ~move KEYS"},
    {"THE RIGHT ANALOG STICK", "THE MOUSE"},
    {"THE RIGHT STICK", "THE MOUSE"},
    {"LEFT ANALOG STICK", "~move KEYS"},
    {"RIGHT ANALOG STICK", "MOUSE"},
    {"DU JOYSTICK ANALOGIQUE GAUCHE", "DES TOUCHES ~move"},
    {"LE JOYSTICK ANALOGIQUE GAUCHE", "LES TOUCHES ~move"},
    {"LE JOYSTICK ANALOGIQUE DROIT", "LA SOURIS"},
    {"JOYSTICK ANALOGIQUE GAUCHE", "TOUCHES ~move"},
    {"JOYSTICK ANALOGIQUE DROIT", "SOURIS"},
    {"MIT DEM LINKEN ANALOG-STICK", "MIT DEN TASTEN ~move"},
    {"DEN LINKEN ANALOG-STICK", "DIE TASTEN ~move"},
    {"MIT DEM RECHTEN ANALOG-STICK", "MIT DER MAUS"},
    {"LINKER ANALOG-STICK", "TASTEN ~move"},
    {"RECHTER ANALOG-STICK", "MAUS"},
    {"LA LEVETTA ANALOGICA SINISTRA", "I TASTI ~move"},
    {"LA LEVETTA ANALOGICA DESTRA", "IL MOUSE"},
    {"LEVETTA ANALOGICA SINISTRA", "TASTI ~move"},
    {"LEVETTA ANALOGICA DESTRA", "MOUSE"},
};
constexpr Change kButtons[]{
    {"BOT\323N R3", "BOT\323N ~r3"},
    {"BOT\323N SELECT", "BOT\323N ~select"},
    {"PULSA START", "PULSA ~start"},
    {"R3 BUTTON", "~r3 BUTTON"},
    {"SELECT BUTTON", "~select BUTTON"},
    {"PRESS START BUTTON", "PRESS ~start"},
    {"TOUCHE R3", "TOUCHE ~r3"},
    {"TOUCHE SELECT", "TOUCHE ~select"},
    {"APPUIE SUR START", "APPUIE SUR ~start"},
    {"R3-TASTE", "TASTE ~r3"},
    {"SELECT-TASTE", "TASTE ~select"},
    {"START-TASTE", "TASTE ~start"},
    {"PREMI R3", "PREMI ~r3"},
    {"TASTO SELECT", "TASTO ~select"},
    {"TASTO START", "TASTO ~start"},
};
constexpr Change kMapSide[]{
    {"ESQUINA INFERIOR DERECHA", "ESQUINA INFERIOR IZQUIERDA"},
    {"LOWER RIGHT", "LOWER LEFT"},
    {"CANTO INFERIOR DIREITO", "CANTO INFERIOR ESQUERDO"},
    {"COIN INFERIEUR DROIT", "COIN INFERIEUR GAUCHE"},
    {"ANGOLO IN BASSO A DESTRA", "ANGOLO IN BASSO A SINISTRA"},
    {"UNTEREN RECHTEN", "UNTEREN LINKEN"},
};

template <std::size_t N>
void apply(std::string& text, const Change (&changes)[N]) {
    for (const auto& change : changes)
        for (auto at = text.find(change.from); at != std::string::npos; at = text.find(change.from, at + change.to.size()))
            text.replace(at, change.from.size(), change.to);
}

}  // namespace

std::string control_texts(std::string_view text, const ControlTextOptions& options) {
    std::string out(text);
    if (!options.gamepad) apply(out, kSticks);
    apply(out, kButtons);
    if (options.map_left) apply(out, kMapSide);
    return out;
}

}  // namespace openusm::world
