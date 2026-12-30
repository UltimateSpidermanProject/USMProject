// N10: item entities, guns, bullets and thrown items (world/enemy_weapon).
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pc_script.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "format/pc_scene.h"
#include "format/pcanim.h"
#include "format/pcanim_preview.h"
#include "format/pcmesh.h"
#include "format/pcmesh_vertex.h"
#include "test_harness.h"
#include "world/enemy_weapon.h"

using namespace openusm;
using namespace openusm::world::weapon;

namespace {

bool near(float a, float b, float e = 1e-3f) { return std::fabs(a - b) <= e; }
float length(const Vec3& v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

std::string corpus() {
    const char* c = std::getenv("OPENUSM_CORPUS");
    return c ? c : "";
}

}  // namespace

OPENUSM_TEST(EnemyWeapon, the_move_mode_names_the_item_that_fires) {
    CHECK_TRUE(fired_weapon(3) == std::optional<std::size_t>(0));
    CHECK_TRUE(fired_weapon(5) == std::optional<std::size_t>(2));
    CHECK_TRUE(fired_weapon(16) == std::optional<std::size_t>(0));
    CHECK_TRUE(fires_both(16));
    CHECK_TRUE(!fires_both(3));
    // Melee, subdual, feed, holster and draw fire nothing.
    for (const int mode : {0, 1, 2, 14, 15}) CHECK_TRUE(!fired_weapon(mode));
}

OPENUSM_TEST(EnemyWeapon, an_empty_clip_reloads_and_that_trigger_shoots_nothing) {
    GunData gun;
    gun.clip_size = 2;
    gun.ammo = 2;
    GunState state(gun);
    CHECK_TRUE(state.trigger(gun) == GunState::Result::kFire);
    CHECK_TRUE(state.trigger(gun) == GunState::Result::kFire);
    CHECK_TRUE(state.trigger(gun) == GunState::Result::kReload);
    CHECK_TRUE(state.trigger(gun) == GunState::Result::kFire);
    // clip -1 never reloads.
    GunData endless;
    GunState police(endless);
    for (int i = 0; i < 50; ++i) CHECK_TRUE(police.trigger(endless) == GunState::Result::kFire);
}

OPENUSM_TEST(EnemyWeapon, a_trigger_delay_holds_the_shot) {
    GunData gun;
    gun.delay = 0.1f;
    GunState state(gun);
    CHECK_TRUE(state.trigger(gun) == GunState::Result::kNothing);
    CHECK_TRUE(state.trigger(gun) == GunState::Result::kNothing);  // ignored while pending
    CHECK_TRUE(state.tick(gun, 0.05f) == GunState::Result::kNothing);
    CHECK_TRUE(state.tick(gun, 0.06f) == GunState::Result::kFire);
    CHECK_TRUE(state.tick(gun, 0.06f) == GunState::Result::kNothing);
}

OPENUSM_TEST(EnemyWeapon, a_loop_gun_fires_until_it_is_released) {
    // SABLE_MERC's merc_24mmAR: ShootAuto runs 0.95 s, the signal at 0.23.
    GunData gun;
    gun.flags = GunData::kLoopMuzzle;
    gun.rate = 0.075f;
    gun.clip_size = gun.ammo = 20;
    GunState state(gun);
    for (int i = 0; i < 30; ++i) CHECK_TRUE(state.tick(gun, 1.0f / 60.0f) == GunState::Result::kNothing);
    CHECK_TRUE(state.trigger(gun) == GunState::Result::kFire);
    int shots = 1;
    for (int i = 0; i < 43; ++i) shots += state.tick(gun, 1.0f / 60.0f) == GunState::Result::kFire;
    // 0.075 s are five frames of 60 (4.5, never two shots in one).
    CHECK_EQ(shots, 1 + 43 / 5);
    CHECK_EQ(state.ammo, 20 - shots);
    CHECK_TRUE(state.release());
    CHECK_TRUE(!state.release());
    for (int i = 0; i < 60; ++i) CHECK_TRUE(state.tick(gun, 1.0f / 60.0f) == GunState::Result::kNothing);
    // The empty clip costs one beat of the burst, which goes on.
    state.ammo = 1;
    CHECK_TRUE(state.trigger(gun) == GunState::Result::kFire);
    CHECK_TRUE(state.tick(gun, 0.08f) == GunState::Result::kReload);
    CHECK_TRUE(state.tick(gun, 0.04f) == GunState::Result::kNothing);
    CHECK_TRUE(state.tick(gun, 0.04f) == GunState::Result::kFire);
    CHECK_EQ(state.ammo, 19);
    // Without the flag one trigger is one shot, whatever its rate.
    gun.flags = 0;
    GunState single(gun);
    CHECK_TRUE(single.trigger(gun) == GunState::Result::kFire);
    CHECK_TRUE(!single.firing);
    for (int i = 0; i < 60; ++i) CHECK_TRUE(single.tick(gun, 1.0f / 60.0f) == GunState::Result::kNothing);
}

OPENUSM_TEST(EnemyWeapon, the_stream_has_one_direction_until_release_and_one_shot_per_tick) {
    GunData gun;
    gun.flags = GunData::kLoopMuzzle;
    gun.rate = 0.075f;
    GunState state(gun);
    RetailRand rand{7};
    const Vec3 front{0,0,1}, side{1,0,0};
    CHECK_TRUE(state.trigger(gun) == GunState::Result::kFire);
    CHECK_TRUE(state.burst_aim(GunImpact::Flame,front,rand) == front);
    CHECK_TRUE(state.tick(gun,0.08f) == GunState::Result::kFire);
    CHECK_TRUE(state.trigger(gun) == GunState::Result::kNothing);
    CHECK_TRUE(state.burst_aim(GunImpact::Flame,side,rand) == front);
    CHECK_TRUE(state.release());
    CHECK_TRUE(state.trigger(gun) == GunState::Result::kFire);
    CHECK_TRUE(state.burst_aim(GunImpact::Flame,side,rand) == side);
}

OPENUSM_TEST(EnemyWeapon, a_street_pistol_can_miss_at_eight_metres_without_losing_point_blank_hits) {
    RetailRand rand{71};
    GunState state;
    const Vec3 aim{0,0,1};
    int hits = 0;
    for (int i=0; i<500; ++i) {
        const auto ray = state.burst_aim(GunImpact::SmallArms,aim,rand);
        CHECK_TRUE(near(length(ray),1.0f));
        const Vec3 end{ray[0]*16,1,ray[2]*16};
        CHECK_TRUE(segment_hits_capsule({0,1,0},end,{0,0,2},1.8f,0.36f).has_value());
        if (segment_hits_capsule({0,1,0},end,{0,0,8},1.8f,0.36f)) ++hits;
    }
    CHECK_TRUE(hits > 180 && hits < 330);
    CHECK_TRUE(state.burst_aim(GunImpact::Heavy,aim,rand) == aim);
}

OPENUSM_TEST(EnemyWeapon, the_flame_damage_window_does_not_block_other_damage) {
    for (int fps : {30,60,120}) {
        HeroGunResponse hero;
        int burns=0;
        for (int frame=0;frame<fps;++frame) {
            hero.advance(1.0f/static_cast<float>(fps));
            if (hero.takes(GunImpact::Flame)) ++burns;
            CHECK_TRUE(!hero.takes(GunImpact::Flame));
            CHECK_TRUE(hero.takes(GunImpact::SmallArms));
            CHECK_TRUE(hero.takes(GunImpact::Heavy));
        }
        CHECK_EQ(burns,3);
    }
}

OPENUSM_TEST(EnemyWeapon, spread_stays_inside_half_the_cone) {
    openusm::world::combo::RetailRand rand{7};
    const Vec3 aim{0, 0, 1};
    float widest = 0;
    for (int i = 0; i < 500; ++i) {
        const auto d = spread_direction(aim, {0, 1, 0}, 0.2f, rand);
        CHECK_TRUE(near(length(d), 1.0f));
        widest = std::fmax(widest, std::acos(std::fmin(1.0f, d[2])));
    }
    CHECK_TRUE(widest <= 0.1f + 1e-3f);
    CHECK_TRUE(widest > 0.08f);  // and it does use the cone
    const auto exact = spread_direction(aim, {0, 1, 0}, 0.0f, rand);
    CHECK_TRUE(near(exact[2], 1.0f));
}

OPENUSM_TEST(EnemyWeapon, a_bullet_holds_two_frames_then_flies_its_speed) {
    GunData gun;
    gun.bullet_speed = 50.0f;
    gun.range = 25.0f;
    auto bullet = make_bullet(gun, {0, 1, 0}, {0, 0, 1});
    Vec3 from{}, to{};
    int frames = 0, moving = 0;
    float travelled = 0;
    while (bullet.advance(1.0f / 60.0f, from, to) && frames < 1000) {
        ++frames;
        const float step = to[2] - from[2];
        if (step > 0) {
            ++moving;
            CHECK_TRUE(step <= 50.0f / 60.0f + 1e-3f);
            travelled += step;
        } else CHECK_TRUE(moving == 0);
    }
    CHECK_TRUE(frames - moving == 2);
    CHECK_TRUE(travelled > 23.0f);
    CHECK_TRUE(travelled < 25.5f);
}

OPENUSM_TEST(EnemyWeapon, segments_meet_a_standing_capsule) {
    const auto hit = segment_hits_capsule({0, 1, 0}, {0, 1, 10}, {0, 0, 5}, 1.8f, 0.36f);
    CHECK_TRUE(hit.has_value());
    if (hit) CHECK_TRUE(near(*hit, 0.464f, 0.01f));
    CHECK_TRUE(!segment_hits_capsule({1, 1, 0}, {1, 1, 10}, {0, 0, 5}, 1.8f, 0.36f));
    CHECK_TRUE(!segment_hits_capsule({0, 3, 0}, {0, 3, 10}, {0, 0, 5}, 1.8f, 0.36f));
    CHECK_TRUE(!segment_hits_capsule({0, 1, 0}, {0, 1, 4}, {0, 0, 5}, 1.8f, 0.36f));
}

OPENUSM_TEST(EnemyWeapon, a_thrown_arc_lands_on_its_target) {
    const Vec3 from{0, 1.5f, 0}, to{12, 0, 0};
    const auto v = ballistic_velocity(from, to, 15.0f, 1.0f);
    CHECK_TRUE(near(length(v), 15.0f, 0.01f));
    const float t = 12.0f / v[0];
    CHECK_TRUE(near(from[1] + v[1] * t - 0.5f * 9.8f * t * t, 0.0f, 0.02f));
    // Out of reach: 45 degrees.
    const auto far = ballistic_velocity(from, {500, 0, 0}, 15.0f, 1.0f);
    CHECK_TRUE(near(far[0], far[1], 0.01f));
}

OPENUSM_TEST(EnemyWeapon, the_struck_body_takes_the_scaled_damage) {
    ProjectileData p;
    p.damage = 9;
    p.damage_scale = 1.5f;
    CHECK_TRUE(p.amount(true) == 13.0f);  // int(13.5)
    CHECK_TRUE(p.amount(false) == 9.0f);
}

OPENUSM_TEST(EnemyWeaponCorpus, items_decode_to_the_values_read_by_hand) {
    const auto root = corpus();
    if (root.empty()) SKIP_AT("set OPENUSM_CORPUS for the weapon entities");
    struct Row { const char *pack, *item; WeaponKind kind; float damage; int clip; };
    int read = 0;
    for (const Row& r : std::initializer_list<Row>{
             {"S02_SHOCKER_PACK", "cop_pistol", WeaponKind::kGun, 2.5f, -1},
             {"CITY_SKINHEAD_GANG", "skins_flamethrower", WeaponKind::kGun, 8.0f, -1},
             {"CITY_MERC_GANG", "merc_24mmAR", WeaponKind::kGun, 2.5f, 20},
             {"PK_V03_THROW_DOWN", "SABLE_MERCSHOTGUN", WeaponKind::kGun, 2.0f, 8},
             {"PK_V03_THROW_DOWN", "SABLE_MERCGRENADELAUNCHER", WeaponKind::kProjectile, 15.0f, 0}}) {
        const auto bytes = fs::read_file(root + "/" + r.pack + ".PCPACK");
        if (!bytes) continue;
        const auto directory = format::parse_pcpack_directory(bytes->data(), bytes->size());
        if (!directory) continue;
        for (const auto& row : directory->generic_entries) {
            if (row.key_type != 4 || row.name_hash != retail_hash(r.item) || !row.payload_size) continue;
            const auto view = format::pcpack_payload_view(bytes->data(), bytes->size(), row);
            if (!view) continue;
            const auto data = parse_weapon_entity(view->data, view->size);
            CHECK_TRUE(data.has_value());
            if (!data) continue;
            ++read;
            if (row.name_hash == retail_hash("skins_flamethrower")) {
                CHECK_TRUE(gun_impact(data->gun,row.name_hash,true) == GunImpact::Flame);
                CHECK_TRUE(near(data->gun.rate,0.075f));
                CHECK_TRUE((data->gun.flags & GunData::kLoopMuzzle)!=0);
            } else if (row.name_hash == retail_hash("cop_pistol") || row.name_hash == retail_hash("merc_24mmAR")) {
                CHECK_TRUE(gun_impact(data->gun,row.name_hash,false) == GunImpact::SmallArms);
                CHECK_TRUE(gun_impact(data->gun,row.name_hash,true) == GunImpact::Heavy);
            }
            std::printf("    %s kind=%d damage=%.2f clip=%d spread=%.4f speed=%.1f\n", r.item, static_cast<int>(data->kind),
                        static_cast<double>(data->kind == WeaponKind::kGun ? data->gun.damage : static_cast<float>(data->projectile.damage)),
                        data->gun.clip_size, static_cast<double>(data->gun.spread), static_cast<double>(data->gun.bullet_speed));
            CHECK_TRUE(data->kind == r.kind);
            // How long each effect lives (record +0x10, 0x4EFC00).
            if (r.kind == WeaponKind::kGun)
                for (const float seconds : {data->gun.fire_seconds, data->gun.ricochet_seconds, data->gun.body_seconds})
                    CHECK_TRUE(near(seconds, 0.2f) || near(seconds, 0.5f) || near(seconds, 1.0f));
            if (r.kind == WeaponKind::kGun) CHECK_TRUE(near(data->gun.damage, r.damage));
            else CHECK_TRUE(data->projectile.damage == static_cast<int>(r.damage));
            break;
        }
    }
    CHECK_TRUE(read >= 3);  // positive control
}

OPENUSM_TEST(EnemyWeaponCorpus, the_pistol_script_names_its_effects) {
    const auto root = corpus();
    if (root.empty()) SKIP_AT("set OPENUSM_CORPUS for the weapon entities");
    const auto bytes = fs::read_file(root + "/S02_SHOCKER_PACK.PCPACK");
    if (!bytes) return;
    const auto directory = format::parse_pcpack_directory(bytes->data(), bytes->size());
    CHECK_TRUE(static_cast<bool>(directory));
    if (!directory) return;
    bool found = false;
    for (const auto& row : directory->generic_entries) {
        if (row.key_type != 15 || row.name_hash != retail_hash("cop_pistol") || !row.payload_size) continue;
        const auto view = format::pcpack_payload_view(bytes->data(), bytes->size(), row);
        if (!view) continue;
        const auto script = format::parse_pc_script(view->data, view->size);
        if (!script) continue;
        const auto fx = read_weapon_effects(*script);
        found = true;
        CHECK_TRUE(retail_hash(fx.muzzle) == retail_hash("fx_muzrevolver"));
        CHECK_TRUE(retail_hash(fx.ricochet) == retail_hash("fx_bullethit"));
        CHECK_TRUE(retail_hash(fx.body) == retail_hash("fx_bullethit_character"));
        CHECK_TRUE(retail_hash(fx.decal) == retail_hash("fx_bullet_hole"));
        CHECK_TRUE(fx.muzzle_more.empty() && fx.body_on_venom.empty());
        CHECK_TRUE(near(fx.decal_seconds, 20.0f));
        break;
    }
    CHECK_TRUE(found);
}

// The Hammers' submachine gun runs the script of another name.
OPENUSM_TEST(EnemyWeaponCorpus, a_gun_runs_the_script_it_names) {
    const auto root = corpus();
    if (root.empty()) SKIP_AT("set OPENUSM_CORPUS for the weapon entities");
    for (const auto& [pack, item, script] : {std::array{"/CITY_FTB_GANG.PCPACK", "fou_SMG", "MP5"},
                                             std::array{"/CH_VWR_SHIELD_AGENT.PCPACK", "shield_energyrifle", "SABLE_MERCENERGYRIFLE"},
                                             std::array{"/CH_VWR_GMU_COP_FAT.PCPACK", "cop_pistol", "cop_pistol"},
                                             std::array{"/CITY_MERC_GANG.PCPACK", "merc_pistol", ""}}) {
        const auto bytes = fs::read_file(root + pack);
        CHECK_TRUE(bytes.has_value());
        const auto directory = format::parse_pcpack_directory(bytes->data(), bytes->size());
        bool found = false, there = !*script;
        for (const auto& row : directory->generic_entries) {
            if (row.key_type == 15 && row.name_hash == retail_hash(script) && row.payload_size) there = true;
            if (row.key_type != 4 || row.name_hash != retail_hash(item) || !row.payload_size) continue;
            const auto view = format::pcpack_payload_view(bytes->data(), bytes->size(), row);
            if (row.name_hash == retail_hash("shield_energyrifle"))
                for (const auto& other : directory->generic_entries) {
                    if (other.key_type != 15 || other.name_hash != retail_hash(script) || !other.payload_size) continue;
                    const auto code = format::pcpack_payload_view(bytes->data(), bytes->size(), other);
                    const auto parsed = format::parse_pc_script(code->data, code->size);
                    CHECK_TRUE(parsed.has_value());
                    const auto fx = read_weapon_effects(*parsed);
                    CHECK_EQ(retail_hash(fx.muzzle), retail_hash("fx_nrg_muzrifle"));
                    CHECK_TRUE(fx.muzzle_more.size() == 1 && retail_hash(fx.muzzle_more.front()) == retail_hash("fx_ratatat"));
                    CHECK_EQ(retail_hash(fx.body), retail_hash("fx_nrghit"));
                    CHECK_EQ(retail_hash(fx.body_on_venom), retail_hash("fx_vnm_nrghit"));
                }
            found = view && weapon_script(view->data, view->size) == (*script ? retail_hash(script) : 0u);
        }
        CHECK_TRUE(found && there);
    }
}

// U15: RATATAT shows with the muzzle flash, and an item may name another's script.
OPENUSM_TEST(EnemyWeaponCorpus, the_energy_rifle_says_ratatat) {
    const auto root = corpus();
    if (root.empty()) SKIP_AT("set OPENUSM_CORPUS for the weapon entities");
    const auto bytes = fs::read_file(root + "/CITY_SHIELD_AGENT.PCPACK");
    if (!bytes) return;
    const auto directory = format::parse_pcpack_directory(bytes->data(), bytes->size());
    CHECK_TRUE(static_cast<bool>(directory));
    if (!directory) return;
    const auto payload = [&](const char* name, std::uint32_t type) -> std::optional<format::PcPackPayloadView> {
        for (const auto& row : directory->generic_entries)
            if (row.key_type == type && row.name_hash == retail_hash(name) && row.payload_size)
                if (const auto view = format::pcpack_payload_view(bytes->data(), bytes->size(), row)) return *view;
        return std::nullopt;
    };
    const auto item = payload("shield_energyrifle", 4), code = payload("SABLE_MERCENERGYRIFLE", 15);
    CHECK_FALSE(payload("shield_energyrifle", 15).has_value());
    CHECK_TRUE(item && code);
    if (!item || !code) return;
    const auto script = format::parse_pc_script(code->data, code->size);
    CHECK_TRUE(static_cast<bool>(script));
    if (!script) return;
    CHECK_TRUE(item_uses_script(item->data, item->size, retail_hash("SABLE_MERCENERGYRIFLE"), *script));
    CHECK_FALSE(item_uses_script(item->data, item->size, retail_hash("MP5"), *script));
    const auto fx = read_weapon_effects(*script);
    CHECK_TRUE(retail_hash(fx.muzzle) == retail_hash("fx_nrg_muzrifle"));
    CHECK_EQ(fx.muzzle_more.size(), std::size_t{1});
    CHECK_TRUE(!fx.muzzle_more.empty() && retail_hash(fx.muzzle_more.front()) == retail_hash("fx_ratatat"));
}

// 0x4FFA80: a gunner stood unhurt under a policeman's fire because his own
// categories have "Shoot" and the shot carried it.
OPENUSM_TEST(EnemyWeapon, a_bullet_cannot_be_dodged) {
    openusm::world::combo::ComboMove shot;
    shot.category_hash = retail_hash("Shoot");
    shot.results_field_8 = retail_hash("Wounded_Right");
    shot.results_field_c = retail_hash("Dodge");
    shot.move_class = 7;
    const auto hit = bullet_hit(shot);
    CHECK_EQ(hit.category_hash, std::uint32_t{0});
    CHECK_EQ(hit.results_field_c, std::uint32_t{0});
    CHECK_EQ(hit.move_class, 0x11);
    CHECK_EQ(hit.results_field_8, retail_hash("Wounded_Right"));  // he still reacts
}

// 0x4C3270 and 0x50C090 over the ported masks: a friend is spared only by a
// weapon that carries the flag, and a victim without a team differs.
OPENUSM_TEST(EnemyWeapon, shots_spare_friends_only_with_the_team_flag) {
    using openusm::world::ai_team::Team;
    const std::optional<Team> gang = Team::GangSkinhead, hero = Team::Spiderman, none;
    CHECK_TRUE(openusm::world::ai_team::friendly(Team::GangSkinhead, Team::GangSkinhead));  // what the rest rests on
    CHECK_TRUE(!openusm::world::ai_team::friendly(Team::GangSkinhead, Team::Spiderman));
    CHECK_TRUE(bullet_may_hit(true, gang, hero));
    CHECK_TRUE(!bullet_may_hit(true, gang, gang));
    CHECK_TRUE(bullet_may_hit(false, gang, gang));
    CHECK_TRUE(!bullet_may_hit(true, gang, none));
    CHECK_TRUE(!bullet_may_hit(true, none, hero));
    CHECK_TRUE(blast_may_hit(true, gang, hero));
    CHECK_TRUE(!blast_may_hit(true, gang, gang));
    CHECK_TRUE(blast_may_hit(false, gang, gang));
    CHECK_TRUE(blast_may_hit(true, gang, none));
}

// The SHIELD agent plays clips made on a skeleton that numbers its extra
// channels differently: his rifle used to float 0.7 m away from the hand.
OPENUSM_TEST(EnemyWeaponCorpus, borrowed_clips_keep_the_grip_in_the_hand) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the SHIELD agent");
    const auto pack = openusm::fs::read_file(std::string(root) + "/CH_VWR_SHIELD_AGENT.PCPACK");
    CHECK_TRUE(pack.has_value());
    namespace fmt = openusm::format;
    const auto directory = fmt::parse_pcpack_directory(pack->data(), pack->size());
    CHECK_TRUE(directory.has_value());
    const auto resource = [&](unsigned type, std::uint32_t name) {
        for (const auto& row : directory->tl_entries)
            if (row.tl_type == type && row.name_hash == name && row.payload_size)
                if (const auto view = fmt::pcpack_payload_view(pack->data(), pack->size(), row))
                    return fmt::PcmeshBytes{view->data, view->size};
        return fmt::PcmeshBytes{};
    };
    const auto agent = openusm::retail_hash("SHIELD_AGENT");
    const auto rig = resource(11, agent), mesh_bytes = resource(2, agent);
    const auto mesh = fmt::parse_pcmesh(mesh_bytes.data, mesh_bytes.size);
    CHECK_TRUE(mesh.has_value());
    const auto geometry = fmt::decode_pcmesh_mesh(mesh_bytes.data, mesh_bytes.size, *mesh, 0);
    CHECK_TRUE(geometry.has_value());
    std::size_t checked = 0;
    for (const auto& row : directory->tl_entries) {
        if (row.tl_type != 8 || !row.payload_size) continue;
        const auto view = fmt::pcpack_payload_view(pack->data(), pack->size(), row);
        const auto bank = view ? fmt::parse_pcanim(view->data, view->size)
                               : openusm::Result<fmt::PcanimBank>(openusm::Error::OffsetOutOfRange);
        if (!bank) continue;
        for (const char* name : {"gss_idl", "gss_run", "gss_gunfirednlt", "gss_gunfireuplt"})
            for (std::size_t i = 0; i < bank->clips.size(); ++i) {
                if (bank->clips[i].name.hash != openusm::retail_hash(name)) continue;
                const auto made_on = bank->skeletons.at(bank->clips[i].skeleton_index).hash;
                const auto clip = fmt::build_pcanim_preview({view->data, view->size}, i, rig, mesh_bytes, mesh->meshes[0],
                                                            *geometry, made_on == agent ? rig : resource(11, made_on));
                CHECK_TRUE(clip.has_value());
                CHECK_EQ(clip->right_prop.size(), clip->frames);
                CHECK_EQ(clip->right_hand.size(), clip->frames);
                for (std::size_t f = 0; f < clip->frames; ++f) {
                    const auto& grip = clip->right_prop[f];
                    const auto& hand = clip->right_hand[f];
                    CHECK_TRUE(std::hypot(std::hypot(grip[12] - hand[0], grip[13] - hand[1]), grip[14] - hand[2]) < 0.2f);
                }
                ++checked;
            }
    }
    CHECK_TRUE(checked >= 4);
}

// Silver Sable's darts drain the hero; the other guns of her pack do not.
OPENUSM_TEST(EnemyWeaponCorpus, the_dart_gun_poisons) {
    const auto root = corpus();
    if (root.empty()) SKIP_AT("set OPENUSM_CORPUS for the weapon entities");
    const auto bytes = fs::read_file(root + "/S10_P4.PCPACK");
    CHECK_TRUE(bytes.has_value());
    const auto directory = format::parse_pcpack_directory(bytes->data(), bytes->size());
    CHECK_TRUE(static_cast<bool>(directory));
    int seen = 0;
    for (const auto& row : directory->generic_entries) {
        const bool dart = row.name_hash == retail_hash("SABLE_DARTGUN");
        if (row.key_type != 15 || !row.payload_size || (!dart && row.name_hash != retail_hash("SABLE_MERCENERGYRIFLE"))) continue;
        const auto code = format::pcpack_payload_view(bytes->data(), bytes->size(), row);
        const auto parsed = format::parse_pc_script(code->data, code->size);
        CHECK_TRUE(parsed.has_value());
        const auto fx = read_weapon_effects(*parsed);
        CHECK_EQ(fx.poison, dart ? 5.0f : 0.0f);
        CHECK_EQ(fx.poison_seconds, dart ? 2.0f : 0.0f);
        ++seen;
    }
    CHECK_EQ(seen, 2);
}
