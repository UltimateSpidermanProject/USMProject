    std::vector<openusm::world::TimedCaption> movie_captions, cut_captions;
    std::map<std::uint32_t,std::string> voice_captions;
    std::filesystem::path caption_profile_seen;
    std::optional<openusm::world::GameLanguage> caption_language_seen;
    std::string caption_cut_name;
    std::string movie_subtitle_shown;

    const std::filesystem::path& caption_profile() const {
        if (frontend && !frontend->storage.empty()) return frontend->storage;
        // The standalone viewer uses the same profile for the entire session.
        static const auto standalone = [] {
            std::array<wchar_t,32768> path{};
            const auto size = GetEnvironmentVariableW(L"LOCALAPPDATA",path.data(),static_cast<DWORD>(path.size()));
            if (size && size < path.size()) return openusm::mods::profile_directory(path.data());
            return std::filesystem::path{};
        }();
        return standalone;
    }

    std::filesystem::path caption_folder() const {
        if (!city) return {};
        const auto& profile = caption_profile();
        if (profile.empty()) return {};
        return profile/"Subtitles"/openusm::world::game_language_name(options.language);
    }

    // Both editions share the profile and use the retail font's Latin-1 glyphs.
    static std::string caption_file(const std::filesystem::path& path) {
        std::ifstream file(path,std::ios::binary|std::ios::ate);
        const auto size = file ? static_cast<std::streamoff>(file.tellg()) : 0;
        if (size <= 0 || size > 2*1024*1024) return {};
        std::string bytes(static_cast<std::size_t>(size),'\0');
        file.seekg(0);
        if (!file.read(bytes.data(),size)) return {};
        std::wstring decoded;
        try {
            decoded = wide(bytes);
        } catch (const std::runtime_error&) {
            return {};
        }
        std::string text;
        for (auto c : decoded) {
            if (c == 0xfeff) continue;
            if (c == 0x2018 || c == 0x2019) c = L'\'';
            if (c == 0x201c || c == 0x201d) c = L'"';
            if (c == 0x2013 || c == 0x2014) c = L'-';
            if (c == 0x2026) { text += "..."; continue; }
            if (c == L'\n' || c == L'\r' || c == L'\t' || c >= 32)
                text += c <= 255 ? static_cast<char>(c) : '?';
        }
        return text;
    }

    static std::string caption_media_name(std::string_view name) {
        const auto split = name.find_last_of(":\\/");
        if (split != std::string_view::npos) name.remove_prefix(split+1);
        if (name.empty() || name.size() > 128 ||
            name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-#") != std::string_view::npos)
            return {};
        return std::string(name);
    }

    std::vector<openusm::world::TimedCaption> load_media_captions(std::string_view kind, std::string_view media) const {
        const auto folder = caption_folder();
        const auto name = caption_media_name(media);
        if (folder.empty() || name.empty()) return {};
        return openusm::world::parse_srt(caption_file(folder/std::string(kind)/(name+".srt")));
    }

    void refresh_voice_captions() {
        const auto& profile = caption_profile();
        if (caption_language_seen == options.language && caption_profile_seen == profile) return;
        caption_language_seen = options.language;
        caption_profile_seen = profile;
        const auto folder = caption_folder();
        voice_captions.clear();
        caption_cut_name.clear();
        cut_captions.clear();
        if (folder.empty()) return;
        std::istringstream rows(caption_file(folder/"voices.tsv"));
        std::string line;
        while (std::getline(rows,line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const auto tab = line.find('\t');
            if (tab == std::string::npos || !tab || tab+1 == line.size() || line.front() == '#') continue;
            const auto name = line.substr(0,tab);
            if (name.size() == 10 && name.compare(0,2,"0x") == 0 &&
                name.find_first_not_of("0123456789abcdefABCDEF",2) == std::string::npos)
                voice_captions.insert_or_assign(static_cast<std::uint32_t>(std::strtoul(name.c_str()+2,nullptr,16)),line.substr(tab+1));
            else if (name.compare(0,2,"0x") != 0)
                voice_captions.insert_or_assign(openusm::retail_hash(name),line.substr(tab+1));
        }
    }

    std::string script_caption(const openusm::world::Subtitles& state) const {
        const auto id = drawn_subtitle(state);
        if (id < 0) return {};
        if (frontend && options.language != city->language) {
            try { return frontend->script_locale.text(static_cast<std::uint32_t>(id),true); }
            catch (const std::runtime_error&) { return {}; }
        }
        if (static_cast<std::size_t>(id) >= city->subtitle_texts.size()) return {};
        return city->subtitle_texts[static_cast<std::size_t>(id)];
    }

    std::string dialogue_caption(const openusm::world::Subtitles& state) {
        if (!city || !options.subtitles) return {};
        refresh_voice_captions();
        std::string_view spoken;
        if (city->igc) {
            auto& cut = *city->igc;
            if (caption_cut_name != cut.name) {
                caption_cut_name = cut.name;
                cut_captions = load_media_captions("Cuts",cut.name);
            }
            spoken = openusm::world::caption_at(cut_captions,cut.time);
        } else {
            caption_cut_name.clear();
            cut_captions.clear();
        }
        if (spoken.empty() && !voice_captions.empty()) {
            for (const auto hash : audio.dialogue_hashes()) {
                const auto caption = voice_captions.find(hash);
                if (caption != voice_captions.end()) { spoken = caption->second; break; }
            }
        }
        std::string text(script_caption(state));
        if (!spoken.empty() && spoken != text) {
            if (!text.empty()) text += '\n';
            text += spoken;
        }
        return text;
    }

    std::string movie_caption() const {
        if (!options.subtitles) return {};
        auto text = movie_subtitles ? script_caption(*movie_subtitles) : std::string{};
        const auto spoken = openusm::world::caption_at(movie_captions,opening_movie.caption_seconds());
        if (!spoken.empty() && spoken != text) {
            if (!text.empty()) text += '\n';
            text += spoken;
        }
        return text;
    }
