// Remaster settings shared by the graphics menu, graphics.txt and command line.
#pragma once

#include <algorithm>
#include <array>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace resource_settings {
enum Id : std::size_t {
    MenuCity, MenuFps, PauseFps, BackgroundFps, AutoHeight, VolumetricFog,
    ShadowBlur, FullBloom, SceneryMb, UploadMb, ReleaseOnMenu, Count
};

struct Control {
    const char* key;
    const wchar_t* flag;
    const wchar_t* disable_flag; // a toggle when present
    const char* label;
    const char* help;
    unsigned initial;
    unsigned migrated;
    std::vector<unsigned> choices;
    const char* unit;

    bool allows(std::size_t value) const {
        return std::find(choices.begin(),choices.end(),value) != choices.end();
    }
};

inline const std::array<Control,Count> controls{{
    {"menu_city",L"--menu-city",L"--no-menu-city","CIUDAD 3D EN EL MEN\332",
     "MUESTRA LA CIUDAD EN VIVO O EL FONDO 2D",1,0,{0,1},""},
    {"menu_fps",L"--menu-fps",nullptr,"FPS DEL MEN\332",
     "LIMITA LOS FPS AL NAVEGAR POR EL MEN\332",144,30,{30,60,90,120,144},""},
    {"pause_fps",L"--pause-fps",nullptr,"FPS EN PAUSA",
     "LIMITA LOS FPS CON EL JUEGO EN PAUSA",144,30,{30,60,90,120,144},""},
    {"background_fps",L"--background-fps",nullptr,"FPS EN SEGUNDO PLANO",
     "LIMITA LOS FPS AL USAR OTRA VENTANA",60,20,{15,20,30,60,120,144},""},
    {"auto_height",L"--auto-height",nullptr,"TOPE DE ESCALADO AUTO.",
     "ALTURA INTERNA OBJETIVO CON ESCALADO AUTOM\301TICO",0,720,{0,540,720,900,1080,1440},"p"},
    {"volumetric_fog",L"--volumetric-fog",L"--no-volumetric-fog","NIEBLA VOLUM\311TRICA",
     "ILUMINA LA NIEBLA ENTRE LOS EDIFICIOS",1,0,{0,1},""},
    {"shadow_blur",L"--shadow-blur",L"--no-shadow-blur","SUAVIZAR SOMBRAS",
     "SUAVIZA LOS BORDES DE LAS SOMBRAS",1,0,{0,1},""},
    {"full_bloom",L"--full-bloom",L"--no-full-bloom","RESPLANDOR EXTENDIDO",
     "EXTIENDE EL HALO ALREDEDOR DE LAS LUCES",1,0,{0,1},""},
    {"scenery_mb",L"--scenery-mb",nullptr,"MEMORIA DE ESCENARIO",
     "MEMORIA OBJETIVO PARA BARRIOS LEJANOS",0,128,{0,128,256,512,1024,1536}," MiB"},
    {"upload_mb",L"--upload-mb",nullptr,"SUBIDA DE TEXTURAS",
     "TEXTURAS A PRECARGAR POR CUADRO AL DESPLAZARSE",4,2,{1,2,4,8}," MiB"},
    {"release_on_menu",L"--release-on-menu",L"--no-release-on-menu","LIBERAR MEMORIA AL SALIR",
     "LIBERA LA ESCENA AL VOLVER AL MEN\332 PRINCIPAL",0,1,{0,1},""},
}};

struct Settings {
    std::array<std::optional<unsigned>,Count> values{};

    unsigned operator[](std::size_t id) const { return values[id].value_or(controls[id].initial); }

    std::string label(std::size_t id) const {
        const auto& control = controls[id];
        const auto value = (*this)[id];
        std::string text = std::string(control.label)+"   ";
        if (control.disable_flag) return text+(value ? "S\xCD" : "NO");
        if (!value) return text+"AUTOM\xC1TICO";
        return text+std::to_string(value)+control.unit;
    }

    void adjust(std::size_t id, int direction) {
        const auto& steps = controls[id].choices;
        const auto at = static_cast<std::size_t>(std::find(steps.begin(),steps.end(),(*this)[id])-steps.begin());
        values[id] = steps[(at+(direction < 0 ? steps.size()-1 : 1))%steps.size()];
    }

    template<class ReadNumber>
    bool parse(const std::wstring& key, ReadNumber read_number) {
        for (std::size_t i = 0; i < Count; ++i) {
            const auto& c = controls[i];
            if (key == c.flag) {
                const auto input = c.disable_flag ? 1u : read_number();
                if (!c.allows(input)) throw std::runtime_error(std::string("Invalid value for ")+c.key);
                values[i] = static_cast<unsigned>(input);
                return true;
            }
            if (c.disable_flag && key == c.disable_flag) {
                values[i] = 0;
                return true;
            }
        }
        return false;
    }

    bool read(const std::string& key, unsigned value) {
        for (std::size_t i = 0; i < Count; ++i) {
            if (key != controls[i].key) continue;
            if (!values[i] && controls[i].allows(value)) values[i] = value;
            return true;
        }
        return false;
    }

    void migrate() {
        // Explicit flags and per-setting preferences take precedence over the old bundle.
        for (std::size_t i = 0; i < Count; ++i)
            if (!values[i]) values[i] = controls[i].migrated;
    }

    void write(std::ostream& out) const {
        for (std::size_t i = 0; i < Count; ++i)
            out << controls[i].key << ' ' << (*this)[i] << '\n';
    }
};
}  // namespace resource_settings
