#pragma once

// The retail gameplay camera: spiderman_camera (vtable 0x8820E0, constructor
// 0x4B78E0, frame_advance 0x4B60B0) and its chain of thirteen camera modes.
// Every rule below was read from USM.exe (VERIFIED, addresses beside each
// step in spider_camera.cpp) unless a line says INFERENCE or NATIVE.
//
// The chain runs from the outside in. Each mode first advances the inner one
// and then corrects its result:
//   shake > still > fixed/static > direction smoothing > combat blend (dir) >
//   aim > eye smoothing > collision > combat blend (eye) > auto-correct >
//   look-around > combat > passive follow.
// The passive follow keeps the eye where it was and only enforces a minimum
// and a maximum distance and a height band, so the camera trails the hero;
// nothing turns it behind the hero by itself except an auto-correct request.

#include <functional>
#include <optional>
#include <vector>

#include "world/collision_surface.h"
#include "world/world_types.h"

namespace openusm::world::camera {

struct Frame {
    Point eye{};
    Point forward{0, 0, 1};
    Point up{0, 1, 0};
};

// hero_type at ai_player_controller+0x420: 1 Spider-Man, 2 Venom, 3 Peter.
// 0 turns the combat camera off (0x4B817F).
enum class HeroType { None = 0, SpiderMan = 1, Venom = 2, Peter = 3 };

// ai_player_controller+0xC (0x449940). Only the values the camera tests.
// 13 and 14 have no recovered name: UNKNOWN.
enum Loco : int {
    kLocoRun = 1,       // ground
    kLocoCrawl = 2,     // wall and ceiling
    kLocoSwing = 3,
    kLocoFall = 5,
    kLocoJump = 6,
    kLocoWallRun = 7,  // a super jump along the wall (types 17, 18; 0x469A67)
    kLocoPoleSwing = 8,
    kLocoWebZip = 9,
};

// The horizontal field of view of every gameplay view: int option 3,
// CAMERA_FOV = 90 degrees (0x936A7C) times 0x870F14.
inline constexpr float kCameraFov = 90.0f * 0.0174532924f;
// The retail projection 0x587DA0 (from 0x53A930): _11 = 1/tan(fov/2) and
// _22 = _11 * width/height over a fixed 640x480 view (0x76E020, 0x76E030), so
// CAMERA_FOV is the horizontal angle at 4:3 and the vertical one is 73.74
// degrees. Retail has no widescreen case.
inline constexpr float kRetailAspect = 640.0f / 480.0f;
// The vertical angle for a horizontal retail angle.
[[nodiscard]] float vertical_fov(float horizontal_fov) noexcept;

// Another entity the camera reads: position and visual radius (vt+0x28).
struct Other {
    Point position{};
    float visual_radius = 1.5f;
};

struct Input {
    // The hero's camera_root bone in world space (0x4A8990); the entity's
    // position when the actor has no such bone.
    Point camera_root{};
    Point visual_center{};   // entity visual centre
    Point entity_position{}; // entity origin
    float floor_offset = 1;  // physical_interface floor offset (0x4BCC50)
    float visual_radius = 1.5f;
    Point up{0, 1, 0};       // actor y row
    Point facing{0, 0, 1};   // actor z row
    HeroType hero = HeroType::SpiderMan;
    int loco = kLocoRun;
    int previous_loco = kLocoRun;
    // Pole swing only (loco 8): the pole's segment.
    std::optional<std::array<Point, 2>> pole;
    // The lock target that turns the camera when it changes (0x6895D0) and the
    // combat lock-on target (0x6895A0). `id` tells two targets apart.
    std::optional<Other> lock_target;
    int lock_id = 0;
    std::optional<Other> combat_target;
    // Living hostile entities (0x4B5F50); the camera keeps those within 30 m.
    std::vector<Other> enemies;
    // Riding a vehicle / no physics (0x4B80E1..0x4B8118), and the air state
    // 0x449E70 of loco 6 and 7: both hold the combat camera off.
    bool combat_hold = false;
    // Camera stick (controls 109 and 108): x right, y down, already through
    // stick_axis() or mouse_axis().
    float look_x = 0, look_y = 0;
    bool mouse_motion = false;    // actual pointer movement this frame, independent of stick thresholds
    bool mouse_look = false;       // byte 0x965BF4, "Settings\MouseLook"
    bool invert_horizontal = false;  // game settings +0x3AC
    bool invert_vertical = false;    // game settings +0x3AD
    bool combat_toggle = false;      // control 102 (CameraCenter) pressed now
    Point shake{};  // shake_root offset in world axes (0x4927A0), metres
    // The same of everybody else on the scene.
    struct Shaker { Point position{}, shake{}; };
    std::vector<Shaker> shakers;
    std::optional<Other> rider;  // S04 only, while physically attached to the follow target
};

struct Contact {
    Point point{}, normal{0, 1, 0};
};

// The two line filters of the collision mode. Retail tests bit 10 of the
// collision box flags: the path of the eye itself is stopped by boxes that
// carry it, the line from the hero to the eye by those that do not.
enum class CastFilter { Marked, Unmarked, All };

struct Collision {
    // First hit of a segment, or nothing (0x4B68C0 -> 0x52EE20).
    std::function<std::optional<Contact>(const Point&, const Point&, CastFilter)> cast;
    // Closest surface point within a radius (0x4B2770 -> 0x533660).
    std::function<std::optional<Contact>(const Point&, float)> closest;
};

// The two queries over a triangle surface, by the marks of its faces. INFERENCE:
// the collision mesh of an entity stops the sight and not the path (its flags,
// 0x4C0E90, are not read). The normal faces the camera.
// `surface` is borrowed and must outlive the result.
[[nodiscard]] Collision surface_collision(CollisionSurface surface);

// pc_joypad_device::get_axis_state (0x58E7F0): `value` is the input action's
// -1..1 (a key is 1; a mouse axis is not limited to 1). The device keeps it as
// a 16-bit style integer, removes a 7000 dead zone, rescales by
// 3.88093285e-05 and drops what is left below 0.1.
[[nodiscard]] float device_axis(float value) noexcept;
// Mouse look (0x81FE60): counts since the last poll times the sensitivity,
// 0.001 * Settings\Sensitivity + 0.001 (0x5AD155, default 50).
[[nodiscard]] float mouse_axis(float counts, int sensitivity = 50) noexcept;
// Replace stick input only when the mouse has supplied relative motion.
void apply_mouse_motion(Input& input, float dx, float dy, float seconds, int sensitivity) noexcept;

class SpiderCamera {
public:
    // 0x4B6310: restarts the whole chain from this view.
    void sync(const Frame& view, const Input& input);
    [[nodiscard]] bool synced() const noexcept { return synced_; }
    // 0x4B60B0. `seconds` is the frame time.
    const Frame& advance(const Input& input, float seconds, const Collision& collision = {});
    [[nodiscard]] const Frame& view() const noexcept { return view_; }

    // NATIVE: puts the camera at this view without the turn behind the hero
    // that a sync ends in (the viewer's own framing: spawns, probes, tests).
    void place(const Frame& view, const Input& input);
    // 0x4B63F0: turn behind the hero over `seconds`; 0 does it at once.
    void autocorrect(float seconds, const Input& input);
    // 0x679640 -> +0x1CE.
    void enable_combat(bool enable) noexcept { combat_enabled_ = enable; }
    [[nodiscard]] bool combat_enabled() const noexcept { return combat_enabled_; }
    // 0x6795A0 / 0x6795D0: a fixed eye looking at a point.
    void set_fixed_static(const Point& eye, const Point& look_at) noexcept;
    void clear_fixed_static() noexcept { fixed_ = false; }
    [[nodiscard]] bool fixed_static() const noexcept { return fixed_; }
    // 0x6795F0: the look-around stick.
    void enable_look_around(bool enable) noexcept;
    // 0x679760 -> +0x1CF: keeps the eye above the water plane.
    void set_above_water(bool enable) noexcept { above_water_ = enable; }

    // Current mode, spiderman_camera +0x1C0.
    enum class Mode { Fixed = 0, LookAround = 1, Combat = 2, Passive = 3 };
    [[nodiscard]] Mode mode() const noexcept { return mode_; }

    // camera_target_info (0x4B3DC0), shown for tests and probes.
    struct Target {
        Point position{}, visual_center{}, velocity{}, up{0, 1, 0}, facing{0, 0, 1};
        float radius = 0, min_look = 0, max_look = 0;
    };
    [[nodiscard]] const Target& target() const noexcept { return target_; }

private:
    struct Mixes { float sluggish = 0, slow = 0, med = 0, fast = 0, pronto = 0; };
    struct CombatBlend { Frame relative; bool valid = false; float weight = 0; };

    void set_mixes(float seconds) noexcept;
    void build_target(const Input& input, float seconds);
    void change_mode(Mode mode) noexcept { previous_mode_ = mode_; mode_ = mode; }
    void recenter(float seconds) noexcept;

    void shake(float dt, Frame& f);
    void still(float dt, Frame& f);
    void fixed_static(float dt, Frame& f);
    void smooth_direction(float dt, Frame& f);
    void blend_combat(float dt, Frame& f, CombatBlend& blend, bool eye);
    void aim(float dt, Frame& f);
    void smooth_eye(float dt, Frame& f);
    void collide(float dt, Frame& f);
    void auto_correct(float dt, Frame& f);
    void look_around(float dt, Frame& f);
    void combat(float dt, Frame& f);
    void passive(float dt, Frame& f);
    void limit_distance(Frame& f, float radius);
    [[nodiscard]] Point behind_hero() const;
    bool pull_from_hit(Point& eye, const Point& from, const Point& to, CastFilter filter) const;

    bool synced_ = false;
    Frame view_;
    Mixes mix_;
    Target target_;
    Point previous_position_{}, previous_up_{0, 1, 0};
    const Input* input_ = nullptr;
    const Collision* collision_ = nullptr;

    Mode mode_ = Mode::Fixed, previous_mode_ = Mode::Fixed;
    int skip_smoothing_ = 0;                      // +0x1C8
    bool look_active_ = false;                    // +0x1CC
    Point look_point_{};                          // 0x959EBC
    bool combat_on_ = true, combat_enabled_ = true;  // +0x1CD, +0x1CE
    bool above_water_ = false;                    // +0x1CF
    int direct_aim_ = 0;                          // 0x959E5C

    Point steady_eye_{}, steady_forward_{0, 0, 1};  // shake
    bool fixed_ = false;
    Point fixed_eye_{}, fixed_forward_{0, 0, 1};
    int skip_direction_ = 1, skip_eye_ = 1;
    CombatBlend direction_blend_, eye_blend_;
    bool correcting_ = true;
    float correct_time_ = 0;
    std::optional<int> correct_lock_;
    bool look_enabled_ = true;
    float stick_x_ = 0, stick_y_ = 0;
    float mouse_hold_ = 0;
    bool combat_hold_ = false;
    std::optional<Other> combat_view_;            // 0x959E58 / 0x959F50
    float follow_min_ = 2.25f, follow_max_ = 4.5f, follow_low_ = -0.5f, follow_high_ = 0.7f;
    Point follow_up_{0, 1, 0};
};

// Helpers of the chain, exposed so tests can compare them with the original.
namespace detail {
// 0x4B3B70: keeps dot(v, axis) of a unit vector inside [low, high].
void constrain_normal(Point& v, const Point& axis, float low, float high) noexcept;
// 0x4B3CB0: the same for the direction from `origin` to `point`.
void constrain_point(Point& point, const Point& origin, const Point& axis, float low, float high) noexcept;
// 0x4B4390: turns the view so a sphere stays within the angle whose cosine is `cosine`.
void include_target(Frame& f, const Point& point, float radius, float cosine) noexcept;
// 0x4B2610 / 0x4B2680: keep a point inside / outside a sphere.
void pull_sphere(Point& point, const Point& center, float radius) noexcept;
void push_sphere(Point& point, const Point& center, float radius) noexcept;
// 0x4B26F0: outside a sphere whose centre is first moved into the plane of
// `point` with normal `axis`.
void push_cylinder(Point& point, const Point& center, const Point& axis, float radius) noexcept;
// 0x4B22E0.
[[nodiscard]] Point rotate(const Point& v, const Point& axis, float angle) noexcept;
// 0x4B2B60: the up vector for a forward one.
[[nodiscard]] Point fix_up(const Point& forward, const Point& up) noexcept;
}  // namespace detail

}  // namespace openusm::world::camera
