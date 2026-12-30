#pragma once

// Port of the retail web swing (ai::swing_state / ai::swing_inode and the
// pendulum constraint inside physical_interface). Every rule below carries the
// PC_EXE address it was read from; values that could not be recovered
// statically are marked INFERENCE or UNKNOWN where they are used.
//
// Frame order in the retail game, and the order SwingState::step keeps:
//   1. swing_inode::frame_advance (0x488040): swing_time += dt.
//   2. swing_state::_frame_advance (0x47DDD0): first frame after activation
//      does nothing; afterwards fire_new_web (0x478820) once the launch
//      animation signal arrives, then update_mode_swinging (0x4779B0):
//      clip_web (0x45AF30) and update_pendulums (0x45B110). Those adjust the
//      pendulum length and push velocity increments (force type 1).
//   3. The gravity force generator (0x534BF0) adds a type-0 increment
//      g * gravity_multiplier * dt.
//   4. physical_interface 0x4F8590: v' = v + increments, position candidate
//      P0 + (v' - half of the type-0 increments) * dt, pendulum constraint
//      (0x4ECCD0 -> 0x4DF7F0), velocity re-derived from the constrained
//      displacement. Collision (0x4F8050) runs after the constraint.
//   5. 0x4ECD50: air resistance (0x4BCCE0) on that velocity.
// SwingState::step does 1-4. The caller applies collision and the swing air
// drag (WalkController's apply_air_drag with the physics_swing_drag_* rows)
// afterwards, which is the retail order.

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>

#include "world/collision_surface.h"

namespace openusm::world {

namespace als_params {
struct FrameOutput;
}

// PC sampling_window: 30 buckets of 1/30 s. Constructor 0x519F90 (reset
// flag set, cursor 0, end 30), push_sample 0x527040, average 0x51A0C0.
struct SwingSamplingWindow {
    struct Sample {
        float value = 0;
        float time = 1.0f / 30.0f;
    };
    std::array<Sample, 31> samples{};
    std::size_t current = 0;
    std::size_t end = 30;
    bool reset = true;

    void push(float seconds, float value);
    [[nodiscard]] float average(float duration) const;
};

// Per-hero tunables. Defaults are the ULTIMATE_SPIDERMAN.PCPACK "Spidey"
// BASE_AI rows (PCPACK_DIRECTORY, type 56) plus the PC constants.
struct SwingParams {
    // PC_EXE: g_gravity 0x921E3C.
    float gravity = 9.8f;
    // PC_EXE: setup_new_web writes physical_interface+0xD0 = 5.0 at 0x478790.
    // swing_state::_activate (0x47DA60) calls setup_for_swing (0x694AF0,
    // which writes physics_gravity_swing) at 0x47DD8D and setup_new_web at
    // 0x47DD94, so 5.0 is the multiplier in effect while swinging.
    float gravity_multiplier = 5.0f;
    // physical_interface+0x10. apply_force_increment divides by it (0x4ED05E,
    // skipped when it equals the constant at 0x871780). Every write found
    // through the physical accessor (vf+0x128) stores 1.0: becoming physical
    // 0x4F7459 and 0x4FD789, the mass copy 0x548EDC (1.0 when the source has
    // none); the one exception is 1e5 at 0x7016CA, in an AI inode activation
    // whose owner was not identified. No constructor default and no
    // entity-data load of the field was found. INFERENCE (strong): 1.0 for
    // the hero; UNKNOWN whether the hero ever takes the 0x7016B0 path.
    float mass = 1.0f;
    float ground_avoidance_height_multiplier = 1.0f;  // swing_ground_avoidance_height_multiplier
    float entry_smoothing = 0.5f;                     // swing_entry_smoothing
    float reel_buttons_delay = 0.0f;                  // optional row, absent -> 0 (0x45B687)
    float boost_force = 50.0f;                        // boost_force
    float boost_cooldown = 1.0f;                      // boost_cooldown
    float boost_min_angle_degrees = -90.0f;           // boost_min_angle
    float boost_max_angle_degrees = 90.0f;            // boost_max_angle
    float web_swing_timer = 0.2f;                     // web_swing_timer
    bool allow_swing = true;                          // loco_allow_swing
};

// Rows read from the hero packs (see the corpus test): "Spidey" swings,
// "Parker" carries the same swing rows with loco_allow_swing 0, "VENOM" has
// no swing rows and loco_allow_swing 0. Unknown actors get the defaults with
// allow_swing false.
[[nodiscard]] SwingParams swing_params_for(std::string_view actor);

struct SwingInput {
    // Controller axis 2 (0x45B17C), in world space. INFERENCE: axis 2 is the
    // camera-relative stick the caller already hands WalkController.
    Point move{};
    // Actor abs_po y and z rows, in place of the state's own (SwingState::
    // body_up / body_forward). Zero vectors keep the state's.
    Point body_up{};
    Point body_forward{};
    // The same for the rows update_pendulums reads for swing_angle (0x45BAB7).
    Point als_up{};
    Point als_forward{};
    bool web_held = true;        // controller button 11 (can_go_to 0x45C9A0)
    bool reel_up = false;        // button 10, shortens the web
    float reel_up_held = 0;      // button 10 held time (game_button+0x1C)
    bool reel_out = false;       // button 14, lengthens the web
    float reel_out_held = 0;
    bool boost = false;          // button 9 triggered this frame
    // ALS eta_of_combat_signal(0) <= 0 in 0x47DE58: the Swing_Launch clip has
    // reached its signal (ANIM_ACTION, frame 7 of usmswingenter*, frame 1 of
    // usmidl2swingentr). The default, for an actor without clips, fires on the
    // first frame the AI runs.
    bool launch_signal = true;
    // ALS layer 0 is in category Swing (0x45C3FA): only then does a collision
    // count. An actor with no ALS is taken as in it.
    bool swing_category = true;
    // ALS layer 0 plays SwingStickyHangLeft / SwingStickyHangRight (0x477A4F).
    bool sticky_hang_state = false;
    float horizontal_limit = 0;  // m/s. Zero keeps the game's normal swing speed.
};

// The ALS category requests of the swing state (0x689D80).
enum class SwingRequest {
    None,
    StickyHangLeft, StickyHangRight,      // 0x45C6D2 / 0x45C6F2
    PushOffLeft, PushOffRight,            // 0x477A8E / 0x477A98
    BounceLeft, BounceRight,              // 0x45C74E / 0x45C77C
    ReelUp,                               // 0x45B9AC / 0x45BA23
    Swing,                                // 0x477AFF / 0x45BA49
};
[[nodiscard]] const char* swing_request_category(SwingRequest request) noexcept;

// ---------------------------------------------------------------------------
// Anchor search: swing_inode::is_eligible (0x4882C0) ->
// find_best_anchor_point (0x488060) -> compute_dynamic_sweet_spot_params
// (0x46AB90) -> swing_anchor_finder::find_best_offset_anchor (0x486280) ->
// accept_swing_point (0x464590) -> propose_something_to_swing_to (0x44C100).
// ---------------------------------------------------------------------------

// compute_dynamic_sweet_spot_params (0x46AB90). `direction` is the raw
// direction handed to the finder: the world stick (controller axis 0), or the
// actor z row when the stick is below 1e-4 (0x46AC42).
struct SwingSweetSpot {
    float angle = 0;   // incline of the sweet spot above the horizontal, radians
    float length = 0;  // finder sweet_spot_distance
    Point direction{};
    bool stick_neutral = false;  // |direction| <= 0.01 (0x46ACDC)
};
[[nodiscard]] SwingSweetSpot swing_sweet_spot(const Point& stick, const Point& camera_look,
                                              const Point& actor_forward, const Point& velocity,
                                              float actor_height) noexcept;

// sweet_cone_t (0x451D20) after find_best_offset_anchor replaced its cosine
// with the finder's (0x48632D): cos(30.01 deg).
struct SwingSweetCone {
    Point position{};    // actor abs position
    Point direction{};   // normalize(sweet_spot - position)
    Point sweet_spot{};
    float cos_limit = 0;
};
[[nodiscard]] SwingSweetCone swing_sweet_cone(float cos_angle, float sin_angle, float length,
                                              const Point& position, const Point& actor_forward,
                                              const Point& direction) noexcept;
// sweet_cone_t::contains_point (0x451F00): strictly inside the cone.
[[nodiscard]] bool swing_cone_contains(const SwingSweetCone& cone, const Point& point) noexcept;

struct SwingAnchorQuery {
    Point position{};       // actor abs position (search position, +0x28)
    Point forward{0, 0, 1}; // actor z row
    Point stick{};          // world stick (controller axis 0)
    Point camera_look{};    // chase camera look; zero -> forward (INFERENCE)
    Point velocity{};
    // find_best_anchor_point's pull length (finder+0x20): 15 when the
    // eligibility check comes from run_state, 10 otherwise (0x488539).
    float max_pull_length = 10.0f;
    // Soup triangles are faces with the outward normal (b-a)x(c-a) (the
    // append_box_surface winding). Set when the winding is not known: every
    // triangle then counts as a face seen from the actor's side, which lets
    // the back faces of closed shapes propose anchors (not retail).
    bool two_sided_faces = false;
};

struct SwingAnchor {
    Point point{};          // pendulum pivot (quick_anchor_info position)
    Point normal{};         // face normal
    Point visual_point{};   // the surface point the web line ends on
    Point search_position{};
    float height = 0;          // accept_swing_point out value (clear height under the point)
    float target_length = 0;   // min(height - 3, |point - search_position|) (0x4881A4)
    float best_distance = 0;   // sqrt(candidate score)
};

// The whole search over the triangle soup. Retail queries OBB subdivision
// nodes and region anchor visitors; see swing_state.cpp for what the soup
// stands in for.
[[nodiscard]] std::optional<SwingAnchor> find_swing_anchor(CollisionSurface surface,
                                                           const SwingAnchorQuery& query);

struct SwingStepResult {
    Point position{};
    Point velocity{};
    bool web_fired = false;           // fire_new_web ran this step
    bool velocity_cancelled = false;  // |anchor angle| > 120 at the firing
    // swing_inode::can_go_to (0x45C850) for an aerial/jump target, ignoring
    // the ALS interruptible check: swing_time >= web_swing_timer and the web
    // is broken, swinging is not allowed, or the web button is released.
    bool can_release = false;
    // 0x47DE83: the measured length reached the 5 m floor, the retail state
    // then tries crawl_is_eligible / oldcrawl_is_eligible (auto crawl attach).
    bool at_minimum_length = false;
};

struct SwingState {
    // Retail statics that outlive one swing (swingers[] at 0x958188, the
    // heading window 0x958E70, the boost timer 0x958100). begin() keeps them.
    float boost_cooldown_timer = 0;           // 0x958100
    std::array<SwingSamplingWindow, 3> heading_window{};
    // no_swing_timer (0x958034): is_eligible adds dt every check (0x4883FC),
    // the swing's end zeroes it (0x4844A8); a proposed anchor only counts
    // above 0.2 s (0x44C157, 0x91F43C).
    float no_swing_timer = 0;
    Point initial_heading{};                  // s_initial_heading 0x958154
    SwingSamplingWindow heading_change_window{};  // 0x958610

    // Per swing.
    bool attached = false;            // swing state active
    bool pendulum_active = false;     // pendulum m_active (0x9581BC)
    Point pivot{};                    // pendulum pivot entity position
    Point visual_point{};             // swinger m_visual_point (0x9581DC)
    float constraint = 0;             // pendulum length (0x9581A4)
    float lenience = 0;               // pendulum+0x20 (0x9581A8)
    float initial_stretch = 0;        // excess taken up over the first 1/30 s
    float measured_length = 0;        // swing_inode+0x30
    float target_length = 0;          // swing_inode+0x2C
    float reel_target = -1;           // swinger+0x50 (0x9581D8)
    int approach_mode = 1;            // swing_inode+0x3C (is_eligible sets 1)
    float swing_time = 0;             // swing_inode+0x28
    float since_collision = 100;      // swing_inode+0x84
    float anchor_angle_degrees = 0;   // swing_inode+0x80
    bool first_frame = false;         // swing_inode+0x24
    bool web_fired = false;           // swing_inode+0x54
    bool web_broken = false;          // swing_inode+0x44
    Point last_forward{0, 0, 1};
    // update_pendulums ALS values (0x45BAB7..0x45C016).
    float swing_angle = -1;           // swing_inode+0x8C, radians in [0, 2pi)
    float previous_swing_angle = -1;  // swing_inode+0x88
    float als_speed = 0;              // |velocity| -> param 0
    float heading_change = 0;         // heading_change_window average(0.3) -> param 12
    bool als_frame_valid = false;     // update_pendulums ran this step
    // The web line drawn out from the hand (swinger+0x08 = 0x9581D4), see
    // web_line_extend(). setup_new_web zeroes it (0x478614); step() advances
    // it from the second frame on (0x477DDA). The polytube max_length is
    // extension * |pivot - line start| (0x477E7F..0x477E9F); at 1 or above
    // the whole tube shows.
    float web_extension = 0;

    // The actor's abs_po y and z rows. Every swing state of the ALS runs the
    // mocomp class 0x207, which sets the actor to params 24 / 27, and
    // update_mode_swinging writes those from 0x44BEB0 every frame (0x477B64
    // -> 0x499690): up toward the visual point, forward = the velocity
    // rejected from it, approached by reorient_vectors (0x495450).
    Point body_up{0, 1, 0};
    Point body_forward{0, 0, 1};

    // What the collision step touched last frame (physical_interface flag
    // bit 5, +0x5C normal, +0x68 point). The caller sets it after step().
    struct Contact {
        Point point{}, normal{};
    };
    std::optional<Contact> contact;
    // swing_inode+0x40: 1 sticky hang, 2 bounce, 3 reel up, else 0.
    int contact_mode = 0;
    Point contact_position{};         // +0x58, the actor 0.58 off the surface
    Point contact_normal{};           // +0x70
    Point hang_axis{};                // +0x64, along the wall, against the actor's z
    float hang_side = 0;              // +0x7C, >= 0 hangs on the left
    SwingRequest request = SwingRequest::None;  // this step's

    // The sticky wall clips are mirrored: one hand braces against the
    // wall while the raised one grips the line. Use the blended pose so
    // the line changes hands with the animation, not the stick direction.
    [[nodiscard]] Point grip(const Point& right, const Point& left) const noexcept {
        return attached && contact_mode == 1 && left[1] > right[1] ? left : right;
    }

    // swing_state::_activate (0x47DA60) + setup_new_web (0x4783B0). anchor is
    // the proposed attach point, search_position the actor position the
    // anchor search ran from (something_to_swing_to+0x28) and target_length
    // the search's target length (+0x5C). Returns the activated position:
    // the actor moves 0.2 along its up axis (0x91F484).
    Point begin(const Point& position, const Point& velocity, const Point& anchor,
                const Point& search_position, float target_length,
                const Point& body_up = {0, 1, 0}, const Point& body_forward = {});
    // The same from a retail search result: pivot = anchor.point, the web's
    // visual end = anchor.visual_point (setup_new_web 0x478499..).
    Point begin(const Point& position, const Point& velocity, const SwingAnchor& anchor,
                const Point& body_up = {0, 1, 0}, const Point& body_forward = {});

    // One frame. surface may be null; clip_web and the ground-avoidance probe
    // then see no geometry. dt must be positive.
    SwingStepResult step(const CollisionSurface* surface, const Point& position,
                         const Point& velocity, const SwingInput& input,
                         const SwingParams& params, float seconds);

    // Leaves the swing (the pendulum stops constraining). Velocity is kept;
    // the caller restores normal physics (cleanup_from_swing, 0x694D80).
    void end();
};

// 0x48C0C0: linear map of x from [x0,x1] to [y0,y1], clamped to the y range.
// Returns y0 when x0 == x1.
[[nodiscard]] float swing_ramp(float x, float x0, float x1, float y0, float y1) noexcept;

// pendulum::apply_constraint (0x4DF7F0). Beyond the length the point is
// pulled to length + (distance - length) * clamp(lenience * dt, 0, 1).
[[nodiscard]] Point swing_constrain(const Point& candidate, const Point& pivot, float length,
                                    float lenience, float seconds) noexcept;

// physical_interface integration with one pendulum (0x4F8590):
// impulse = type-1 velocity increments, gravity_step = type-0 increment.
struct SwingIntegration {
    Point position, velocity;
};
[[nodiscard]] SwingIntegration swing_integrate(const Point& position, const Point& velocity,
                                               const Point& impulse, const Point& gravity_step,
                                               bool constrained, const Point& pivot, float length,
                                               float lenience, float seconds) noexcept;

// get_swing_cur_max_anchor_dist (0x44C1F0): 72 at or above y = 25, 30 below
// y = 0 (swing_sweet_lower 0x9591C0 is never written, BSS 0), linear between.
[[nodiscard]] float swing_max_anchor_distance(float actor_height) noexcept;

// setup_new_web (0x478590..0x478603): the initial web length from the
// search position, eased toward the target length. Below 3 m the pendulum
// stays inactive.
[[nodiscard]] float swing_initial_length(float distance, float target_length) noexcept;

// generic_compute_swing_angle (0x44BC20) as 0x44BCD0 calls it with the actor
// z row, y row and -Y: acos(z.-Y), negated when y.-Y >= 0, wrapped into
// [0, 2pi) with floor.
[[nodiscard]] float swing_body_angle(const Point& body_forward, const Point& body_up) noexcept;

// compute_forward_and_up_directions (0x44BEB0) for one step: the rows the
// actor takes next. INFERENCE: the per-frame blend (swing_time^2 in the first
// second, 0x91F690, then 0.5, 0x91F68C) is taken per 1/30 s, the step the
// frame limiter starts with (0x5AC38D).
struct SwingRows {
    Point up, forward;
};
[[nodiscard]] SwingRows swing_reorient(const Point& position, const Point& velocity, const Point& visual_point,
                                       const Point& up, const Point& forward, float swing_time,
                                       float seconds) noexcept;

// 0x45C41B..0x45C49E: where a contact normal points in the actor's frame,
// degrees in [0, 360), 0 along the z row and 90 along the x row.
[[nodiscard]] float swing_contact_angle(const Point& normal, const Point& up, const Point& forward) noexcept;

// ---------------------------------------------------------------------------
// ALS params. Append to an als_params::FrameOutput; apply it to layer 0.
// ---------------------------------------------------------------------------
// swing_state::_activate 0x47DD6F: 13 = swing_inode+0x80, the anchor angle in
// degrees. Call once after begin().
void swing_activate_als_params(const SwingState& swing, als_params::FrameOutput& out);
// update_pendulums 0x45BFAA..0x45C016, every step after the first:
// 17 = swing time, 10 = swing_angle * 57.2957763, 12 = heading change
// average, 0 = speed. Writes nothing when the step did not run the update.
void swing_frame_als_params(const SwingState& swing, als_params::FrameOutput& out);

// ---------------------------------------------------------------------------
// Web line (swing_inode::init_swingers 0x4875F0, update_mode_swinging 0x4779B0).
// ---------------------------------------------------------------------------
struct WebLineStyle {
    // PolytubeCustomMaterial(nglGetTexture("spideywebstring"), blend 2, 0, 0x48).
    static constexpr const char* texture = "spideywebstring";
    static constexpr int blend_mode = 2;
    static constexpr int material_arg = 0x48;  // meaning UNKNOWN (material+0x28)
    static constexpr float tube_radius = 0.1f;       // polytube+0xF0 (0x3DCCCCCD)
    static constexpr float tiles_per_meter = 1.5f;   // +0xF8
    static constexpr int num_sides = 2;              // +0xF4
    static constexpr float field_104 = 45.0f;        // +0x104, v at the first point (0x5B6D0D)
    static constexpr unsigned color = 0xFFFFFFFEu;   // color32 dword as stored (byte 0 = 0xFE)
    static constexpr int control_points = 4;
    static constexpr int spline_segments = 10;       // spline+0x30
    static constexpr int spline_type = 3;            // spline+0x38
};

// update_mode_swinging 0x477DDA..0x477EAA: while the extension (swinger+0x08)
// is below 1 it grows by dt*1.5 (0x87E708), or dt*6 (0x87EBD4) with fast_swing
// (0x95833C, cleared by setup_new_web 0x47840E), and the polytube max_length
// (+0xFC) becomes extension * rope_length; at 1 or above max_length is -1
// (whole tube). Returns max_length.
[[nodiscard]] float web_line_extend(float& extension, float rope_length, float seconds,
                                    bool fast_swing = false) noexcept;
// 0x4780C4..0x4780FC: the downward sag of the middle control points,
// (constraint - |a - pivot| - 0.5) * 0.5 + (constraint - 9) * (1/9), zero
// when below 0.01. `hand_to_pivot` is the distance from the line start a (the
// 0x5BD230 point at 0x477D1D, the hand) to the pendulum pivot (0x47809A..
// 0x4780AC read [esp+0x2C..0x34], still a: mid went to other slots because of
// the push at 0x478018). b = the visual point (swinger+0x10 = 0x9581DC,
// 0x477FDF) and mid = (3*a + 2*b) / 5. The four control points are a,
// (a+mid)/2 - sag*Y, (mid+b)/2 - sag*Y and b (0x477FA4, 0x478139..0x478328):
// the interior ones sit 0.2 and 0.7 of the way along the line. The line ends
// on the visual point, never on the pivot.
[[nodiscard]] float web_line_sag(float constraint, float hand_to_pivot) noexcept;
[[nodiscard]] float swing_render_sag(const SwingState& swing, const Point& hand) noexcept;

}  // namespace openusm::world
