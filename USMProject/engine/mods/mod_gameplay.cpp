#include "mod_gameplay.h"
#include "mod_manifest.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <stdexcept>

namespace openusm::mods {
namespace {
using Action = GameplayAction;
constexpr std::pair<std::string_view,Action> actions[] = {
    {"add_health",Action::AddHealth},
    {"set_health",Action::SetHealth},
    {"adjust_health",Action::AdjustHealth},
    {"browse_interiors",Action::BrowseInteriors},
    {"teleport_interior",Action::TeleportInterior},
    {"restore_health",Action::RestoreHealth},
    {"toggle_invincibility",Action::ToggleInvincibility},
    {"switch_character",Action::SwitchCharacter},
    {"toggle_debug",Action::ToggleDebug},
    {"set_time",Action::SetTime},
    {"return_to_bugle",Action::ReturnToBugle},
    {"reset_tools",Action::ResetTools},
    {"browse_characters",Action::BrowseCharacters},
    {"set_jump_height",Action::SetJumpHeight},
    {"adjust_jump_height",Action::AdjustJumpHeight},
};
}

const std::string& GameplayLabel::get(std::string_view locale) const {
    const auto found = translations.find(locale);
    return found != translations.end() ? found->second : translations.at("en");
}

std::optional<GameplayModel> gameplay_model(std::string_view value) {
    // Three safe asset identifiers, always resolved against the installed PC packs.
    const auto identifier=[](std::string_view part) {
        return !part.empty() && part.size()<=80 && std::all_of(part.begin(),part.end(),[](unsigned char c) {
            return (c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') || c=='_' || c=='-';
        });
    };
    const auto sep=value.find(':');
    if (sep==value.npos) return std::nullopt;
    const auto last=value.find(':',sep+1);
    const auto pack=value.substr(0,sep), actor=value.substr(sep+1,last==value.npos ? value.npos : last-sep-1);
    const auto entity=last==value.npos ? actor : value.substr(last+1);
    if (!identifier(pack) || !identifier(actor) || !identifier(entity)) return std::nullopt;
    return GameplayModel{std::string(pack),std::string(actor),std::string(entity)};
}

bool gameplay_attack_binding_allowed(world::input::Binding binding) noexcept {
    namespace in = world::input;
    if (binding.device == 1) {
        const auto vk = in::dik_to_vk(binding.code);
        // The window owns menu, time-of-day and mod tool shortcuts.
        return vk && *vk != 0x1B && *vk != 0x0D && *vk != 0x09 && !(*vk >= '1' && *vk <= '4') &&
            !(*vk >= 0x70 && *vk <= 0x7E);
    }
    if (binding.device == 2) return in::mouse_code_to_vk(binding.code).has_value();
    // RB also drives the default Venom grapple.
    return binding.device == 3 && binding.code != 0x1A && in::pad_label(binding.code);
}

void GameplayPlayer::overlay(const GameplayPlayer& later) {
    if (later.model) {
        if (!(model==later.model)) {
            attacks={};
            attack_binds.clear();
        }
        model=later.model;
        native_moves=later.native_moves;
    }
    if (later.max_health) max_health=later.max_health;
    if (later.damage) damage=later.damage;
    if (later.invincible) invincible=later.invincible;
    if (later.jump_height) jump_height=later.jump_height;
    if (later.move_speed) move_speed=later.move_speed;
    if (later.can_swing) can_swing=later.can_swing;
    if (later.can_super_jump) can_super_jump=later.can_super_jump;
    if (later.can_wall_crawl) can_wall_crawl=later.can_wall_crawl;
    if (later.can_feed) can_feed=later.can_feed;
    if (later.hunger) hunger=later.hunger;
    for (std::size_t i=0; i<attacks.size(); ++i)
        if (later.attacks[i]) attacks[i]=later.attacks[i];
    for (const auto& bind : later.attack_binds) {
        const auto found = std::find_if(attack_binds.begin(),attack_binds.end(),[&](const GameplayAttackBind& previous) {
            return previous.owner == bind.owner && previous.id == bind.id;
        });
        if (found != attack_binds.end()) *found = bind;
        else if (attack_binds.size() < kGameplayAttackBindLimit) attack_binds.push_back(bind);
    }
}

GameplayConfig parse_gameplay_config(std::string_view data, const std::string& file) {
    const auto error = [&](std::size_t line, const std::string& reason) {
        return std::runtime_error(file+":"+std::to_string(line)+": "+reason);
    };
    if (data.size()>kGameplayFileLimit) throw error(1,"gameplay menu exceeds 64 KiB");
    const auto root = parse_json(data,file);
    const auto keys = [&](const Json& obj, std::initializer_list<std::string_view> allowed) {
        if (obj.type!=Json::object) throw error(obj.line,"expected an object");
        for (const auto& [name,node] : obj.fields)
            if (std::find(allowed.begin(),allowed.end(),name)==allowed.end())
                throw error(node.line,"unknown gameplay field "+name);
    };
    const auto field = [&](const Json& parent, const char* name) -> const Json& {
        if (const auto* node = parent.find(name)) return *node;
        throw error(parent.line,std::string("missing gameplay field ")+name);
    };
    const auto text = [&](const Json& node) {
        if (node.type!=Json::string || node.value.empty() || node.value.size()>96 ||
            node.value.find("\\n")!=std::string::npos || std::any_of(node.value.begin(),node.value.end(),[](unsigned char c) { return c<32 || c==127; }))
            throw error(node.line,"expected a single-line label of 1 to 96 UTF-8 bytes");
        return node.value;
    };
    const auto label = [&](const Json& node) {
        GameplayLabel out;
        if (node.type==Json::string) out.translations.emplace("en",text(node));
        else {
            keys(node,{"en","es","fr","de","it","pt-br"});
            for (const auto& [locale,value] : node.fields) out.translations.emplace(locale,text(value));
            if (!out.translations.count("en")) throw error(node.line,"localized labels require en");
        }
        return out;
    };
    const auto bounded_int=[&](const Json& node,int low,int high) {
        int amount=0;
        const auto end=node.value.data()+node.value.size();
        const auto read=std::from_chars(node.value.data(),end,amount);
        if (node.type!=Json::number || read.ec!=std::errc{} || read.ptr!=end || amount<low || amount>high)
            throw error(node.line,"expected an integer from "+std::to_string(low)+" to "+std::to_string(high));
        return amount;
    };
    const auto model_value=[&](const Json& node) {
        auto model=node.type==Json::string ? gameplay_model(node.value) : std::nullopt;
        if (!model) throw error(node.line,"expected the installed model pack:actor[:entity]");
        return *model;
    };
    const auto native_moveset=[&](const Json& node) {
        if (node.type!=Json::string || (node.value!="inherit" && node.value!="native"))
            throw error(node.line,"moveset must be inherit or native");
        return node.value=="native";
    };
    const auto identifier=[&](const Json& node) {
        if (node.type!=Json::string || node.value.empty() || node.value.size()>80 ||
            node.value.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=std::string::npos)
            throw error(node.line,"expected a local game resource identifier");
        return node.value;
    };
    keys(root,{"api","title","items","players"});
    const auto& api=field(root,"api");
    if (api.type!=Json::number || api.value!=std::to_string(kGameplayApiVersion))
        throw error(api.line,"unsupported gameplay API, expected 1");
    GameplayConfig config;
    if (const auto* players=root.find("players")) {
        keys(*players,{"spiderman","venom"});
        if (players->fields.empty()) throw error(players->line,"players requires at least one slot");
        for (const auto& [slot,node] : players->fields) {
            keys(node,{"model","moveset","max_health","damage","invincible","jump_height","move_speed",
                       "can_swing","can_super_jump","can_wall_crawl","can_feed","hunger","attacks","attack_binds"});
            if (node.fields.empty()) throw error(node.line,"empty player profile");
            auto& profile=config.players[slot=="venom"];
            if (const auto* model=node.find("model")) profile.model=model_value(*model);
            if (const auto* moves=node.find("moveset")) {
                if (!profile.model) throw error(moves->line,"moveset requires a model");
                profile.native_moves=native_moveset(*moves);
            }
            if (const auto* hp=node.find("max_health")) profile.max_health=bounded_int(*hp,1,10000);
            if (const auto* damage=node.find("damage")) profile.damage=bounded_int(*damage,0,10000);
            if (const auto* height=node.find("jump_height"))
                profile.jump_height=bounded_int(*height,kJumpHeightMin,kJumpHeightMax);
            if (const auto* speed=node.find("move_speed")) profile.move_speed=bounded_int(*speed,25,300);
            for (const auto& [name,member] : {
                     std::pair{"invincible",&GameplayPlayer::invincible}, {"can_swing",&GameplayPlayer::can_swing},
                     {"can_super_jump",&GameplayPlayer::can_super_jump}, {"can_wall_crawl",&GameplayPlayer::can_wall_crawl},
                     {"can_feed",&GameplayPlayer::can_feed}, {"hunger",&GameplayPlayer::hunger}}) {
                if (const auto* flag=node.find(name)) {
                    if (flag->type!=Json::boolean) throw error(flag->line,std::string(name)+" must be true or false");
                    profile.*member=flag->value=="true";
                }
            }
            if (const auto* attacks=node.find("attacks")) {
                keys(*attacks,{"punch","kick","special","swing","feed"});
                constexpr std::array inputs{"punch","kick","special","swing","feed"};
                for (std::size_t i=0; i<inputs.size(); ++i)
                    if (const auto* clip=attacks->find(inputs[i])) profile.attacks[i]=identifier(*clip);
            }
            if (const auto* binds=node.find("attack_binds")) {
                if (binds->type!=Json::array || binds->items.size()>kGameplayAttackBindLimit)
                    throw error(binds->line,"expected up to 16 attack binds");
                for (const auto& entry : binds->items) {
                    keys(entry,{"id","label","clip","key","pad","damage","reach"});
                    GameplayAttackBind bind;
                    bind.id = identifier(field(entry,"id"));
                    if (std::any_of(profile.attack_binds.begin(),profile.attack_binds.end(),[&](const GameplayAttackBind& old) {
                        return old.id == bind.id;
                    })) throw error(entry.line,"duplicate attack bind "+bind.id);
                    bind.label = label(field(entry,"label"));
                    bind.clip = identifier(field(entry,"clip"));
                    if (const auto* damage=entry.find("damage")) bind.damage=bounded_int(*damage,0,10000);
                    if (const auto* reach=entry.find("reach")) bind.reach=bounded_int(*reach,1,20);
                    if (const auto* key=entry.find("key")) {
                        const char ch = key->type==Json::string && key->value.size()==1 ? key->value[0] : '\0';
                        const auto code = (ch>='A' && ch<='Z') || (ch>='0' && ch<='9') ?
                            world::input::vk_to_dik(ch) : std::nullopt;
                        if (!code || !gameplay_attack_binding_allowed({1,*code}))
                            throw error(key->line,"expected an available uppercase letter or digit");
                        bind.defaults[0] = {1,*code};
                    }
                    if (const auto* pad=entry.find("pad")) {
                        for (const auto code : {0x05u,0x06u,0x15u,0x16u,0x17u,0x18u,0x19u,0x1Au,0x1Du,0x1Eu}) {
                            const auto button=static_cast<std::uint16_t>(code);
                            if (pad->type==Json::string && pad->value==world::input::pad_label(button))
                                bind.defaults[2] = {3,button};
                        }
                        if (!gameplay_attack_binding_allowed(bind.defaults[2]))
                            throw error(pad->line,"unknown or reserved gamepad button");
                    }
                    profile.attack_binds.push_back(std::move(bind));
                }
            }
        }
    }
    if (!root.find("title") && !root.find("items")) {
        if (root.find("players")) return config;
        throw error(root.line,"expected players or a menu");
    }
    const auto& items=field(root,"items");
    if (items.type!=Json::array || items.items.empty() || items.items.size()>32)
        throw error(items.line,"expected 1 to 32 menu items");
    GameplayMenu result{label(field(root,"title")),{}};
    for (const auto& row : items.items) {
        keys(row,{"label","action","value","moveset"});
        const auto& action=field(row,"action");
        const auto known=std::find_if(std::begin(actions),std::end(actions),
            [&](const auto& pair) { return action.type==Json::string && action.value==pair.first; });
        if (known==std::end(actions)) throw error(action.line,"unknown gameplay action");
        GameplayItem item{label(field(row,"label")),known->second};
        const auto* value=row.find("value");
        const auto* moveset=row.find("moveset");
        if (moveset && item.action!=Action::SwitchCharacter)
            throw error(moveset->line,"moveset is only valid for switch_character");
        switch (item.action) {
        case Action::AddHealth:
            if (!value) throw error(row.line,"add_health requires an integer from 1 to 1000");
            item.value=bounded_int(*value,1,1000);
            break;
        case Action::SetHealth:
        case Action::AdjustHealth:
            if (!value) throw error(row.line,"health action requires a value");
            item.value=bounded_int(*value,item.action==Action::SetHealth ? 1 : -10000,10000);
            if (!item.value) throw error(value->line,"health action requires a nonzero value");
            break;
        case Action::TeleportInterior:
            if (!value) throw error(row.line,"teleport_interior requires a district identifier");
            item.destination=identifier(*value);
            break;
        case Action::SetJumpHeight:
            // The action without a value restores the enabled player profile.
            if (value) item.value=bounded_int(*value,kJumpHeightMin,kJumpHeightMax);
            break;
        case Action::AdjustJumpHeight: {
            constexpr int span=kJumpHeightMax-kJumpHeightMin;
            if (!value) throw error(row.line,"adjust_jump_height requires a change in percentage points");
            item.value=bounded_int(*value,-span,span);
            if (!item.value) throw error(value->line,"adjust_jump_height requires a nonzero change");
            break;
        }
        case Action::SwitchCharacter:
            if (!value || value->type!=Json::string)
                throw error(row.line,"switch_character expects spiderman, venom or pack:actor[:entity]");
            if (value->value=="spiderman" || value->value=="venom") {
                if (moveset) throw error(moveset->line,"moveset requires a model");
                item.value=value->value=="venom";
            } else {
                item.model=model_value(*value);
                if (moveset) item.native_moves=native_moveset(*moveset);
            }
            break;
        case Action::SetTime: {
            constexpr std::array<std::string_view,4> times{"day","night","rain","sunset"};
            if (!value || value->type!=Json::string) throw error(row.line,"set_time expects day, night, rain or sunset");
            const auto time=std::find(times.begin(),times.end(),value->value);
            if (time==times.end()) throw error(value->line,"set_time expects day, night, rain or sunset");
            item.value=static_cast<int>(time-times.begin());
            break;
        }
        default:
            if (value) throw error(value->line,"this gameplay action does not accept a value");
            break;
        }
        result.items.push_back(std::move(item));
    }
    config.menu=std::move(result);
    return config;
}

GameplayMenu parse_gameplay_menu(std::string_view data, const std::string& file) {
    auto config=parse_gameplay_config(data,file);
    if (!config.menu) throw std::runtime_error(file+": expected a menu");
    return std::move(*config.menu);
}

} // namespace openusm::mods
