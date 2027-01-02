// NATIVE: immutable mod data. Only the UI thread publishes or changes settings.
#pragma once
#include "mods/mod_library.h"
#include "mods/mod_gameplay.h"
#include "mods/mod_material.h"
#include "format/dds_image.h"
#include "mods/mod_music.h"
#include <memory>
#include <set>

namespace openusm::mods {
using Image=format::DdsImage;
namespace pathfs=std::filesystem;
// All game settings and saves must use the same profile as the launcher and manager.
inline pathfs::path profile_directory(const pathfs::path& base) {
    const auto current = base / "USMProject";
    const auto legacy = base / "OpenUSM";
    std::error_code ec;
    if (pathfs::exists(current, ec) || ec) return current;
    return pathfs::is_directory(legacy, ec) ? legacy : current;
}
using Bytes=std::vector<std::uint8_t>;
struct Bundle {
    Library library;
    struct Gameplay {
        std::string mod_id, target;
        GameplayMenu menu;
    };
    std::vector<Gameplay> gameplay;
    GameplayPlayers players;
    GlbPacks glb; // NATIVE: keyed by pack, mesh and section
    std::shared_ptr<const std::string> remaster_font;
    std::map<std::string,std::shared_ptr<const Image>> images;
    std::map<std::string,std::shared_ptr<const Bytes>> packs;
    std::map<std::string,std::string> tables;
    std::map<std::string,std::shared_ptr<const Image>> previews;
    std::map<std::string,std::pair<pathfs::file_time_type,std::uintmax_t>> stamps;
    std::map<std::string,std::map<unsigned,std::string>> texts;
    std::map<std::uint32_t,std::shared_ptr<const format::WavePcm>> music;
    using Sound=std::pair<std::string,std::shared_ptr<const format::WavePcm>>;
    std::map<std::uint32_t,std::vector<Sound>> sounds;
    std::size_t bytes=0;
    bool textures=false;
    const Image* image(const std::string& kind,std::uint32_t hash,const std::string& pack) const;
};
std::shared_ptr<const Bundle> snapshot();
// Only the thread loading a gallery model sees this selection. It cannot
// publish changes to the active library, player, settings or save file.
class CostumeScope {
    std::shared_ptr<const Bundle> previous;
public:
    bool own_mesh=false;
    CostumeScope(const pathfs::path& game,const std::string& hero,const std::string& id);
    ~CostumeScope();
    CostumeScope(const CostumeScope&)=delete;
    CostumeScope& operator=(const CostumeScope&)=delete;
};
std::shared_ptr<const Bytes> pack_bytes(const std::wstring& path);
std::string to_latin(const std::string& utf8);
Image decode_image(const std::string& data, bool dds, std::size_t budget);
void export_image(const pathfs::path& root, std::uint32_t id, const Image& image);
class Runtime {
    pathfs::path storage;
    bool hidden=true, disabled=false, marked=false;
    std::string edition;
    bool gameplay_probe=false;
    Library scan(const std::string& mode,const State& state,bool recover=false) const;
    unsigned long long poll_at=0, changed_at=0;
    std::size_t signature=0;
public:
    pathfs::path folder, game;
    Library draft;
    std::string message;
    ~Runtime();
    void start(const pathfs::path& root,const std::string& mode,bool invisible,bool safe,bool test_bundle=false);
    bool apply(bool models,bool rescan=true);
    bool changed(unsigned long long now);
    void create(const pathfs::path& test_folder={}); // MODS: optional isolated test library
    void rescan_draft(const std::string& mode);
    void restore();
    void rollback(std::shared_ptr<const Bundle> prior);
};
} // namespace openusm::mods
