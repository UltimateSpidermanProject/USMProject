// Members of App: checks of the notice with a key on it and of the mouse
// sensitivity in the remastered interface, called by verify_remaster().

    static void remaster_expect(bool ok, const char* what) { if (!ok) fail(std::string("Remastered interface: ")+what); }
    // The slider by keys, pad and mouse; its file and "default keys".
    template<class Frame>
    void verify_mouse_slider(const std::wstring& prefix, const Frame& frame) {
        auto& front = *frontend;
        const auto kept = options;
        settings_probe = std::filesystem::temp_directory_path()/(L"usmproject-sensitivity-"+std::to_wstring(GetCurrentProcessId())+L".txt");
        const auto rows = front_rows();
        remaster_expect(rows.front().action == FrontAction::MouseSensitivity,"the mouse sensitivity is not in the controls");
        front.selected = front.first = 0;
        options.mouse_sensitivity = 50;
        front_key(VK_RIGHT);
        remaster_expect(options.mouse_sensitivity == 55,"the arrow did not raise the sensitivity");
        front_gamepad(XINPUT_GAMEPAD_DPAD_LEFT);
        front_gamepad(XINPUT_GAMEPAD_DPAD_LEFT);
        remaster_expect(options.mouse_sensitivity == 45,"the pad did not lower the sensitivity");
        const auto file_value = [&] {
            std::ifstream in(settings_probe);
            std::string key;
            for (int value = 0; in >> key >> value;) if (key == "mouse_sensitivity") return value;
            return -1;
        };
        remaster_expect(file_value() == 45,"the sensitivity was not saved");
        front.dirty = true;
        frame(prefix+L"options-sensitivity");
        const auto track = std::find_if(remaster_zones.begin(),remaster_zones.end(),[](const auto& z) { return z.id == openusm::remaster::kSliderZone; });
        remaster_expect(track != remaster_zones.end(),"the slider has no place for the mouse");
        using P = openusm::remaster::Painter;
        const auto zone = *track;
        const auto at = [&](float value) {
            const float x = zone.left+(zone.right-zone.left)*(P::kTrackPast+value*P::kTrack)/(P::kTrack+2*P::kTrackPast);
            return MAKELPARAM(static_cast<int>(std::lround(x)),static_cast<int>((zone.top+zone.bottom)/2));
        };
        SendMessageW(window,WM_LBUTTONDOWN,MK_LBUTTON,at(0.8f));
        const auto pressed = options.mouse_sensitivity;
        SendMessageW(window,WM_MOUSEMOVE,MK_LBUTTON,at(0.2f));
        const auto dragged = options.mouse_sensitivity;
        SendMessageW(window,WM_MOUSEMOVE,MK_LBUTTON,at(-0.6f));
        const auto past = options.mouse_sensitivity;
        SendMessageW(window,WM_MOUSEMOVE,MK_LBUTTON,at(0.3f));
        SendMessageW(window,WM_LBUTTONUP,0,at(0.3f));
        const auto left = options.mouse_sensitivity;
        SendMessageW(window,WM_MOUSEMOVE,0,at(0.9f));
        std::printf("REMASTER_SENSITIVITY press=%u drag=%u past=%u release=%u after=%u file=%d\n",pressed,dragged,past,left,
                    options.mouse_sensitivity,file_value());
        remaster_expect(pressed >= 79 && pressed <= 81 && dragged >= 19 && dragged <= 21 && past == 0 && left >= 29 && left <= 31 &&
                        options.mouse_sensitivity == left,"the mouse does not drag the slider");
        remaster_expect(file_value() == static_cast<int>(left),"the dragged sensitivity was not saved");
        // Read again, as the next start does, in both editions.
        for (const bool remastered : {false,true}) {
            options.mouse_sensitivity = 50;
            options.remaster_edition = remastered;
            load_graphics_settings();
            remaster_expect(options.mouse_sensitivity == left,"the saved sensitivity was not read again");
        }
        options.remaster_edition = kept.remaster_edition;
        if (prefix.empty()) {
            for (std::size_t i = 0; i < kLanguageNames.size(); ++i) {
                choose_language(static_cast<openusm::world::GameLanguage>(i));
                front.dirty = true;
                frame(L"sensitivity-language-"+std::to_wstring(i));
            }
            choose_language(kept.language);
            if (set_display_size(2560,1080) || set_display_size(1920,804)) {
                front.dirty = true;
                frame(L"sensitivity-wide");
            }
            remaster_expect(set_display_size(kDisplay1080Width,kDisplay1080Height),"the window did not go back to its size");
        }
        const auto all = front_rows();
        const auto reset = std::find_if(all.begin(),all.end(),[](const auto& r) { return r.action == FrontAction::ControlsDefault; });
        remaster_expect(reset != all.end(),"the controls have no defaults row");
        front_action(*reset);
        remaster_expect(options.mouse_sensitivity == 50 && file_value() == 50,"the defaults did not restore the sensitivity");
        std::error_code error;
        std::filesystem::remove(settings_probe,error);
        settings_probe.clear();
        options = kept;
        front.selected = front.first = 0;
        front.dirty = true;
    }
    template<class Until>
    float remaster_run(float seconds, const Until& until) {
        const auto start = std::chrono::steady_clock::now();
        const auto gone = [&] { return std::chrono::duration<float>(std::chrono::steady_clock::now()-start).count(); };
        while (gone() < seconds && !until()) { render({}); Sleep(4); }
        return gone();
    }
    // S02's workout opens with a cut scene: a notice waits behind it.
    template<class Frame>
    void verify_cut_notice(const Frame& frame) {
        front_launch(std::nullopt,FrontLaunch::Workout);
        for (int i = 0; i < 6000 && !frontend->in_game; ++i) { render({}); Sleep(5); }
        remaster_expect(city && city->campaign && frontend->in_game,"the workout did not start");
        tips_test = true;
        remaster_forget_tips();
        remaster_push_tip({L"Consejo",L"Aviso de prueba durante la escena.",openusm::remaster::Sign::Info},true);
        const char* phase = "";
        const auto began = std::chrono::steady_clock::now();
        int cut = 0, hidden = 0;
        float seen = 0;
        const auto watch = [&] {
            const char* now = cut_holds() ? "cut" : mission_movie ? "movie" : remaster_cinema() ? "black" : "play";
            cut += cut_holds();
            if (remaster_cinema()) {
                ++hidden;
                seen = std::max(seen,cards[kTipCard].shown);
            }
            if (now != std::exchange(phase,now))
                std::printf("REMASTER_CUT_PHASE %s t=%.2f notice=%.2f fade=%d\n",now,
                            std::chrono::duration<double>(std::chrono::steady_clock::now()-began).count(),
                            static_cast<double>(cards[kTipCard].shown),city_fade());
        };
        remaster_run(40,[&] { watch(); return cut > 120; });
        remaster_expect(cut > 120,"no cut scene came up");
        frame(L"cut-notice");
        std::printf("REMASTER_CUT_NOTICE cut=%d hidden=%d seen=%.2f waiting=%zu age=%.2f\n",cut,hidden,static_cast<double>(seen),
                    remaster_tips.size(),remaster_tips.empty() ? -1.0 : static_cast<double>(remaster_tips.front().age));
        remaster_expect(seen <= 0 && !remaster_tips.empty(),"the notice shows over the cut scene");
        // The cut catches it while it is up: gone at once, and for good if it was read.
        cards[kTipCard].want = true;
        cards[kTipCard].shown = 1;
        render({});
        remaster_expect(cards[kTipCard].shown <= 0 && !remaster_close_tip(),"the cut scene does not take the notice away");
        remaster_tips.front().age = remaster_tips.front().read;
        render({});
        remaster_expect(remaster_tips.empty() || remaster_tips.front().age <= 0,"a notice that was read waits for the end of the cut");
        // One nobody has seen comes up after it, from zero.
        remaster_forget_tips();
        remaster_push_tip({L"Consejo",L"Otro aviso de prueba, para despu\u00e9s de la escena.",openusm::remaster::Sign::Info},true);
        remaster_run(60,[&] {
            watch();
            if (cut_holds() || mission_movie) skip_cut = true;
            return cards[kTipCard].shown >= 1;
        });
        std::printf("REMASTER_CUT_AFTER seen=%.2f shown=%.2f\n",static_cast<double>(seen),static_cast<double>(cards[kTipCard].shown));
        remaster_expect(seen <= 0 && cards[kTipCard].shown >= 1 && !remaster_cinema(),"the notice does not come up after the cut scene");
        frame(L"cut-after");
        remaster_forget_tips();
        tips_test = false;
        front_pause();
        settle_pause();
        pause_choose(FrontAction::ToMain);
        remaster_expect(!city && frontend->page == FrontPage::Main,"the workout did not return to the menu");
    }
    template<class Frame>
    void verify_enter_notice(const Frame& frame) {
        auto& script = *city->roam->state;
        auto& card = cards[kTipCard];
        const auto raise = [&](const char* body, bool question = false) {
            script.dialog = ViewerMissionState::Dialog{"STREET SMARTS",body,question,0,{}};
        };
        const auto never = [] { return false; };
        const auto up = [&] { return card.shown >= 1; };
        const auto away = [&] { return card.shown <= 0; };
        script.dialog.reset();
        remaster_forget_tips();
        static_cast<void>(remaster_run(2,away));
        const char* first = "Mant\xE9n pulsado ~square para golpear y encadena tres golpes para lanzar a tu rival.";
        // Passive hints have their own timer. Only script dialogs block play.
        const auto tip = [&](const char* body) {
            remaster_push_tip({L"Street Smarts",remaster_sink.text(body),openusm::remaster::Sign::Info},true);
        };
        tip(first);
        float flash = 0;
        remaster_run(3,[&] { flash = std::max(flash,cards[kAskCard].shown); return up(); });
        remaster_expect(flash <= 0,"a passive hint raised a dialog");
        remaster_expect(up() && remaster_tips.size() == 1,"the notice did not come up");
        const float before = remaster_tips.front().age;
        const float stayed = before+remaster_run(14,[&] { return !card.want; });
        bool half = false;
        const float leaving = remaster_run(2,[&] {
            if (!half && card.shown < 0.6f) { half = true; frame(L"notice-leaving"); }
            return away();
        });
        std::printf("REMASTER_NOTICE stayed=%.2f leaving=%.2f\n",static_cast<double>(stayed),static_cast<double>(leaving));
        remaster_expect(stayed > 9.7f && stayed < 10.4f,"the notice does not leave after ten seconds");
        remaster_expect(leaving > 0.1f && leaving < 1.5f,"the notice leaves at one blow");
        frame(L"notice-gone");
        // The same passive hint is suppressed while a new one is shown.
        tip(first);
        remaster_run(1.5f,never);
        remaster_expect(remaster_tips.empty() && away(),"a notice that had left came back");
        tip("Press ~cross to jump.");
        remaster_run(3,up);
        remaster_expect(up() && remaster_tips.front().age < 1,"a new notice does not count from zero");
        const auto spoken = options.language;
        choose_language(openusm::world::GameLanguage::English);
        if (set_display_size(2560,1080) || set_display_size(1920,804)) {
            remaster_run(1,away);
            remaster_run(2,up);
            frame(L"notice-wide");
        }
        remaster_expect(set_display_size(kDisplay1080Width,kDisplay1080Height),"the window did not go back to its size");
        choose_language(spoken);
        remaster_run(1,away);
        remaster_run(2,up);
        // The pause holds its time.
        remaster_run(1.5f,never);
        const float held = remaster_tips.front().age;
        front_pause();
        settle_pause();
        remaster_run(3,never);
        remaster_expect(remaster_tips.size() == 1 && remaster_tips.front().age-held < 0.2f && away(),"the notice's time runs in the pause");
        pause_choose(FrontAction::Resume);
        remaster_run(3,up);
        const float resumed = remaster_tips.empty() ? -1 : remaster_tips.front().age;
        std::printf("REMASTER_NOTICE before_pause=%.2f after_pause=%.2f\n",static_cast<double>(held),static_cast<double>(resumed));
        remaster_expect(up() && resumed-held < 1,"the notice did not go on after the pause");
        // Its key closes it, and does nothing once there is none.
        SendMessageW(window,WM_KEYDOWN,VK_RETURN,1);
        remaster_run(2,[&] { return remaster_tips.empty(); });
        remaster_expect(away() && remaster_tips.empty(),"the key does not close the notice");
        SendMessageW(window,WM_KEYDOWN,VK_RETURN,1);
        // Only a fresh Enter or A can acknowledge a single-action dialog.
        raise(first);
        remaster_run(3,[&] { return cards[kAskCard].shown >= 1; });
        const auto waiting = [&] { return script.dialog && !script.dialog->answer; };
        remaster_expect(waiting() && cards[kAskCard].shown >= 1 && !card.want,"the confirmation did not stay visible");
        frame(L"notice-confirm");
        const auto hero_before = city->hero.body.position;
        const auto eye_before = city->camera.rig.view().eye;
        const auto health_before = city->hero.health;
        XINPUT_GAMEPAD controls{};
        update_city(&controls);
        controls.sThumbLY = 32767;
        controls.sThumbRX = 30000;
        for (const auto button : {XINPUT_GAMEPAD_B,XINPUT_GAMEPAD_X,XINPUT_GAMEPAD_DPAD_DOWN}) {
            controls.wButtons = static_cast<WORD>(button);
            update_city(&controls);
            controls.wButtons = 0;
            update_city(&controls);
            remaster_expect(waiting(),"an unrelated gamepad button closed the confirmation");
        }
        SendMessageW(window,WM_KEYDOWN,'N',1);
        SendMessageW(window,WM_KEYDOWN,VK_SPACE,1);
        SendMessageW(window,WM_KEYDOWN,VK_RETURN,1L | (1L << 30));
        remaster_run(1.5f,never);
        remaster_expect(waiting() && cards[kAskCard].want,"an unrelated or repeated key closed the confirmation");
        remaster_expect(city->hero.body.position == hero_before && city->hero.health == health_before &&
                        city->camera.rig.view().eye == eye_before,"the city advanced while the confirmation was open");
        // The timed render loop above ran without the simulated device.
        // Sample its released state before the new press, as on connection.
        controls = {};
        update_city(&controls);
        remaster_expect(waiting(),"a neutral gamepad sample closed the confirmation");
        controls.wButtons = XINPUT_GAMEPAD_A;
        update_city(&controls);
        remaster_expect(script.dialog && script.dialog->answer && !city->jump_pressed,"A did not confirm without jumping");
        raise(first);
        update_city(&controls);
        remaster_expect(waiting(),"held A skipped a second confirmation");
        controls.wButtons = 0;
        update_city(&controls);
        SendMessageW(window,WM_KEYDOWN,VK_RETURN,1);
        remaster_run(1,[&] { return !waiting() && cards[kAskCard].shown <= 0; });
        remaster_expect(!waiting() && !cards[kAskCard].want,"a fresh Enter did not close the confirmation");
        std::puts("REMASTER_CONFIRM paused=1 pad_a=1 repeat_ignored=1 enter=1 jump=0");
        // A question needs an answer: it stays, and its key still gives it.
        script.dialog.reset();
        constexpr const char* race_question = "\xBFQuieres correr contra Johnny Storm?";
        raise(race_question,true);
        // Keep the real UI clock running without letting a random city event
        // (e.g. PN04) replace the synthetic question in the shared dialog slot.
        remaster_run(11.5f,[&] {
            city->tick = {};
            city->accumulator = 0;
            return false;
        });
        remaster_expect(cards[kAskCard].shown >= 1 && script.dialog && script.dialog->yes_no &&
                        script.dialog->body == race_question && !script.dialog->answer,"a question left without its answer");
        SendMessageW(window,WM_KEYDOWN,VK_RETURN,1);
        // The key is synchronous. The next script tick may consume the answer.
        remaster_expect(script.dialog && script.dialog->body == race_question && script.dialog->answer.has_value(),
                        "the key does not answer the question");
        script.dialog.reset();
        remaster_forget_tips();
        remaster_run(1,never);
    }
    template<class Frame>
    void verify_notices(const Frame& frame) {
        verify_cut_notice(frame);
        front_launch(std::nullopt,FrontLaunch::FreeSpiderMan);
        for (int i = 0; i < 6000 && !frontend->in_game; ++i) { render({}); Sleep(5); }
        remaster_expect(city && city->roam && frontend->in_game,"free roam did not start");
        tips_test = true;
        remaster_run(8,[&] {
            if (accept_box()) SendMessageW(window,WM_KEYDOWN,VK_RETURN,1);
            return false;
        });
        verify_enter_notice(frame);
        tips_test = false;
        verify_mouse_turn();
        front_pause();
        settle_pause();
        pause_choose(FrontAction::ToMain);
        remaster_expect(!city && frontend->page == FrontPage::Main,"free roam did not return to the menu");
    }
    // The same movement of the mouse at three sensitivities.
    void verify_mouse_turn() {
        const auto kept = options.mouse_sensitivity;
        std::array<float,3> turned{};
        constexpr std::array<unsigned,3> values{0,25,100};
        for (std::size_t i = 0; i < values.size(); ++i) {
            options.mouse_sensitivity = values[i];
            for (int k = 0; k < 60; ++k) { render({}); Sleep(4); }
            const auto heading = [&] {
                const auto eye = camera_eye();
                const auto& at = city->hero.body.position;
                return std::atan2(eye[0]-at[0],eye[2]-at[2]);
            };
            float last = heading();
            const auto start = std::chrono::steady_clock::now();
            auto tick = start;
            for (int k = 0; k < 40; ++k) {
                const auto now = std::chrono::steady_clock::now();
                city->camera.mouse_x += 900*std::chrono::duration<float>(now-tick).count();  // 900 counts per second
                tick = now;
                render({});
                Sleep(4);
                const float at = heading();
                turned[i] += std::remainder(at-last,6.2831853f);
                last = at;
            }
            turned[i] = std::abs(turned[i])/std::chrono::duration<float>(std::chrono::steady_clock::now()-start).count();
        }
        options.mouse_sensitivity = kept;
        std::printf("REMASTER_MOUSE_TURN rad_s_at_0=%.3f at_25=%.3f at_100=%.3f\n",static_cast<double>(turned[0]),
                    static_cast<double>(turned[1]),static_cast<double>(turned[2]));
        // 900 counts/s at 4 rad/s per unit of look, normalized to 60 Hz.
        // Raw mouse motion still turns at sensitivity zero. Allow for the
        // last frame of wall time included after the final input sample.
        for (std::size_t i = 0; i < values.size(); ++i) {
            const float expected = 900.0f * 4.0f * static_cast<float>(values[i]+1) * 0.001f / 60.0f;
            remaster_expect(std::abs(turned[i]-expected) < expected*0.2f,"unexpected mouse turn rate at this sensitivity");
        }
    }
