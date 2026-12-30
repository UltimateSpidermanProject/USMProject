#pragma once
// The web zip (N15), ported from the PC executable (USM.exe, image base
// 0x400000): where the web lands, and how the hero is carried to it.
//
// State flow, VERIFIED:
//   web_zip_inode::is_eligible 0x46C280: needs BASE_AI loco_allow_web_zip != 0
//   (0x46C2A1) and controller button 13 triggered (0x46C2B4), the composite of
//   the ThrowWeb (0x65) and BlackButton (0x68) controls. From RUN the type is
//   0 and from jump 2, both through 0x45DFD0; from a crawl state it is 1,
//   through 0x45D600.
//   web_zip_state::activate 0x45D340 requests Web_Zip, writes params 39 (hit
//   position), 24 (hit normal) and 0 (web_zip_speed) for type 1, sets
//   loco mode 9 and plays the ZIP web sound.
//   web_zip_state::frame_advance 0x47DEF0 -> 0x478A80 fires the web on the
//   clip's first ANIM_ACTION signal (0x478ABE) and keeps the horizontal speed
//   at or below 30 (0x91F768).
//   web_zip_state::can_go_to 0x44C930 ends it: types 0 and 2 may jump (jump
//   types 12 and 13, hero_inode::jump_is_eligible 0x6A7286) once no
//   ANIM_ACTION is left in the clip; type 1 ends on its surface.
//
// The actor position retail measures from is the pelvis-high actor origin,
// physical_interface's floor offset (0x4BCC50) above the ground.

#include <array>
#include <cstdint>
#include <functional>
#include <optional>

#include "world/world_types.h"

namespace openusm::world::web_zip {

// web_zip_inode+0x78.
enum class ZipType : std::uint8_t { Ground = 0, Crawl = 1, Air = 2 };

// The BASE_AI rows. No defaults: a hero without them cannot zip.
struct Params {
    bool allow = false;                  // loco_allow_web_zip (0x958E64)
    float angle1 = 0, angle2 = 0;        // web_zip_angle1 / 2, degrees
    float max_length = 0;                // web_zip_max_length
    float crawl_max_length = 0;          // web_zip_from_crawl_max_length
    float speed = 0;                     // web_zip_speed
    float distance_limit = 0;            // web_zip_distance_limit (0x459770)
    float arc_height = 0;                // web_zip_arc_height (0x459770)
    float floor_offset = 1;              // physical_interface 0x4BCC50
};

struct Anchor {
    Point point{}, normal{};
    bool crawlable = true;  // 0x68A9D0
};

// line_info::check_collision 0x52EE20: the nearest surface on start -> end.
// The caller answers for the world; retail also rejects hits inside a glass
// house (0x44CBF8) and on materials 0x68A9D0 marks as not crawlable. Neither
// is known for the district surface, so every hit counts as crawlable
// (UNKNOWN, as in the crawl checks).
using Ray = std::function<std::optional<Anchor>(const Point& start, const Point& end)>;

// 0x68AA30: room for a segment of half length `half` along `axis` through p.
// Returns the shift that makes room, or nullopt when both sides are blocked.
[[nodiscard]] std::optional<Point> fit_segment(const Ray& ray, const Point& p, const Point& axis, float half);

// web_zip_inode::correct_zip_target_pos 0x44CBD0: slides the hit along its
// surface until 0.5 is free on both sides of both tangents.
[[nodiscard]] std::optional<Anchor> correct_target(const Ray& ray, const Anchor& hit);

// 0x45DFD0, types 0 and 2. `actor` is the actor origin, `forward` its z row.
// In the air, only the two rising rays can reach beyond the straight shot.
[[nodiscard]] std::optional<Anchor> find_anchor_standing(const Ray& ray, const Params& p, const Point& actor,
                                                         const Point& forward, bool standing);

// 0x45D600, type 1. `forward` / `up` are the actor's z and y rows on the
// surface it crawls on.
[[nodiscard]] std::optional<Anchor> find_anchor_crawling(const Ray& ray, const Params& p, const Point& actor,
                                                         const Point& forward, const Point& up);

// Mocomp 0x1F8 (activate 0x4A2880, post 0x4959D0): the crawl zip's motion.
struct CrawlMotion {
    Point start{}, target{};
    Point from_forward{}, from_up{}, to_forward{}, to_up{};
    float duration = 0;  // +0x5C = distance / param 0 (web_zip_speed)
    float clock = 0;     // +0x60
};
struct CrawlPose {
    Point position{}, forward{}, up{};
};
[[nodiscard]] CrawlMotion begin_crawl(const Point& actor, const Point& forward, const Point& up,
                                      const Anchor& anchor, float speed);
// Runs only once the clip has no ANIM_ACTION left (0x4959FF).
CrawlPose step_crawl(CrawlMotion& motion, float seconds);

// 0x495450 -> 0x588630: slerp between two (forward, up) frames.
[[nodiscard]] CrawlPose reorient(const Point& f0, const Point& u0, const Point& f1, const Point& u1, float t);

// can_go_to 0x44C930, type 1: what the zip's end leads to.
enum class CrawlEnd : std::uint8_t { None, Crawl, Run };
[[nodiscard]] CrawlEnd crawl_end(const Point& actor, const Anchor& anchor, float floor_offset) noexcept;

inline constexpr float kSpeedCap = 30.0f;  // 0x91F768

// game_button::override 0x50B640: a button with a delay (+0x2C) reads as up
// until it has been held that long. The web swing button (controller +0x1B8)
// and the black button (+0x11C) have 0.1 s (0x91F410);
// their composite, the zip button (+0x4C), has none, so pressing both within
// 0.1 s zips instead of swinging.
inline constexpr float kButtonDelay = 0.1f;
struct DelayedButton {
    float left = kButtonDelay;  // +0x28
    bool update(bool raw, float seconds, float delay = kButtonDelay) noexcept;
};

// Give the swing button the same opportunity to join a web shot as the
// reverse order. A short tap is delivered on release, never discarded.
struct WebShotButton {
    float remaining = 0;
    bool consumed = false;
    bool ready = false;
    bool update(bool pressed, bool held, bool swing, float seconds) noexcept;
    // Render frames can outnumber combat ticks. Keep a resolved shot separate
    // from the next physical press, including while the button remains held.
    void sample(bool pressed, bool held, bool swing, float seconds, bool follow_up) noexcept;
};

}  // namespace openusm::world::web_zip
