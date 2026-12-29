// a decode always assigns a new serial. Check object identity as well
// as visible/solid state. Traffic light frames are intentionally refreshed.
void trace_cutscene_state(const char* phase, const CitySector& sector) {
    std::uint64_t state = 0;
    const auto record = [&](std::uint64_t value) { state = state*1000003u+value; };
    for (const auto& piece : sector.pieces) {
        record(piece.name);
        record(piece.shown);
    }
    for (const auto& piece : sector.solids) {
        record(piece.name);
        record(piece.first);
        record(piece.count);
        record(piece.removed.size());
    }
    for (const auto& piece : sector.breakables) {
        record(piece.name);
        record(piece.broken);
    }
    std::printf("TEST_CUT_STATE phase=%s district=DG serial=%llu variant=%d vertices=%zu indices=%zu textures=%zu "
                "triangles=%zu lights=%zu pieces=%zu solids=%zu breakables=%zu state=%llu\n",phase,
                static_cast<unsigned long long>(sector.serial),sector.variant,sector.scene.vertices.size(),
                sector.scene.indices.size(),sector.scene.textures.size(),sector.surface.size(),sector.lights.size(),
                sector.pieces.size(),sector.solids.size(),sector.breakables.size(),static_cast<unsigned long long>(state));
}
