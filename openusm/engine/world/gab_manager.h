// Gabs: the loose voice lines of pedestrians, enemies and drivers.
//
// Ported from USM.exe:
//   * voice_box_inode::say 0x6CD880 (gab) / 0x6CD7A0 (sound group) / 0x6CD6C0
//     (file) queues a request {name, kind, mode, priority} and runs the queue;
//   * 0x6D11F0 decides whether the head request plays, waits or is dropped;
//   * the gab lookup 0x5D9800 picks a random line of the speaker's expression
//     that is not in the "said recently" list 0x968514, which is shared by all
//     speakers and ages in 0x5D1DA0.
#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/retail_string_hash.h"
#include "format/gab_database.h"

namespace openusm::world {

// Signal SAY_GAB 0x4CBCB0 names them; ai_say_gab(str,num,num) passes the numbers.
enum class GabMode : std::uint8_t { interrupt = 0, interrupt_lequal = 1, wait = 2 };
enum class GabPriority : std::uint8_t { low = 0, medium = 1, high = 2 };
// The request kind of 0x6DAA50: 0 a voice file, 1 a sound, 2 a gab expression.
enum class GabKind : std::uint8_t { file = 0, sound = 1, gab = 2 };

struct GabRequest {
    RetailStringHash name = 0;
    GabMode mode = GabMode::interrupt;
    GabPriority priority = GabPriority::low;
    GabKind kind = GabKind::gab;
    std::string text{};  // the name a script gave
};

struct GabPlay {
    RetailStringHash sound = 0;
    bool interrupts = false;  // the speaker's current line must stop first
};

// One actor's voice box (VOICE_BOX info node).
struct VoiceBox {
    std::string speaker;           // "speaker_id"; empty = the actor has no voice
    std::deque<GabRequest> queue;
    float remaining = 0;           // seconds left of the line being spoken
    GabPriority priority = GabPriority::low;
    float bark_cooldown = 0;       // universal_soldier +0x74 (0x6AD2E0)
    bool hushed = false;           // somebody of a team it respects speaks (+0x30, 0x6CFD90)
};

// Seconds between two barks of one enemy (0x6AD31A: 5.0). VERIFIED.
inline constexpr float kEnemyBarkCooldown = 5.0f;

class GabManager {
public:
    using Rand = std::function<int()>;  // msvcr71 rand(), 0..32767

    void set_database(const format::GabDatabase* database) noexcept { database_ = database; }
    [[nodiscard]] bool ready() const noexcept { return database_ != nullptr; }

    // 0x5D1DA0: once per frame.
    void advance(float seconds);
    void clear() { recent_.clear(); }

    // 0x5D9800. Null when the speaker has no such expression or every line of
    // it was said recently; a returned line enters the recent list.
    // A host with a partial bank can omit unavailable recordings before
    // the draw. They should not enter the shared "said recently" list.
    using Available = std::function<bool(RetailStringHash)>;
    std::optional<format::GabLine> pick(std::string_view speaker, RetailStringHash expression, const Rand& rand,
                                        const Available& available = {});

    // 0x6CD880: queue a request, then run the queue once. The caller plays the
    // result and stores its length with started().
    std::optional<GabPlay> say(VoiceBox& box, const GabRequest& request, const Rand& rand);
    // 0x6D1530: per frame and actor. `able` false (dead, subdued) hushes it.
    std::optional<GabPlay> advance_box(VoiceBox& box, float seconds, bool able, const Rand& rand);
    static void started(VoiceBox& box, float seconds) noexcept { box.remaining = seconds; }
    // 0x6D11F0: the head request if it may speak now. It then has the box:
    // `interrupts` tells that a line was cut for it.
    struct Turn {
        GabRequest request;
        bool interrupts = false;
    };
    static std::optional<Turn> next(VoiceBox& box);

    // universal_soldier bark 0x6AD2E0: only with a speaker and no more than one
    // in five seconds; the cooldown starts even when no line is free.
    std::optional<GabPlay> bark(VoiceBox& box, RetailStringHash expression, const Rand& rand);

    [[nodiscard]] std::size_t recent() const noexcept { return recent_.size(); }

private:
    struct Said { RetailStringHash line; float remaining; };
    enum class Verdict { play, wait, drop };
    static Verdict judge(const VoiceBox& box, const GabRequest& request) noexcept;
    std::optional<GabPlay> run(VoiceBox& box, const Rand& rand);

    const format::GabDatabase* database_ = nullptr;
    std::vector<Said> recent_;
};

}  // namespace openusm::world
