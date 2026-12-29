// Tests for engine/world/jump_types: the retail per-type jump launch.
// Expected values are derived from the formulas recovered from USM.exe (see
// jump_types.h); the corpus test reads the BASE_AI jump rows when
// OPENUSM_CORPUS is set and skips otherwise.

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/ai_state_graph.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/jump_types.h"

namespace {

using namespace openusm::world::jump;

bool near(float a, float b, float eps = 1e-4f) { return std::fabs(a-b) <= eps; }
bool near3(const Vec3& a, const Vec3& b, float eps = 1e-4f) {
    return near(a[0],b[0],eps) && near(a[1],b[1],eps) && near(a[2],b[2],eps);
}
std::string show(const Vec3& v) {
    return "(" + std::to_string(v[0]) + ", " + std::to_string(v[1]) + ", " + std::to_string(v[2]) + ")";
}
#define CHECK_VEC(a, b) CHECK_MSG(near3((a), (b)), show(a) + " vs " + show(b))
#define CHECK_FLOAT(a, b) CHECK_MSG(near((a), (b)), std::to_string(a) + " vs " + std::to_string(b))

Vec3 expected_force(const Vec3& dir, const Vec3& up, float h, float d, float m) {
    const auto f = calculate_force_vector(h,d,m);
    return {dir[0]*f.horizontal+up[0]*f.vertical, dir[1]*f.horizontal+up[1]*f.vertical,
            dir[2]*f.horizontal+up[2]*f.vertical};
}

LaunchContext context(JumpType type, float h, float d, float m = 1) {
    LaunchContext c;
    c.type = type;
    c.height = h;
    c.distance = d;
    c.gravity_multiplier = m;
    return c;
}

}  // namespace

OPENUSM_TEST(JumpTypes, calculate_force_vector_matches_retail_formula) {
    // g = 9.8*3.75 = 36.75: v = sqrt(2*6*36.75) = 21, T = 42/36.75, d/T = 14.
    const auto run = calculate_force_vector(6,16,3.75f);
    CHECK_FLOAT(run.vertical,21.0f);
    CHECK_FLOAT(run.horizontal,14.0f);
    // Heights below 0.01 are raised to 0.01 (PC 0x4BDA0F).
    const auto low = calculate_force_vector(0,5,1);
    CHECK_FLOAT(low.vertical,std::sqrt(2*0.01f*9.8f));
    CHECK_FLOAT(calculate_force_vector(-3,5,1).vertical,low.vertical);
    // A non-positive gravity leaves both components at zero.
    const auto none = calculate_force_vector(6,16,0);
    CHECK_FLOAT(none.vertical,0.0f);
    CHECK_FLOAT(none.horizontal,0.0f);
}

OPENUSM_TEST(JumpTypes, compute_force_negates_up_for_negative_height) {
    // Spidey's jump_wall_release_height is -1: the push points down the up axis.
    const Vec3 f = compute_force({1,0,0},{0,1,0},-1,0,1);
    CHECK_VEC(f,(Vec3{0,-std::sqrt(0.196f),0}));
    // combine_force (0x44A580) does not negate.
    CHECK_VEC(combine_force({1,0,0},{0,1,0},-1,0,1),(Vec3{0,std::sqrt(0.196f),0}));
    // The direction keeps its magnitude.
    CHECK_VEC(compute_force({0.5f,0,0},{0,1,0},6,16,3.75f),(Vec3{7,21,0}));
}

OPENUSM_TEST(JumpTypes, perfect_force_reaches_the_apex_and_the_target) {
    const Vec3 start{0,0,0}, target{30,10,0};
    const Vec3 f = calculate_perfect_force_vector(start,target,14,1);
    // Apex height vy^2/(2g) is max_y - start.y; flight time covers the rise
    // and the fall to target.y, and the horizontal speed spans the gap in it.
    CHECK_FLOAT(f[1]*f[1]/(2*9.8f),14.0f);
    const float time = f[1]/9.8f+std::sqrt(2*(14-10)/9.8f);
    CHECK_FLOAT(f[0]*time,30.0f);
    CHECK_FLOAT(f[2],0.0f);
}

OPENUSM_TEST(JumpTypes, traits_follow_initiate_switch) {
    struct Row {
        JumpType type;
        Launcher launcher;
        bool two_phase;
        float scale, rate;
        AirControlStart start;
        ReleaseButton release;
    };
    using L = Launcher;
    using A = AirControlStart;
    using R = ReleaseButton;
    const Row rows[] = {
        {JumpType::Fall, L::Ground, false, 0.4f, 0, A::FirstFrame, R::None},
        {JumpType::Run, L::Ground, false, 1, 0, A::FirstFrame, R::Jump},
        {JumpType::Double, L::Air, false, 1, 0, A::FirstFrame, R::Jump},
        {JumpType::DoubleIdle, L::Air, false, 1, 0, A::FirstFrame, R::Jump},
        {JumpType::OffWall, L::Wall, true, 0.4f, 0.5f, A::AfterPhaseTwo, R::Jump},
        {JumpType::WallRelease, L::Wall, true, 0.4f, 0.5f, A::AfterPhaseTwo, R::None},
        {JumpType::WallIdle, L::Wall, true, 0.4f, 0.5f, A::AfterPhaseTwo, R::Jump},
        {JumpType::WallRun, L::Wall, true, 0.4f, 0.5f, A::AfterPhaseTwo, R::Jump},
        {JumpType::WallCrawl, L::Wall, true, 0.4f, 0.5f, A::AfterPhaseTwo, R::Jump},
        {JumpType::ToSwing, L::Ground, false, 1, 0, A::FirstFrame, R::None},
        {JumpType::SlowSwing, L::Swing, false, 1, 0, A::FirstFrame, R::None},
        {JumpType::FastSwing, L::Swing, false, 1, 0, A::FirstFrame, R::None},
        {JumpType::ZipGround, L::Ground, false, 0, 0, A::FirstFrame, R::None},
        {JumpType::ZipAir, L::ZipAir, false, 0, 2, A::FirstFrame, R::None},
        {JumpType::GlassHouse, L::GlassHouse, false, 0, 0, A::FirstFrame, R::None},
        {JumpType::SuperJumpRun, L::SuperJump, true, 1, 0, A::AfterPhaseTwo, R::SuperJump},
        {JumpType::SuperJumpWallIdle, L::SuperJump, false, 1, 0, A::FirstFrame, R::SuperJump},
        {JumpType::SuperJumpWall, L::SuperJumpWall, true, 1, 0, A::AfterPhaseTwo, R::SuperJump},
        {JumpType::InstantSuperJumpWall, L::SuperJumpWall, false, 1, 0, A::AtInitiate, R::SuperJump},
        {JumpType::PoleSwing, L::PoleSwing, false, 1, 0, A::FirstFrame, R::Jump},
        {JumpType::FlyingStart, L::None, false, 1, 0, A::FirstFrame, R::None},
    };
    CHECK_EQ(sizeof(rows)/sizeof(rows[0]),static_cast<std::size_t>(kJumpTypeCount));
    for (const auto& row : rows) {
        const auto t = jump_type_traits(row.type);
        CHECK_EQ(t.launcher,row.launcher);
        CHECK_EQ(t.two_phase,row.two_phase);
        CHECK_FLOAT(t.air_control_scale,row.scale);
        CHECK_FLOAT(t.air_control_rate,row.rate);
        CHECK_EQ(t.air_control_start,row.start);
        CHECK_EQ(t.release_button,row.release);
    }
    CHECK_EQ(jump_type_traits(JumpType::WallRun).phase_one_launcher,L::FromWall);
    CHECK_EQ(jump_type_traits(JumpType::WallIdle).phase_one_launcher,L::ZeroForce);
    CHECK_EQ(jump_type_traits(JumpType::SuperJumpRun).phase_one_launcher,L::ZeroForce);
}

OPENUSM_TEST(JumpTypes, ground_launcher_direction) {
    auto c = context(JumpType::Run,6,16,3.75f);
    c.velocity = {1,0,2};
    c.stick = {0.5f,0,0};
    auto r = initiate_launch(c);
    CHECK_EQ(r.launcher,Launcher::Ground);
    CHECK_VEC(r.force,(Vec3{7,21,0}));
    // Ground jumps keep the current velocity; the force is added on top.
    CHECK_FALSE(r.velocity_written);
    CHECK_VEC(r.velocity,(Vec3{1,0,2}));
    CHECK_FLOAT(r.air_control_scale,1.0f);
    CHECK_FALSE(r.air_control_on);
    // |stick|^2 <= 0.01: forward * 0.01 (PC 0x44ABDE).
    c.stick = {0.05f,0,0};
    CHECK_VEC(initiate_launch(c).force,(Vec3{0,21,0.14f}));
    c.stick_scale = 2;
    c.stick = {0.5f,0,0};
    CHECK_VEC(initiate_launch(c).force,(Vec3{14,21,0}));
    // zip_ground ignores the stick and uses the unscaled forward axis.
    c.type = JumpType::ZipGround;
    CHECK_VEC(initiate_launch(c).force,(Vec3{0,21,14}));
    // The force uses the actor's up axis, not world up.
    c.type = JumpType::Fall;
    c.actor_up = {0,0,1};
    c.actor_forward = {0,-1,0};
    c.stick = {};
    CHECK_VEC(initiate_launch(c).force,(Vec3{0,-0.14f,21}));
}

OPENUSM_TEST(JumpTypes, super_wall_jumps_lerp_direction_toward_up) {
    auto c = context(JumpType::InstantSuperJumpWall,4,25,1);
    c.stick = {0.6f,0.8f,0};
    // d = 0.8: dir = dir*0.2 + up*0.8 = (0.12, 0.96, 0).
    const auto r = initiate_launch(c);
    CHECK_EQ(r.launcher,Launcher::Ground);
    CHECK_VEC(r.force,expected_force({0.12f,0.96f,0},{0,1,0},4,25,1));
    CHECK_TRUE(r.air_control_on);
    c.type = JumpType::Run;
    CHECK_VEC(initiate_launch(c).force,expected_force({0.6f,0.8f,0},{0,1,0},4,25,1));
    // A downward stick (d <= 0) is left alone.
    c.type = JumpType::SuperJumpWall;
    c.phase_two = true;
    c.stick = {0.6f,-0.8f,0};
    CHECK_VEC(initiate_launch(c).force,expected_force({0.6f,-0.8f,0},{0,1,0},4,25,1));
}

OPENUSM_TEST(JumpTypes, wall_family_two_phases) {
    auto c = context(JumpType::WallIdle,3,12,1);
    c.velocity = {3,-5,4};
    c.actor_up = {0,0,1};
    c.surface_normal = {1,0,0};
    // Phase one cancels all velocity and launches nothing.
    auto r = initiate_launch(c);
    CHECK_EQ(r.launcher,Launcher::ZeroForce);
    CHECK_TRUE(r.velocity_written);
    CHECK_VEC(r.velocity,(Vec3{0,0,0}));
    CHECK_VEC(r.force,(Vec3{0,0,0}));
    // Phase two zeroes the vertical speed only and pushes along the surface
    // normal (horizontal) and the actor's up axis (vertical).
    c.phase_two = true;
    r = initiate_launch(c);
    CHECK_EQ(r.launcher,Launcher::Wall);
    CHECK_VEC(r.velocity,(Vec3{3,0,4}));
    CHECK_VEC(r.force,expected_force({1,0,0},{0,0,1},3,12,1));
    CHECK_FLOAT(r.air_control_scale,0.4f);
    CHECK_FLOAT(r.air_control_rate,0.5f);
    // wall_release with a negative height pushes against the up axis.
    c.type = JumpType::WallRelease;
    c.height = -1;
    c.distance = 0;
    CHECK_VEC(initiate_launch(c).force,(Vec3{0,0,-std::sqrt(0.196f)}));
}

OPENUSM_TEST(JumpTypes, wall_run_uses_velocity_direction) {
    auto c = context(JumpType::WallRun,8,15,1);
    c.phase_two = true;
    c.velocity = {3,2,4};
    c.surface_normal = {1,0,0};
    auto r = initiate_launch(c);
    CHECK_VEC(r.velocity,(Vec3{3,0,4}));
    CHECK_VEC(r.force,expected_force({0.6f,0,0.8f},{0,1,0},8,15,1));
    // No horizontal velocity: the surface normal.
    c.velocity = {0,7,0};
    CHECK_VEC(initiate_launch(c).force,expected_force({1,0,0},{0,1,0},8,15,1));
    // Phase one goes through initiate_from_wall.
    c.phase_two = false;
    c.velocity = {1,1,1};
    r = initiate_launch(c);
    CHECK_EQ(r.launcher,Launcher::FromWall);
    CHECK_FALSE(r.velocity_written);
    CHECK_VEC(r.force,(Vec3{0,8,15}));
}

OPENUSM_TEST(JumpTypes, from_wall_uses_height_and_distance_as_speeds) {
    auto c = context(JumpType::WallRun,8,15,1);
    // Upright actor (|up.y| >= 0.8): flat forward; H scales when forward dips.
    c.actor_forward = {0,-0.6f,0.8f};
    auto r = initiate_launch(c);
    CHECK_VEC(r.force,(Vec3{0,3.2f,15}));
    CHECK_TRUE(r.facing.has_value());
    CHECK_VEC(*r.facing,(Vec3{0,0,1}));
    // On a wall the up axis plus five times the flat stick picks the side.
    c.actor_forward = {0,0,1};
    c.actor_up = {1,0,0};
    c.stick = {0,0.9f,0.5f};
    const float k = 1.0f/std::sqrt(1+2.5f*2.5f);
    r = initiate_launch(c);
    CHECK_VEC(r.force,(Vec3{15*k,8,15*2.5f*k}));
    c.stick = {};
    CHECK_VEC(initiate_launch(c).force,(Vec3{15,8,0}));
}

OPENUSM_TEST(JumpTypes, super_jump_run_picks_launcher_from_up_axis) {
    auto c = context(JumpType::SuperJumpRun,45,120,1);
    c.velocity = {2,0,0};
    auto r = initiate_launch(c);
    CHECK_EQ(r.launcher,Launcher::ZeroForce);
    CHECK_FALSE(r.velocity_written);
    CHECK_VEC(r.force,(Vec3{0,0,0}));
    c.phase_two = true;
    c.stick = {0,0,1};
    CHECK_EQ(initiate_launch(c).launcher,Launcher::Ground);
    c.actor_up = {0.3f,0.95f,0};
    CHECK_EQ(initiate_launch(c).launcher,Launcher::FromWall);
    c.type = JumpType::SuperJumpWallIdle;
    c.phase_two = false;
    CHECK_EQ(initiate_launch(c).launcher,Launcher::FromWall);
}

OPENUSM_TEST(JumpTypes, double_jump_vertical_reset) {
    auto c = context(JumpType::Double,6.75f,7,1);
    c.previous_type = JumpType::Run;
    c.velocity = {1,5,0};
    auto r = initiate_launch(c);
    CHECK_EQ(r.launcher,Launcher::Air);
    CHECK_VEC(r.velocity,(Vec3{1,0,0}));
    CHECK_VEC(r.force,expected_force({0,0,1},{0,1,0},6.75f,7,1));
    // After a fall the vertical speed is kept while rising, zeroed while falling.
    c.previous_type = JumpType::Fall;
    r = initiate_launch(c);
    CHECK_FALSE(r.velocity_written);
    CHECK_VEC(r.velocity,(Vec3{1,5,0}));
    c.velocity = {1,-5,0};
    CHECK_VEC(initiate_launch(c).velocity,(Vec3{1,0,0}));
}

OPENUSM_TEST(JumpTypes, swing_release_rebuilds_velocity) {
    auto c = context(JumpType::FastSwing,1.75f,4.6f,1);
    c.swing_nerf_threshold = 0.4f;
    c.swing_time = 1;
    c.velocity = {3,4,0};
    auto r = initiate_launch(c);
    CHECK_TRUE(r.velocity_written);
    CHECK_VEC(r.velocity,(Vec3{3,4,0}));
    CHECK_VEC(r.force,expected_force({0,0,1},{0,1,0},1.75f,4.6f,1));
    // Horizontal speed is capped at 35 (0x91F670) on the whole vector.
    c.swing_vel_mul = 20;
    CHECK_VEC(initiate_launch(c).velocity,(Vec3{35,80*35.0f/60,0}));
    // Short swings are nerfed by (time/threshold)^2.
    c.swing_vel_mul = 1;
    c.swing_time = 0.2f;
    CHECK_VEC(initiate_launch(c).velocity,(Vec3{0.75f,1,0}));
    // Downward speed is dropped before renormalising.
    c.swing_time = 1;
    c.velocity = {3,-4,0};
    CHECK_VEC(initiate_launch(c).velocity,(Vec3{5,0,0}));
}

OPENUSM_TEST(JumpTypes, zip_air_uses_perfect_force) {
    auto c = context(JumpType::ZipAir,15,15,1);
    c.zip_target = {40,10,0};
    c.zip_distance_limit = 30;
    c.zip_arc_height = 4;
    c.velocity = {12,-3,5};
    const auto r = initiate_launch(c);
    CHECK_VEC(r.force,calculate_perfect_force_vector({0,0,0},{30,10,0},14,1));
    CHECK_VEC(r.velocity,(Vec3{12*10.0f/13,-3,5*10.0f/13}));
    CHECK_FLOAT(r.air_control_scale,0.0f);
    CHECK_FLOAT(r.air_control_rate,2.0f);
}

OPENUSM_TEST(JumpTypes, glass_house_and_pole_swing_reset_velocity) {
    auto c = context(JumpType::GlassHouse,6,5,1);
    c.glass_house_target = {0,5,-3};
    c.velocity = {4,4,4};
    auto r = initiate_launch(c);
    CHECK_VEC(r.velocity,(Vec3{0,0,0}));
    const auto f = calculate_force_vector(6,5,1);
    CHECK_VEC(r.force,(Vec3{0,f.vertical,-0.1f*f.horizontal}));
    CHECK_VEC(*r.facing,(Vec3{0,0,-1}));
    c.glass_house_target = {};
    CHECK_VEC(*initiate_launch(c).facing,(Vec3{0,0,1}));
    // Pole swing ignores jump_params: height 10, distance 15, world up.
    c = context(JumpType::PoleSwing,99,99,1);
    c.actor_forward = {0,0.6f,0.8f};
    c.actor_up = {1,0,0};
    c.velocity = {1,2,3};
    r = initiate_launch(c);
    CHECK_VEC(r.velocity,(Vec3{0,0,0}));
    CHECK_VEC(r.force,(Vec3{0,14,5.25f}));
}

OPENUSM_TEST(JumpTypes, flying_start_reapplies_carried_force) {
    auto c = context(JumpType::FlyingStart,0,0,1);
    c.carried_force = {1,2,3};
    c.velocity = {4,5,6};
    const auto r = initiate_launch(c);
    CHECK_EQ(r.launcher,Launcher::None);
    CHECK_VEC(r.force,(Vec3{1,2,3}));
    CHECK_VEC(r.velocity,(Vec3{4,5,6}));
}

OPENUSM_TEST(JumpTypes, launch_adds_force_over_mass) {
    CHECK_VEC(apply_force_increment({1,2,3},{4,6,8},2),(Vec3{3,5,7}));
    CHECK_VEC(apply_force_increment({1,2,3},{4,6,8},0),(Vec3{1,2,3}));
    LaunchResult r;
    r.velocity = {1,0,0};
    r.force = {0,21,14};
    CHECK_VEC(launch_velocity(r,1),(Vec3{1,21,14}));
}

OPENUSM_TEST(JumpTypes, air_control_scale_ramps_and_clamps) {
    CHECK_FLOAT(advance_air_control_scale(0.4f,0.5f,1.0f/30),0.4f+0.5f/30);
    CHECK_FLOAT(advance_air_control_scale(0.4f,0.5f,2),1.0f);
    CHECK_FLOAT(advance_air_control_scale(0,2,0.25f),0.5f);
    CHECK_FLOAT(advance_air_control_scale(0.7f,0,5),0.7f);
    CHECK_FLOAT(advance_air_control_scale(0.2f,-1,1),0.0f);
}

OPENUSM_TEST(JumpTypes, air_transitions) {
    CHECK_FALSE(can_double_jump(JumpType::Double,true,1));
    CHECK_FALSE(can_double_jump(JumpType::GlassHouse,true,1));
    CHECK_TRUE(can_double_jump(JumpType::Run,false,0));
    CHECK_FALSE(can_double_jump(JumpType::WallIdle,true,0.2f));
    CHECK_TRUE(can_double_jump(JumpType::WallIdle,true,0.25f));
    CHECK_FALSE(can_double_jump(JumpType::WallIdle,false,1));
    CHECK_FALSE(can_jump_off_wall_from_air(JumpType::ZipAir,true,1));
    CHECK_TRUE(can_jump_off_wall_from_air(JumpType::Double,false,0));
    CHECK_EQ(double_jump_type(true),JumpType::DoubleIdle);
    CHECK_EQ(double_jump_type(false),JumpType::Double);
}

OPENUSM_TEST(JumpTypes, param_name_table_order) {
    const auto& names = jump_param_names();
    CHECK_EQ(names[1].height,"jump_run_height");
    CHECK_EQ(names[7].distance,"jump_wall_run_distance");
    CHECK_EQ(names[18].height,"jump_instant_super_jump_wall_height");
    for (const auto& n : names) {
        CHECK_EQ(n.height.substr(0,5),"jump_");
        CHECK_EQ(n.height.substr(n.height.size()-7),"_height");
        CHECK_EQ(n.distance.substr(n.distance.size()-9),"_distance");
        CHECK_EQ(n.height.substr(0,n.height.size()-7),n.distance.substr(0,n.distance.size()-9));
    }
}

OPENUSM_TEST(JumpTypesCorpus, hero_base_ai_jump_rows) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the hero BASE_AI jump rows");
    using namespace openusm;
    struct Hero {
        const char* pack;
        const char* actor;
        int present;  // types [0, present) carry both rows, the rest none
    };
    for (const Hero hero : {Hero{"ULTIMATE_SPIDERMAN", "Spidey", 15}, Hero{"VENOM", "VENOM", 19},
                            Hero{"PETER_PARKER", "Parker", 15}}) {
        const auto bytes = fs::read_file(std::string(root) + "/" + hero.pack + ".PCPACK");
        CHECK_OK(bytes, hero.pack);
        const auto dir = format::parse_pcpack_directory(bytes->data(), bytes->size());
        CHECK_OK(dir, hero.pack);
        std::optional<format::BaseAi> ai;
        for (const auto& row : dir->generic_entries) {
            if (row.name_hash != retail_hash(hero.actor) || row.key_type != 56 || !row.payload_size) continue;
            const auto view = format::pcpack_payload_view(bytes->data(), bytes->size(), row);
            CHECK_OK(view, hero.actor);
            auto parsed = format::parse_base_ai(view->data, view->size);
            CHECK_OK(parsed, hero.actor);
            ai = *parsed;
        }
        CHECK_MSG(ai.has_value(), hero.actor);
        const auto value = [&](std::string_view name) -> std::optional<float> {
            for (const auto& p : ai->params) {
                if (p.name_hash != retail_hash(name)) continue;
                float f = 0;
                std::memcpy(&f, &p.value_bits, 4);
                return f;
            }
            return std::nullopt;
        };
        const auto& names = jump_param_names();
        for (int t = 0; t < kJumpTypeCount; ++t) {
            const auto idx = static_cast<std::size_t>(t);
            CHECK_EQ(value(names[idx].height).has_value(), t < hero.present);
            CHECK_EQ(value(names[idx].distance).has_value(), t < hero.present);
        }
        if (std::string(hero.actor) == "Spidey") {
            CHECK_FLOAT(*value("jump_run_height"),6.0f);
            CHECK_FLOAT(*value("jump_run_distance"),16.0f);
            CHECK_FLOAT(*value("jump_wall_release_height"),-1.0f);
            // The run launch at the PC default normal gravity multiplier
            // (0x937D30, 3.75) with a full stick: 21 m/s up, 14 m/s along.
            auto c = context(JumpType::Run,*value("jump_run_height"),*value("jump_run_distance"),3.75f);
            c.stick = {1,0,0};
            CHECK_VEC(initiate_launch(c).force,(Vec3{14,21,0}));
        }
    }
}
