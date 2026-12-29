// deterministic checks for the three pose compensators.
OPENUSM_TEST(AlsMocomp, direct_flight_world_before_local_and_retained_direction) {
    MocompParams p;
    p.p0_ground_speed = 8.0f;
    p.p30_move_dir = MVec3{0.5f, 0.0f, 0.0f};
    p.p27_desired_dir = MVec3{0.0f, 0.0f, 1.0f};
    auto fr = frame_at({1, 2, 3});
    fr.dt = 0.25f;
    fr.root.t = {0, 0, 2};
    auto st = activate_mocomp(0x1F9, p, fr);
    p.p30_move_dir.reset();  // retained from activation
    auto r = step_mocomp(0x1F9, st, p, fr);
    CHECK(r.moved_by_clip && !r.unported);
    CHECK(approx3(r.frame_delta, {1, 0, 2}));
    p.p27_desired_dir.reset();  // falls back to 30, turns before the clip moves
    r = step_mocomp(0x1F9, st, p, fr);
    CHECK(approx3(r.frame_delta, {3, 0, 0}));
}
OPENUSM_TEST(AlsMocomp, electro_fall_integrates_before_floor_contact) {
    MocompParams p;
    auto fr = frame_at({0, 1, 0});
    fr.dt = 0.1f;
    fr.root.t = {1, 2, 3};
    fr.rest_height = 0.0f;
    auto st = activate_mocomp(0x1FB, p, fr);
    auto r = step_mocomp(0x1FB, st, p, fr);
    CHECK(!r.moved_by_clip && !r.unported && !r.landed);
    CHECK(approx3(r.frame_delta, {0, -0.2f, 0}));
    fr.pose = r.pose;
    r = step_mocomp(0x1FB, st, p, fr);
    CHECK(approx(r.pose.pos[1], 0.4f));
    fr.pose = r.pose;
    r = step_mocomp(0x1FB, st, p, fr);
    CHECK(r.landed && approx(r.pose.pos[1], 0.0f));
    CHECK(approx(st.velocity[1], -6.0f));
}
OPENUSM_TEST(AlsMocomp, zip_rise_is_incremental_and_speed_can_hold) {
    MocompParams p;
    p.p0_ground_speed = 8;
    p.p1 = -1;
    p.p2_speed_rate = -1;
    p.p21_drop = 2;
    p.p22_rise = 4;
    p.p23_rise_time = 1;
    p.p30_move_dir = MVec3{0, 0, 1};
    p.pb_zip_playback = 0.75f;
    auto fr = frame_at({0, 0, 0});
    fr.dt = 0.25f;
    fr.root.t = {1, 2, 3};
    auto st = activate_mocomp(0x210, p, fr);
    auto r = step_mocomp(0x210, st, p, fr);
    CHECK(!r.moved_by_clip && !r.unported);
    CHECK(approx3(r.pose.pos, {0, 1.5f, 2}));
    CHECK(r.playback_speed && approx(*r.playback_speed, 0.75f));
    p.p0_ground_speed = 0;
    p.p2_speed_rate = 0;
    for (int i = 0; i < 3; ++i) {
        fr.pose = r.pose;
        r = step_mocomp(0x210, st, p, fr);
    }
    CHECK(approx3(r.pose.pos, {0, 2, 8}));
    p.p2_speed_rate = 2;
    p.p1 = 2;
    p.p30_move_dir = MVec3{1, 0, 0};
    fr.pose = r.pose;
    r = step_mocomp(0x210, st, p, fr);
    CHECK(approx3(r.frame_delta, {0.70710678f, -0.5f, 0.70710678f}));
}
