#include "world/script_effects.h"

#include <algorithm>
#include <cmath>

#include "core/retail_string_hash.h"
#include "world/comic_page.h"

namespace openusm::world {

std::string ParticleEntities::effect_name(const std::string& type_name) {
    // S01's "effects\\entites\\fx_shock", S03's "effect\\aeps\\fx_sparks" (sic).
    const auto folder = type_name.find_first_of("\\/");
    if (folder == std::string::npos) return {};
    auto first = type_name.substr(0, folder);
    for (auto& c : first) c = static_cast<char>(retail_ascii_lower(c));
    auto name = resource_name(type_name);
    if ((first != "effects" && name.rfind("fx_", 0) != 0) || name == "fx_cam_flash") return {};  // drawn by the camera
    return name;
}

void ParticleEntities::step(const MissionWorld& world, float seconds, const Find& find, const Describe& describe) {
    for (auto it = entities_.begin(); it != entities_.end();) it = world.entity(it->first) ? std::next(it) : entities_.erase(it);
    for (const auto& [handle, entity] : world.entities()) {
        if (entity.kind != WorldEntity::Kind::Created) continue;
        auto known = entities_.find(handle);
        if (known == entities_.end()) {
            const auto name = effect_name(entity.type_name);
            if (name.empty()) continue;
            known = entities_.emplace(handle, Entity{}).first;
        }
        auto& mine = known->second;
        const bool restarted = mine.shown != entity.shown;
        const bool pulse = !entity.visible && restarted;
        const bool over = pulse || (entity.visible && (!mine.visible || restarted));
        mine.visible = entity.visible;
        mine.shown = entity.shown;
        if (!entity.visible && !pulse) {
            mine.playing.clear();
            continue;
        }
        const aeps::Vec3 at{entity.position.x, entity.position.y, entity.position.z};
        if (over) {
            mine.rolled = 0;
            mine.playing.clear();
            if (const auto* effects = find(effect_name(entity.type_name)))
                for (const auto effect : *effects)
                    if (const auto* system = describe(effect)) {
                        Playing play;
                        play.effect = effect;
                        aeps::start(play.live, system, at, seed_++);
                        mine.playing.push_back(std::move(play));
                    }
        }
        const auto& f = entity.facing;
        const float flat = std::sqrt(f.x * f.x + f.z * f.z);
        const float x = flat > 1e-4f ? f.x / flat : 0.0f, z = flat > 1e-4f ? f.z / flat : 1.0f;
        // A newly visible effect began this frame. A slow frame can span
        // its entire emission window before it has ever been drawn.
        const float elapsed = pulse ? 1.0f / 60.0f : over ? std::min(seconds, 1.0f / 60.0f) : seconds;
        for (auto& play : mine.playing) {
            // The caller's effect table may have grown since the start.
            if (const auto* system = describe(play.effect)) play.live.system = system;
            play.live.origin = at;
            play.live.axis_x = {z, 0, -x};
            play.live.axis_z = {x, 0, z};
            // pre_roll(num): S03's fires already burn when he gets there.
            // NATIVE: in frames of a thirtieth; retail takes it in one.
            for (float ahead = entity.pre_roll - mine.rolled; ahead > 1e-4f; ahead -= 1.0f / 30.0f)
                aeps::advance(play.live, std::min(ahead, 1.0f / 30.0f));
            aeps::advance(play.live, elapsed);
        }
        mine.rolled = entity.pre_roll;
        mine.playing.erase(std::remove_if(mine.playing.begin(), mine.playing.end(),
                                          [](const Playing& p) { return aeps::finished(p.live); }),
                           mine.playing.end());
    }
}

bool CameraFlashes::step(const MissionWorld& world) {
    for (auto it = shown_.begin(); it != shown_.end();)
        it = world.entity(it->first) ? std::next(it) : shown_.erase(it);
    bool flash = false;
    for (const auto& [handle, entity] : world.entities()) {
        const std::string_view type = entity.type_name;
        const auto separator = type.find_last_of("\\/");
        const auto name = separator == std::string_view::npos ? type : type.substr(separator+1);
        if (name.size() != 12 || retail_hash(name) != retail_hash("fx_cam_flash")) continue;
        auto& before = shown_[handle];
        flash |= entity.visible || entity.shown > before;
        before = entity.shown;
    }
    return flash;
}

std::uint8_t effect_cast_list(const MissionWorld& world, const WorldEntity& effect,
                              const std::vector<std::vector<std::string>>& groups) noexcept {
    const auto* entity = &effect;
    // A malformed attachment cycle must never trap the renderer.
    for (auto count = world.entities().size(); entity && count; --count) {
        if (entity->kind == WorldEntity::Kind::Hero) return 1;
        if (entity->name_hash)
            if (const auto list = comic_page::cast_list(entity->name_hash, false, groups)) return list;
        entity = entity->parent ? world.entity(entity->parent) : nullptr;
    }
    return 0;
}

Result<std::unique_ptr<EffectScript>> EffectScript::load(const Source& source) {
    auto image = chuck::parse_program_image(source.program.data, source.program.size);
    if (!image) return image.error();
    std::unique_ptr<EffectScript> out(new EffectScript);
    auto& vm = out->vm_;
    if (source.library.size) {
        auto table = chuck::parse_library_table(source.library.data, source.library.size);
        if (!table) return table.error();
        vm.set_library(std::move(*table));
    }
    for (const auto* block : {&source.game_vars, &source.shared_vars}) {
        if (!block->size) continue;
        auto variables = chuck::parse_global_variable_block(block->data, block->size);
        if (!variables) return variables.error();
        vm.set_global_variables(*variables);
    }
    bind_mission_natives(vm, out->world_);
    out->world_.attach(vm);
    bind_mission_world_natives(vm, out->world_);
    auto loaded = vm.load(std::move(*image));
    if (!loaded) return loaded.error();
    out->executable_ = *loaded;
    for (const auto& object : out->executable_->objects)
        for (const auto& instance : object->instances) vm.massacre_threads(*instance, std::nullopt, nullptr);
    // The constructors of the effect objects wait a frame before they build
    // their pools; the encounter's fields come after them, as startup() does.
    for (int i = 0; i < 3; ++i) vm.run_frame(kFrame);
    if (source.info)
        static_cast<void>(initialize_game_init_instances(vm, *out->executable_, *source.info,
                                                         retail_hash(source.data_object.c_str()), out->world_));
    return out;
}

bool EffectScript::start(const std::string& function, const std::string& object) {
    const auto full = retail_hash(function.c_str());
    const auto owner = object.empty() ? 0u : retail_hash(object.c_str());
    for (const auto& candidate : executable_->objects) {
        if (!candidate->image || (owner && candidate->image->name != owner) || candidate->instances.empty()) continue;
        for (const auto index : candidate->image->functions) {
            const auto& entry = executable_->image.script.functions[index];
            if (entry.full_name != full) continue;
            auto& instance = *candidate->instances.front();
            auto* thread = vm_.add_thread(instance, {executable_, index});
            if (!thread) return false;
            if (entry.argument_bytes >= 4) {  // a method: `this`
                vm_.memory().write_u32(thread->sp, instance.object_address);
                thread->sp += 4;
            }
            return true;
        }
    }
    return false;
}

void EffectScript::step(float seconds) {
    carry_ = std::min(carry_ + seconds, 0.25f);
    while (carry_ >= kFrame) {
        carry_ -= kFrame;
        world_.step(kFrame);
        vm_.run_frame(kFrame);
    }
}

}  // namespace openusm::world
