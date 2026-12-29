// NATIVE: opt-in Remaster experiments. No changes to profile serialization.
// Panels is no longer one of them: a comic page keeps the remastered picture.
// The UI and the Vulkan submit path run on the presentation thread.
#pragma once
#include <cstdlib>
#include <string>
namespace render_stages {
enum Step : unsigned { Panels=1, Lamps=2, Ink=4, Tones=8, Distance=16, Budget=32 };
inline unsigned& mask() {
    static unsigned bits=[] {
        const auto* s=std::getenv("OPENUSM_RENDER_STAGES");
        if (!s || !*s) return static_cast<unsigned>(Panels|Budget);
        char* end=nullptr;
        const auto n=std::strtoul(s,&end,10);
        return end && !*end && n<64 ? static_cast<unsigned>(n) : 0u;
    }();
    return bits;
}
inline bool on(unsigned step) { return (mask()&step)!=0; }

// test_igc submits synchronously. Only its hidden fixed-step render
// uses the capture index as a clock. Restore before returning to normal play.
struct FixedIgcFrame {
    inline static thread_local const FixedIgcFrame* current = nullptr;
    const FixedIgcFrame* previous = current;
    const std::size_t index;
    explicit FixedIgcFrame(std::size_t frame_index) noexcept : index(frame_index) { current = this; }
    ~FixedIgcFrame() { current = previous; }
    FixedIgcFrame(const FixedIgcFrame&) = delete;
    FixedIgcFrame& operator=(const FixedIgcFrame&) = delete;
};
inline void toggle(std::size_t step) {
    if (step>0 && step<=Budget && !(step&(step-1))) mask()^=static_cast<unsigned>(step);
}
template<class Rows,class Action>
void settings(Rows& rows,Action action,bool enabled) {
    static const char* names[]={"LUZ EN VI\xD1" "ETAS","LUZ COMPARTIDA","TINTA EN LA CIUDAD",
                                "SOMBRAS DE DOS TONOS","TRANSICI\xD3N LEJANA","ESCALADO A 60 FPS"};
    unsigned bit=1;
    for (const auto* name : names) {
        rows.push_back({std::string(name)+(on(bit)?"   S\xCD":"   NO"),action,bit,enabled});
        bit*=2;
    }
}
}
