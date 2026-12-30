// seven S03 traces made the same two sets of requests at the opening
// teleport and the first camera cut. Predict only the bytes and decoding;
// the VM, variants, slots, purges and scene composition still decide every use.
// One worker, joined before load_city returns, sees no mutable CityWalk data.
struct ChapterPrefetch {
    struct Request {
        std::size_t district;
        std::wstring file;
        std::string name;
        int variant;
        bool interior;
    };
    std::vector<Request> requests;
    std::shared_ptr<const CitySectorAssets> assets;
    CityWalk::ChapterPreview cache;
    double elapsed = 0;
    std::size_t estimated_bytes = 0, shared_pixels = 0, trimmed_bytes = 0;
    std::atomic<bool> stop{false};
    PTP_WORK work = nullptr;

    void run() noexcept {
        const auto began = std::chrono::steady_clock::now();
        // Local to this worker and mod generation. A district may reference
        // the same immutable arena textures as its neighbours. Hold only the
        // lookup index until this prediction finishes, never a global cache.
        std::map<std::pair<std::wstring,std::size_t>,std::shared_ptr<const openusm::format::DdsImage>> images;
        for (const auto& r : requests) {
            if (stop.load(std::memory_order_relaxed) || cache.bundle != openusm::mods::snapshot()) break;
            try {
                const auto image = read_pack_image(r.file);
                auto sector = decode_city_sector(image,*assets,r.name,r.variant,cache.texture,r.interior);
                // Only trim substantial spare capacity, on the worker. Do not
                // trim composed scenes: they still have to append live actors.
                const auto trim = [&](auto& data) {
                    const auto capacity = data.capacity();
                    if ((capacity-data.size())*sizeof(data.front()) < 256u*1024u) return;
                    data.shrink_to_fit();
                    trimmed_bytes += (capacity-data.capacity())*sizeof(data.front());
                };
                trim(sector.scene.vertices);
                trim(sector.scene.indices);
                // CollisionGrid points into sector.surface, whose address must remain stable.
                // Soft limit for the principal decoded buffers. The process
                // also owns metadata, collision grids, temporary files etc.
                auto bytes = sector.scene.vertices.capacity()*sizeof(Vertex)+
                    sector.scene.indices.capacity()*sizeof(std::uint32_t)+
                    sector.surface.capacity()*sizeof(openusm::world::Triangle);
                for (auto& tex : sector.scene.textures) {
                    if (!tex.image) continue;
                    const auto& img = *tex.image;
                    if (!tex.glb && !tex.source.pack.empty()) {
                        const auto [entry,inserted] = images.emplace(std::make_pair(tex.source.pack,tex.source.row),tex.image);
                        const auto& prior = *entry->second;
                        if (!inserted && img.width == prior.width && img.height == prior.height &&
                            img.row_stride == prior.row_stride && img.rgba == prior.rgba) {
                            shared_pixels += img.rgba.capacity();
                            tex.image = entry->second;
                            continue;
                        }
                    }
                    bytes += img.rgba.capacity();
                }
                if (bytes > 192u*1024u*1024u-estimated_bytes) break;
                cache.spare.emplace(r.district,CityWalk::ChapterPreview::Entry{r.interior,std::move(sector)});
                estimated_bytes += bytes;
            } catch (...) {
                // A failed prediction never changes the outcome of load_city.
                break;
            }
        }
        elapsed = ms_since(began);
    }
    static void CALLBACK callback(PTP_CALLBACK_INSTANCE,void* context,PTP_WORK) {
        static_cast<ChapterPrefetch*>(context)->run();
    }
    void start(const CityWalk& walk, const Options& opts) noexcept {
        cache.arena = opts.campaign_script == "s04_rhino_beatdown";
        const auto* enabled = std::getenv(cache.arena ? "OPENUSM_TEST_S04_PREFETCH" : "OPENUSM_TEST_S03_PREFETCH");
        const bool predict = enabled ? std::string_view(enabled) == "1" :
            opts.vulkan && opts.background_streaming.value_or(!opts.hidden);
        if (!predict || !walk.campaign || !walk.sector_assets ||
            (!cache.arena && opts.campaign_script != "s03_rhino_rampage_enc") || !opts.igc.empty() ||
            walk.active_district >= walk.districts.size() ||
            walk.districts[walk.active_district].name != (cache.arena ? "GN" : "IL")) return;
        try {
            assets = walk.sector_assets;
            cache.texture = opts.texture_mode;
            cache.bundle = openusm::mods::snapshot();
            // The four heaviest come first. Interior mode comes from the SIN.
            static constexpr std::pair<const char*,int> expected[] = {
                {"GK",2},{"FK",0},{"IL",2},{"FL",0},{"FJ",0},{"FL_INT_B",0},
                {"GJ",0},{"FK_INT_A",0},{"FL_INT_A",0},{"FL_INT_C",0},{"FL_INT_B",0}
            };
            // S04 forces a second, pristine GN (variant 2) and its seven
            // neighbours in the opening VM flush. Do not reuse damaged sets.
            static constexpr std::pair<const char*,int> arena[] = {
                {"GN",2},{"GM",0},{"FM_INT_C",0},{"FM_INT_B",0},{"FM_INT_A",0},
                {"FL_INT_A",0},{"FL_INT_C",0},{"FL_INT_B",0}
            };
            const auto* predicted = cache.arena ? arena : expected;
            const auto count = cache.arena ? std::size(arena) : std::size(expected);
            for (std::size_t j=0; j<count; ++j) {
                const auto& [label,version] = predicted[j];
                for (std::size_t i = 0; i < walk.districts.size(); ++i) {
                    if (walk.districts[i].name != label || walk.district_packs[i].empty()) continue;
                    auto path = walk.district_pack(i,version);
                    std::error_code missing;
                    if (std::filesystem::exists(path,missing))
                        requests.push_back({i,std::move(path),label,version,(walk.district_flags[i]&0x22u)!=0});
                    break;
                }
            }
            if (requests.empty()) return;
            work = CreateThreadpoolWork(&ChapterPrefetch::callback,this,nullptr);
            if (work) SubmitThreadpoolWork(work);
        } catch (...) { }
    }
    void join(bool cancel) noexcept {
        if (!work) return;
        if (cancel) stop.store(true,std::memory_order_relaxed);
        WaitForThreadpoolWorkCallbacks(work,cancel ? TRUE : FALSE);
        CloseThreadpoolWork(work);
        work = nullptr;
    }
    // Compose before the first simulation tick, when skies, LOD and
    // landmarks are final. Match by the real sorted district load serials.
    // A changed lock, variant or mod falls back to normal composition.
    void layouts(const CityWalk& walk) {
        if (cache.spare.size() != (cache.arena ? 8u : 11u)) return;
        MEMORYSTATUSEX info{};
        info.dwLength = sizeof(info);
        // Reserve less on machines already under pressure. Textures in the
        // static layouts are shared with the sectors, never copied.
        const auto free = GlobalMemoryStatusEx(&info) ? info.ullAvailPhys : 0ull;
        const std::size_t cap = free >= (2ull<<30) ? 240u<<20 : free >= (1ull<<30) ? 192u<<20 : 128u<<20;
        auto input = city_static_input(walk);
        for (unsigned phase = 0; phase < (cache.arena ? 1u : 3u); ++phase) {
            input.sectors.clear();
            CityWalk::ChapterPreview::Layout layout;
            for (auto it = cache.spare.begin(); it != cache.spare.end(); ++it) {
                const auto id = it->first;
                const auto& name = walk.districts[id].name;
                if (name == "FL" && phase != 1) continue;
                if (!cache.arena && name == "FL_INT_A" && phase == 0) continue;
                if (name == "FL_INT_C" && phase != 0) continue;
                if (name == "FL_INT_B" &&
                    (phase == 1 || (it == cache.spare.lower_bound(id)) != (phase == 0))) continue;
                input.sectors.push_back({id,&it->second.sector});
                layout.loads.push_back({id,it->second.sector.serial});
            }
            if (input.sectors.size() != 8) return;
            layout.composed = compose_city_static(input);
            const auto& scene = layout.composed.scene;
            const auto bytes = scene.vertices.capacity()*sizeof(Vertex)+scene.indices.capacity()*sizeof(std::uint32_t)+
                layout.composed.surface.capacity()*sizeof(openusm::world::Triangle);
            if (bytes > cap-estimated_bytes) break;
            for (const auto& part : scene.parts)
                layout.bounds.parts.push_back(scan_part_bounds(scene,part));
            for (const auto& batch : scene.batches)
                layout.bounds.batches.push_back(scan_batch_bounds(scene,batch));
            estimated_bytes += bytes;
            cache.layouts.push_back(std::move(layout));
        }
    }
    void finish(CityWalk& walk) {
        if (!work) return;
        const auto began = std::chrono::steady_clock::now();
        join(false);
        if (cache.bundle != openusm::mods::snapshot()) return;
        std::printf("TEST_%s_PREFETCH requests=%zu sectors=%zu buffers=%zu worker_ms=%.3f wait_ms=%.3f\n",
            cache.arena?"S04":"S03",requests.size(),cache.spare.size(),estimated_bytes,elapsed,ms_since(began));
        std::printf("CITY_PREFETCH_MEMORY shared_rgba_bytes=%zu trimmed_bytes=%zu\n",shared_pixels,trimmed_bytes);
        const auto assembling = std::chrono::steady_clock::now();
        try { layouts(walk); } catch (...) { } // prediction must never prevent a normal load
        std::printf("CITY_LAYOUT_PREFETCH layouts=%zu buffers=%zu ms=%.3f\n",
                    cache.layouts.size(),estimated_bytes,ms_since(assembling));
        if (!cache.spare.empty()) walk.chapter_preview.emplace(std::move(cache));
    }
    ~ChapterPrefetch() { join(true); }
};
