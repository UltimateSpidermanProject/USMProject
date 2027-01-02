// NATIVE: the MODS pages of the Original edition, included inside App. The
// game has no such page, so they are built from the ones it does have: the
// list and the options are its statistics page (pause_menu_interface, moved by
// world/pause_menu), the card is its costume viewer (unlock_costumes) and the
// questions are its big text box. What a page does to the library is still
// mods_key / mods_apply, shared with the Remaster.
    enum class ModsView { List, Card, Tools };
    enum class ModsDevice { Keys, Mouse, Pad };
    // A place the mouse can use: the key it stands for, the row it is on and,
    // in the card's column, the mod it shows.
    struct ModsHot {
        HudClip box;
        WPARAM key = 0;
        int row = -1, mod = -1;
    };
    struct ModsBox {
        std::string title, body;
        int flavor = 1;
        bool ask = false, left = true;
        ULONGLONG opened = 0;
    };
    struct ModsHelp {
        const char* pad;    // glyph of font 3 (hud_text_layout's table)
        const char* key;    // name of the key
        const char* mouse;  // name of the button; "" only the word, which is clicked
        const char* word;
        WPARAM sends;
        int rank;           // the highest leave first when the bar is full
        bool lit = false;
    };
    struct ModsPages {
        pause_ui::PauseMenu slide;  // the panel's own animations
        ModsView page = ModsView::List;
        ModsDevice device = ModsDevice::Keys;
        bool over_root = false, closing = false, running = false;
        ULONGLONG tick = 0, notice_at = 0;
        std::size_t first = 0, tool = 0, tool_first = 0, action = 0, line = 0, lines = 0, empty = 0;
        std::string notice;
        std::optional<ModsBox> box;
        std::vector<ModsHot> hot;
        std::array<int,2> mouse{-1,-1};
        std::shared_ptr<const HudPanel> card;
        std::array<std::optional<HudImage>,7> icons;
        std::map<std::string,std::optional<HudImage>> pictures;
    };
    ModsPages mods_ui;
    bool mods_slides=false;  // a hidden test asks for the animations
    std::vector<std::string> mods_spill;  // and learns which texts leave the page
    static constexpr std::size_t kModsRows=pause_ui::kStatusVisibleRows;
    static constexpr float kModsCardRoom=364, kModsCardScale=0.85f;
    static constexpr std::uint32_t kModsWarning=0xffff5a3cu, kModsWhite=0xfff6eeeeu;

    // ---- texts ----
    const std::array<HudFont,5>& mods_fonts() const {
        return mods_original_fonts[1].atlas?mods_original_fonts:frontend->fonts;
    }
    // Latin-1 capitals, the only letters both fonts have. "~" would be read as a button.
    static std::string mods_caps(const std::string& utf8) {
        auto text=openusm::mods::to_latin(utf8);
        for (auto& c : text) {
            const auto code=static_cast<unsigned char>(c);
            if ((code>='a' && code<='z') || (code>=0xe0 && code<=0xfe && code!=0xf7)) c=static_cast<char>(code-0x20);
            else if (code<0x20 || c=='~') c=' ';
        }
        return text;
    }
    static std::string mods_say(const char* spanish) { return openusm::ui::tr_menu(openusm::mods::to_latin(spanish)); }
    float mods_span(std::string_view text,float scale,unsigned font=1) const {
        const auto& glyphs=mods_fonts()[font].glyphs;
        float total=0;
        for (const char c : text)
            if (const auto it=glyphs.find(static_cast<unsigned char>(c)); it!=glyphs.end())
                total+=static_cast<float>(it->second.advance)*scale;
        return total;
    }
    std::string mods_fit(std::string text,float room,float scale,unsigned font=1) const {
        if (mods_span(text,scale,font)<=room) return text;
        while (!text.empty() && mods_span(text+"...",scale,font)>room) text.pop_back();
        while (!text.empty() && text.back()==' ') text.pop_back();
        return text+"...";
    }
    std::vector<std::string> mods_wrap(const std::string& text,float room,float scale,unsigned font=1) const {
        std::vector<std::string> lines;
        std::string line;
        for (std::size_t at=0;at<text.size();) {
            while (at<text.size() && text[at]==' ') ++at;
            auto end=std::min(text.find(' ',at),text.size());
            auto word=text.substr(at,end-at);
            at=end;
            if (word.empty()) break;
            const auto joined=line.empty()?word:line+' '+word;
            if (mods_span(joined,scale,font)<=room) { line=joined; continue; }
            if (!line.empty()) lines.push_back(std::exchange(line,{}));
            while (mods_span(word,scale,font)>room) {  // a path or an identifier
                std::size_t n=1;
                while (n<word.size() && mods_span(std::string_view(word).substr(0,n+1),scale,font)<=room) ++n;
                if (n>=word.size()) break;
                if (const auto bar=word.find_last_of("\\/",n-1); bar!=std::string::npos && bar) n=bar+1;
                lines.push_back(word.substr(0,n));
                word.erase(0,n);
            }
            line=word;
        }
        if (!line.empty()) lines.push_back(line);
        return lines;
    }
    enum : unsigned { kModsCentre=0, kModsLeft=16, kModsRight=32 };
    void mods_write(HudCanvas& canvas,const std::string& text,float x,float y,std::uint32_t tint,
                    float scale=1,unsigned align=kModsLeft,unsigned font=1) {
        if (text.empty() || !(tint>>24)) return;
        auto& front=*frontend;
        if (options.hidden && !mods_sliding()) {
            const float span=mods_span(text,scale,font);
            const float from=align==kModsLeft?x:align==kModsRight?x-span:x-span*0.5f;
            if (from<4 || from+span>636) mods_spill.push_back(text);
        }
        front.labels.texts.front()={"label",font,tint,align,0,x,y,scale,scale,0,0,0,0,0,0,false};
        draw_hud_text(canvas,front.labels,mods_fonts(),"label",text,tint);
    }
    std::string mods_name(const std::string& id) const {
        for (const auto& e : mods.draft.entries) if (e.mod.id==id && !e.mod.name.empty()) return mods_caps(e.mod.name);
        return mods_caps(id);
    }
    static const char* mods_kind(const std::string& kind) {
        static constexpr std::pair<const char*,const char*> names[]={{"skin","TRAJE"},{"model","MODELO"},{"texture","TEXTURA"},
            {"font","FUENTE"},{"music","MÚSICA"},{"ui","INTERFAZ"},{"text","TEXTO"},{"sound","SONIDO"},{"pack","PACK"}};
        for (const auto& [key,name] : names) if (kind==key) return name;
        return "OTRO";
    }
    // The library's own Spanish messages, "Sentence: detail".
    std::string mods_phrase(const std::string& utf8) const {
        static constexpr std::pair<const char*,const char*> known[]={
            {"Falta","FALTA EL MOD"},{"Desactivado","NECESITA QUE ACTIVES"},{"Incompatible","NO FUNCIONA JUNTO A"},
            {"ID repetido","OTRO MOD USA EL MISMO ID"},{"Ciclo de carga","SE NECESITAN ENTRE SÍ"},
            {"Requisito inválido","TIENE ERRORES EL MOD QUE NECESITA"}};
        if (utf8=="Sin cambios") return mods_say("TODAVÍA NO CAMBIA NADA");
        const auto gap=utf8.find(": ");
        if (gap!=std::string::npos) {
            const auto head=utf8.substr(0,gap), rest=utf8.substr(gap+2);
            for (const auto& [from,to] : known) if (head==from) return mods_say(to)+": "+mods_name(rest);
            if (head=="Aplicado. Mods activos") return mods_say("CAMBIOS APLICADOS. MODS ACTIVOS")+": "+rest.substr(0,rest.find('.'));
            if (const auto json=utf8.find("mod.json:"); json!=std::string::npos) return mods_caps(utf8.substr(json));
            const auto capital=mods_caps(head);
            return openusm::ui::tr_menu(capital)+": "+mods_phrase(rest);
        }
        static const std::string kept="Se conserva la versión anterior. ";
        if (utf8.rfind(kept,0)==0) return mods_say("NO SE APLICÓ NADA")+". "+mods_phrase(utf8.substr(kept.size()));
        return openusm::ui::tr_menu(mods_caps(utf8));
    }
    std::string mods_finding(const openusm::mods::Entry& e,const openusm::mods::Issue& issue) const {
        static const std::string covers=" tapa a ";
        if (issue.level==openusm::mods::Level::conflict) {
            const auto gap=issue.message.rfind(": ");
            const auto verb=gap==std::string::npos?gap:issue.message.find(covers,gap);
            if (verb!=std::string::npos) {
                const auto winner=issue.message.substr(gap+2,verb-gap-2), loser=issue.message.substr(verb+covers.size());
                const auto what=issue.message.substr(0,gap);
                const auto space=what.find(' ');
                const bool wins=winner==e.mod.id;
                return mods_say(wins?"TAPA A":"LO TAPA")+" "+mods_name(wins?loser:winner)+": "+
                    mods_say(mods_kind(what.substr(0,space)))+(space==std::string::npos?"":" "+mods_caps(what.substr(space+1)));
            }
        }
        if (const auto json=issue.message.find("mod.json:"); json!=std::string::npos) return mods_caps(issue.message.substr(json));
        return mods_phrase(issue.message);
    }
    static bool mods_clashes(const openusm::mods::Entry& e) {
        return std::any_of(e.findings.begin(),e.findings.end(),
            [](const auto& f){return f.level==openusm::mods::Level::conflict;});
    }
    static const char* mods_status(const openusm::mods::Entry& e) {
        return e.broken()?"ERROR":mods_clashes(e)?"CONFLICTO":e.active()?"ACTIVO":"APAGADO";
    }

    // ---- state ----
    // What the menu shows and the game does not have yet.
    bool mods_pending() const {
        const auto now=mods.draft.state();
        const auto live=openusm::mods::snapshot()->library.state();
        if (now.enabled!=live.enabled || now.editing!=live.editing || now.worn!=live.worn) return true;
        const auto common=[](const std::vector<std::string>& own,const std::vector<std::string>& other) {
            std::vector<std::string> out;
            for (const auto& id : own) if (std::find(other.begin(),other.end(),id)!=other.end()) out.push_back(id);
            return out;
        };
        return common(now.order,live.order)!=common(live.order,now.order);
    }
    bool mods_was_on(const openusm::mods::Entry& e) const {
        const auto live=openusm::mods::snapshot();
        for (const auto& it : live->library.entries) if (it.dir==e.dir) return it.requested;
        return false;
    }
    void mods_notice(std::string text) {
        mods_ui.notice=std::move(text);
        mods_ui.notice_at=GetTickCount64();
        frontend->dirty=true;
    }
    void mods_ask(std::string title,std::string body,int flavor,bool question) {
        mods_ui.box=ModsBox{std::move(title),std::move(body),flavor,question,true,GetTickCount64()};
        frontend->dirty=true;
    }
    openusm::mods::Entry* mods_chosen() {
        const auto ids=mods_list();
        return mods_selected<ids.size()?&mods.draft.entries[ids[mods_selected]]:nullptr;
    }
    void mods_choose(const std::filesystem::path& dir) {
        const auto ids=mods_list();
        for (std::size_t i=0;i<ids.size();++i) if (mods.draft.entries[ids[i]].dir==dir) mods_selected=i;
    }
    // One of the shared commands, with its message told in this menu's way.
    void mods_run(WPARAM command) {
        auto& ui=mods_ui;
        mods.message.clear();
        const auto* chosen=mods_chosen();
        const auto dir=chosen?chosen->dir:std::filesystem::path{};
        if (command=='R') {
            ui.pictures.clear();
            const bool applied=mods_apply(true);
            mods_choose(dir);
            if (applied || mods_wait) mods_notice(mods_phrase(mods.message));
            else mods_ask(mods_say("ERROR"),mods_phrase(mods.message),3,false);
            return;
        }
        ui.running=true;
        mods_key(command);
        ui.running=false;
        if (command=='N') {
            static const std::string made="Creado ";
            const bool ok=mods.message.rfind(made,0)==0;
            mods_sound(ok?"accept":"error");
            if (ok) {
                mods_filter=0;
                mods_conflicts=false;
                mods_choose(mods.folder/std::filesystem::u8path(mods.message.substr(made.size())));
                mods_notice(mods_say("CREADO")+": "+mods_caps(mods.message.substr(made.size())));
                return;
            }
        } else if (command=='X' || command=='O') mods_sound("accept");
        ui.line=0;
        if (!mods.message.empty() && mods.message!="R para aplicar") mods_notice(mods_phrase(mods.message));
    }
    // The outfits wait in the unlockables page; here one is put on at once.
    void mods_put_on() {
        namespace mod=openusm::mods;
        const auto* chosen=mods_chosen();
        if (!chosen || chosen->mod.mode!="add") return;
        const auto id=chosen->mod.id;
        const auto hero=chosen->mod.character;
        const bool take_off=chosen->applied() && !mods_pending();
        if (!take_off && !chosen->requested) mods_run(VK_SPACE);
        const bool venom=hero=="venom";
        const bool live=city && city->venom==venom && !city->igc && !city->stream_job.job;
        if (!live || !city->hero.model.vertices.size()) {
            for (auto& e : mods.draft.entries)
                if (e.mod.mode=="add" && e.mod.character==hero) e.equipped=!take_off && e.mod.id==id && e.active();
            mods_run('R');
            return;
        }
        if (mods_pending()) {
            mods_run('R');
            if (mods_ui.box || mods_wait) return;
        }
        if (!frontend->unlock) unlock_open();
        auto& gallery=*frontend->unlock;
        mods_outfits(gallery);
        std::size_t index=3;  // the suit the added ones are made over (mods_outfits)
        for (std::size_t i=0;i<gallery.outfits.size();++i)
            if (!gallery.outfits[i].emblem && gallery.outfits[i].hero==hero && gallery.outfits[i].id==(take_off?std::string{}:id)) index=unlock_ui::kCostumeCount+i;
        mods_wear(gallery,index);
        auto told=mods_caps(std::exchange(gallery.notice,{}));
        static const std::string worn="EQUIPADO - ";
        if (told.rfind(worn,0)==0) told=mods_say("TRAJE EQUIPADO")+": "+told.substr(worn.size());
        else if (take_off) told=mods_say("TRAJE DEL JUEGO PUESTO");
        mods_notice(openusm::ui::tr_menu(told));
        for (std::size_t i=0;i<mods.draft.entries.size();++i) if (mods.draft.entries[i].mod.id==id) mods_choose(mods.draft.entries[i].dir);
    }

    // ---- opening and leaving ----
    bool mods_sliding() const { return mods_ui.slide.active()==pause_ui::Menu::Transition; }
    bool mods_animates() const { return !options.hidden || mods_slides; }
    void mods_settle() {
        for (int i=0;i<120 && mods_sliding();++i) mods_ui.slide.update(1.0f/30.0f,pause_context());
        (void)mods_ui.slide.take_sounds();
    }
    void mods_retail_enter() {
        auto& front=*frontend;
        auto art=std::move(mods_ui.card);
        auto icons=std::move(mods_ui.icons);
        const auto hands=mods_ui.device;
        mods_ui=ModsPages{};
        mods_ui.card=std::move(art);
        mods_ui.icons=std::move(icons);
        mods_ui.device=hands;
        const bool paused=front.in_game && front.page==FrontPage::Pause;
        mods_ui.over_root=paused && front.pause_menu.active()==pause_ui::Menu::Root && !front.pause_menu.dialog();
        if (mods_ui.over_root) mods_ui.slide=front.pause_menu;
        mods_ui.slide.start_transition(3);
        (void)mods_ui.slide.take_sounds();
        mods_ui.tick=GetTickCount64();
        if (!mods_animates() || (paused && !mods_ui.over_root)) mods_settle();
        if (!mods.draft.notices.empty()) mods_notice(mods_phrase(mods.draft.notices.front()));
    }
    void mods_leave() {
        auto& ui=mods_ui;
        mods_sound("back");
        mods.restore();
        ui.box.reset();
        ui.hot.clear();
        ui.page=ModsView::List;
        frontend->notice.clear();  // told on these pages already
        if (ui.over_root && mods_animates()) {
            ui.slide.start_transition(12);
            ui.closing=true;
        } else {
            mods_open=false;
            if (!frontend->in_game) frontend->entered=GetTickCount64();  // the menu's box opens again
        }
        frontend->dirty=true;
    }

    // ---- input ----
    struct ModsTool { const char* name; const char* hint; WPARAM key; };
    static const std::array<ModsTool,9>& mods_tools() {
        static constexpr std::array<ModsTool,9> list{{
            {"APLICAR Y RECARGAR","APLICA LO QUE CAMBIASTE Y VUELVE A LEER LA CARPETA DE MODS.",'R'},
            {"MOSTRAR","ELIGE QUÉ CLASE DE MODS SE VE EN LA LISTA.",VK_TAB},
            {"SOLO CONFLICTOS","DEJA EN LA LISTA LOS MODS QUE CAMBIAN LO MISMO QUE OTRO.",'C'},
            {"APAGAR TODOS","APAGA TODOS LOS MODS. EL JUEGO QUEDA COMO EL ORIGINAL AL APLICAR.",'D'},
            {"MODO EDICIÓN","MIENTRAS JUGÁS, CADA ARCHIVO QUE GUARDES SE VUELVE A CARGAR SOLO.",'E'},
            {"CREAR UN MOD NUEVO","PREPARA UNA CARPETA CON SU MOD.JSON PARA QUE EMPIECES EL TUYO.",'N'},
            {"EXPORTAR TEXTURAS","GUARDA EN PNG LAS TEXTURAS DEL PERSONAJE, PARA EDITARLAS.",'X'},
            {"ABRIR LA CARPETA","MUESTRA EN WINDOWS LA CARPETA DONDE VAN LOS MODS.",'O'},
            {"IMPORTAR MOD","ELIGE UN ARCHIVO .USMMOD.",'I'}}};
        return list;
    }
    static const std::array<ModsTool,4>& mods_first_steps() {
        static constexpr std::array<ModsTool,4> list{{
            {"ABRIR LA CARPETA","MUESTRA EN WINDOWS LA CARPETA DONDE VAN LOS MODS.",'O'},
            {"VOLVER A BUSCAR","LEE OTRA VEZ LA CARPETA DE MODS.",'R'},
            {"CREAR UN MOD NUEVO","PREPARA UNA CARPETA CON SU MOD.JSON PARA QUE EMPIECES EL TUYO.",'N'},
            {"IMPORTAR MOD","ELIGE UN ARCHIVO .USMMOD.",'I'}}};
        return list;
    }
    enum class ModsAct { Switch, Wear, Up, Down, Apply };
    std::vector<ModsAct> mods_acts(const openusm::mods::Entry& e) const {
        std::vector<ModsAct> list{ModsAct::Switch};
        if (e.mod.mode=="add") list.push_back(ModsAct::Wear);
        list.insert(list.end(),{ModsAct::Up,ModsAct::Down,ModsAct::Apply});
        return list;
    }
    // The lines of the card's text that fit over its actions.
    std::size_t mods_card_lines() const {
        const auto ids=mods_list();
        return mods_selected<ids.size() && mods_acts(mods.draft.entries[ids[mods_selected]]).size()>4?5:6;
    }
    static const char* mods_filter_name(std::size_t index) {
        static constexpr const char* names[]={"TODOS","TRAJES","MODELOS","TEXTURAS","FUENTES","MÚSICA","OTROS"};
        return names[index%std::size(names)];
    }
    void mods_filter_step(int by) {
        const auto* chosen=mods_chosen();
        const auto dir=chosen?chosen->dir:std::filesystem::path{};
        mods_filter=(mods_filter+7+static_cast<std::size_t>(by+7))%7;
        mods_conflicts=false;
        mods_selected=mods_ui.first=0;
        mods_choose(dir);
        mods_sound("toggle");
    }
    void mods_step(std::size_t& at,std::size_t count,int by,bool wrap=true) {
        if (!count) return;
        const auto n=static_cast<long long>(count);
        auto next=static_cast<long long>(at)+by;
        next=wrap?((next%n)+n)%n:std::clamp(next,0LL,n-1);
        if (static_cast<std::size_t>(next)!=at) mods_sound("move");
        at=static_cast<std::size_t>(next);
    }
    void mods_box_key(WPARAM key) {
        auto& ui=mods_ui;
        const bool question=ui.box->ask;
        if (question && (key==VK_LEFT || key==VK_RIGHT)) {
            ui.box->left=key==VK_LEFT;
            mods_sound("move");
        } else if (key==VK_ESCAPE || key==VK_BACK) {
            ui.box.reset();
            mods_sound("back");
        } else if (key==VK_RETURN || key==VK_SPACE) {
            const bool yes=ui.box->left;
            ui.box.reset();
            if (!question) mods_sound("accept");
            else if (yes) {
                mods_run('R');
                if (!ui.box) mods_leave();
            } else mods_leave();
        }
    }
    void mods_act(ModsAct act) {
        switch (act) {
        case ModsAct::Switch: mods_run(VK_SPACE); break;
        case ModsAct::Wear: mods_put_on(); break;
        case ModsAct::Up: mods_run('U'); break;
        case ModsAct::Down: mods_run('J'); break;
        case ModsAct::Apply: mods_run('R'); break;
        }
    }
    bool mods_retail_key(WPARAM key) {
        auto& ui=mods_ui;
        frontend->dirty=true;
        if (ui.closing || mods_sliding()) return true;  // as the pause pages do
        ui.notice.clear();
        if (ui.box) { mods_box_key(key); return true; }
        const auto count=mods_list().size();
        if (mods_selected>=count) mods_selected=0;
        static constexpr WPARAM shared[]={VK_SPACE,'U','J','R','D','N','E','X','O'};
        if (std::find(std::begin(shared),std::end(shared),key)!=std::end(shared)) {
            if (count || (key!=VK_SPACE && key!='U' && key!='J')) mods_run(key);
            return true;
        }
        if (key=='C') {
            mods_run(key);
            ui.page=ModsView::List;
            ui.first=0;
            return true;
        }
        const int by=key==VK_DOWN?1:key==VK_UP?-1:key==VK_NEXT?static_cast<int>(kModsRows):key==VK_PRIOR?-static_cast<int>(kModsRows):0;
        const bool page_key=key==VK_NEXT || key==VK_PRIOR;
        const bool back=key==VK_ESCAPE || key==VK_BACK;
        switch (ui.page) {
        case ModsView::List:
            if (back) {
                if (mods_pending() && !mods_wait)
                    mods_ask("MODS",mods_say("HAY CAMBIOS SIN APLICAR. ¿QUERÉS APLICARLOS?"),1,true);
                else mods_leave();
            } else if (key==VK_TAB) {
                ui.page=ModsView::Tools;
                mods_sound("accept");
            } else if (mods.draft.entries.empty()) {
                if (by) mods_step(ui.empty,mods_first_steps().size(),by<0?-1:1);
                else if (key==VK_RETURN) mods_run(mods_first_steps()[ui.empty].key);
            } else if (by) mods_step(mods_selected,count,by,!page_key);
            else if (key==VK_HOME || key==VK_END) mods_step(mods_selected,count,key==VK_HOME?-1024:1024,false);
            else if (key==VK_LEFT || key==VK_RIGHT) mods_filter_step(key==VK_LEFT?-1:1);
            else if (key==VK_RETURN && count) {
                ui.page=ModsView::Card;
                ui.action=ui.line=0;
                mods_sound("accept");
            }
            break;
        case ModsView::Card: {
            const auto* chosen=mods_chosen();
            if (back || !chosen) {
                ui.page=ModsView::List;
                mods_sound("back");
                break;
            }
            const auto acts=mods_acts(*chosen);
            if (ui.action>=acts.size()) ui.action=0;
            if (page_key) {
                ui.lines=mods_card_text(*chosen,kModsCardRoom,kModsCardScale).size();
                const auto fits=mods_card_lines(), last=ui.lines>fits?ui.lines-fits:0, prior=ui.line;
                ui.line=key==VK_NEXT?std::min(ui.line+fits-1,last):ui.line-std::min(ui.line,fits-1);
                if (prior!=ui.line) mods_sound("move");
            } else if (by) mods_step(ui.action,acts.size(),by);
            else if (key==VK_LEFT || key==VK_RIGHT) {
                mods_step(mods_selected,count,key==VK_LEFT?-1:1);
                ui.line=0;
                if (const auto* next=mods_chosen(); next && ui.action>=mods_acts(*next).size()) ui.action=0;
            } else if (key==VK_RETURN) mods_act(acts[ui.action]);
            break;
        }
        case ModsView::Tools:
            if (back || key==VK_TAB) {
                ui.page=ModsView::List;
                mods_sound("back");
            } else if (by) mods_step(ui.tool,mods_tools().size(),by,!page_key);
            else if (key==VK_RETURN || key==VK_LEFT || key==VK_RIGHT) {
                const auto sends=mods_tools()[ui.tool].key;
                const bool turns=sends==VK_TAB || sends=='C' || sends=='E';
                if (key!=VK_RETURN && !turns) break;
                if (sends==VK_TAB) mods_filter_step(key==VK_LEFT?-1:1);
                else mods_run(sends);
                if (sends=='N') ui.page=ModsView::Card;
            }
            break;
        }
        return true;
    }
    void mods_retail_pad(WORD pressed) {
        static constexpr std::pair<WORD,WPARAM> map[]={{XINPUT_GAMEPAD_B,VK_ESCAPE},{XINPUT_GAMEPAD_A,VK_RETURN},
            {XINPUT_GAMEPAD_X,VK_SPACE},{XINPUT_GAMEPAD_Y,VK_TAB},{XINPUT_GAMEPAD_START,'R'},{XINPUT_GAMEPAD_BACK,VK_ESCAPE},
            {XINPUT_GAMEPAD_DPAD_UP,VK_UP},{XINPUT_GAMEPAD_DPAD_DOWN,VK_DOWN},{XINPUT_GAMEPAD_DPAD_LEFT,VK_LEFT},
            {XINPUT_GAMEPAD_DPAD_RIGHT,VK_RIGHT},{XINPUT_GAMEPAD_LEFT_SHOULDER,VK_PRIOR},{XINPUT_GAMEPAD_RIGHT_SHOULDER,VK_NEXT}};
        for (const auto& [bit,key] : map) if (pressed&bit) {
            mods_ui.device=ModsDevice::Pad;
            mods_retail_key(key);
            return;
        }
    }
    bool mods_retail_mouse(int x,int y,bool click,bool right=false) {
        auto& ui=mods_ui;
        const auto size=front_display_size();
        if (size[0]<=0 || size[1]<=0 || ui.closing || mods_sliding()) return true;
        if (!click && !right && ui.mouse==std::array<int,2>{x,y}) return true;
        ui.mouse={x,y};
        ui.device=ModsDevice::Mouse;
        frontend->dirty=true;
        const float sx=(static_cast<float>(x)-(static_cast<float>(width)-size[0])*0.5f)*640/size[0];
        const float sy=(static_cast<float>(y)-(static_cast<float>(height)-size[1])*0.5f)*480/size[1];
        const auto spots=ui.hot;
        const auto at=std::find_if(spots.rbegin(),spots.rend(),[&](const auto& h) {
            return sx>=h.box.left && sx<h.box.right && sy>=h.box.top && sy<h.box.bottom;
        });
        if (at==spots.rend()) return true;
        if (ui.box) {
            if (at->row>=0) ui.box->left=at->row==0;
            if (click) mods_retail_key(VK_RETURN);
            return true;
        }
        if (at->row>=0) {
            const auto row=static_cast<std::size_t>(at->row);
            auto& cursor=ui.page==ModsView::Card?ui.action:ui.page==ModsView::Tools?ui.tool:
                mods.draft.entries.empty()?ui.empty:mods_selected;
            if (cursor!=row) { cursor=row; mods_sound("move"); }
            if (right && ui.page==ModsView::List && !mods.draft.entries.empty()) { mods_retail_key(VK_SPACE); return true; }
        }
        if (!click) return true;
        if (at->mod>=0) {
            if (mods_selected!=static_cast<std::size_t>(at->mod)) mods_sound("move");
            mods_selected=static_cast<std::size_t>(at->mod);
            ui.line=0;
        } else if (at->key) mods_retail_key(at->key);
        return true;
    }
    bool mods_right_click(int x,int y) {
        return mods_open && !remaster() && mods_retail_mouse(x,y,false,true);
    }
    bool mods_wheel(int delta) {
        if (!mods_open || remaster()) return false;
        mods_ui.device=ModsDevice::Mouse;
        auto& ui=mods_ui;
        if (ui.page==ModsView::Card && !ui.box) {
            const auto last=ui.lines>mods_card_lines()?ui.lines-mods_card_lines():0;
            if (delta>0 && ui.line) --ui.line;
            else if (delta<0 && ui.line<last) ++ui.line;
            frontend->dirty=true;
        } else mods_retail_key(delta>0?VK_UP:VK_DOWN);
        return true;
    }

    // ---- drawing ----
    // How far the slide has the element from its place.
    struct ModsPose { float x=0,y=0; };
    ModsPose mods_pose(std::string_view name,bool is_quad=false) const {
        const auto& board=frontend->pause_panel;
        const auto key=pause_key(board,mods_ui.slide,name,is_quad);
        if (!key) return {};
        if (is_quad) {
            const auto* found=board.find(name);
            return found?ModsPose{key->x-found->center[0],key->y-found->center[1]}:ModsPose{};
        }
        const auto found=std::find_if(board.texts.begin(),board.texts.end(),[&](const auto& t){return t.name==name;});
        return found==board.texts.end()?ModsPose{}:ModsPose{key->x+found->anim_offset_x-found->x,0};  // they only slide sideways
    }
    static void mods_fill(HudCanvas& canvas,float left,float top,float right,float bottom,std::uint32_t tint) {
        canvas.quad({{{left,top,0,0,tint},{left,bottom,0,1,tint},{right,top,1,0,tint},{right,bottom,1,1,tint}}},nullptr);
    }
    // The statistics page: frame, title, hilite on `row`, bar with `total` rows.
    void mods_status_page(HudCanvas& canvas,const std::string& title,int row,std::size_t at,std::size_t total) {
        const auto& board=frontend->pause_panel;
        const auto& slide=mods_ui.slide;
        for (const auto name : pause_ui::page_draw_list(pause_ui::Menu::Status,1).quads) {
            if (name.substr(0,16)!="pm_status_hilite") { draw_pause_quad(canvas,board,slide,name); continue; }
            if (row<0) continue;
            const auto key=pause_key(board,slide,name,true);
            canvas.draw(board,name,HudCanvas::bounds,0,30.0f*static_cast<float>(row),0,{},std::nullopt,1,key?&*key:nullptr);
        }
        if (total>kModsRows) {
            for (const auto name : {"pm_scroll_arrow_down","pm_scroll_arrow_up","pm_scroll_bar_01","pm_scroll_bar_02"})
                draw_pause_quad(canvas,board,slide,name);
            const auto *icon=board.find("pm_scroll_spider_icon"), *end=board.find("pm_scroll_spider_icon_end_marker");
            if (icon && end) {
                const auto key=pause_key(board,slide,"pm_scroll_spider_icon",true);
                canvas.draw(board,"pm_scroll_spider_icon",HudCanvas::bounds,0,(end->center[1]-icon->center[1])*
                    static_cast<float>(at)/static_cast<float>(total-1),0,{},std::nullopt,1,key?&*key:nullptr);
            }
            mods_ui.hot.push_back({{565,150,597,182},VK_UP});
            mods_ui.hot.push_back({{565,318,597,350},VK_DOWN});
        }
        const auto off=mods_pose("pm_header_text_AWARDS");
        mods_write(canvas,title,68+off.x,117+off.y,pause_ui::kGrey,1,kModsLeft,4);
    }
    // The red box: a line about who made it and up to two of text.
    void mods_explain(HudCanvas& canvas,const std::string& lead,const std::string& text,std::uint32_t tint) {
        const auto off=mods_pose("pm_status_explanation_box_text_BLANK");
        constexpr float scale=0.85f, room=500;
        std::vector<std::pair<std::string,std::uint32_t>> lines;
        if (!lead.empty()) lines.emplace_back(mods_fit(lead,room,scale),pause_ui::kSelected);
        auto wrapped=mods_wrap(text,room,scale);
        const std::size_t keep=lead.empty()?3:2;
        if (wrapped.size()>keep) {
            wrapped[keep-1]=mods_fit(wrapped[keep-1]+' '+wrapped[keep],room,scale);
            wrapped.resize(keep);
        }
        for (auto& line : wrapped) lines.emplace_back(std::move(line),tint);
        float y=375-9*static_cast<float>(lines.size()-1);
        for (const auto& [line,colour] : lines) {
            mods_write(canvas,line,100+off.x,y+off.y,colour,scale);
            y+=18;
        }
    }
    // The help of the bar, one entry per action, for the device in use.
    void mods_help(HudCanvas& canvas,std::vector<ModsHelp> items,float x,float y,float room) {
        constexpr float scale=0.8f, gap=15;
        const auto hands=mods_ui.device;
        struct Piece { std::string cap,word; float cap_width,total; const ModsHelp* item; };
        std::vector<Piece> row;
        float used=0;
        for (;;) {
            row.clear();
            used=0;
            for (const auto& item : items) {
                Piece piece{{},mods_say(item.word),0,0,&item};
                if (hands==ModsDevice::Pad) piece.cap=item.pad;
                else {
                    const auto name=std::string(hands==ModsDevice::Mouse?item.mouse:item.key);
                    if (!name.empty()) piece.cap="\""+mods_say(name.c_str())+"\"";
                }
                if (!piece.cap.empty()) piece.cap_width=mods_span(piece.cap,hands==ModsDevice::Pad?0.62f:scale,
                                                                   hands==ModsDevice::Pad?3u:1u)+4;
                piece.total=piece.cap_width+mods_span(piece.word,scale);
                used+=piece.total+(row.empty()?0:gap);
                row.push_back(std::move(piece));
            }
            if (used<=room || items.size()<2) break;
            items.erase(std::max_element(items.begin(),items.end(),[](const auto& a,const auto& b){return a.rank<b.rank;}));
        }
        float at=x-used*0.5f;
        for (const auto& piece : row) {
            const bool lit=piece.item->lit;
            const bool word_only=hands==ModsDevice::Mouse && piece.cap.empty();
            const auto tint=lit?pause_ui::kSelected:word_only?kModsWhite:pause_ui::kGrey;
            if (!piece.cap.empty()) {
                if (hands==ModsDevice::Pad) mods_write(canvas,piece.cap,at,y-2,0xffffffffu,0.62f,kModsLeft,3);
                else mods_write(canvas,piece.cap,at,y,pause_ui::kSelected,scale);
            }
            mods_write(canvas,piece.word,at+piece.cap_width,y,tint,scale);
            if (word_only || hands!=ModsDevice::Mouse)
                mods_ui.hot.push_back({{at-gap*0.5f,y-12,at+piece.total+gap*0.5f,y+12},piece.item->sends});
            at+=piece.total+gap;
        }
    }
    void mods_bar(HudCanvas& canvas,std::vector<ModsHelp> items,float x,float y,float room) {
        if (mods_ui.notice.empty()) mods_help(canvas,std::move(items),x,y,room);
        else mods_write(canvas,mods_fit(mods_ui.notice,room,0.8f),x,y,pause_ui::kSelected,0.8f,kModsCentre);
    }
    // Pad glyphs of font 3: A 22, B 25, X 23, Y 24, START 2D, D-pad sides 2E, up and down 2F.
    std::vector<ModsHelp> mods_page_help(bool has_mod,bool is_on) const {
        std::vector<ModsHelp> list;
        const bool pending=mods_pending();
        if (mods_ui.page==ModsView::Card) {
            list.push_back({"\"","ENTER","CLIC","ELEGIR",VK_RETURN,3});
            list.push_back({".","< >","","OTRO MOD",VK_RIGHT,5});
            if (mods_ui.lines>mods_card_lines()) list.push_back({"(","AV PÁG","RUEDA","LEER MÁS",VK_NEXT,4});
        } else if (mods_ui.page==ModsView::Tools) list.push_back({"\"","ENTER","CLIC","ELEGIR",VK_RETURN,3});
        else {
            if (has_mod) {
                list.push_back({"\"","ENTER","CLIC","VER FICHA",VK_RETURN,4});
                list.push_back({"#","ESPACIO","CLIC DERECHO",is_on?"APAGAR":"ACTIVAR",VK_SPACE,3});
            } else if (mods.draft.entries.empty()) list.push_back({"\"","ENTER","CLIC","ELEGIR",VK_RETURN,3});
            list.push_back({"$","TAB","","OPCIONES",VK_TAB,5});
        }
        if (pending) list.push_back({"-","R","","APLICAR",'R',1,true});
        list.push_back({"%","ESC","","VOLVER",VK_ESCAPE,0});
        return list;
    }
    void mods_draw_empty(HudCanvas& canvas,ModsPose off) {
        auto& ui=mods_ui;
        // Four or five lines fit above the rows, which start at 250.
        float y=164;
        const auto line=[&](const std::string& text,std::uint32_t tint,float scale) {
            mods_write(canvas,text,100+off.x,y,tint,scale);
            y+=17.5f;
        };
        line(mods_say("TODAVÍA NO HAY MODS"),pause_ui::kSelected,1);
        y+=2;
        for (const auto& part : mods_wrap(mods_say("PONÉ LA CARPETA DE CADA MOD, CON SU MOD.JSON, EN:"),455,0.85f))
            line(part,kModsWhite,0.85f);
        const auto place=mods_wrap(mods_caps(mods.folder.u8string()),455,0.8f);
        const auto room=static_cast<std::size_t>(std::max(1.0f,(244-y)/17.5f+1));
        for (std::size_t i=place.size()>room?place.size()-room:0;i<place.size();++i)  // its end says more
            line(place[i],pause_ui::kGrey,0.8f);
        const auto& steps=mods_first_steps();
        for (std::size_t i=0;i<steps.size();++i) {
            const auto row=i+kModsRows-steps.size();
            const auto at=175+30*static_cast<float>(row);
            const bool on=i==ui.empty;
            mods_write(canvas,mods_say(steps[i].name),100+off.x,at+off.y,on?pause_ui::kSelected:pause_ui::kUnselected,
                       on?pause_ui::kSelectedScale:1.0f);
            ui.hot.push_back({{60,at-15,630,at+15},VK_RETURN,static_cast<int>(i)});
        }
    }
    void mods_draw_list(HudCanvas& canvas) {
        auto& ui=mods_ui;
        const auto ids=mods_list();
        const auto& all=mods.draft.entries;
        const auto count=ids.size();
        if (mods_selected>=count) mods_selected=0;
        ui.first=std::min(ui.first,count>kModsRows?count-kModsRows:0);
        if (mods_selected<ui.first) ui.first=mods_selected;
        if (mods_selected>=ui.first+kModsRows) ui.first=mods_selected+1-kModsRows;
        const auto off=mods_pose("pm_status_text_left_01_BLANK");
        const int shown=all.empty()?static_cast<int>(ui.empty+kModsRows-mods_first_steps().size()):
            count?static_cast<int>(mods_selected-ui.first):-1;
        mods_status_page(canvas,"MODS",shown,mods_selected,count);
        if (all.empty()) {
            mods_draw_empty(canvas,off);
            mods_explain(canvas,{},mods_say(mods_first_steps()[ui.empty].hint),pause_ui::kGrey);
            return;
        }
        const auto head=mods_pose("pm_header_text_AWARDS");
        const auto kind=mods_say(mods_conflicts?"CONFLICTOS":mods_filter_name(mods_filter));
        const auto tally="   "+std::to_string(count?mods_selected+1:0)+" / "+std::to_string(count);
        const auto told="<  "+kind+"  >"+tally;
        const float wide=mods_span(told,0.9f);
        mods_write(canvas,told,598+head.x,108+head.y,kModsWhite,0.9f,kModsRight);
        const float arrow=598-wide+mods_span("<  "+kind+"  >",0.9f);
        ui.hot.push_back({{598-wide-8,96,(598-wide+arrow)*0.5f,122},VK_LEFT});
        ui.hot.push_back({{(598-wide+arrow)*0.5f,96,arrow+8,122},VK_RIGHT});
        if (!count) {
            float y=205;
            for (const auto& part : mods_wrap(mods_say(mods_conflicts?"NINGÚN MOD ACTIVO CAMBIA LO MISMO QUE OTRO":
                                                       "NO HAY MODS DE ESTE TIPO"),440,1)) {
                mods_write(canvas,part,100+off.x,y+off.y,kModsWhite,1);
                y+=24;
            }
            mods_explain(canvas,{},mods_say("CON IZQUIERDA Y DERECHA SE CAMBIA EL TIPO DE MOD."),pause_ui::kGrey);
            return;
        }
        for (std::size_t i=ui.first;i<std::min(count,ui.first+kModsRows);++i) {
            const auto& e=all[ids[i]];
            const bool on=i==mods_selected;
            const float y=175+30*static_cast<float>(i-ui.first);
            const float scale=on?pause_ui::kSelectedScale:1.0f;
            const auto tint=on?pause_ui::kSelected:pause_ui::kUnselected;
            const auto state=e.broken() || mods_clashes(e)?kModsWarning:e.requested?kModsWhite:on?pause_ui::kSelected:pause_ui::kDisabled;
            auto status=mods_say(mods_status(e));
            if (e.requested!=mods_was_on(e)) status+=" *";
            const auto name=std::to_string(ids[i]+1)+". "+mods_caps(e.mod.name);
            mods_write(canvas,mods_fit(name,238,scale),100+off.x,y+off.y,tint,scale);
            const auto sort=mods_say(mods_kind(e.mod.type));
            const float small=std::min(0.8f,92/std::max(1.0f,mods_span(sort,1)));
            mods_write(canvas,sort,346+off.x,y+off.y,tint,small);
            const auto room=560-442.0f;
            const float word=std::min(scale,room/std::max(1.0f,mods_span(status,1)));
            mods_write(canvas,status,560+off.x,y+off.y,state,word,kModsRight);
            ui.hot.push_back({{60,y-15,436,y+15},VK_RETURN,static_cast<int>(i)});
            ui.hot.push_back({{436,y-15,564,y+15},VK_SPACE,static_cast<int>(i)});
        }
        const auto& e=all[ids[mods_selected]];
        auto lead=mods_say("AUTOR")+": "+(e.mod.author.empty()?std::string("-"):mods_caps(e.mod.author));
        if (!e.mod.version.empty()) lead+="   "+mods_say("VERSIÓN")+": "+mods_caps(e.mod.version);
        const auto worst=std::find_if(e.findings.begin(),e.findings.end(),[&](const auto& f) {
            return f.level==(e.broken()?openusm::mods::Level::error:openusm::mods::Level::conflict);
        });
        if (worst!=e.findings.end()) mods_explain(canvas,lead,mods_finding(e,*worst),0xffffffffu);
        else mods_explain(canvas,lead,mods_caps(e.mod.describe(mods_language())),pause_ui::kGrey);
    }
    const char* mods_language() const {
        switch (options.language) {
        case openusm::world::GameLanguage::English: return "en";
        case openusm::world::GameLanguage::French: return "fr";
        case openusm::world::GameLanguage::German: return "de";
        case openusm::world::GameLanguage::Italian: return "it";
        case openusm::world::GameLanguage::PortugueseBrazil: return "pt-br";
        default: return "es";
        }
    }
    void mods_draw_tools(HudCanvas& canvas) {
        auto& ui=mods_ui;
        const auto& tools=mods_tools();
        if (ui.tool<ui.tool_first) ui.tool_first=ui.tool;
        if (ui.tool>=ui.tool_first+kModsRows) ui.tool_first=ui.tool+1-kModsRows;
        const auto off=mods_pose("pm_status_text_left_01_BLANK");
        mods_status_page(canvas,mods_say("OPCIONES"),static_cast<int>(ui.tool-ui.tool_first),ui.tool,tools.size());
        for (std::size_t i=ui.tool_first;i<std::min(tools.size(),ui.tool_first+kModsRows);++i) {
            const auto& tool=tools[i];
            const bool on=i==ui.tool;
            const float y=175+30*static_cast<float>(i-ui.tool_first);
            const float scale=on?pause_ui::kSelectedScale:1.0f;
            const auto tint=on?pause_ui::kSelected:pause_ui::kUnselected;
            std::string value;
            if (tool.key==VK_TAB) value="< "+mods_say(mods_filter_name(mods_filter))+" >";
            else if (tool.key=='C') value=mods_say(mods_conflicts?"SÍ":"NO");
            else if (tool.key=='E') value=mods_say(mods.draft.editing?"SÍ":"NO");
            else if (tool.key=='R' && mods_pending()) value="*";
            mods_write(canvas,mods_fit(mods_say(tool.name),value.empty()?450.0f:300.0f,scale),100+off.x,y+off.y,tint,scale);
            mods_write(canvas,value,560+off.x,y+off.y,tint,scale,kModsRight);
            ui.hot.push_back({{60,y-15,564,y+15},VK_RETURN,static_cast<int>(i)});
        }
        mods_explain(canvas,{},mods_say(tools[ui.tool].hint),pause_ui::kGrey);
    }
    // ---- the card ----
    void mods_load_card() {
        if (mods_ui.card) return;
        const auto game=read_pack_image((mods.game/"GAME.PCPACK").wstring());
        const auto viewer=read_pack_image((mods.game/"UNLOCKABLES_CHARS_COSTUMES.PCPACK").wstring());
        mods_ui.card=std::make_shared<HudPanel>(load_hud_panel(viewer,game,"unlock_costumes",true));
        const auto root=read_pack_image((mods.game/"UNLOCKABLES.PCPACK").wstring());
        for (std::size_t i=0;i<mods_ui.icons.size();++i)
            mods_ui.icons[i]=hud_texture(root,openusm::retail_hash("u_mm_big_icon_0"+std::to_string(i+1)));
    }
    // The mod's own picture; without one, an icon of the unlockables menu.
    const HudImage* mods_picture(const openusm::mods::Entry& e,bool& own) {
        namespace mod=openusm::mods;
        own=true;
        const auto place=e.dir.u8string();
        auto found=mods_ui.pictures.find(place);
        if (found==mods_ui.pictures.end()) {
            std::optional<HudImage> image;
            try { image=mod::decode_image(mod::read_data(e.dir,"preview.png",4u<<20),false,16u<<20); }
            catch (const std::exception&) {}  // most mods bring none
            found=mods_ui.pictures.emplace(place,std::move(image)).first;
        }
        if (found->second) return &*found->second;
        own=false;
        const auto& t=e.mod.type;
        const auto& icon=mods_ui.icons[t=="skin"?6:t=="model"?2:t=="texture"?4:t=="ui" || t=="font" || t=="text"?1:t=="music" || t=="sound"?3:5];
        return icon?&*icon:nullptr;
    }
    // `own` pictures fill the box without being deformed; the game's icons
    // stretch with the page, as they do in its own menus.
    void mods_icon(HudCanvas& canvas,const openusm::mods::Entry& e,HudClip place) {
        bool own=false;
        const auto* image=mods_picture(e,own);
        const std::uint32_t tint=e.requested?0xffffffffu:0xff787878u;
        mods_fill(canvas,place.left,place.top,place.right,place.bottom,0xff000000u);
        if (!image || !image->width || !image->height) return;
        float u=0,v=0;
        if (own) {
            const float shape=(place.right-place.left)*static_cast<float>(canvas.layout_width())/HudCanvas::width/(place.bottom-place.top);
            const float mine=static_cast<float>(image->width)/static_cast<float>(image->height);
            if (mine>shape) u=(1-shape/mine)*0.5f;
            else v=(1-mine/shape)*0.5f;
        }
        canvas.quad({{{place.left,place.top,u,v,tint},{place.left,place.bottom,u,1-v,tint},
                      {place.right,place.top,1-u,v,tint},{place.right,place.bottom,1-u,1-v,tint}}},image);
    }
    std::vector<std::pair<std::string,std::uint32_t>> mods_card_text(const openusm::mods::Entry& e,float room,float scale) const {
        std::vector<std::pair<std::string,std::uint32_t>> lines;
        const auto add=[&](const std::string& text,std::uint32_t tint) {
            for (auto& part : mods_wrap(text,room,scale)) lines.emplace_back(std::move(part),tint);
        };
        const auto& m=e.mod;
        for (const auto& f : e.findings) if (f.level==openusm::mods::Level::error) add(mods_finding(e,f),kModsWarning);
        for (const auto& f : e.findings) if (f.level==openusm::mods::Level::conflict) add(mods_finding(e,f),pause_ui::kSelected);
        add(mods_caps(m.describe(mods_language())),kModsWhite);
        for (const auto& f : e.findings) if (f.level==openusm::mods::Level::warning) add(mods_finding(e,f),pause_ui::kSelected);
        if (m.mode=="add") add(mods_say(e.applied()?"ES EL TRAJE QUE LLEVA PUESTO.":"TAMBIÉN SE ELIGE EN DESBLOQUEABLES, TRAJES."),kModsWhite);
        if (mods_clashes(e)) add(mods_say("SI DOS MODS CAMBIAN LO MISMO, GANA EL QUE ESTÁ MÁS ABAJO EN LA LISTA."),kModsWhite);
        const auto needs=[&](const char* title,const std::vector<std::string>& others) {
            if (others.empty()) return;
            std::string names;
            for (const auto& id : others) names+=(names.empty()?"":", ")+mods_name(id);
            add(mods_say(title)+": "+names,kModsWhite);
        };
        needs("NECESITA",m.requires_ids);
        needs("NO FUNCIONA JUNTO A",m.incompatible);
        if (!m.changes.empty()) add(mods_say("QUÉ CAMBIA")+":",pause_ui::kSelected);
        for (const auto& c : m.changes) {
            add(mods_say(mods_kind(c.kind))+": "+mods_caps(c.target)+(c.pack.empty()?"":" ("+mods_caps(c.pack)+")")+
                " - "+mods_caps(c.file),pause_ui::kGrey);
            if (c.kind=="model") add(mods_say("UN MODELO CON OTRA FORMA PUEDE PERDER LOS GESTOS DE LA CARA."),pause_ui::kGrey);
        }
        if (!m.id.empty()) add("ID: "+mods_caps(m.id),pause_ui::kGrey);
        return lines;
    }
    void mods_draw_card(HudCanvas& canvas) {
        mods_load_card();
        auto& ui=mods_ui;
        const auto ids=mods_list();
        const auto& e=mods.draft.entries[ids[mods_selected]];
        const auto& board=*ui.card;
        for (const auto* piece : unlock_depth_order(board)) {
            const std::string_view name=piece->name;
            if (name=="u_cost_main_icon") { mods_icon(canvas,e,{134,49,214,129}); continue; }
            if (name=="u_cost_icon_01_question_mark") {
                // The column: the chosen mod on its second place, where the pointer is.
                for (int slot=0;slot<7;++slot) {
                    const auto index=static_cast<long long>(mods_selected)+slot-1;
                    if (index<0 || index>=static_cast<long long>(ids.size())) continue;
                    const float top=42+54*static_cast<float>(slot);
                    mods_fill(canvas,50,top-2,98,top+46,0xff000000u);
                    mods_icon(canvas,mods.draft.entries[ids[static_cast<std::size_t>(index)]],{52,top,96,top+44});
                    ui.hot.push_back({{50,top-2,98,top+46},0,-1,static_cast<int>(index)});
                }
                continue;
            }
            if (name.rfind("u_cost_icon_",0)==0 || name=="u_cost_placeholder") continue;
            canvas.draw(board,name);
        }
        // The big title over the picture's right, two lines as the costumes'.
        const auto name=mods_caps(e.mod.name);
        float big=1;
        auto title=mods_wrap(name,362,big,4);
        for (const float less : {0.75f,0.62f}) if (title.size()>2) { big=less; title=mods_wrap(name,362,big,4); }
        if (title.size()>3) { title[2]=mods_fit(title[2]+' '+title[3],362,big,4); title.resize(3); }
        const float drop=title.size()>2?25.0f:36.0f;
        for (std::size_t i=0;i<title.size();++i)
            mods_write(canvas,title[i],228,(title.size()>2?39.0f:49.0f)+drop*static_cast<float>(i),0xffffffffu,big,kModsLeft,4);
        constexpr float left=192, scale=kModsCardScale, step=19, top=165;
        auto lead=mods_say(mods_kind(e.mod.type))+"   "+mods_say("AUTOR")+": "+
            (e.mod.author.empty()?std::string("-"):mods_caps(e.mod.author));
        if (!e.mod.version.empty()) lead+="   "+mods_say("VERSIÓN")+": "+mods_caps(e.mod.version);
        mods_write(canvas,mods_fit(lead,380,scale),left,141,pause_ui::kSelected,scale);
        const auto fits=mods_card_lines();
        const auto text=mods_card_text(e,kModsCardRoom,scale);
        ui.lines=text.size();
        ui.line=std::min(ui.line,ui.lines>fits?ui.lines-fits:0);
        for (std::size_t i=ui.line;i<std::min(ui.lines,ui.line+fits);++i)
            mods_write(canvas,text[i].first,left,top+step*static_cast<float>(i-ui.line),text[i].second,scale);
        if (ui.lines>fits) {
            const auto& bars=frontend->pause_panel;
            mods_fill(canvas,566,172,576,254,0xff161005u);
            mods_fill(canvas,568,174,574,252,0xffe6d03fu);
            canvas.draw(bars,"pm_scroll_arrow_up",HudCanvas::bounds,-10,-4);
            canvas.draw(bars,"pm_scroll_arrow_down",HudCanvas::bounds,-10,-86);
            canvas.draw(bars,"pm_scroll_spider_icon",HudCanvas::bounds,-10,-10+50*static_cast<float>(ui.line)/
                static_cast<float>(ui.lines-fits));
            ui.hot.push_back({{555,146,587,178},VK_PRIOR});
            ui.hot.push_back({{555,232,587,264},VK_NEXT});
        }
        const auto acts=mods_acts(e);
        if (ui.action>=acts.size()) ui.action=0;
        for (std::size_t i=0;i<acts.size();++i) {
            const float y=383-22*static_cast<float>(acts.size()-i)+4;
            const bool on=i==ui.action;
            if (on) canvas.quad({{{173,y-11,0,0,0xff000000u},{167,y+11,0,1,0xff000000u},{506,y-11,1,0,0xff000000u},{500,y+11,1,1,0xff000000u}}},nullptr);
            const char* label="APLICAR LOS CAMBIOS";
            std::string value;
            if (acts[i]==ModsAct::Switch) {
                label=e.requested?"APAGAR":"ACTIVAR";
                value=mods_say(mods_status(e));
            } else if (acts[i]==ModsAct::Wear) label=e.applied() && !mods_pending()?"QUITAR ESTE TRAJE":"USAR ESTE TRAJE";
            else if (acts[i]==ModsAct::Up) {
                label="SUBIR EN LA LISTA";
                value=std::to_string(ids[mods_selected]+1)+" / "+std::to_string(mods.draft.entries.size());
            } else if (acts[i]==ModsAct::Down) label="BAJAR EN LA LISTA";
            else if (mods_pending()) value="*";
            const float size=on?1.05f:0.9f;
            const auto tint=on?pause_ui::kSelected:pause_ui::kUnselected;
            mods_write(canvas,mods_fit(mods_say(label),220,size),left,y,tint,size);
            mods_write(canvas,value,494,y,tint,size*0.95f,kModsRight);
            ui.hot.push_back({{170,y-11,506,y+11},VK_RETURN,static_cast<int>(i)});
        }
    }
    void mods_draw_retail(ULONGLONG now) {
        auto& front=*frontend;
        auto& ui=mods_ui;
        const float dt=ui.tick?static_cast<float>(now-ui.tick)*0.001f:0.0f;
        ui.tick=now;
        const auto context=pause_context();
        ui.slide.update(dt,context);
        (void)ui.slide.take_sounds();
        if (ui.closing && !mods_sliding()) {
            ui.closing=mods_open=false;
            front.dirty=true;
            refresh_front_overlay(now);
            return;
        }
        if (!ui.notice.empty() && now-ui.notice_at>5000) ui.notice.clear();
        const bool sliding=mods_sliding();
        ui.hot.clear();
        if (ui.page==ModsView::Card && !mods_chosen()) ui.page=ModsView::List;
        auto canvas=sliding && !front.in_game?front_canvas():HudCanvas(front_canvas_width(),hud_scale());
        canvas.set_ui_art(ui_art);
        canvas.set_detailed_art_sampling(options.ui_textures_hd() || mods_ui_art);
        canvas.set_layout_stretch(true);  // like every page of the pause menu
        if (sliding && ui.over_root) draw_pause_root(canvas,front,ui.slide,context);
        const bool visible=ui.slide.pages().page!=pause_ui::Menu::None;
        if (ui.page==ModsView::Card) {
            mods_draw_card(canvas);
            mods_bar(canvas,mods_page_help(true,false),320,430,536);
        } else {
            if (visible) {
                if (ui.page==ModsView::Tools) mods_draw_tools(canvas);
                else mods_draw_list(canvas);
            }
            for (const auto name : pause_ui::nav_draw_list().quads) draw_pause_quad(canvas,front.pause_panel,ui.slide,name);
            const auto* chosen=mods_chosen();
            const auto off=mods_pose("pm_nav_bar_01",true);
            if (!ui.closing) mods_bar(canvas,mods_page_help(chosen!=nullptr,chosen && chosen->requested),320+off.x,430+off.y,574);
        }
        if (ui.box) {
            ui.hot.clear();
            const auto& question=*ui.box;
            draw_dialog_box(canvas,front.message_box,options.hidden?10.0f:static_cast<float>(now-question.opened)*0.001f,question.title,question.body,
                            question.flavor,question.ask,question.left,{mods_say("SÍ"),mods_say("NO"),mods_say("ACEPTAR")});
            if (question.ask) {
                ui.hot.push_back({{180,275,300,305},VK_RETURN,0});
                ui.hot.push_back({{340,275,460,305},VK_RETURN,1});
            } else ui.hot.push_back({{260,275,380,305},VK_RETURN,0});
        }
        canvas.set_layout_stretch(false);
        draw_fps(canvas);
        upload_overlay(canvas.finish());
        front.dirty=false;
        front_canvas_tick=now;
    }
