// NATIVE: opt-in metadata trace for silent tests. Never records PCM.
// The original direct-first, single-alias resolution path is untouched.
    bool audio_audit_enabled=false;
    void trace_audio_index(bool muted) {
        audio_audit_enabled=muted && std::getenv("OPENUSM_TEST_AUDIO")!=nullptr;
        if (!audio_audit_enabled) return;
        for (const auto& item : entries) std::printf("TEST_WAVE %08X\n",item.first);
        for (const auto& a : aliases.rows()) std::printf("TEST_ALIAS %08X %08X\n",a.key,a.wave);
    }
    void trace_audio_request(std::uint32_t key,const openusm::format::SoundAlias* a,const Entry* hit) const {
        if (!audio_audit_enabled) return;
        std::printf("TEST_SOUND request=%08X mode=%s wave=%08X resolved=%d\n",key,
                    a ? "alias" : "direct",a ? a->wave : key,hit!=nullptr);
    }
    void trace_audio_loops() const {
        if (!audio_audit_enabled || !std::getenv("OPENUSM_TEST_RETRY")) return;
        for (const auto& voice : voices) if (voice.loop && !voice.done)
            std::printf("RETRY_LOOP key=%016llX owner=%llu music=%d\n",static_cast<unsigned long long>(voice.key),
                        static_cast<unsigned long long>(voice.owner),voice.layer==AudioLayer::Music);
    }
    void trace_audio_reset(bool keep,std::size_t previous) const {
        if (!audio_audit_enabled) return;
        std::size_t effects=0;
        for (const auto& item : voices) if (item.layer!=AudioLayer::Music) ++effects;
        std::printf("TEST_CLEAR keep_music=%d before=%zu after=%zu nonmusic=%zu\n",keep,previous,voices.size(),effects);
    }
