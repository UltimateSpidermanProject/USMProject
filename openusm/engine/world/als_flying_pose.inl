// pose-only ALS motion. These helpers live in the private namespace
// of als_mocomp.cpp and use its row-vector and external-parameter conventions.

// VERIFIED: 0x495360, compare candidate Y with floor + pelvis, then snap.
void clamp_flying_pose(MocompResult& r, const MocompFrame& fr) noexcept {
    if (fr.rest_height && r.pose.pos[1] - *fr.rest_height < kMinSpeed) {  // 0x4953A7, 0x870F1C
        r.pose.pos[1] = *fr.rest_height;
        r.landed = true;
    }
}

// VERIFIED: 0x4A8350 and 0x4A55D0 both refresh +0x14 with 0x4A55F0. An
// absent vector retains the last one. An absent 27 copies 30, not actor Z.
void direct_flight(MocompResult& r, MocompState& st, const MocompParams& p, const MocompFrame& fr) noexcept {
    if (p.p30_move_dir) st.flight_dir = *p.p30_move_dir;
    const auto desired = p.p27_desired_dir.value_or(st.flight_dir);
    const auto up = normalized(p.p24_up.value_or(fr.pose.y));
    // VERIFIED: 0x4A13B0, vt+0x50 = 0x496A00, +0x58 = 0x4959A0.
    auto turned = face_toward(fr.pose, reject(desired, up), up, fr.dt, kFacingThreshold,
                              face_turn_rate(p, kDefaultFaceRate));
    // VERIFIED: +0x54 0x496A40 adds a world-space displacement BEFORE
    // vt+0x2C 0x4A9390 applies the local clip delta. No normalization of 30.
    turned.pos = add(turned.pos, scale(st.flight_dir, fr.dt * p.p0_ground_speed.value_or(0.0f)));
    r.pose = apply_root_motion(turned, fr.root, p.p15_movement_scale);
    r.moved_by_clip = true;
}

// VERIFIED: 0x4AD5F0; the small-sine path returns the first operand.
MVec3 zip_arc(const MVec3& from, const MVec3& to, float amount) noexcept {
    const auto angle = std::acos(clamp_unit(dot(from, to)));
    const auto sine = std::sin(angle);
    if (sine < kSmallSq) return from;
    return add(scale(from, std::sin((1.0f - amount) * angle) / sine),
               scale(to, std::sin(amount * angle) / sine));
}

// VERIFIED: ALS 0x210 post 0x4A7D60; actor physics flags outside this pose
// calculation (0x4A447A, 0x496740) still belong to the physics bridge.
void zip_flight(MocompResult& r, MocompState& st, const MocompParams& p, const MocompFrame& fr) noexcept {
    const float speed = p.p0_ground_speed.value_or(0.0f);
    // 0x4A4510 / 0x4A45A0. Negative snaps, zero holds.
    const auto amount = [&](float rate) { return std::clamp(rate * fr.dt, 0.0f, 1.0f); };
    if (p.p2_speed_rate < 0.0f) st.zip_speed = speed;
    else st.zip_speed += (speed - st.zip_speed) * amount(p.p2_speed_rate);
    const auto dir = p.p30_move_dir.value_or(MVec3{});
    st.flight_dir = p.p1 < 0.0f ? dir : zip_arc(st.flight_dir, dir, amount(p.p1));

    // VERIFIED: 0x4A46B0 adds only the positive increment along actor up.
    // The zero-duration case saturates on the first positive time step.
    float rise = 0.0f;
    if (p.p23_rise_time < 0.0f) st.zip_time = 0.0f;
    else if (p.p22_rise > 0.0f) {
        st.zip_time += fr.dt;
        const float t = p.p23_rise_time > 0.0f ? std::clamp(st.zip_time / p.p23_rise_time, 0.0f, 1.0f) : 1.0f;
        const float elevation = p.p22_rise * std::sqrt(t);
        if (elevation > st.zip_rise) {
            rise = elevation - st.zip_rise;
            st.zip_rise = elevation;
        }
    }
    // VERIFIED: 0x4967C0, 0x4A47E0. Parameter 21 uses world up (0x91F858).
    auto pos = add(fr.pose.pos, scale(fr.pose.y, rise));
    pos = add(pos, scale(st.flight_dir, st.zip_speed * fr.dt));
    r.pose.pos = sub(pos, scale(kWorldUp, p.p21_drop * fr.dt));
    clamp_flying_pose(r, fr);
    r.pose = face_toward(r.pose, st.flight_dir, fr.pose.y, fr.dt, std::cos(kFlightFacing),
                         face_turn_rate(p, kDefaultFaceRate));
    r.playback_speed = p.pb_zip_playback;  // 0x4A7E09..0x4A7E2A, playback_speed or 1
}
