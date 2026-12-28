#include "test_harness.h"

#include "core/retail_string_hash.h"
#include "world/als_movement.h"

using openusm::retail_hash;
using namespace openusm::world::als;

OPENUSM_TEST(AlsMovement, the_state_names_what_he_does) {
    const auto of = [](const char* category, const char* state = "") {
        return movement_of(retail_hash(category),retail_hash(state));
    };
    CHECK(of("idle_walk_run") == Movement::Ground);
    CHECK(of("Jump_Land","StdJumpLandToIdl") == Movement::Land);
    CHECK(of("Jump_Land","SoftJmpLandToRun") == Movement::LandRun);
    CHECK(of("crawling") == Movement::Crawl && of("Crawl_Transition") == Movement::Crawl);
    CHECK(of("Jump_Off_Wall_Fly") == Movement::Air && of("WEB_ZIP") == Movement::Zip);
    CHECK(of("Swing_Bounce_Left") == Movement::Swing && of("Jump_To_Swing") == Movement::SwingLaunch);
    // Not his own movement.
    for (const char* other : {"Punch1","Combat_Jump","Combat_Fall","Wounded_Upper","PRE_INTERACT","Crawl_2_Flying_Punch"})
        CHECK(!of(other));
}

OPENUSM_TEST(AlsMovement, a_signal_sounds_once) {
    // A one-shot: its first frame when it starts, and never again past its end.
    CHECK(clip_span(0,0.1f,true,false).passes(0) && !clip_span(0,0.1f,false,false).passes(0));
    CHECK(clip_span(0.4f,0.5f,false,false).passes(0.5f) && !clip_span(0.5f,0.6f,false,false).passes(0.5f));
    CHECK(clip_span(0.95f,1.05f,false,false).passes(1) && !clip_span(1.25f,1.35f,false,false).passes(0.3f));
    // It started past the signal.
    CHECK(!clip_span(0.3f,0.4f,true,false).passes(0.2f));
    // A loop, with a clock that goes on and with one that goes back.
    CHECK(clip_span(0.95f,1.05f,false,true).passes(0) && clip_span(1.25f,1.35f,false,true).passes(0.3f));
    CHECK(clip_span(0.95f,0.05f,false,true).passes(0) && clip_span(0.95f,0.05f,false,true).passes(0.97f));
    CHECK(!clip_span(0.95f,0.05f,false,true).passes(0.5f));
    // One a lap.
    int count = 0;
    for (int i = 0; i < 300; ++i)
        count += clip_span(static_cast<float>(i)*0.01f,static_cast<float>(i+1)*0.01f,i == 0,true).passes(0.255f);
    CHECK_EQ(count,3);
}
