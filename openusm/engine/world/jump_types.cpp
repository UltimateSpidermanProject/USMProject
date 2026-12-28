#include "world/jump_types.h"

#include <cmath>

namespace openusm::world::jump {
namespace {

constexpr Vec3 kWorldUp{0, 1, 0};  // PC 0x91F4E8..0x91F4F0
constexpr Vec3 kWorldZ{0, 0, 1};   // PC 0x91F4F4..0x91F4FC

Vec3 add(const Vec3& a, const Vec3& b) { return {a[0]+b[0], a[1]+b[1], a[2]+b[2]}; }
Vec3 scale(const Vec3& a, float s) { return {a[0]*s, a[1]*s, a[2]*s}; }
float dot(const Vec3& a, const Vec3& b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }

// PC 0x4016C0 vector3d::normalize: unchanged when |v|^2 <= 1e-10 (0x86F854).
Vec3 normalize(Vec3 v) {
    const float l2 = dot(v,v);
    if (!(l2 > 1e-10f)) return v;
    return scale(v,1.0f/std::sqrt(l2));
}

// PC 0x48A850 vector3d::set_length, same 1e-10 guard.
Vec3 with_length(Vec3 v, float length) {
    const float l2 = dot(v,v);
    if (!(l2 > 1e-10f)) return v;
    return scale(v,length/std::sqrt(l2));
}

// The inlined "y = 0, then normalise x/z" idiom (0x44A8C5, 0x44B158, 0x44B341).
// y is cleared even when the guard leaves x/z untouched.
Vec3 flat_normalized(Vec3 v) {
    v[1] = 0;
    const float l2 = v[0]*v[0]+v[2]*v[2];
    if (l2 > 1e-10f) {
        const float inv = 1.0f/std::sqrt(l2);
        v[0] *= inv;
        v[2] *= inv;
    }
    return v;
}

// PC 0x44AB30 initiate_from_ground.
Vec3 ground_force(const LaunchContext& c) {
    Vec3 dir = c.actor_forward;
    if (c.type != JumpType::ZipGround) {
        // 0x44AB80 stick; 0x44ABB5: |stick|^2 > 0.01 (0x870F1C) takes
        // stick * scale, otherwise forward * 0.01.
        if (dot(c.stick,c.stick) > 0.01f) dir = scale(c.stick,c.stick_scale);
        else dir = scale(dir,0.01f);
    }
    if (c.type == JumpType::InstantSuperJumpWall || c.type == JumpType::SuperJumpWall) {
        // 0x44AC20: d = dir . world up; when d > 0 the direction becomes
        // dir*(1-d) + up*d. dir is not unit here, so d is not a cosine.
        const float d = dot(dir,kWorldUp);
        if (d > 0) dir = add(scale(dir,1-d),scale(kWorldUp,d));
    }
    return compute_force(dir,c.actor_up,c.height,c.distance,c.gravity_multiplier);
}

// PC 0x44A770 initiate_from_wall: uses height and distance directly as
// speeds, with no calculate_force_vector.
Vec3 from_wall_force(const LaunchContext& c, Vec3& facing) {
    Vec3 dir;
    // 0x44A80C: fcomp 0.8, branch on C0, so an unordered compare also takes
    // the stick branch.
    if (!(std::fabs(dot(kWorldUp,c.actor_up)) >= 0.8f)) {  // 0x87E72C
        dir = c.actor_up;
        const Vec3 stick = c.stick;
        if (dot(stick,stick) > 1e-4f) {  // 0x8711FC
            // 0x44A884: up + 5*(stick.x, 0, stick.z) (0x91F66C = 5, y * 0.0).
            dir = add(dir,{stick[0]*5.0f,0.0f,stick[2]*5.0f});
            dir = normalize(dir);
        }
    } else {
        dir = c.actor_forward;
    }
    dir = flat_normalized(dir);
    facing = dir;
    // 0x44AA2F: with the forward axis read BEFORE the reorientation,
    // H = h when forward.y >= 0, else h * (forward.y + 1).
    const float fy = dot(c.actor_forward,kWorldUp);
    const float h = fy < 0 ? (fy+1.0f)*c.height : c.height;
    return add(scale(kWorldUp,h),scale(dir,c.distance));
}

}  // namespace

const std::array<ParamNames, kJumpTypeCount>& jump_param_names() noexcept {
    static const std::array<ParamNames, kJumpTypeCount> names{{
        {"jump_fall_height", "jump_fall_distance"},
        {"jump_run_height", "jump_run_distance"},
        {"jump_double_height", "jump_double_distance"},
        {"jump_double_idle_height", "jump_double_idle_distance"},
        {"jump_off_wall_height", "jump_off_wall_distance"},
        {"jump_wall_release_height", "jump_wall_release_distance"},
        {"jump_wall_idle_height", "jump_wall_idle_distance"},
        {"jump_wall_run_height", "jump_wall_run_distance"},
        {"jump_wall_crawl_height", "jump_wall_crawl_distance"},
        {"jump_to_swing_height", "jump_to_swing_distance"},
        {"jump_slow_swing_height", "jump_slow_swing_distance"},
        {"jump_fast_swing_height", "jump_fast_swing_distance"},
        {"jump_zip_ground_height", "jump_zip_ground_distance"},
        {"jump_zip_air_height", "jump_zip_air_distance"},
        {"jump_glass_house_height", "jump_glass_house_distance"},
        {"jump_super_jump_run_height", "jump_super_jump_run_distance"},
        {"jump_super_jump_wall_idle_height", "jump_super_jump_wall_idle_distance"},
        {"jump_super_jump_wall_height", "jump_super_jump_wall_distance"},
        {"jump_instant_super_jump_wall_height", "jump_instant_super_jump_wall_distance"},
        {"jump_pole_swing_height", "jump_pole_swing_distance"},
        {"jump_flying_start_height", "jump_flying_start_distance"},
    }};
    return names;
}

// The x87 code keeps intermediates on the FPU stack (MSVC runs it at 53-bit
// precision) and rounds only on stores, so intermediates here are doubles and
// the stored outputs are floats.
ForceComponents calculate_force_vector(float height, float distance, float gravity_multiplier) noexcept {
    ForceComponents out;
    const double g = static_cast<double>(kGravity)*static_cast<double>(gravity_multiplier);
    if (height < 0.01f) height = 0.01f;  // 0x4BDA02 (a NaN height is kept)
    if (!(g > 0)) return out;            // 0x4BDA17
    const double v = std::sqrt(static_cast<double>(height)*g*2.0);
    out.vertical = static_cast<float>(v);
    const double airtime = (v+v)/g;
    if (std::fabs(airtime) > static_cast<double>(1e-4f))  // 0x4BDA38
        out.horizontal = static_cast<float>(static_cast<double>(distance)/airtime);
    return out;
}

Vec3 combine_force(const Vec3& direction, const Vec3& up, float height, float distance,
                   float gravity_multiplier) noexcept {
    const auto f = calculate_force_vector(height,distance,gravity_multiplier);
    return add(scale(direction,f.horizontal),scale(up,f.vertical));
}

Vec3 compute_force(const Vec3& direction, const Vec3& up, float height, float distance,
                   float gravity_multiplier) noexcept {
    // 0x44A6D6: the original up when height >= 0 (a NaN also keeps it).
    const Vec3 u = height < 0 ? scale(up,-1) : up;
    return combine_force(direction,u,height,distance,gravity_multiplier);
}

Vec3 calculate_perfect_force_vector(const Vec3& start, const Vec3& target, float max_y,
                                    float gravity_multiplier) noexcept {
    const auto d = [](float x) { return static_cast<double>(x); };
    const double half_g = d(kGravity)*d(gravity_multiplier)*0.5;          // 0x870D44
    const float vy = static_cast<float>(std::sqrt((d(max_y)-d(start[1]))*half_g*4.0));  // 0x871BDC
    const double fall = std::sqrt((d(max_y)-d(target[1]))/half_g);
    const double inv = 1.0/(d(vy)/(half_g+half_g)+fall);
    return {static_cast<float>((d(target[0])-d(start[0]))*inv), vy,
            static_cast<float>((d(target[2])-d(start[2]))*inv)};
}

JumpTypeTraits jump_type_traits(JumpType type) noexcept {
    // PC 0x4599C0 cases (jump table 0x45A46C) for scale/rate/launcher;
    // 0x469ED8/0x469EC4 for the air-control start; 0x458B46..0x458BA8 for the
    // release button.
    JumpTypeTraits t;
    switch (type) {
    case JumpType::Fall:  // 0x459E5F; anim Jump_In_Air
        t.launcher = Launcher::Ground; t.air_control_scale = 0.4f; break;
    case JumpType::Run:  // 0x459DF0; anim Jump_Launch
        t.launcher = Launcher::Ground; t.release_button = ReleaseButton::Jump; break;
    case JumpType::Double:
    case JumpType::DoubleIdle:  // 0x459E86; anim Jump_Double
        t.launcher = Launcher::Air; t.release_button = ReleaseButton::Jump; break;
    case JumpType::OffWall:
    case JumpType::WallRelease:
    case JumpType::WallIdle:
    case JumpType::WallCrawl:  // 0x459F94
        t.launcher = Launcher::Wall; t.two_phase = true; t.phase_one_launcher = Launcher::ZeroForce;
        t.air_control_scale = 0.4f; t.air_control_rate = 0.5f;
        t.air_control_start = AirControlStart::AfterPhaseTwo;
        t.release_button = type == JumpType::WallRelease ? ReleaseButton::None : ReleaseButton::Jump;
        break;
    case JumpType::WallRun:  // 0x459EBF; phase one plays Jump_Off_Wall_Fly
        t.launcher = Launcher::Wall; t.two_phase = true; t.phase_one_launcher = Launcher::FromWall;
        t.air_control_scale = 0.4f; t.air_control_rate = 0.5f;
        t.air_control_start = AirControlStart::AfterPhaseTwo; t.release_button = ReleaseButton::Jump;
        break;
    case JumpType::ToSwing:  // 0x45A322; anim Jump_To_Swing
        t.launcher = Launcher::Ground; break;
    case JumpType::SlowSwing:
    case JumpType::FastSwing:  // 0x45A35A; anim Jump_From_Swing
        t.launcher = Launcher::Swing; break;
    case JumpType::ZipGround:  // 0x459E29
        t.launcher = Launcher::Ground; t.air_control_scale = 0; break;
    case JumpType::ZipAir:  // 0x459E41
        t.launcher = Launcher::ZipAir; t.air_control_scale = 0; t.air_control_rate = 2.0f; break;
    case JumpType::GlassHouse:  // 0x45A3C6; anim JumpLaunch
        t.launcher = Launcher::GlassHouse; t.air_control_scale = 0; break;
    case JumpType::SuperJumpRun:  // 0x459B89; phase one plays Super_Jump_Launch
        t.launcher = Launcher::SuperJump; t.two_phase = true; t.phase_one_launcher = Launcher::ZeroForce;
        t.air_control_start = AirControlStart::AfterPhaseTwo; t.release_button = ReleaseButton::SuperJump;
        break;
    case JumpType::SuperJumpWallIdle:  // 0x459BEB; anim Super_Jump_Launch
        t.launcher = Launcher::SuperJump; t.release_button = ReleaseButton::SuperJump; break;
    case JumpType::SuperJumpWall:  // 0x459CF8; phase one plays Super_Wall_Jump_Launch
        t.launcher = Launcher::SuperJumpWall; t.two_phase = true; t.phase_one_launcher = Launcher::ZeroForce;
        t.air_control_start = AirControlStart::AfterPhaseTwo; t.release_button = ReleaseButton::SuperJump;
        break;
    case JumpType::InstantSuperJumpWall:  // 0x459C24; anim Instant_Super_Wall_Jump_Launch
        t.launcher = Launcher::SuperJumpWall; t.air_control_start = AirControlStart::AtInitiate;
        t.release_button = ReleaseButton::SuperJump;
        break;
    case JumpType::PoleSwing:  // 0x45A390; anim Jump_In_Air
        t.launcher = Launcher::PoleSwing; t.release_button = ReleaseButton::Jump; break;
    case JumpType::FlyingStart:  // 0x45A3F7
        t.launcher = Launcher::None; break;
    }
    return t;
}

LaunchResult initiate_launch(const LaunchContext& c) noexcept {
    const auto traits = jump_type_traits(c.type);
    LaunchResult r;
    r.velocity = c.velocity;
    r.air_control_scale = traits.air_control_scale;
    r.air_control_rate = traits.air_control_rate;
    r.air_control_on = traits.air_control_start == AirControlStart::AtInitiate;
    Launcher launcher = traits.two_phase && !c.phase_two ? traits.phase_one_launcher : traits.launcher;
    if (launcher == Launcher::SuperJump)  // 0x44AD51: up.y > 0.98 (0x87E730)
        launcher = c.actor_up[1] > 0.98f ? Launcher::Ground : Launcher::FromWall;
    if (launcher == Launcher::SuperJumpWall) launcher = Launcher::Ground;  // 0x44AD8C
    r.launcher = launcher;
    // Phase one of types 4/5/6/8 calls cancel_all_velocity (0x45A304 ->
    // 0x4CEDA0, which also clears the pending increment).
    if (traits.two_phase && !c.phase_two && traits.launcher == Launcher::Wall
        && c.type != JumpType::WallRun) {
        r.velocity = {};
        r.velocity_written = true;
    }
    switch (launcher) {
    case Launcher::None:
        r.force = c.carried_force;
        break;
    case Launcher::ZeroForce:
        r.force = {};
        break;
    case Launcher::Ground:
        r.force = ground_force(c);
        break;
    case Launcher::FromWall: {
        Vec3 facing{};
        r.force = from_wall_force(c,facing);
        r.facing = facing;
        break;
    }
    case Launcher::Air: {
        // 0x44B23D: vertical speed zeroed after a run/double/wall/pole jump
        // (previous type 1,2,3,4,6,7,8,19) or while falling.
        const auto p = c.previous_type;
        const bool listed = p == JumpType::OffWall || p == JumpType::WallIdle || p == JumpType::WallCrawl
            || p == JumpType::WallRun || p == JumpType::Double || p == JumpType::DoubleIdle
            || p == JumpType::Run || p == JumpType::PoleSwing;
        if (listed || c.velocity[1] < 0) {
            r.velocity[1] = 0;
            r.velocity_written = true;
        }
        r.force = compute_force(c.actor_forward,c.actor_up,c.height,c.distance,c.gravity_multiplier);
        break;
    }
    case Launcher::Wall: {
        // 0x459630: vertical speed zeroed, horizontal kept.
        r.velocity[1] = 0;
        r.velocity_written = true;
        Vec3 dir = c.surface_normal;
        if (c.type == JumpType::WallRun) {
            // 0x459679: the horizontal velocity direction, or the surface
            // normal when it normalises to exactly the zero vector.
            const Vec3 v = normalize(r.velocity);
            if (!(v[0] == 0 && v[1] == 0 && v[2] == 0)) dir = v;
        }
        r.force = compute_force(dir,c.actor_up,c.height,c.distance,c.gravity_multiplier);
        break;
    }
    case Launcher::Swing: {
        // 0x44ADA0: the swing velocity is rebuilt and SET, then the force adds.
        const Vec3 v = c.velocity;
        const float length = std::sqrt(dot(v,v));
        float vy = v[1]*c.swing_y_bias;
        if (vy < 0) vy = 0;  // 0x44AEAD
        Vec3 n{v[0], vy, v[2]};
        const float n2 = dot(n,n);
        if (n2 > 1e-10f) n = scale(n,1.0f/std::sqrt(n2));
        // 0x44AEFD: times the speed, stored, then times jump_from_swing_vel_mul.
        Vec3 out = scale(scale(n,length),c.swing_vel_mul);
        const float entry = std::sqrt(out[2]*out[2]+out[0]*out[0]);
        if (entry > 35.0f) out = scale(out,35.0f/entry);  // 0x91F670
        if (c.swing_time < c.swing_nerf_threshold) {       // 0x44AFC4
            const float t = c.swing_time/c.swing_nerf_threshold;
            out = scale(out,t*t);
        }
        r.velocity = out;
        r.velocity_written = true;
        r.force = compute_force(c.actor_forward,c.actor_up,c.height,c.distance,c.gravity_multiplier);
        break;
    }
    case Launcher::ZipAir: {
        // 0x459770.
        Vec3 target = c.zip_target;
        const Vec3 pos = c.actor_position;
        Vec3 d{target[0]-pos[0], 0, target[2]-pos[2]};
        const float dy = target[1]-pos[1];
        if (c.zip_distance_limit*c.zip_distance_limit < d[0]*d[0]+d[2]*d[2]) {
            d = with_length(d,c.zip_distance_limit);
            target = {pos[0]+d[0], pos[1]+d[1]+dy, pos[2]+d[2]};
        }
        const float over_target = target[1]+c.zip_arc_height;
        const float over_start = pos[1]+0.5f;  // 0x870D44
        const float max_y = over_start < over_target ? over_target : over_start;
        Vec3 v = c.velocity;
        const float vy = v[1];
        v[1] = 0;
        if (std::sqrt(v[0]*v[0]+v[2]*v[2]) > 10.0f) v = with_length(v,10.0f);  // 0x871D34
        v[1] = vy;
        r.velocity = v;
        r.velocity_written = true;
        r.force = calculate_perfect_force_vector(pos,target,max_y,c.gravity_multiplier);
        break;
    }
    case Launcher::GlassHouse: {
        // 0x44B300.
        Vec3 d = flat_normalized({c.glass_house_target[0]-c.actor_position[0], 0,
                                  c.glass_house_target[2]-c.actor_position[2]});
        if (!(dot(d,d) > 1e-4f)) d = kWorldZ;  // 0x44B3B2
        r.facing = d;
        r.velocity = {};
        r.velocity_written = true;
        r.force = compute_force(d,kWorldUp,c.height,c.distance,c.gravity_multiplier);
        r.force[0] *= 0.1f;  // 0x87E63C
        r.force[2] *= 0.1f;
        break;
    }
    case Launcher::PoleSwing: {
        // 0x44B120: velocity zeroed; flat forward, world up, constants
        // height 10 (0x91F674) and distance 15 (0x91F678) via 0x44A580.
        r.velocity = {};
        r.velocity_written = true;
        r.force = combine_force(flat_normalized(c.actor_forward),kWorldUp,10.0f,15.0f,c.gravity_multiplier);
        break;
    }
    case Launcher::SuperJump:
    case Launcher::SuperJumpWall:
        break;  // resolved above
    }
    return r;
}

Vec3 apply_force_increment(const Vec3& velocity, const Vec3& force, float mass) noexcept {
    if (mass == 0) return velocity;  // 0x4ED051 fucompp against 0.0
    return add(velocity,scale(force,1.0f/mass));
}

Vec3 launch_velocity(const LaunchResult& result, float mass) noexcept {
    return apply_force_increment(result.velocity,result.force,mass);
}

float advance_air_control_scale(float scale_value, float rate, float seconds) noexcept {
    if (std::fabs(rate) < 1.1920929e-07f) return scale_value;  // 0x87E678
    const float next = seconds*rate+scale_value;
    if (next > 1.0f) return 1.0f;
    if (next < 0.0f) return 0.0f;
    return next;
}

bool can_jump_off_wall_from_air(JumpType current, bool air_control_on, float time_in_jump) noexcept {
    // PC 0x449DF0; 0x91F414 = 0.2.
    switch (current) {
    case JumpType::OffWall: case JumpType::WallIdle: case JumpType::WallCrawl: case JumpType::WallRun:
        return air_control_on && time_in_jump > 0.2f;
    case JumpType::GlassHouse: case JumpType::ZipAir: case JumpType::ZipGround:
        return false;
    default:
        return true;
    }
}

bool can_double_jump(JumpType current, bool air_control_on, float time_in_jump) noexcept {
    // PC 0x449D90; 0x91F414 = 0.2.
    switch (current) {
    case JumpType::OffWall: case JumpType::WallIdle: case JumpType::WallCrawl: case JumpType::WallRun:
        return air_control_on && time_in_jump > 0.2f;
    case JumpType::Double: case JumpType::DoubleIdle: case JumpType::GlassHouse:
        return false;
    default:
        return true;
    }
}

JumpType double_jump_type(bool stick_neutral) noexcept {
    return stick_neutral ? JumpType::DoubleIdle : JumpType::Double;  // 0x469FDE
}

}  // namespace openusm::world::jump
