// NATIVE: synthetic fixtures, never write user data.
#include "test_harness.h"
#include <stdexcept>
#include "mods/mod_manifest.h"
#include "core/retail_string_hash.h"

namespace {
using namespace openusm::mods;
std::string sample(const std::string& id="autor.azul", const std::string& extra="") {
    return R"({"format":1,"name":"Cielo","id":")"+id+R"(","type":"texture","author":"A","version":"1",)"+
        extra+R"("changes":[{"kind":"texture","target":"Sky","file":"img/test.png"}]})";
}
bool invalid(const std::string& text, const std::string& prefix="mod.json:") {
    try { (void)parse_manifest(text); }
    catch (const std::runtime_error& e) { return std::string(e.what()).find(prefix)==0; }
    return false;
}
OPENUSM_TEST(ModsManifest, unicode_and_hash) {
    auto m=parse_manifest(sample("autor.luz",R"("description":{"es":"¡Acci\u00f3n! \uD83C\uDF08","fr":"été"},)"));
    CHECK_EQ(m.describe("it"),"¡Acción! 🌈");
    CHECK_EQ(m.describe("fr"),"été");
    CHECK_EQ(m.changes.at(0).hash,openusm::retail_hash("sky"));
    CHECK_EQ(resource_hash("0x1234ABCD"),0x1234abcdu);
    CHECK_EQ(pack_key("Game.PCPACK"),"game");
}
OPENUSM_TEST(ModsManifest, malformed) {
    const auto text=sample();
    CHECK_FALSE(invalid(text));
    for (std::size_t i=0; i<text.size(); ++i) CHECK(invalid(text.substr(0,i)));
    CHECK(invalid("{\n\"id\":1,\n\"\\u0069d\":2}","mod.json:3:"));
    CHECK(invalid(sample("Bad")));
    CHECK(invalid(sample("a",R"("description":"\uD800!",)")));
    CHECK(invalid(sample("a","\"description\":\"\xc0\x80\",")));
    CHECK(invalid(sample("a","\"tags\":"+std::string(42,'[')+std::string(42,']')+",")));
    for (const auto* token : {"1.","01","1E","--1","true,",R"("\uDC00")","null true","[0,]","{\"a\":1,}"}) {
        bool bad=false;
        try { (void)parse_json(token,"probe"); } catch (const std::runtime_error&) { bad=true; }
        CHECK(bad);
    }
}
OPENUSM_TEST(ModsManifest, data_only) {
    CHECK(safe_relative("v1.2/azúl.png"));
    for (auto path : {"..","/etc/file","../x.png","a/../b","a\\..\\b","C:img.png","\\\\servidor\\p",
                      "prn.txt","Lpt1.png","a/NUL .png","a./b","a:b.png","a//b","a/","COM².ini"})
        CHECK_FALSE(safe_relative(path));
    for (const std::string file : {"x.bat","x.dll","x.png.exe","NUL.png","../x.png"}) {
        auto s=sample();
        s.replace(s.find("img/test.png"),12,file);
        CHECK(invalid(s));
    }
}
OPENUSM_TEST(ModsManifest, mutations) {
    const auto s=sample();
    unsigned accepted=0, rejected=0;
    std::uint32_t seed=17;
    for (int i=0; i<2000; ++i) {
        seed=1664525u*seed+1013904223u;
        auto data=s;
        data[seed%s.size()]^=static_cast<char>((seed>>24)|1u);
        if (invalid(data)) ++rejected;
        else ++accepted;
    }
    CHECK(accepted>0 && rejected>0);
}
} // namespace

#include "mods/mod_library.h"
#include "mods/mod_conflicts.h"
#include <chrono>
#include <fstream>
namespace {
namespace fs=std::filesystem;
struct Sandbox {
    // Windows can return an 8.3 alias for TEMP. Resolve only the system
    // directory, so the library still checks every link in the test tree.
    fs::path root=fs::canonical(fs::temp_directory_path())/
        ("ousm-mods-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Sandbox() { if (!fs::create_directory(root)) throw std::runtime_error("test directory unavailable"); }
    ~Sandbox() { std::error_code ec; fs::remove_all(root,ec); }
    void add(const std::string& name, const std::string& data) const {
        const auto dir=root/name;
        fs::create_directories(dir/"img");
        std::ofstream(dir/"mod.json")<<data;
        std::ofstream(dir/"img/test.png")<<"synthetic";
    }
};
Entry enabled(const std::string& id, const std::string& extra="") {
    Entry e;
    e.mod=parse_manifest(sample(id,extra));
    e.requested=true;
    return e;
}
bool has(const Entry& e, Level level) {
    for (const auto& issue : e.findings) if (issue.level==level) return true;
    return false;
}
OPENUSM_TEST(ModsLibrary, settings_and_hidden) {
    Sandbox dir;
    auto storage=dir.root/"profile";
    State s{{"a","b"},{"b"},true};
    save_state(storage,s,true);
    mark_running(storage,true,true);
    CHECK_FALSE(fs::exists(storage));
    save_state(storage,s,false);
    save_state(storage,s,false);
    const auto loaded=load_state(storage);
    CHECK(loaded.order==s.order && loaded.enabled==s.enabled && loaded.editing);
    mark_running(storage,true,false);
    CHECK(previous_crash(storage));
    mark_running(storage,false,false);
    CHECK_FALSE(previous_crash(storage));
}
OPENUSM_TEST(ModsLibrary, damaged_and_missing) {
    Sandbox dir;
    dir.add("a",sample("a"));
    dir.add("b",sample("b"));
    dir.add("c","{");
    dir.add("_source","ignored");
    fs::remove(dir.root/"b/img/test.png");
    State s{{},{"a","b","c"},false};
    auto lib=discover(dir.root,"original",s);
    CHECK_EQ(lib.entries.size(),3u);
    CHECK(lib.entries[0].active());
    CHECK(lib.entries[1].broken() && lib.entries[2].broken());
    CHECK_FALSE(discover(dir.root,"original",s,true).entries[0].active());
}
OPENUSM_TEST(ModsLibrary, development_examples_are_excluded_by_manifest_id) {
    Sandbox dir;
    dir.add("from_old_release",sample("example_mod_menu"));
    dir.add("other_mod",sample("author.custom"));
    const State state{{},{"example_mod_menu","author.custom"},false};
    for (const char* edition : {"original","remaster"}) {
        const auto filtered=discover(dir.root,edition,state,false,{},{"example_mod_menu"});
        CHECK_EQ(filtered.entries.size(),1u);
        CHECK_EQ(filtered.entries[0].mod.id,"author.custom");
        CHECK(filtered.entries[0].active());
    }
    CHECK_EQ(discover(dir.root,"original",state).entries.size(),2u);
    CHECK(fs::is_regular_file(dir.root/"from_old_release/mod.json"));
}
OPENUSM_TEST(ModsLibrary, links_and_limits) {
    Sandbox dir;
    dir.add("a",sample("a"));
    auto mod=dir.root/"a";
    CHECK_EQ(read_data(mod,"img/test.png",9),"synthetic");
    bool rejected=false;
    try { read_data(mod,"img/test.png",8); } catch (const std::exception&) { rejected=true; }
    CHECK(rejected);
    std::ofstream(dir.root/"outside")<<"not mod data";
    std::error_code ec;
    fs::create_symlink(dir.root/"outside",mod/"link",ec);
    if (!ec) {
        rejected=false;
        try { read_data(mod,"link",100); } catch (const std::exception&) { rejected=true; }
        CHECK(rejected);
    }
}
OPENUSM_TEST(ModsLibrary, dependency_order) {
    Library lib;
    lib.entries={enabled("a",R"("requires":["b"],)"),enabled("b",R"("load_after":["c"],)"),enabled("c")};
    lib.resolve();
    CHECK_EQ(lib.entries[0].mod.id,"c");
    CHECK_EQ(lib.entries[2].mod.id,"a");
    CHECK(lib.entries[2].active());
    lib.entries[1].requested=false;
    lib.resolve();
    CHECK(lib.entries[2].broken());
    lib.entries.erase(lib.entries.begin()+1);
    lib.resolve();
    CHECK(lib.entries[1].broken());
}
OPENUSM_TEST(ModsLibrary, cycles) {
    Library lib;
    lib.entries={enabled("a",R"("requires":["b"],)"),enabled("b",R"("load_after":["a"],)"),enabled("c")};
    lib.resolve();
    CHECK(lib.entries[0].broken() && lib.entries[1].broken() && lib.entries[2].active());
}
OPENUSM_TEST(ModsLibrary, duplicates_and_edition) {
    Library lib;
    lib.edition="original";
    lib.entries={enabled("a"),enabled("a"),enabled("c",R"("editions":["remaster"],)")};
    lib.resolve();
    for (const auto& e : lib.entries) CHECK(e.broken());
}
OPENUSM_TEST(ModsLibrary, incompatible) {
    Library lib;
    lib.entries={enabled("a"),enabled("b",R"("incompatible":["a"],)")};
    lib.resolve();
    CHECK(lib.entries[0].broken() && lib.entries[1].broken());
    lib.entries[1].requested=false;
    lib.resolve();
    CHECK(lib.entries[0].active());
}
OPENUSM_TEST(ModsConflicts, same_destination_and_order) {
    Library lib;
    lib.entries={enabled("a"),enabled("b")};
    auto& c=lib.entries[1].mod.changes[0];
    c.target="0x0001f777";
    c.hash=resource_hash(c.target);
    CHECK_EQ(c.hash,openusm::retail_hash("sky"));
    lib.resolve();
    CHECK(has(lib.entries[0],Level::conflict));
    const Entry* owner=nullptr;
    CHECK(lib.lookup("texture",openusm::retail_hash("sky"),"a",&owner));
    CHECK_EQ(owner->mod.id,"b");
    lib.move(1,-1);
    lib.resolve();
    CHECK(lib.lookup("texture",openusm::retail_hash("sky"),"a",&owner));
    CHECK_EQ(owner->mod.id,"a");
}
OPENUSM_TEST(ModsConflicts, scope_and_pack) {
    Library lib;
    lib.entries={enabled("a"),enabled("b")};
    lib.entries[1].mod.changes[0].pack="game";
    lib.resolve();
    CHECK(has(lib.entries[0],Level::conflict));
    lib.entries[0].mod.changes[0].pack="other";
    lib.resolve();
    CHECK_FALSE(has(lib.entries[0],Level::conflict));
    lib.entries[0].mod.changes[0].pack="game";
    lib.entries[1].mod.changes[0].kind="pack";
    lib.resolve();
    CHECK(has(lib.entries[0],Level::conflict));
    CHECK_FALSE(lib.lookup("texture",openusm::retail_hash("sky"),"Game.PCPACK"));
    lib.move(1,-1);
    lib.resolve();
    CHECK(lib.lookup("texture",openusm::retail_hash("sky"),"Game.PCPACK"));
}
OPENUSM_TEST(ModsConflicts, duplicate_change_and_unknown_target) {
    Library lib;
    lib.entries={enabled("a")};
    auto& list=lib.entries[0].mod.changes;
    list.push_back(list.front());
    lib.resolve([](const Change&){return false;});
    CHECK_EQ(lib.entries[0].findings.size(),3u);
    CHECK(has(lib.entries[0],Level::warning) && lib.entries[0].active());
}
} // namespace

#include "mods/mod_model.h"
#include <cstdlib>
namespace {
openusm::mods::Blob test_blob(const fs::path& p) {
    std::ifstream f(p,std::ios::binary);
    CHECK(f.good());
    return {std::istreambuf_iterator<char>(f),std::istreambuf_iterator<char>()};
}
#include "mods_fixtures.h"
std::string example_glb(bool bones) {
    const auto* bytes=bones?example_rigged_model:example_model;
    return {reinterpret_cast<const char*>(bytes),bones?sizeof(example_rigged_model):sizeof(example_model)};
}
OPENUSM_TEST(ModsModel, rigged_and_rigid) {
    for (const bool bones : {false,true}) {
        const auto parsed=parse_glb(example_glb(bones));
        CHECK_EQ(parsed.pieces.size(),1u);
        CHECK_EQ(parsed.pieces.front().palette.size(),bones?15u:0u);
        CHECK(!parsed.pieces.front().indices.empty());
    }
}
OPENUSM_TEST(ModsModel, truncated_and_mutated) {
    auto src=example_glb(true);
    const auto rejects=[](std::string_view s) {
        try { (void)parse_glb(s); } catch (const std::runtime_error&) { return true; }
        return false;
    };
    for (std::size_t i=0;i<src.size();i+=103) CHECK(rejects(std::string_view(src).substr(0,i)));
    unsigned ok=0,bad=0;
    std::uint32_t seed=53;
    for (unsigned i=0;i<300;++i) {
        seed=seed*1664525+1013904223;
        auto copy=src;
        copy[seed%copy.size()]^=static_cast<char>(seed>>24);
        if (rejects(copy)) ++bad;
        else ++ok;
    }
    CHECK(ok>0 && bad>0);
    src.replace(src.find("TEXCOORD_0"),10,"BAD_UV0000");
    CHECK(rejects(src));
}
OPENUSM_TEST(ModsModelCorpus, donor_readback) {
    const auto* packs=std::getenv("OPENUSM_CORPUS");
    if (!packs) SKIP_AT("needs OPENUSM_CORPUS");
    const auto game=test_blob(fs::path(packs)/"GAME.PCPACK");
    for (const bool bones : {false,true}) {
        auto pack=test_blob(fs::path(packs)/(bones?"ULTIMATE_SPIDERMAN.PCPACK":"CITY_ARENA.PCPACK"));
        auto parsed=parse_glb(example_glb(bones));
        const auto size=pack.size();
        const auto target=openusm::retail_hash(bones?"ultimate_spiderman000":"mailboxa000");
        patch_mesh(pack,target,parsed,game);
        CHECK(pack.size()>size);
        if (bones) {
            parsed.joint_names.at(0)="no_such_bone";
            bool rejected=false;
            try { patch_mesh(pack,target,parsed,game); } catch (const std::runtime_error&) { rejected=true; }
            CHECK(rejected);
        }
    }
}
}

// NATIVE: wardrobe registration is distinct from applying a replacement.
#include "test_mods_material.inl" // NATIVE: GLB material regression tests
#include "mods/mod_music.h"
namespace {
std::string wardrobe_skin(const std::string& id,const std::string& extra="") {
    return R"({"format":1,"type":"skin","author":"A","name":"Test","version":"1","id":")"+id+
        R"(",)"+extra+R"("changes":[{"kind":"texture","target":"US_BODY_HIGH","file":"img/test.png"}]})";
}
OPENUSM_TEST(ModsManifest, hero_variants_and_direct_replacements) {
    const auto skin=parse_manifest(wardrobe_skin("a"));
    CHECK_EQ(skin.mode,"add");
    CHECK_EQ(skin.character,"spiderman");
    const auto model=[](const std::string& target,const std::string& extra="") {
        return std::string(R"({"format":1,"id":"m","type":"model","name":"Test","author":"A","version":"1",)")+
            extra+R"("changes":[{"kind":"model","target":")"+target+R"(","file":"figure.glb"}]})";
    };
    const auto hero=parse_manifest(model("ULTIMATE_SPIDERMAN000"));
    CHECK_EQ(hero.mode,"add");
    CHECK_EQ(hero.character,"spiderman");
    const auto other=parse_manifest(model("venom000"));
    CHECK_EQ(other.mode,"add");
    CHECK_EQ(other.character,"venom");
    CHECK_EQ(parse_manifest(model("mailboxa000")).mode,"replace");
    CHECK_EQ(parse_manifest(model("VENOM000",R"("mode":"replace",)")).mode,"replace");
    CHECK_EQ(parse_manifest(wardrobe_skin("a",R"("mode":"replace",)")).mode,"replace");
    const auto named=parse_manifest(model("0x12345678",R"("character":"Spider-Man","mode":"add",)"));
    CHECK_EQ(named.character,"spiderman");
    CHECK_EQ(named.mode,"add");
    CHECK(invalid(model("hero",R"("mode":"unknown",)")));
}
OPENUSM_TEST(ModsLibrary, wardrobe_selection_survives_reordering_and_restart) {
    Sandbox dir;
    dir.add("a",wardrobe_skin("a"));
    dir.add("b",wardrobe_skin("b"));
    const auto storage=dir.root/"_profile";
    State s{{"b","a"},{"b","a"},false,{"a"}};
    auto lib=discover(dir.root,"remaster",s);
    CHECK_EQ(lib.entries.size(),2u);
    CHECK(lib.entries[0].active() && !lib.entries[0].applied());
    CHECK(lib.entries[1].applied());
    CHECK_FALSE(has(lib.entries[0],Level::conflict));
    lib.move(1,-1);
    lib.resolve();
    CHECK_EQ(lib.entries[0].mod.id,"a");
    save_state(storage,lib.state(),false);
    const auto restored=load_state(storage);
    CHECK(restored.order==lib.state().order && restored.enabled==lib.state().enabled && restored.worn==s.worn);
    lib=discover(dir.root,"original",restored);
    const Entry* owner=nullptr;
    const auto hash=resource_hash("US_BODY_HIGH");
    CHECK(lib.lookup("texture",hash,"ULTIMATE_SPIDERMAN",&owner));
    CHECK_EQ(owner->mod.id,"a");
    lib.entries[0].requested=false;
    lib.resolve();
    CHECK(lib.state().worn.empty());
    CHECK_FALSE(lib.lookup("texture",hash,"ULTIMATE_SPIDERMAN",&owner));
    CHECK(owner==nullptr);
    CHECK(lib.entries[1].active());
    CHECK(discover(dir.root,"original",restored,true).state().worn.empty());
}
OPENUSM_TEST(ModsConflicts, only_equipped_outfit_competes_with_an_override) {
    Library lib;
    for (const auto* id : {"base","a","b"}) {
        Entry e;
        e.mod=parse_manifest(wardrobe_skin(id));
        e.requested=true;
        lib.entries.push_back(e);
    }
    lib.entries[0].mod.mode="replace";
    lib.resolve();
    for (const auto& e : lib.entries) CHECK_FALSE(has(e,Level::conflict));
    const auto winner=[&](){
        const Entry* owner=nullptr;
        CHECK(lib.lookup("texture",resource_hash("US_BODY_HIGH"),"ULTIMATE_SPIDERMAN",&owner));
        return owner->mod.id;
    };
    CHECK_EQ(winner(),"base");
    for (const std::size_t slot : {1u,2u}) {
        lib.entries[1].equipped=slot==1;
        lib.entries[2].equipped=slot==2;
        lib.resolve();
        CHECK_EQ(winner(),lib.entries[slot].mod.id);
        CHECK(has(lib.entries[0],Level::conflict));
        CHECK(has(lib.entries[slot],Level::conflict));
        CHECK_FALSE(has(lib.entries[3-slot],Level::conflict));
    }
    // A malformed saved preference cannot equip two different skins at once.
    lib.entries[1].equipped=true;
    lib.resolve();
    CHECK_EQ(lib.state().worn.size(),1u);
}
OPENUSM_TEST(ModsManifest, music_is_a_global_wav) {
    const auto json=[](const std::string& filename,const std::string& extra="") {
        return std::string(R"({"format":1,"id":"m","type":"music","name":"Test","author":"A","version":"1",)")+
            R"("changes":[{"kind":"music","target":"FE_MUSIC_MAINMENU",)"+extra+R"("file":")"+filename+R"("}]})";
    };
    const auto parsed=parse_manifest(json("music/Test.WAV"));
    CHECK_EQ(parsed.changes.at(0).hash,resource_hash("FE_MUSIC_MAINMENU"));
    CHECK(invalid(json("music/test.mp3")));
    CHECK(invalid(json("music/test.wav",R"("pack":"GAME",)")));
    CHECK(invalid(json("../test.wav")));
}
void pcm_word(std::string& data,std::size_t at,std::uint32_t value) {
    for (unsigned i=0;i<4;++i) data.at(at+i)=static_cast<char>((value>>(8*i))&255u);
}
std::string silent_wave(unsigned channels) {
    // Two silent frames. Each header field is set independently of the reader.
    std::string data(44+4*channels,'\0');
    data.replace(0,4,"RIFF");
    pcm_word(data,4,36+4*channels);
    data.replace(8,8,"WAVEfmt ");
    pcm_word(data,16,16);
    data[20]=1;
    data[22]=static_cast<char>(channels);
    pcm_word(data,24,48000);
    pcm_word(data,28,96000*channels);
    data[32]=static_cast<char>(2*channels);
    data[34]=16;
    data.replace(36,4,"data");
    pcm_word(data,40,4*channels);
    return data;
}
bool music_rejected(std::string_view data) {
    try { (void)read_music(data); } catch (const std::runtime_error&) { return true; }
    return false;
}
OPENUSM_TEST(ModsMusic, pcm_mono_stereo_and_padded_metadata) {
    for (unsigned channels : {1u,2u}) {
        auto data=silent_wave(channels);
        const auto decoded=read_music(data);
        CHECK_EQ(decoded.channels,channels);
        CHECK_EQ(decoded.rate,48000u);
        CHECK_EQ(decoded.samples.size(),2u*channels);
        for (const auto value : decoded.samples) CHECK(value==0);
        data.insert(36,"JUNK\1\0\0\0x\0",10);
        pcm_word(data,4,static_cast<std::uint32_t>(data.size()-8));
        CHECK(read_music(data).samples==decoded.samples);
    }
}
OPENUSM_TEST(ModsMusic, bounds_before_allocation) {
    const auto data=silent_wave(2);
    CHECK_FALSE(music_rejected(data));
    for (std::size_t i=0;i<data.size();++i) CHECK(music_rejected(std::string_view(data).substr(0,i)));
    CHECK(music_rejected(silent_wave(3)));
    for (const auto index : {0u,4u,8u,12u,16u,20u,22u,24u,28u,32u,34u,36u,40u}) {
        auto changed=data;
        changed[index]^=1;
        CHECK(music_rejected(changed));
    }
    auto overflow=data;
    pcm_word(overflow,40,0xffffffffu);
    CHECK(music_rejected(overflow));
    auto cut=data.substr(0,data.size()-2);
    pcm_word(cut,4,42);
    pcm_word(cut,40,6);
    CHECK(music_rejected(cut));
    auto duplicate=data+data.substr(36);
    pcm_word(duplicate,4,static_cast<std::uint32_t>(duplicate.size()-8));
    CHECK(music_rejected(duplicate));
}
} // namespace

#include "mods/mod_gameplay.h"

namespace {
OPENUSM_TEST(ModsGameplay, validates_actions_values_and_labels) {
    using A=GameplayAction;
    const auto menu=parse_gameplay_menu(R"({
        "api":1,"title":{"en":"Tools","es":"Utilidades"},
        "items":[
            {"action":"add_health","label":"Add HP","value":25},
            {"action":"switch_character","label":"Venom","value":"venom"},
            {"action":"set_time","label":"Rain","value":"rain"},
            {"action":"toggle_debug","label":"Debug"}
        ]
    })","menu.json");
    CHECK_EQ(menu.title.get("es"),"Utilidades");
    CHECK_EQ(menu.title.get("fr"),"Tools");
    CHECK_EQ(menu.items.size(),4u);
    CHECK(menu.items.at(0).action==A::AddHealth);
    CHECK_EQ(menu.items.at(0).value,25u);
    CHECK_EQ(menu.items.at(1).value,1u);
    CHECK_EQ(menu.items.at(2).value,2u);
    CHECK(menu.items.at(3).action==A::ToggleDebug);
}
OPENUSM_TEST(ModsGameplay, rejects_invalid_schema_without_affecting_other_mods) {
    const auto rejects=[](const std::string& row, const std::string& version="1") {
        try { parse_gameplay_menu(R"({"api":)"+version+R"(,"title":"Tools","items":[)"+row+"]}","menu.json"); }
        catch (const std::runtime_error&) { return true; }
        return false;
    };
    CHECK(rejects(R"({"action":"toggle_debug","label":"Debug"})","2"));
    CHECK(rejects(R"({"action":"add_health","label":"HP","value":1.5})"));
    CHECK(rejects(R"({"action":"add_health","label":"HP","value":1001})"));
    CHECK(rejects(R"({"action":"toggle_debug","label":"Debug","value":1})"));
    CHECK(rejects(R"({"action":"switch_character","label":"Debug","value":"npc"})"));
    CHECK(rejects(R"({"action":"set_jump_height","label":"Jump","value":401})"));
    CHECK(rejects(R"({"action":"adjust_jump_height","label":"Jump","value":0})"));
    CHECK(rejects(R"({"action":"set_health","label":"HP","value":0})"));
    CHECK(rejects(R"({"action":"teleport_interior","label":"Teleport","value":"../room"})"));
    CHECK(rejects(R"({"action":"unknown","label":"Debug"})"));
    CHECK(rejects(R"({"action":"toggle_debug","label":{"es":"Depurar"}})"));
    CHECK(rejects(R"({"action":"toggle_debug","label":"Line\u000aBreak"})"));
}
} // namespace

OPENUSM_TEST(ModsGameplay, player_rules_do_not_require_a_menu) {
    const auto config=parse_gameplay_config(R"({"api":1,"players":{
        "spiderman":{"max_health":200,"damage":0,"invincible":false,"jump_height":150},
        "venom":{"model":"PK_V12_VENVSCAR:carnage","moveset":"native","damage":24,"move_speed":120,
                "can_swing":false,"can_super_jump":true,"can_wall_crawl":true,"can_feed":true,"hunger":false,
                "attacks":{"punch":"cng_doubleslash1","swing":"cng_tentacleblast"},
                "attack_binds":[{"id":"lash","label":{"en":"Lash","es":"Latigazo"},"clip":"cng_tentwhiprt",
                                 "key":"K","pad":"LB","damage":30,"reach":8}]}
    }})","player.json");
    CHECK_FALSE(config.menu.has_value());
    CHECK_EQ(*config.players[0].max_health,200u);
    CHECK_EQ(*config.players[0].damage,0u);
    CHECK_FALSE(*config.players[0].invincible);
    CHECK_EQ(*config.players[0].jump_height,150);
    CHECK_FALSE(config.players[1].jump_height.has_value());
    CHECK_EQ(config.players[1].model->actor,"carnage");
    CHECK_TRUE(config.players[1].native_moves);
    CHECK_EQ(*config.players[1].move_speed,120);
    CHECK_FALSE(*config.players[1].can_swing);
    CHECK_TRUE(*config.players[1].can_super_jump);
    CHECK_TRUE(*config.players[1].can_wall_crawl);
    CHECK_TRUE(*config.players[1].can_feed);
    CHECK_FALSE(*config.players[1].hunger);
    CHECK_EQ(*config.players[1].attacks[static_cast<std::size_t>(GameplayInput::Swing)],"cng_tentacleblast");
    const auto& bind=config.players[1].attack_binds.at(0);
    CHECK_EQ(bind.id,"lash");
    CHECK_EQ(bind.label.get("es"),"Latigazo");
    CHECK_EQ(*bind.damage,30u);
    CHECK_EQ(*bind.reach,8u);
    CHECK_EQ(bind.defaults[0].code,*openusm::world::input::vk_to_dik('K'));
    CHECK_EQ(std::string(openusm::world::input::pad_label(bind.defaults[2].code)),"LB");
    auto ven=config.players[1];
    ven.overlay(config.players[0]);
    CHECK_EQ(ven.model->actor,"carnage");
    CHECK_EQ(*ven.damage,0u);
    CHECK_EQ(*ven.jump_height,150);
    CHECK_FALSE(gameplay_model("../CARNAGE:carnage").has_value());
}
