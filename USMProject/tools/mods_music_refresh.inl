// NATIVE: keep playback time in seconds, including when the sample rate changes.
bool GameAudio::play_bonus_pcm(std::shared_ptr<const WavePcm> pcm) {
    if (!ready() || !pcm || !pcm->rate || pcm->channels!=2 || pcm->samples.empty()) return false;
    Voice v;
    v.layer=AudioLayer::Collector;
    v.group=mixing::Group::Movie;
    v.pool=mixing::Pool::StreamedMusic;
    v.priority=true;
    v.sample=std::move(pcm);
    v.retries=mixing::kRetryFrames;
    stop(AudioLayer::Collector);
    const Lock hold(state_->mutex);
    state_->voices.push_back(std::move(v));
    return true;
}
bool GameAudio::has_track(std::uint32_t hash) const {
    auto* e=state_->select(hash,0);
    if (const auto* a=state_->aliases.lookup(hash,e!=nullptr)) e=state_->select(a->wave,0);
    return e!=nullptr;
}
void GameAudio::refresh_music() {
    if (!ready()) return;
    const Lock hold(state_->mutex);
    for (auto& v : state_->voices) {
        if (v.layer!=AudioLayer::Music || v.owner || v.done) continue;
        auto next=state_->music_voice(static_cast<std::uint32_t>(v.key),0);
        if (!next || next->sample==v.sample) continue;
        const auto frames=static_cast<double>(next->sample->samples.size()/next->sample->channels);
        v.frame=std::fmod(v.frame*next->sample->rate/v.sample->rate,frames);
        v.sample=next->sample;
        v.key=next->key;
        v.group=next->group;
        v.source_volume=next->source_volume;
        v.source_pitch=next->source_pitch;
        v.wave=next->wave;
    }
}
