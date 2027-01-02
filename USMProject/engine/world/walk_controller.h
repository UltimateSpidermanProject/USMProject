#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "world/als_params.h"
#include "world/collision_surface.h"
#include "world/swing_state.h"
#include "world/web_zip.h"
#include "world/world_types.h"

namespace openusm::world {

struct SceneContact {
    Point point, normal;
    float fraction;
    bool crawlable = true;  // 0x68A9D0
    bool tight = false;     // 0x694A30
};

struct YawBox {
    Point center, half_extents;
    float yaw;
};

struct JumpProfile {
    float run_height, run_distance;
    float double_height, double_distance;
    float double_idle_height, double_idle_distance;
    // PC_EXE: g_gravity at 0x921E3C is 9.8. The BASE_AI jump_gravity_* rows
    // scale it per phase (PC 0x4599C0 seeds, PC 0x458890 ramps).
    float gravity = 9.8f, initial = 1, peak = 1, fall = 1, gravity_rate = 0;
    // physics_gravity_normal, or the PC default at 0x937D30 when the actor has
    // no row. PC 0x4584E0 (jump activate) -> 0x698E50 -> 0x694D80 writes it to
    // the physics multiplier, and the take-off force (PC 0x44A580) reads that
    // multiplier before apply_jets first runs.
    float normal = 3.75f;
    // physics_gravity_swing, or g_swing_gravity (0x937D34, 2.25): PC 0x694AF0
    // writes it to the physics multiplier for the swing state.
    float swing = 2.25f;
    // jump_mario_power / jump_mario_peak: once the jump button is released
    // (PC 0x458BEC), apply_jets removes mario_power*dt from the vertical speed
    // while it is above -mario_peak and damps horizontal speed by 0.5*dt
    // (PC 0x458C01..0x458CDE).
    float mario_power = 0, mario_peak = 0;
    // jets_force_limit / jets_decay_limit / jets_force_feedback /
    // jets_decay_coeff: air control in apply_jets (PC 0x458DF2..0x4593A4).
    float jets_force_limit = 0, jets_decay_limit = 0, jets_force_feedback = 0, jets_decay_coeff = 0;
    // physics_normal_drag[_min_speed|_horz_scale|_up_scale|_down_scale],
    // written by PC 0x694D80 with defaults 0x937D28 (0.001), 0x96BE3C (BSS,
    // 0) and 1.0, and consumed by the integrator's air resistance (0x4BCCE0).
    float drag = 0.001f, drag_min_speed = 0, drag_horz = 1, drag_up = 1, drag_down = 1;
    // physics_swing_drag_<level> / _min_speed_<level> / _horz|up|down_scale,
    // written by PC setup_for_swing (0x694AF0). The level is the save game's
    // swing speed (gamefile+0xC0 -> +0x3A8); out of range it falls back to
    // 0x937D2C (0.0225) and 0x96BE3C. Scales default to 1.0 (0x937D38..40).
    float swing_drag = 0.0225f, swing_drag_min_speed = 0, swing_drag_horz = 1, swing_drag_up = 1, swing_drag_down = 1;
    // jump_params 6, 8 and 5 (PC 0x958D30, 0x958D50, 0x958D20):
    // jump_wall_idle_*, jump_wall_crawl_* and jump_wall_release_*.
    float wall_idle_height = 0, wall_idle_distance = 0;
    float wall_crawl_height = 0, wall_crawl_distance = 0;
    float wall_release_height = 0, wall_release_distance = 0;
    // jump_<type>_height / _distance for every jump_params entry (0x958CD0),
    // indexed by jump::JumpType. The named rows above win for their types.
    std::array<float, 21> type_height{}, type_distance{};
    // jump_from_swing_y_bias / _vel_mul and web_swing_jump_nerf_threshhold,
    // read by the swing jump launcher (0x44ADA0). INFERENCE defaults.
    float swing_jump_y_bias = 1, swing_jump_vel_mul = 1, swing_jump_nerf_threshold = 0;
    // physical_interface+0x10 "MASS" (0x4C9500), which apply_force_increment
    // divides by (0x4ED051). VERIFIED 1.0 for every hero: un_mash 0x4DF4A0
    // leaves the field as the ENTITY image stores it, and the images of
    // ULTIMATE_SPIDERMAN, PETER_PARKER and VENOM store 1.0 (the same field
    // reads 1000 for props and 2000 for VCL_HUMMER).
    float mass = 1;
    // loco_allow_swing / loco_allow_super_jump (BASE_AI).
    bool allow_swing = false, allow_super_jump = false;
    bool has_dive_fall = false;  // BASE_AI has_dive_fall (0x958558)
    // jump_off_wall_facing_arc, degrees (0x6A62D4). 0: the hero has no row,
    // and no jump off a wall from the air.
    float off_wall_facing_arc = 0;
    // fall_medium_height / fall_large_height, for landing damage and vibration
    // (0x6942E0). 0 when the actor's takes_fall_damage is not 1.
    float fall_medium_height = 0, fall_large_height = 0;
    // Both rumble bands feed height - medium into apply_damage (0x694470..AC).
    [[nodiscard]] float fall_damage(float height) const noexcept {
        return fall_medium_height > 0 && height > fall_medium_height ? height-fall_medium_height : 0;
    }
};

struct TraversalInput {
    Point movement{};
    Point forward{};
    bool jump = false;
    bool climb = false;
    bool ability = false;
    bool venom = false;
    bool jump_held = false;
    const JumpProfile* jump_profile = nullptr;
    // BASE_AI swing rows; null disables the retail swing.
    const SwingParams* swing = nullptr;
    // Retail locomotion moves the hero by ANIMATION, not by a stick speed:
    // run_state::frame_advance (0x473650) only writes ALS params (0 = |stick|
    // * 7.0 at 0x47386E, 27 desired dir, 30, 24), and the base state's
    // mocomp composes the clip's root delta onto the actor in its post step
    // (walk / run class 0x20A and crawl class 0x206 -> 0x4A13B0 -> 0x4A9390,
    // scaled by param 15, which no hero code writes: 1.0 at 0x4A0F81). When
    // set, this is that frame's world-space displacement (als::step_mocomp's
    // frame_delta). It replaces the native stick speed on the ground
    // (grounded, no web) and on a wall (projected onto the wall plane).
    // Absent: the native fallback (6 * stick on the ground, climb_speed *
    // crawl_stick on a wall), kept for actors with no ALS.
    std::optional<Point> root_motion{};
    // While a Crawl_Transition plays (WalkController::ledge) the same field
    // carries the transition mocomp's frame delta (class 0x1F7, post 0x49AC80:
    // the homing toward the 0x4A7E40 target). The actor pose is the mocomp's;
    // no physics runs (U07).
    // The chase camera's look direction (0x46AB90 measures the stick against
    // it); zero -> the planar `forward`. Last: callers initialise by position.
    Point camera_look{};

    // N15: the web zip button (controller button 13) went down this step, and
    // the hero's zip rows; null disables the zip.
    bool web_zip = false;
    const web_zip::Params* zip = nullptr;
    // physical_interface 0x4BCC50: the actor origin's height over its feet.
    // 0 keeps the feet as the origin (actors with no mesh).
    float floor_offset = 0;
    // The actor's z row; zero -> `forward` (the camera's).
    Point actor_forward{};
    // The ALS plays Wall_Run / Wall_Run_To_Crawl (0x6A746C): a jump is type 7.
    bool wall_running = false;
    // The clip of the running wind-up or zip: `action_fired` once its first
    // ANIM_ACTION signal is reached, `action_done` once no combat signal is
    // left in it (get_eta_of_combat_signal 0x689C20 <= 0). Absent: the actor
    // plays no such clip and both count as reached at once. During a wind-up
    // or a zip root_motion carries that clip's root, as for `ledge`.
    std::optional<bool> action_fired{}, action_done{};
    // Swinging: controller buttons 9 (went down: the boost) and 10 (held: reel
    // the web up), get_button 0x467E10 -> controls 97 (Punch) and 99 (Kick).
    bool swing_boost = false, swing_reel_up = false;
    // What the ALS plays in the swing (SwingInput). An actor with no ALS is
    // taken as in the Swing category.
    bool swing_category = true, sticky_hang_state = false;
    // The ALS state on layer 0 may be left (vf+0x14, 0x4934D0).
    bool interruptable = true;
    // Height of something under his feet that is not in the surface (the roof
    // of a car). Without it the standing test drops him every step.
    std::optional<float> support{};
    // The controller's world stick while on a surface (world_stick.h): it
    // replaces crawl_stick below for an actor that keeps one.
    std::optional<Point> surface_stick{};
    // Whether what is at that point of the surface cannot be crawled
    // (0x68A9D0: bit 0x40 of the OBB leaf, lamp posts and railings mostly).
    // Null: everything can.
    const std::function<bool(const Point&)>* noncrawlable = nullptr;
    float swing_speed_limit = 0;  // horizontal m/s while on a web, zero for original
    float jump_height_scale = 1; // Player-initiated jump height multiplier.
    float move_speed_scale = 1;   // Ground locomotion speed multiplier.
};

// The stick on a wall as the crawl reads it: the camera-forward component
// maps to "up the wall", the camera-right component to sideways along it.
// Retail reads the controller's world stick (controller_inode vf+0x50,
// 0x6A6604), which world_stick.h ports; this is the same mapping on a face
// with no memory of the last frame. Magnitude = the planar stick (<= 1).
[[nodiscard]] Point crawl_stick(const Point& movement, const Point& forward, const Point& wall_normal) noexcept;

// Native controller over the district contact surfaces.
// Positions and movement are in unscaled world coordinates.
struct WalkController {
    static constexpr float climb_speed = 4.0f;

    // Crawl_Transition over the top of a wall (U07). Retail chain, VERIFIED:
    // crawl_state::frame_advance 0x47D710 runs check_exterior_transition
    // 0x47BFF0 every frame with motion; a flat top (record +0x5, "up-righted"
    // floor result: types 2/3/4 with +0x10 = (0,1,0)) posts 0x4A and
    // crawl_transition_state::activate 0x46A340 requests Crawl_Transition. Its
    // states use mocomp 0x1F7 (activate 0x4A7E40): home toward
    // record+0x1C - d * record+0x28, projected off the actor's y, at
    // "movement_speed" (5.0 default, 0x4A5EF9), every frame (eta refreshed to
    // 1e-4, 0x497530). When the clip has played (0x45AA40) 0x45A4C0 moves the
    // actor to its BIP01 PELVIS bone and re-squares it; record +0x10 .y >
    // 0.7324219 (0x45AB7A) then posts 0x47 (to the ground / run state).
    struct Ledge {
        // NATIVE: where an actor with no ALS (nobody calls
        // finish_crawl_transition) is put once the homing arrives. Retail has
        // no such point: the pelvis of the played clip decides it.
        Point landing;
        als_params::CrawlParamsRecord record;
        Point target{};                   // 0x1F7 homing target (0x4A829E)
        Point up{0, 1, 0}, forward{0, 0, 1};  // actor y / z after set_abs_po (0x47D489)
        // A record that is not up-righted (record +0x5 clear: an interior
        // surface ahead, 0x47B1E0, or a face beyond an edge, 0x47BFF0) posts
        // 0x4B at the end (0x45AB7A) and crawl_state resumes on that surface.
        // `up` / `forward` then stay the actor's rows during the clip (no
        // set_abs_po), and these are the rows crawling resumes with:
        // y = record +0x10, z from set_po (0x5BD050) as in the check.
        std::optional<Point> resume_normal;
        Point resume_forward{0, 0, 1};  // and on a floor, where he faces (0x45A4C0)
        // From the ground onto a wall (0x6A6900 RUN branch, record type 6):
        // the actor keeps its upright rows until the clip ends. wall_normal is
        // (0,1,0) meanwhile, the surface under the feet.
        bool from_ground = false;
    };

    // Phase one of a two-phase jump (hero_inode+0x7C set, 0x4599C0): the hero
    // is in the jump state with no launch force yet; phase two launches when
    // the wind-up clip's action signal has passed (0x469CEA / 0x469C76 /
    // 0x469B07). Only for an actor that reports its clip (action_done).
    struct WindUp {
        std::uint8_t type = 0;
        // Params 27 and 24 at the request (0x45A280): where the hero faces,
        // and its up. The launch reads them as the actor's rows.
        Point forward{0, 0, 1}, up{0, 1, 0};
        Point surface_normal{};
        // The actor's y row was the surface normal (first 0x5BF0B0 test, true
        // on a wall and false in the air), and that normal is world up or
        // down (second test, a ceiling).
        bool on_surface = false, on_ceiling = false;
        float weightless = 0;  // physical_interface+0xA4 (0x4BD0B0)
        float time = 0;
    };
    // The web zip in progress (web_zip_state).
    struct Zip {
        web_zip::ZipType type = web_zip::ZipType::Ground;
        web_zip::Anchor anchor;
        bool fired = false;           // web_zip_inode+0x7C
        web_zip::CrawlMotion motion;  // type 1
        web_zip::CrawlPose pose;      // type 1: the actor's rows and origin
        float time = 0;
    };

    Point position{};
    std::optional<WindUp> wind_up;
    std::optional<Zip> zip;
    // One step long: a zip began / its web left the hand.
    bool zip_started = false, zip_fired = false;
    // physical_interface+0x74, the direction gravity pulls. The wall super
    // jumps (types 17 and 18) pull toward the wall they left (0x459D95 /
    // 0x459C96); jump_state+0x58..0x74 then turns it back to down in 0.5 s.
    Point gravity_direction{0, -1, 0}, gravity_from{0, -1, 0};
    float gravity_turn = 0;  // jump_state+0x70, seconds left of the turn
    // hero_inode+0x58 / +0x64: where a wall super jump began and its up.
    Point launch_origin{}, launch_up{0, 1, 0};
    float vertical_speed = 0;
    bool grounded = false;
    float ground_normal_y = 1;  // of what he stands on (physical_interface +0x104)
    bool air_jump_available = false, air_jump_fired = false;
    std::optional<Point> wall_normal;
    std::optional<Ledge> ledge;
    float climb_distance = 0;
    std::optional<Point> web_anchor;
    Point momentum{};
    float web_length = 0;
    float web_retry = 0;
    bool web_held = false;
    bool charged_leap = false;
    bool variable_jump = false;
    // PC jump_state+0x82: set once the button is released, cleared by initiate.
    bool jump_released = false;
    bool profiled_jump = false;
    bool passed_jump_apex = false;
    // Retail swing (swing_state / swing_inode / pendulum).
    SwingState swing;
    // hero_inode+0x54: the current jump type (jump::JumpType).
    std::uint8_t jump_type = 0;
    // Jumps begun off a wall (types 4 to 8): retail raises TRICK_WALL_JUMP on
    // the hero then (0x459F50, 0x45A07F); the trick races count them.
    std::uint32_t wall_jumps = 0;
    // jump_state+0x83 (air control on), set one frame after initiate for the
    // first-frame types (frame_advance runs apply_jets before 0x469AC0).
    bool air_control_on = false, air_control_pending = false;
    // jump_state+0x98: per-second ramp of jets_scale (0x449F30).
    float jets_rate = 0;
    // hero_inode+0x70: time in the current jump.
    float time_in_jump = 0;
    bool ability_held = false;
    bool ability_reserved_for_charge = false;
    // PC jump_state+0x40: reaction of the air-control pushes, zeroed by
    // initiate (PC 0x45A40E).
    Point jets_reaction{};
    // PC jump_state+0x94: air-control scale chosen per jump type by initiate.
    float jets_scale = 1;
    // PC global 0x959288: speed-cap accumulator above g_jump_cap_vel.
    float jets_cap_accumulator = 0;
    // Mirrors physical_interface::m_gravity_multiplier during a profiled jump.
    float jump_gravity_multiplier = 1;
    // Vertical speed at take-off, kept for animation and probes.
    float jump_launch_speed = 0;

    // Types 17 and 18 while gravity still pulls toward the wall.
    [[nodiscard]] bool wall_flight() const noexcept;
    // The actor origin (its pelvis) when its up row is `up`.
    [[nodiscard]] Point origin(const Point& up, float floor_offset) const noexcept;
    // The same point of a crawler (wall_normal set): crawl_floor_offset off the
    // surface. On a vertical face `position` stays the probe height below it.
    [[nodiscard]] Point crawl_origin(bool venom) const noexcept;

    // Last crawl step's displacement on the wall: the animated frame delta
    // the exterior check's motion gate reads (0x47C0DB, |delta|^2 >= 1e-4).
    Point crawl_delta{};
    // The part of it this controller let through (cancel_crawl_motion).
    Point crawl_moved{};
    void cancel_crawl_motion(const Point& direction) noexcept;  // 0x4E3970
    // The actor's z on a surface that is not a vertical wall (a ceiling),
    // where world up gives no heading: the direction of the last crawl step.
    Point crawl_heading{0, 0, 1};

    [[nodiscard]] float web_slack() const;
    // crawl_transition_state end (0x45AA40 -> 0x45A4C0): the actor is put at
    // `pelvis` (the BIP01 PELVIS world position at the clip's end). Up-righted
    // records post 0x47: the actor leaves the wall and the run state's physics
    // settles it on the floor under the pelvis; returns whether a floor was
    // found (otherwise it falls, never stays on the wall). Other records post
    // 0x4B: crawling resumes on the new surface (resume_normal); returns
    // whether that surface was found under the pelvis (otherwise it falls).
    bool finish_crawl_transition(CollisionSurface surface, const Point& pelvis);
    // hero_inode::engage_water_exit 0x6944D0: out of the water onto the quay
    // wall behind a WATER_EXIT_MARKER (its 4x4 pose, z into the wall). False,
    // and nothing changes, when no wall is there (retail then uses the record
    // of the failed cast; UNKNOWN whether a shipped marker ever does).
    bool engage_water_exit(CollisionSurface surface, const std::array<float, 16>& marker, bool venom);
    // Jump type 14 (0x478E5A -> 0x44B300): out of whatever he was doing and
    // back toward `target`, in this body's feet coordinates. Returns where
    // the hero then faces.
    Point leave_glass_wall(const JumpProfile& profile, const Point& target);
    // `speed`: metres per second of a full-length `movement` (an AI goto asks for its own).
    void step(CollisionSurface surface, Point movement, bool jump, float seconds, float speed = 6.0f);
    void step_traversal(CollisionSurface surface, const TraversalInput& input, float seconds);
    // The 0x1F0 controller on a no-target air strike holds XZ until ATTACK.
    // It supplies root motion separately, without clearing the jump velocity.
    void step_air_strike(CollisionSurface surface, const JumpProfile& profile, float floor_offset,
                         bool preparing, float seconds);
    // A reacting actor (world/victim_reaction.h): `displacement` is the clip's
    // root motion this frame; a launched body (not grounded) also flies on
    // `momentum`, under g_gravity 9.8 (0x921E3C). Landing clears the momentum.
    // It never carries him to where the level has no floor at all.
    void step_reaction(CollisionSurface surface, const Point& displacement, float seconds, float gravity = 9.8f);
    void separate_from(CollisionSurface surface, const Point& other, float separation);
    void stop_at_actor(CollisionSurface surface, const Point& previous,
                       const Point& other, float separation);
};

// Measures one uninterrupted drop, starting at jump entry (0x4736A6),
// not at the apex. The same landing drives the health and rumble paths.
struct FallTracker {
    float step(const WalkController& before, const WalkController& after) noexcept;
private:
    std::optional<float> previous_y;
    float takeoff_y = 0;
};

void append_box_surface(std::vector<Triangle>& surface, const Point& center,
                        const std::array<Point, 3>& half_axes);

[[nodiscard]] std::optional<float> ground_height(
    CollisionSurface surface, const Point& top, float bottom, float* normal_y = nullptr) noexcept;
// Samples the center and the interior near each corner of a walkable face.
[[nodiscard]] bool has_walkable_support(
    CollisionSurface surface, const Triangle& face) noexcept;
[[nodiscard]] bool line_clear(CollisionSurface surface, const Point& start, const Point& end);
// `accept`: the faces the line may meet (the filters of 0x52EE20); none = all.
using FaceFilter = std::function<bool(const Triangle&)>;
[[nodiscard]] std::optional<SceneContact> scene_contact(
    CollisionSurface surface, const Point& start, const Point& end, const FaceFilter& accept = {});
[[nodiscard]] std::optional<SceneContact> box_entry(
    const YawBox& box, const Point& start, const Point& end) noexcept;
[[nodiscard]] Point camera_position(CollisionSurface surface,
                                    const Point& target, const Point& requested);

}  // namespace openusm::world
