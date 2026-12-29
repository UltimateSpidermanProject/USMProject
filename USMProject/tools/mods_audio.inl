// NATIVE: do not touch sound effects that share a hash with music.
    std::optional<Voice> music_voice(std::uint32_t hash,std::uint32_t actor) {
        const auto data=openusm::mods::snapshot();
        const auto it=data->music.find(hash);
        if (it==data->music.end()) return prepare(hash,actor,false);
        Voice v;
        v.sample=it->second;
        v.key=hash;
        v.wave=hash;
        v.group=mixing::Group::Music;
        v.pool=mixing::Pool::StreamedMusic;
        v.retries=mixing::kRetryFrames;
        const auto* e=select(hash,actor);
        if (const auto* a=aliases.lookup(hash,e!=nullptr)) e=select(a->wave,actor);
        if (e) v.loop=(e->metadata.flags & mixing::kWaveLoop)!=0;
        if (silent) std::printf("MODS_MUSIC key=%08X rate=%u channels=%u\n",hash,v.sample->rate,v.sample->channels);
        return v;
    }
