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
    std::size_t estimated_bytes = 0;
    std::atomic<bool> stop{false};
    PTP_WORK work = nullptr;

    void run() noexcept {
        const auto began = std::chrono::steady_clock::now();
        for (const auto& r : requests) {
            if (stop.load(std::memory_order_relaxed) || cache.bundle != openusm::mods::snapshot()) break;
            try {
                const auto image = read_pack_image(r.file);
                auto sector = decode_city_sector(image,*assets,r.name,r.variant,cache.texture,r.interior);
                // Soft limit for the principal decoded buffers. The process
                // also owns metadata, collision grids, temporary files etc.
                auto bytes = sector.scene.vertices.capacity()*sizeof(Vertex)+
                    sector.scene.indices.capacity()*sizeof(std::uint32_t)+
                    sector.surface.capacity()*sizeof(openusm::world::Triangle);
                for (const auto& tex : sector.scene.textures)
                    if (tex.image) bytes += tex.image->rgba.capacity();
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
        const auto* enabled = std::getenv("OPENUSM_TEST_S03_PREFETCH");
        if (!enabled || std::string_view(enabled) != "1" || !walk.campaign || !walk.sector_assets ||
            opts.campaign_script != "s03_rhino_rampage_enc" || !opts.igc.empty() ||
            walk.active_district >= walk.districts.size() || walk.districts[walk.active_district].name != "IL") return;
        try {
            assets = walk.sector_assets;
            cache.texture = opts.texture_mode;
            cache.bundle = openusm::mods::snapshot();
            // The four heaviest come first. Interior mode comes from the SIN.
            static constexpr std::pair<const char*,int> expected[] = {
                {"GK",2},{"FK",0},{"IL",2},{"FL",0},{"FJ",0},{"FL_INT_B",0},
                {"GJ",0},{"FK_INT_A",0},{"FL_INT_A",0},{"FL_INT_C",0}
            };
            for (const auto& [label,version] : expected) {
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
    void join() noexcept {
        if (!work) return;
        stop.store(true,std::memory_order_relaxed);
        WaitForThreadpoolWorkCallbacks(work,TRUE);
        CloseThreadpoolWork(work);
        work = nullptr;
    }
    void finish(CityWalk& walk) {
        if (!work) return;
        const auto began = std::chrono::steady_clock::now();
        join();
        if (cache.bundle != openusm::mods::snapshot()) return;
        std::printf("TEST_S03_PREFETCH requests=%zu sectors=%zu buffers=%zu worker_ms=%.3f wait_ms=%.3f\n",
            requests.size(),cache.spare.size(),estimated_bytes,elapsed,ms_since(began));
        if (!cache.spare.empty()) walk.chapter_preview.emplace(std::move(cache));
    }
    ~ChapterPrefetch() { join(); }
};
