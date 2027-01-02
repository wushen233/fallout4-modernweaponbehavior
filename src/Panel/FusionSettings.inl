namespace Panel::Fusion
{
    namespace
    {
        namespace Keys = fusionui::keys;
        namespace W = fusionui::modern::w;
        using Category = WeaponConfig::OModCategory;
        constexpr auto AmmoAction = "mwb.switch-ammunition-omod"sv;
        int AmmoKey{};
        int ToggleKey{};
        int LeanLeftKey{};
        int LeanRightKey{};
        constexpr auto Provider = "MWB";

        struct Action
        {
            const char* ID;
            Text Label;
            void (*Run)();
            void (*HeldAction)(bool){ nullptr };
            int* HeldCode{ nullptr };
        };

        constexpr Action Actions[]{
            { "mwb.inspect", Loc("Hotkey_Inspect", "Inspect weapon"), [] { (void)Papyrus::Inspect(); } },
            { "mwb.ammo-check", Loc("Hotkey_AmmoCheck", "Check ammo"), [] { (void)Papyrus::AmmoCheck(); } },
            { "mwb.switch-fire-mode", Loc("Hotkey_SwitchWeaponMode", "Switch weapon mode"), [] { (void)Papyrus::SwitchWeaponMode(); } },
            { "mwb.lean-left", Loc("Hotkey_LeanLeft", "Lean left"), nullptr, &Lean::LeftButton, &LeanLeftKey },
            { "mwb.lean-right", Loc("Hotkey_LeanRight", "Lean right"), nullptr, &Lean::RightButton, &LeanRightKey },
            { "mwb.lower-weapon", Loc("Hotkey_LowerWeapon", "Lower / raise weapon"), [] { (void)Papyrus::ToggleLowerWeapon(); } },
            { "mwb.switch-muzzle-omod", Loc("Hotkey_SwitchMuzzleOMod", "Switch muzzle attachment"), [] { Hooks::DispatchOModHotkey(Category::Muzzle, true); } },
            { "mwb.switch-sight-omod", Loc("Hotkey_SwitchSightOMod", "Switch sight"), [] { Hooks::DispatchOModHotkey(Category::Sight, true); } },
            { AmmoAction.data(), Loc("Hotkey_SwitchAmmunitionOMod", "Switch ammunition"), [] { Hooks::HandleAmmoSwitchWheelHotkey(true); } },
            { "mwb.switch-underbarrel-omod", Loc("Hotkey_SwitchUnderbarrelOMod", "Switch underbarrel attachment"), [] { Hooks::DispatchOModHotkey(Category::Underbarrel, true); } },
            { "mwb.debug-overlay", Loc("Hotkey_DebugOverlay", "Debug overlay (mod authors)"), [] { SetOverlayShown(!OverlayShown()); } }
        };

        const auto& Pages()
        {
            static const auto All = [] {
                auto Result = SettingsPages();
                Result.push_back({ "hotkeys", Loc("Page_Hotkeys", "Hotkeys"), Loc("Hotkeys_Info", "Tap to cycle ammunition. Hold to open the ammunition wheel."), "", {} });
                Result.push_back({ "exclusions", Loc("Page_Exclusions", "Exclusions"), Loc("Page_Exclusions_Summary", "Take features away from weapons and keywords."), "", {} });
                Result.push_back({ "weapon-in-hand", Loc("Common_WeaponInHand", "Weapon in hand"), Loc("Page_WeaponInHand_Summary", "Information about the equipped weapon."), "", {} });
                Result.push_back({ "animation-replacer", Loc("Page_AnimationReplacer", "Animation Replacer"), Loc("Page_AnimationReplacer_Summary", "Animation rules and clips."), "", {} });
                Result.push_back({ "log", Loc("Page_Log", "Log"), Loc("Page_Log_Summary", "MWB.log as it is written, with search."), "", {} });
                Result.push_back({ "home", Loc("Page_Home", "Home"), Loc("Page_Home_Summary", "Version, runtime and links."), "", {} });
                Result.push_back({ "features", Loc("Page_Features", "Features"), Loc("Page_Features_Summary", "Everything Modern Weapon Behavior does."), "", {} });
                Result.push_back({ "changelog", Loc("Page_Changelog", "Changelog"), Loc("Page_Changelog_Summary", "What changed in each version."), "", {} });
                return Result;
            }();
            return All;
        }

        void Reset(const PageText& Page)
        {
            for (const auto& Group : Page.Groups)
                for (const auto& Row : Group.Options)
                    Settings::SetNumber(Row.Which, Settings::DefaultNumber(Row.Which));
        }

        void ResetAll()
        {
            for (const auto& Page : Pages()) Reset(Page);
            Settings::Save();
        }

        void DrawRow(const OptionText& Row, std::string_view Jump)
        {
            const auto& Label = Tr(Row.Label);
            const auto Which = Row.Which;
            ImGui::PushID(Row.ID);
            if (Label == Jump) ImGui::SetScrollFromPosY(ImGui::GetCursorPosY(), 0.2f);
            ImGui::BeginDisabled(Row.Parent && !Settings::GetToggle(*Row.Parent));
            if (Settings::IsToggle(Which))
            {
                const bool On = Settings::GetToggle(Which);
                if (W::Switch(Label.c_str(), On))
                {
                    Settings::SetToggle(Which, !On);
                    Committed(Which);
                }
            }
            else
            {
                auto Value = Settings::GetNumber(Which);
                const auto Limits = Settings::NumberRange(Which);
                ImGui::TextUnformatted(Label.c_str());
                if (W::SliderFloat("##value", Value, Limits.Minimum, Limits.Maximum, Settings::WholeNumber(Which) ? "%.0f" : "%.2f"))
                    Settings::SetNumber(Which, std::round(Value * 20.0f) / 20.0f);
                if (ImGui::IsItemDeactivatedAfterEdit()) Committed(Which);
            }
            if (std::abs(Settings::GetNumber(Which) - Settings::DefaultNumber(Which)) > 0.001f)
            {
                if (Settings::IsToggle(Which)) ImGui::SameLine();
                if (W::Button(Tr("Reset_Item", "Reset").c_str()))
                {
                    Settings::SetNumber(Which, Settings::DefaultNumber(Which));
                    Committed(Which);
                }
            }
            DrawMuted(Host(), Tr(Row.Description));
            ImGui::EndDisabled();
            if (Which == Option::FireModeSwitch && !Settings::FireModeSwitchPending())
                ui::DrawStyledText(Host(), Tr("Next_Launch", "Takes effect on the next launch."), { .tone = dmui::TextTone::kWarning, .wrapped = true });
            ImGui::Spacing();
            ImGui::PopID();
        }

        struct Menu final : fusionui::Client
        {
            const PageText* Selected{};
            std::string Header;
            bool Searching{};

            void SelectPage(const PageText& Page)
            {
                Selected = &Page;
                Header = fusionui::SettingsSearch();
                Searching = false;
            }

            void DrawSettingsNavigation(const fusionui::FrameContext&) override
            {
                const auto* Current = Selected ? Selected : &Pages().front();
                for (const auto& Page : Pages())
                {
                    ImGui::PushID(Page.ID);
                    if (W::NavigationItem("##page", Tr(Page.Label).c_str(), nullptr, !Searching && Current == &Page))
                        SelectPage(Page);
                    ImGui::PopID();
                }
            }

            void Index()
            {
                std::vector<fusionui::SettingsEntry> Entries;
                for (const auto& Page : Pages())
                {
                    Entries.push_back({ Tr(Page.Label), Tr("Title", ClientName), Tr(Page.Summary), Page.ID });
                    for (const auto& Group : Page.Groups)
                        for (const auto& Row : Group.Options)
                            Entries.push_back({ Tr(Row.Label), Tr(Group.Label), Tr(Row.Description), Page.ID });
                    if (Page.ID == "hotkeys"sv)
                        for (const auto& Key : Actions)
                            Entries.push_back({ Tr(Key.Label), Tr(Page.Label), {}, Page.ID });
                }
                fusionui::SetSettingsIndex(*this, Entries);
            }

            void Draw(const fusionui::FrameContext&) override
            {
                if (RefreshLanguage()) Index();
                // Opening a page leaves the shared search text intact until the next edit.
                if (const auto Query = fusionui::SettingsSearch(); Query != Header)
                {
                    Header = Query;
                    Searching = !Query.empty();
                }
                const auto Jump = fusionui::TakeSettingsJump(*this);
                if (!Selected) Selected = &Pages().front();
                if (Jump)
                    for (const auto& Page : Pages())
                        if (Page.ID == Jump->page) SelectPage(Page);

                W::Title(Searching ? Tr("Title", ClientName) : Tr(Selected->Label));
                if (!Searching && !Selected->Groups.empty())
                {
                    ImGui::SameLine();
                    if (W::Button(Tr("Reset_Page", "Reset page").c_str()))
                    {
                        Reset(*Selected);
                        Settings::Save();
                    }
                }
                if (Settings::FireModeSwitchPending())
                    ui::DrawStyledText(Host(), Tr("Toast_FireModeRestart", "Fire mode switch changes the next time you start the game."), { .tone = dmui::TextTone::kWarning, .wrapped = true });
                ImGui::Separator();
                const auto Label = Jump ? Jump->label : std::string{};
                if (ImGui::BeginChild(Searching ? "##MWBsearch" : Selected->ID, {}, ImGuiChildFlags_NavFlattened))
                {
                    for (const auto& Page : Pages())
                    {
                        if (!Searching && Selected != &Page) continue;
                        ImGui::PushID(Page.ID);
                        const bool All = !Searching || fusionui::SettingsMatches(Tr(Page.Label), Tr(Page.Summary));
                        for (const auto& Group : Page.Groups)
                        {
                            bool Started = false;
                            for (const auto& Row : Group.Options)
                            {
                                if (!All && !fusionui::SettingsMatches(Tr(Group.Label)) && !fusionui::SettingsMatches(Tr(Row.Label), Tr(Row.Description))) continue;
                                if (!Started && (Searching || Tr(Group.Label) != Tr(Page.Label))) W::Heading(Tr(Group.Label));
                                Started = true;
                                DrawRow(Row, Label);
                            }
                        }
                        const std::string_view ID{ Page.ID };
                        if (ID == "hotkeys")
                        {
                            if (All) DrawMuted(Host(), Tr(Page.Summary));
                            for (const auto& Key : Actions)
                            {
                                if (!All && !fusionui::SettingsMatches(Tr(Key.Label))) continue;
                                ImGui::PushID(Key.ID);
                                Keys::HotkeyEditor(Provider, Key.ID);
                                ImGui::SameLine();
                                ImGui::TextUnformatted(Tr(Key.Label).c_str());
                                if (Tr(Key.Label) == Label) ImGui::SetScrollHereY();
                                ImGui::PopID();
                            }
                        }
                        else if (All && Page.Groups.empty())
                        {
                            if (ID == "home") DrawHome();
                            if (ID == "features") DrawFeatures(Host());
                            if (ID == "changelog") DrawChangelog(Host());
                            if (ID == "weapon-in-hand") DrawWeapon(Host());
                            if (ID == "exclusions") DrawExclusions(Host());
                            if (ID == "animation-replacer") DrawReplacer(Host());
                            if (ID == "log") DrawLog(Host());
                        }
                        ImGui::PopID();
                    }
                }
                ImGui::EndChild();
            }
        } SettingsMenu;

        struct DebugOverlay final : fusionui::Client
        {
            void Draw(const fusionui::FrameContext& Frame) override
            {
                ImGui::SetNextWindowPos({ Frame.width - 20, 20 }, ImGuiCond_Always, { 1, 0 });
                ImGui::SetNextWindowSizeConstraints({ 300, 0 }, { Frame.width * 0.45f, Frame.height * 0.9f });
                if (ImGui::Begin("##MWBTrace", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_AlwaysAutoResize))
                    DrawOverlay(Host());
                ImGui::End();
            }
        } Trace;
    }

    bool Overlay(bool Show)
    {
        if (Show) return fusionui::Open(Trace);
        fusionui::Close(Trace);
        return true;
    }

    void ReleaseAmmo()
    {
        const int Key = std::exchange(AmmoKey, 0);
        const auto* UI = RE::UI::GetSingleton();
        if (!UI || UI->GameIsPaused())
        {
            Hooks::ResetPendingOModHotkey();
            return;
        }
        Hooks::HandleAmmoSwitchWheelHotkey(false);
        if (AmmoSwitchWheel::IsOpen() && Settings::AmmoSwitchWheelToggleMode()) ToggleKey = Key;
    }

    void ReleaseLean(int Code)
    {
        for (const auto& Key : Actions)
        {
            if (Key.HeldCode && *Key.HeldCode && (Code == 0 || Code == *Key.HeldCode))
            {
                *Key.HeldCode = 0;
                Key.HeldAction(false);
            }
        }
    }

    void Update()
    {
        if (!Active) return;
        if (RefreshLanguage()) SettingsMenu.Index();
        // A modal Fusion wheel consumes the release before PlayerControls can see it.
        if (LeanLeftKey || LeanRightKey)
        {
            const auto* UI = RE::UI::GetSingleton();
            if (!UI || UI->GameIsPaused() || AmmoSwitchWheel::IsOpen() || UI->GetMenuOpen("LoadingMenu") || UI->GetMenuOpen("MainMenu"))
                ReleaseLean(0);
        }
        if (AmmoKey && !Held(AmmoKey)) ReleaseAmmo();
        if (!ToggleKey) return;
        if (!AmmoSwitchWheel::IsOpen()) ToggleKey = 0;
        else if (Held(ToggleKey))
        {
            ToggleKey = 0;
            Hooks::ResetPendingOModHotkey();
        }
    }

    void OnButton(const RE::ButtonEvent& Event)
    {
        if (!Active || (!Event.QJustPressed() && !Event.QReleased())) return;
        auto Code = static_cast<int>(Event.QIDCode());
        switch (Event.device.get())
        {
        case RE::INPUT_DEVICE::kKeyboard: break;
        case RE::INPUT_DEVICE::kMouse: Code += 256; break;
        case RE::INPUT_DEVICE::kGamepad: Code = Keys::FromGamepadMask(Event.QIDCode()); break;
        default: return;
        }
        if (Code <= 0) return;
        if (Event.QReleased())
        {
            ReleaseLean(Code);
            if (Code == AmmoKey) ReleaseAmmo();
            return;
        }
        if (Event.QDisabled() || Event.handled == RE::InputEvent::HANDLED_RESULT::kStop || AmmoSwitchWheel::IsOpen()) return;
        const auto* UI = RE::UI::GetSingleton();
        if (!UI || UI->GameIsPaused() || UI->GetMenuOpen("MainMenu") || UI->GetMenuOpen("LoadingMenu")) return;
        const auto* Controls = RE::ControlMap::GetSingleton();
        if (!Controls || Controls->byTextEntryCount != 0) return;
        const int Mods = Keys::HeldModifiers();
        for (const auto& Key : Actions)
        {
            const auto [Bound, Required] = Keys::CurrentHotkey(Provider, Key.ID);
            if (Bound != Code) continue;
            if (Code >= 266)
            {
                const auto HeldPad = Keys::HeldPadButton(Mods);
                if (Keys::HeldPadButton(Required) != (HeldPad == Code ? 0 : HeldPad)) continue;
            }
            else if (Required != (Mods & 7)) continue;
            if (Key.ID == AmmoAction) AmmoKey = Code;
            if (Key.HeldCode)
            {
                *Key.HeldCode = Code;
                Key.HeldAction(true);
            }
            else
                Key.Run();
        }
    }

    bool Install()
    {
        if (!Compatible()) return false;
        if (!fusionui::Register(SettingsMenu, { .name = "MWB.Settings", .settings = true, .settingsLabel = ClientName,
            .settingsCategory = "Fusion", .settingsVersion = "3.6", .settingsReset = ResetAll })) return false;
        Active = true;
        if (!fusionui::Register(Trace, { .name = "MWB.Trace", .modal = false }))
            REX::WARN("Fusion settings: cannot register debug overlay");
        for (const auto& Key : Actions)
        {
            const auto [Code, Mods] = InitialBinding(Key.ID);
            if (!Keys::RegisterHandledHotkey(Provider, ClientName, { Key.ID, Key.Label.English, Code, Mods },
                [Label = Key.Label](Keys::Binding& Binding) { Binding.label = Tr(Label); }))
                REX::WARN("Fusion settings: cannot register {}", Key.ID);
        }
        REX::INFO("Fusion settings: {} pages, {} hotkeys", Pages().size(), std::size(Actions));
        return true;
    }
}
