    // NATIVE, optional V09 test controller. The phase advances
    // once per controller decision, independently of loading and movies.
    struct EscapePadAudit {
        enum class Policy { Off, Sync, Direct, Reach, Weave, Vault, Focus };
        static Policy policy() {
            const auto* raw=std::getenv("OPENUSM_TEST_ESCAPE");
            if (!raw) return Policy::Off;
            const std::string_view name(raw);
            if (name=="sync") return Policy::Sync;
            if (name=="direct") return Policy::Direct;
            if (name=="reach") return Policy::Reach;
            if (name=="weave") return Policy::Weave;
            if (name=="vault") return Policy::Vault;
            if (name=="focus") return Policy::Focus;
            return Policy::Off;
        }
        const Policy choice=policy();
        std::size_t beat=0;
        float stage=0;
        bool warning=false;
        Vec sample{};
        std::size_t sample_beat=0, evade_until=0;
        // both new options play CP1 with the Sync controller.
        bool alternate() const {
            return beat && (choice==Policy::Direct || choice==Policy::Reach || choice==Policy::Weave);
        }
        bool second() const {
            return beat && stage>=2 && (choice==Policy::Vault || choice==Policy::Focus);
        }
        std::size_t last_jump=0;
        bool vaulting() const {
            return second() && choice==Policy::Vault && last_jump && beat>=last_jump && beat-last_jump<18u;
        }
        std::size_t clock_for(std::size_t tick) const { return beat ? beat : tick; }
        bool advance(float cp,const CityWalk& walk,std::size_t tick) {
            if (choice==Policy::Off) return false;
            if (!(cp>=1.0f)) { beat=0; return false; }
            const bool first=!beat || cp!=stage;
            if (first) {
                stage=cp;
                beat=sample_beat=evade_until=last_jump=0;
            }
            ++beat; // one-based because zero is the idle marker of detour()
            warning=walk.rival.attack>0;
            if (first || beat%600u==0u)
                std::printf("CONTROLS_ESCAPE_PHASE tick=%zu cp=%.0f beat=%zu variant=%u hp=%d rival=%d\n",
                            tick,static_cast<double>(cp),beat,static_cast<unsigned>(choice),
                            walk.hero.health,walk.rival.health);
            return first;
        }
        // The generic probe will jump at high targets and sometimes get
        // caught on the truck. In these trials run up on foot instead.
        Vec route(const Vec& feet,const Vec& dest) {
            const float gap=traffic_distance(feet,dest);
            if (!sample_beat || beat-sample_beat>=120u) {
                if (sample_beat && gap>3.6f && traffic_distance(feet,sample)<0.85f)
                    evade_until=beat+80u;
                sample=feet;
                sample_beat=beat;
            }
            const bool stuck=beat<evade_until && gap>3.6f;
            const bool weave=choice==Policy::Weave && warning && gap>4.8f && gap<19.0f;
            if (!stuck && !weave) return dest;
            const float side=(stuck ? 1.8f : 0.85f)*((beat/(stuck ? 240u : 96u))%2u ? -1.0f : 1.0f);
            return {dest[0]+side*(dest[2]-feet[2]),dest[1],dest[2]-side*(dest[0]-feet[0])};
        }
    };
