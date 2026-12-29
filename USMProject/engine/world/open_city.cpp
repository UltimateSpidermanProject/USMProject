#include "world/open_city.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <utility>

#include "core/retail_string_hash.h"
#include "world/event_natives.h"

namespace openusm::world {
namespace {

constexpr std::uint32_t kScript = 15, kInstanceInfo = 16, kMissionTable = 27, kGameVars = 42, kSharedVars = 43;
constexpr std::uint32_t kPackFlags = 0x3000;  // condition bits 12, 13
constexpr float kDay = 86400.0f;              // 0x15180 game seconds

std::string upper(std::string text) {
    for (auto& c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}
std::string lower(std::string text) {
    for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}
std::array<float, 16> identity() { return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}; }

}  // namespace

OpenCity::OpenCity(MissionWorld& world, Game game, const std::vector<std::string>& districts)
    : world_(world), game_(std::move(game)), fights_({game_.resource, game_.vehicle_rig, game_.vehicle_height}) {
    const auto need = [this](const std::string& pack, const char* name, std::uint32_t type) {
        auto bytes = game_.resource(pack, retail_hash(name), type);
        if (!bytes) throw std::runtime_error("open city: " + pack + " has no " + name + " of type " + std::to_string(type));
        return std::move(*bytes);
    };
    const auto library = need("CITY_ARENA", "all_slc_functions_mac", 49);
    auto table = chuck::parse_library_table(library.data(), library.size());
    if (!table) throw std::runtime_error("open city: bad script library table");
    vm_.set_library(std::move(*table));
    for (const bool is_game : {true, false}) {
        const auto bytes = need("GAME", "master", is_game ? kGameVars : kSharedVars);
        const auto block = chuck::parse_global_variable_block(bytes.data(), bytes.size());
        if (!block) throw std::runtime_error("open city: bad script variable block");
        vm_.set_global_variables(*block);
        (is_game ? gv_names_ : sv_names_) = block->names;
    }
    bind_mission_natives(vm_, world_);
    bind_mission_world_natives(vm_, world_);
    bind_race_natives(vm_, world_, *this, state_);
    bind_event_natives(vm_, world_, *this, state_);
    // create_credits() 0x672630, a no-op; destroy_credits(), play_credits()
    // 0x672670 and stop_credits() 0x672690.
    for (const auto& [slot, on] : {std::pair<std::uint16_t, bool>{51, false}, {91, false}, {270, true}, {412, false}})
        vm_.bind_native(0, slot, [this, on = on](chuck::NativeContext&) {
            credits_ = on;
            return true;
        });
    world_.attach(vm_);
    if (game_.trace_line)
        actors_.set_ray([this](const ai::StreetVec& from, const ai::StreetVec& to) -> std::optional<ai::Contact> {
            ScriptLine line;
            line.start = {from[0], from[1], from[2]};
            line.end = {to[0], to[1], to[2]};
            if (!game_.trace_line(line)) return std::nullopt;
            return ai::Contact{{line.hit_pos.x, line.hit_pos.y, line.hit_pos.z},
                               {line.hit_normal.x, line.hit_normal.y, line.hit_normal.z}};
        });

    // game 0x57EDC0 / 0x57EE42: a new game runs INIT_GV and INIT_SV to their
    // end before the level script.
    for (const char* name : {"init_gv", "init_sv"}) {
        const auto bytes = need("GAME", name, kScript);
        auto image = chuck::parse_program_image(bytes.data(), bytes.size());
        if (!image) throw std::runtime_error(std::string("open city: bad script ") + name);
        const auto exe = vm_.load(std::move(*image));
        if (!exe) throw std::runtime_error(std::string("open city: cannot load ") + name);
        const auto done = [&] {
            for (const auto& o : (*exe)->objects)
                for (const auto& i : o->instances)
                    if (!i->threads.empty()) return false;
            return true;
        };
        for (int frame = 0; frame < 16; ++frame) {
            vm_.run_frame(0.0f);
            if (done()) break;
        }
        vm_.unload(**exe);
    }
    add_table("CITY_ARENA");
    for (const auto& district : districts) add_table(district);
    if (const auto list = game_.resource("CITY_ARENA", retail_hash("city_arena"), format::kTokenDefResource))
        tokens_ = format::parse_token_defs(list->data(), list->size());
}

OpenCity::~OpenCity() = default;

void OpenCity::add_table(const std::string& pack) {
    // Named like its pack; the _V1 / _V2 variants of a district carry the
    // district's own name (GK_V1 holds "GK").
    const auto name = pack.substr(0, pack.find("_V"));
    const auto bytes = game_.resource(pack, retail_hash(name.c_str()), kMissionTable);
    if (!bytes) return;
    auto parsed = format::parse_pc_mission_table(bytes->data(), bytes->size());
    if (!parsed || (parsed->conditions.empty() && pack != "CITY_ARENA")) return;
    tables_.push_back(std::make_unique<Table>(Table{pack, std::move(*parsed)}));
}

void OpenCity::start() {
    const auto bytes = game_.resource("CITY_ARENA", retail_hash("city_arena"), kScript);
    if (!bytes) throw std::runtime_error("open city: CITY_ARENA has no city script");
    auto image = chuck::parse_program_image(bytes->data(), bytes->size());
    if (!image) throw std::runtime_error("open city: bad city script");
    const auto exe = vm_.load(std::move(*image));
    if (!exe) throw std::runtime_error("open city: cannot load the city script");
    city_ = *exe;
    loading_level_ = true;
    // A game that loads locks the manager (0x5BB5B0 at 0x57F486 and 0x61C5EE);
    // mission_handler() unlocks it (@377d) after its unlocking boxes, so no
    // mission ends before the script listens to MISSION_END (@378c).
    locked_ = true;
}

// ---- variables ---------------------------------------------------------------

std::optional<std::uint32_t> OpenCity::offset_of(bool game, const std::string& name) const {
    for (const auto& [known, offset] : game ? gv_names_ : sv_names_)
        if (known == name) return offset;
    return std::nullopt;
}
std::optional<float> OpenCity::read(bool game, std::uint32_t offset) const {
    const auto block = vm_.variable_block(game);
    if (!block || offset + 4 > block->second) return std::nullopt;
    std::uint32_t bits = 0;
    const_cast<chuck::Vm&>(vm_).memory().read_u32(block->first + offset, bits);
    float value;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}
void OpenCity::write(bool game, std::uint32_t offset, float value) {
    const auto block = vm_.variable_block(game);
    if (!block || offset + 4 > block->second) return;
    std::uint32_t bits;
    std::memcpy(&bits, &value, sizeof bits);
    vm_.memory().write_u32(block->first + offset, bits);
}
float OpenCity::gv(const std::string& name, std::size_t element) const {
    const auto at = offset_of(true, name);
    return at ? read(true, *at + static_cast<std::uint32_t>(4 * element)).value_or(0.0f) : 0.0f;
}
float OpenCity::sv(const std::string& name, std::size_t element) const {
    const auto at = offset_of(false, name);
    return at ? read(false, *at + static_cast<std::uint32_t>(4 * element)).value_or(0.0f) : 0.0f;
}
void OpenCity::set_gv(const std::string& name, float value, std::size_t element) {
    if (const auto at = offset_of(true, name)) write(true, *at + static_cast<std::uint32_t>(4 * element), value);
}
void OpenCity::set_sv(const std::string& name, float value, std::size_t element) {
    if (const auto at = offset_of(false, name)) write(false, *at + static_cast<std::uint32_t>(4 * element), value);
}
OpenCity::Bytes OpenCity::game_variables() const {
    const auto block = vm_.variable_block(true);
    if (!block) return {};
    const auto* bytes = const_cast<chuck::Vm&>(vm_).memory().bytes(block->first, block->second);
    return bytes ? Bytes(bytes, bytes + block->second) : Bytes{};
}
bool OpenCity::set_game_variables(const Bytes& data) {
    const auto block = vm_.variable_block(true);
    if (!block || data.size() != block->second) return false;
    auto* bytes = vm_.memory().bytes(block->first, block->second);
    if (!bytes) return false;
    std::copy(data.begin(), data.end(), bytes);
    return true;
}

// ---- mission manager ---------------------------------------------------------

bool OpenCity::tests_pass(const std::vector<format::PcMissionStateTest>& tests) const {
    const auto value = [this](const format::MissionVariable& v) {
        return read(v.storage == format::MissionVariableStorage::Game, v.byte_offset);
    };
    return std::all_of(tests.begin(), tests.end(), [&](const auto& test) {
        const auto left = value(test.left);
        const auto right = test.right ? value(*test.right) : std::optional<float>(test.constant);
        return left && right && test.compare(*left, *right);
    });
}

const format::PcMissionInstance* OpenCity::choose_instance(const format::PcMissionTable& table,
                                                          const format::PcMissionCondition& condition) {
    const auto resident = [this](const std::array<float, 3>& p) {
        const bool origin = p[0] * p[0] + p[1] * p[1] + p[2] * p[2] < 0.01f;  // 0x5BB6C5, 0x55DD30
        return origin || !game_.point_resident || game_.point_resident(p);
    };
    const auto hero = world_.hero_position();
    const float least = condition.ranges[0] * condition.ranges[0], most = condition.ranges[1] * condition.ranges[1];
    const format::PcMissionInstance* chosen = nullptr;
    float chosen_distance = 0;
    int matches = 0;
    for (const auto& instance : condition.instances) {
        bool ready = tests_pass(instance.tests);
        for (std::size_t i = 0; ready && i < instance.markers.count; ++i)
            ready = resident(table.markers.at(instance.markers.first + i));
        if (!ready) continue;
        float distance = 0;
        if (!(condition.flags & 0x2000u) && instance.transform) {
            const auto& m = *instance.transform;
            if (!resident({m[12], m[13], m[14]})) continue;
            const float dx = hero.x - m[12], dz = hero.z - m[14];
            distance = dx * dx + dz * dz;
            if (distance < least || distance > most) continue;
        }
        ++matches;
        if (!chosen) {
            chosen = &instance;
            chosen_distance = distance;
            if (condition.flags & 8u) break;
        } else if (condition.flags & 0x10u) {
            // 0x48AC60(1.0): a uniform draw in [0, 1].
            const float draw = static_cast<float>(world_.crt_rand()) / 32767.0f;
            if (draw <= 1.0f / static_cast<float>(matches)) chosen = &instance;
        } else if (((condition.flags & 2u) && distance < chosen_distance) ||
                   ((condition.flags & 4u) && distance > chosen_distance)) {
            chosen = &instance;
            chosen_distance = distance;
        }
    }
    return chosen;
}

// set_hero(str) (CITY_ARENA) swaps the costume and asks is_hero_spidey() in
// the same breath, so the answer follows the swap before the game loads him.
ScriptHero OpenCity::hero_kind() {
    // handle_load_game() dresses Spider-Man as the city loads: a saved game
    // begins with him. NATIVE: a city opened with Venom keeps him, already
    // loaded; nobody is swapped then.
    if (!hero_dressed_ && !world_.hero_costume().empty()) {
        if (hero_ == ScriptHero::Venom) world_.set_hero_costume(gv("gv_story_finished") != 0 ? "venom_spider" : "venom");
        costume_seen_ = costume_taken_ = world_.hero_costume();
        hero_dressed_ = true;
    }
    if (const auto& costume = world_.hero_costume(); costume != costume_seen_) {
        costume_seen_ = costume;
        std::string name = costume;
        for (auto& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        hero_ = name.rfind("venom", 0) == 0 ? ScriptHero::Venom
              : name == "peter_parker"      ? ScriptHero::PeterParker
                                            : ScriptHero::SpiderMan;
    }
    return hero_;
}

std::optional<std::string> OpenCity::take_hero_swap() {
    static_cast<void>(hero_kind());
    if (costume_seen_ == costume_taken_) return std::nullopt;
    costume_taken_ = costume_seen_;
    return costume_taken_;
}

void OpenCity::car_exploded() {
    world_.raise("A_CAR_HAS_EXPLODED", 0);
    world_.raise("entity::TRAFFIC_CAR_EXPLODED", MissionWorld::kHero);
}

void OpenCity::evaluate(const Table& table, std::vector<OpenCityMission>& best, int& priority) {
    const std::uint32_t hero_bit = hero_ == ScriptHero::SpiderMan ? 0x8000u
                                 : hero_ == ScriptHero::Venom     ? 0x4000u
                                 : hero_ == ScriptHero::PeterParker ? 0x10000u : 0u;
    for (const auto& condition : table.data.conditions) {
        if (!(condition.flags & hero_bit)) continue;
        if (condition.flags & 0x800u) {
            const int hour = static_cast<int>(gv("game_clock_timer")) / 3600 % 24;
            if (!(condition.flags & (hour > 7 && hour < 19 ? 0x200u : 0x400u))) continue;
        }
        if (!tests_pass(condition.tests)) continue;
        const int rank = condition.field_20;
        if (priority >= 0 && rank > priority) continue;
        if (game_.supports && !game_.supports(condition.script)) continue;
        const auto* instance = choose_instance(table.data, condition);
        if (!instance) continue;
        if (rank != priority) best.clear();
        priority = rank;
        OpenCityMission m;
        m.script = condition.script;
        if (condition.flags & kPackFlags) m.pack = upper("pk_" + condition.script);
        m.table = table.pack;
        m.condition = &condition;
        m.instance = instance;
        for (std::size_t i = 0; i < instance->strings.count; ++i)
            m.strings.push_back(table.data.strings.at(instance->strings.first + i));
        best.push_back(std::move(m));
    }
}

const std::vector<format::PlacedEntity>& OpenCity::placed_entities() {
    const std::string pack = active_ && !active_->table.empty() ? active_->table : "CITY_ARENA";
    auto [it, fresh] = placed_.try_emplace(pack);
    if (fresh) {
        const auto name = pack.substr(0, pack.find("_V"));
        if (const auto bytes = game_.resource(pack, retail_hash(name.c_str()), format::kPlacedEntityResource))
            it->second = format::parse_placed_entities(bytes->data(), bytes->size());
    }
    return it->second;
}

std::vector<ScriptVector3> OpenCity::places(const std::string& script) const {
    std::vector<ScriptVector3> found;
    for (const auto& table : tables_)
        for (const auto& condition : table->data.conditions)
            for (const auto& instance : condition.instances)
                if (condition.script == script && instance.transform)
                    found.push_back({(*instance.transform)[12], (*instance.transform)[13], (*instance.transform)[14]});
    return found;
}

std::optional<OpenCityMission> OpenCity::choose() {
    if (tables_.empty()) return std::nullopt;
    std::vector<OpenCityMission> best;
    int priority = -1;
    evaluate(*tables_.front(), best, priority);
    // One resident district per frame; the next frame takes the next one.
    for (std::size_t tried = 0; tables_.size() > 1 && tried < tables_.size() - 1; ++tried) {
        if (next_table_ >= tables_.size()) next_table_ = 1;
        const auto& table = *tables_[next_table_++];
        if (game_.district_resident && !game_.district_resident(table.pack)) continue;
        evaluate(table, best, priority);
        break;
    }
    if (best.empty()) return std::nullopt;
    if (best.size() == 1) return best.front();
    std::size_t pick = 0;
    for (int draw = 0; draw < 6; ++draw) {
        pick = static_cast<std::size_t>(world_.crt_rand()) * best.size() / 32768u;
        if (std::find(recent_.begin(), recent_.end(), best[pick].script) == recent_.end()) break;
    }
    recent_.insert(recent_.begin(), best[pick].script);
    if (recent_.size() > 10) recent_.pop_back();
    return best[pick];
}

std::string OpenCity::mission_string(int index) {
    return active_ && index >= 0 && static_cast<std::size_t>(index) < active_->strings.size()
        ? active_->strings[static_cast<std::size_t>(index)] : std::string{};
}

std::array<float, 16> OpenCity::mission_key_po() {
    if (active_ && active_->key) return *active_->key;
    return active_ && active_->instance && active_->instance->transform ? *active_->instance->transform : identity();
}

void OpenCity::unload_script() {  // 0x5BB3F0
    if (active_) unload_requested_ = true;
}

void OpenCity::activate() {  // 0x5DEFA0
    auto mission = std::move(*loading_);
    loading_.reset();
    const auto script = retail_hash(lower(mission.script).c_str());
    std::optional<Bytes> code, info;
    for (const auto& pack : {mission.pack, mission.table, std::string("CITY_ARENA")}) {
        if (pack.empty()) continue;
        if (!code) code = game_.resource(pack, script, kScript);
        if (!info && !mission.instance->script_data.empty())
            info = game_.resource(pack, retail_hash(mission.instance->script_data.c_str()), kInstanceInfo);
    }
    auto image = code ? chuck::parse_program_image(code->data(), code->size())
                      : Result<chuck::ProgramImage>(Error::FileNotFound);
    if (!image) {
        failed_.push_back(mission.script);
        return;
    }
    std::optional<ScriptInstanceInfo> instance_info;
    if (info) {
        instance_info.emplace();
        instance_info->bytes = std::move(*info);
        if (mission.instance->transform) instance_info->mission_po = *mission.instance->transform;
    }
    world_.set_instance_info(instance_info);
    if (game_.set_instance_info) game_.set_instance_info(instance_info);
    active_ = std::move(mission);
    unload_requested_ = false;
    unload_state_ = 0;
    if (const auto exe = vm_.load(std::move(*image))) mission_ = *exe;
}

void OpenCity::finish_unload() {  // 0x5DBD00
    if (unload_state_ == 0) {
        if (mission_) {
            const auto name = mission_->image.name;
            vm_.unload(*mission_);
            world_.release_executable(name);
            mission_ = nullptr;
        }
        if (car_script_) {
            const auto name = car_script_->image.name;
            vm_.unload(*car_script_);
            world_.release_executable(name);
            car_script_ = nullptr;
        }
        own_scripts_.clear();
        unload_state_ = 1;
        return;
    }
    if (active_ && !active_->pack.empty() && game_.pack_changed) game_.pack_changed(active_->pack, false);
    active_.reset();
    state_.hud.pursuit = {};  // their panels go with the pack
    state_.hud.score = {};
    world_.clear_mission_end();
    world_.set_instance_info(std::nullopt);
    unload_requested_ = false;
    unload_state_ = 0;
}

void OpenCity::start_own_scripts() {
    if (!mission_) return;
    std::vector<EntityHandle> fresh;
    for (const auto& [handle, e] : world_.entities()) {
        if (e.kind != WorldEntity::Kind::Created || e.type_name.rfind("vehicles", 0) != 0 || own_scripts_.count(handle)) continue;
        const auto own = e.ifc.find(script_string_hash("SD_NUM_2"));
        if (own != e.ifc.end() && own->second != 0) fresh.push_back(handle);
    }
    for (const auto handle : fresh) {
        if (!car_script_) {
            for (const auto& pack : world_.pushed_packs()) {
                std::string upper = pack;  // the files' own spelling
                std::transform(upper.begin(), upper.end(), upper.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
                const auto code = game_.resource(upper, retail_hash("car_combat_hummer"), kScript);
                auto image = code ? chuck::parse_program_image(code->data(), code->size())
                                  : Result<chuck::ProgramImage>(Error::FileNotFound);
                if (!image) continue;
                if (const auto exe = vm_.load(std::move(*image))) car_script_ = *exe;
                break;
            }
        }
        if (!car_script_) return;  // its pack may still come
        own_scripts_.insert(handle);
        for (const auto& object : car_script_->objects) {
            const auto& functions = object->image->functions;
            if (functions.empty() || chuck::FunctionRef{car_script_, functions[0]}.function().full_name !=
                                         script_string_hash("ENX_MASTER_OBJECT(entity)")) continue;
            std::array<std::uint8_t, 4> parameter{};
            std::memcpy(parameter.data(), &handle, parameter.size());
            vm_.run_instance(*vm_.add_instance(*object, 0, parameter.data(), nullptr), true);
        }
    }
}

void OpenCity::advance_clock(float seconds) {
    real_fraction_ += static_cast<double>(seconds);
    if (real_fraction_ >= 1.0) {
        real_fraction_ -= 1.0;
        set_gv("real_world_timer", gv("real_world_timer") + 1.0f);
    }
    clock_fraction_ += static_cast<double>(seconds);
    float clock = gv("game_clock_timer");
    for (; clock_fraction_ >= 1.0; clock_fraction_ -= 1.0) {
        clock += 1.0f;
        if (clock > kDay) {
            clock -= kDay;
            set_gv("game_days", gv("game_days") + 1.0f);
            const float weekday = gv("game_day_of_the_week") + 1.0f;
            set_gv("game_day_of_the_week", weekday > 6.0f ? 0.0f : weekday);
        }
    }
    set_gv("game_clock_timer", clock);
}

void OpenCity::step(float seconds, bool paused) {
    state_.hud.announcer.step(seconds);
    if (state_.hud.medal.step(seconds, accept_)) world_.play_sound(MedalBox::kCloseSound);
    state_.hud.meter.step(seconds);
    state_.hud.pursuit.step(seconds);
    state_.hud.score.step(seconds);
    set_sv("g_game_paused", paused || pauses_game() ? 1.0f : 0.0f);
    if (paused || pauses_game()) return;

    advance_clock(seconds);
    if (unload_requested_) finish_unload();
    if (loading_ && streamer_idle() && !(game_.darkening && game_.darkening())) {
        activate();
    } else if (!loading_ && !active_ && !locked_) {
        if (auto next = choose()) {
            if (std::find(failed_.begin(), failed_.end(), next->script) == failed_.end()) {
                loading_ = std::move(next);
                if (loading_->pack.empty()) activate();
                else if (game_.pack_changed) game_.pack_changed(loading_->pack, true);
            }
        }
    }
    advance_tokens(seconds);
    advance_cars(seconds);
    // WATER_TRIGGER (0x54A430): entity_sinks(hero) on its ENTER, when 0x52FE00
    // finds him in no dry place; what lies deeper down does not ask again.
    const bool below = world_.hero_position().y < kSeaLevel;
    if (below && !below_sea_) {
        in_water_ = under_water(world_.hero_position());
        if (in_water_) call_city("entity_sinks(entity)", {MissionWorld::kHero});
    } else if (!below) in_water_ = false;
    below_sea_ = below;
    // Whatever else enters: a car goes the same way, with its own splash
    // (anybody_sinks @0044, @008d). INFERENCE: of the entities 0x53CC00 may
    // report, only the scripts' cars exist here outside the hero.
    for (const auto& [handle, car] : cars_.cars()) {
        static_cast<void>(car);
        const auto* e = world_.entity(handle);
        if (!e || !(e->position.y < kSeaLevel) || !under_water(e->position)) sunk_cars_.erase(handle);
        else if (sunk_cars_.insert(handle).second) call_city("entity_sinks(entity)", {handle});
    }
    vm_.run_frame(seconds);
    start_own_scripts();
    // handle_load_game() freezes the hero and no script lifts it: the end of
    // the level load does (0x557F5F, after the first script frames).
    if (std::exchange(loading_level_, false)) {
        world_.freeze_hero(false);
        static_cast<void>(hero_kind());
        hero_dressed_ = true;
    }
    actors_.set_hero_team(hero_ == ScriptHero::Venom ? ai_team::Team::Venom : ai_team::Team::Spiderman);
    actors_.set_car_speed([this](EntityHandle handle) {
        const auto* car = cars_.car(handle);
        return car ? car->speed : 0.0f;
    });
    actors_.step(world_, seconds, [this](const std::string& name) {
        return active_ && !active_->pack.empty()
            ? game_.resource(active_->pack, retail_hash(name.c_str()), format::kPathGraphResource) : std::nullopt;
    });
    plays_ = npc_.step(world_, actors_, interfaces_, seconds);
    // The Human Torch's own entity data: SD_NUM_5 (0x4BE59A) is 48, which his
    // waypoints ask for (PK_LM_STORM_RACES type 4 johnny_storm +0x2E7C).
    if (auto* torch = world_.entity(world_.find_entity_by_name(script_string_hash("JOHNNY_STORM"))))
        torch->ifc.emplace(script_string_hash("SD_NUM_5"), 48.0f);
    world_.step(seconds);
    state_.step(world_, seconds);
}

void OpenCity::advance_cars(float seconds) { drive_script_cars(world_, cars_, seconds, game_.car_blocked); }

// ---- engine -> script ---------------------------------------------------------

bool OpenCity::call_city(const std::string& signature, const std::vector<std::uint32_t>& cells) {
    if (!city_) return false;
    const auto function = vm_.find_function(*city_, retail_hash(signature.c_str()));
    if (!function) return false;
    for (const auto& object : city_->objects) {
        const auto& own = object->image->functions;
        if (!object->global_instance || std::find(own.begin(), own.end(), function->index) == own.end()) continue;
        auto* thread = vm_.add_thread(*object->global_instance, *function);
        for (const auto cell : cells) {
            vm_.memory().write_u32(thread->sp, cell);
            thread->sp += 4;
        }
        return true;
    }
    return false;
}

void OpenCity::press(const std::string& signal) { world_.raise(signal, world_.script_controller(1)); }

// ---- tokens --------------------------------------------------------------------

void OpenCity::enable_tokens_of_type(int type, bool on) {
    if (type >= 0 && type < 9) token_types_[static_cast<std::size_t>(type)] = on;
}

int OpenCity::token_index_from_id(int type, int number) {
    for (std::size_t i = 0; i < tokens_.size(); ++i)
        if (tokens_[i].type == type && tokens_[i].number == number) return static_cast<int>(i);
    return -1;
}

bool OpenCity::token_available(int id) const {
    return id >= 0 && read(true, kGvTokenCollected + 4u * static_cast<std::uint32_t>(id)).value_or(1.0f) == 0.0f;
}

void OpenCity::advance_tokens(float seconds) {
    const auto cell = [](float value) {
        std::uint32_t bits;
        std::memcpy(&bits, &value, sizeof bits);
        return bits;
    };
    // 0x550CB0. Retail visits six changes a frame; every token is visited
    // here (INFERENCE: only the frame a token appears on differs).
    for (std::size_t i = 0; i < tokens_.size(); ++i) {
        const auto& token = tokens_[i];
        const bool wanted = token_type_enabled(token.type) && token_available(token.id) &&
            (!game_.point_resident || game_.point_resident(token.position));
        const auto at = std::find_if(live_.begin(), live_.end(), [i](const LiveToken& t) { return t.index == i; });
        if (wanted && at == live_.end()) {
            LiveToken live;
            live.index = i;
            live.entity = world_.create_entity({}, "tokens", "TOKEN_" + std::to_string(token.id));
            if (auto* e = world_.entity(live.entity)) {
                e->position = {token.position[0], token.position[1], token.position[2]};
                e->variant = static_cast<std::uint32_t>(token.type);  // vfunc +0x268(type)
            }
            live_.push_back(live);
        } else if (!wanted && at != live_.end()) {
            // 0x550B5F: he was in it (a teleport, EXIT MISSION, a token switched
            // off): its offer goes too, or its thread would take the next press.
            if (!at->armed) call_city("left_token_trigger()", {});
            world_.destroy_entity({}, at->entity);
            live_.erase(at);
        }
    }
    constexpr float kTurn = 6.2831854820251465f;  // [0x87EE00]
    token_angle_ = std::fmod(token_angle_ + seconds * kTurn, kTurn);

    const auto hero = world_.hero_position();
    for (std::size_t n = 0; n < live_.size();) {
        auto& live = live_[n];
        const auto& token = tokens_[live.index];
        const float dx = hero.x - token.position[0], dy = hero.y - token.position[1], dz = hero.z - token.position[2];
        const bool inside = dx * dx + dy * dy + dz * dz < kTokenTriggerRadius * kTokenTriggerRadius;
        if (!inside) {
            if (!live.armed) call_city("left_token_trigger()", {});  // 0x54C0C0
            live.armed = true;
            ++n;
            continue;
        }
        if (!live.armed) {
            ++n;
            continue;
        }
        const auto name = vm_.install_temp_string(token.name);
        const char* enter = token.type == 4 ? "on_trick_race_enter(entity,num,str)"
                          : token.type == 8 ? "on_storm_race_enter(entity,num,str)"
                          : token.type == 5 ? "on_venom_race_enter(entity,num,str)"
                          : token.type == 6 ? "on_combat_tour_enter(entity,num,str)" : nullptr;
        if (enter) {
            live.armed = false;
            call_city(enter, {live.entity, cell(static_cast<float>(token.number)), name});
            ++n;
            continue;
        }
        // 0x555CC5: the pickups 0..3 and 7.
        const auto type = static_cast<std::uint32_t>(token.type);
        write(true, kGvTokenCollected + 4u * static_cast<std::uint32_t>(token.id), 1.0f);
        const float tally = read(true, kGvTokenTally + 4u * type).value_or(0.0f) + 1.0f;
        write(true, kGvTokenTally + 4u * type, tally);
        ++pickups_;
        const auto total = std::count_if(tokens_.begin(), tokens_.end(),
                                         [&token](const format::TokenDef& t) { return t.type == token.type; });
        call_city("on_token_pickup(entity,num,num,num,str)",
                  {live.entity, cell(static_cast<float>(token.type)), cell(tally), cell(static_cast<float>(total)), name});
        world_.destroy_entity({}, live.entity);
        live_.erase(live_.begin() + static_cast<std::ptrdiff_t>(n));
    }
}

// ---- the game's answers ---------------------------------------------------------

void OpenCity::open_unlockables() {
    if (game_.open_unlockables) game_.open_unlockables();
}
std::uint32_t OpenCity::district_by_id(int id) {
    return game_.district_by_id ? game_.district_by_id(id) : static_cast<std::uint32_t>(std::max(id, 0));
}
bool OpenCity::line_of_sight(const ScriptVector3& from, const ScriptVector3& to) {
    return !game_.line_of_sight || game_.line_of_sight(from, to);
}
bool OpenCity::trace_line(ScriptLine& line) {
    line.hit_pos = line.end;
    line.hit_normal = {0, 0, 1};
    return game_.trace_line && game_.trace_line(line);
}
bool OpenCity::under_water(const ScriptVector3& point) {
    return game_.under_water ? game_.under_water(point) : point.y < kSeaLevel;
}
void OpenCity::exit_water(EntityHandle entity) {
    if (entity == MissionWorld::kHero && game_.exit_water) game_.exit_water();
}

}  // namespace openusm::world
