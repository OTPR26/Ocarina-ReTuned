void GraphicsSettingsPanel::Draw() {
    using RetunedFrontend::SettingsPage;
    enum class TopTab : int { General = 0, Graphics = 1, Audio = 2, Controls = 3, Gameplay = 4, Cheats = 5, Progress = 6, Mods = 7, Count = 8 };
    static constexpr std::array<const char*, 8> kTabLabels{{
        "General", "Graphics", "Audio", "Controls", "Gameplay", "Editor", "Progress", "Mods"
    }};
    static TopTab activeTab = TopTab::General;
    static std::array<int, 8> selectedRow{0, 0, 0, 0, 0, 0, 0, 0};

    RetunedFrontend::SettingsNav.HorizontalCategories = false;
    const bool mobile = RetunedFrontend::MobileSettingsPlatform();
    const bool touch = RetunedFrontend::TouchPlatform();
    const bool randomizer = RetunedFrontend::RandomizerMenu.Available();
    auto config = Ship::Context::GetRawInstance()->GetConfig();

    if (RetunedFrontend::RequestedSettingsPage >= 0) {
        const auto req = static_cast<SettingsPage>(RetunedFrontend::RequestedSettingsPage);
        if (req == SettingsPage::General) { activeTab = TopTab::General; selectedRow[0] = 0; }
        else if (req == SettingsPage::SaveFiles) { activeTab = TopTab::General; selectedRow[0] = 2; }
        else if (req == SettingsPage::SaveStates) { activeTab = TopTab::General; selectedRow[0] = 3; }
        else if (req == SettingsPage::About) { activeTab = TopTab::General; selectedRow[0] = 6; }
        else if (req == SettingsPage::Graphics) { activeTab = TopTab::Graphics; selectedRow[1] = 0; }
        else if (req == SettingsPage::Advanced) { activeTab = TopTab::Graphics; selectedRow[1] = 8; }
        else if (req == SettingsPage::Audio) { activeTab = TopTab::Audio; selectedRow[2] = 0; }
        else if (req == SettingsPage::Controls) { activeTab = TopTab::Controls; selectedRow[3] = 0; }
        else if (req == SettingsPage::Touch) { activeTab = TopTab::Controls; selectedRow[3] = 5; }
        else if (req == SettingsPage::Hud) { activeTab = TopTab::Gameplay; selectedRow[4] = 0; }
        else if (req == SettingsPage::QualityOfLife) { activeTab = TopTab::Gameplay; selectedRow[4] = 2; }
        else if (req == SettingsPage::Randomizer) { activeTab = TopTab::Gameplay; selectedRow[4] = 3; }
        else if (req == SettingsPage::Cheats) { activeTab = TopTab::Cheats; selectedRow[5] = 0; }
        else if (req == SettingsPage::Progress) { activeTab = TopTab::Progress; selectedRow[6] = 0; }
        else if (req == SettingsPage::Mods) { activeTab = TopTab::Mods; selectedRow[7] = 0; }
        RetunedFrontend::RequestedSettingsPage = -1;
    }

    const bool popupOpen = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    if (!popupOpen && !ImGui::IsAnyItemActive()) {
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false)) {
            activeTab = static_cast<TopTab>((int(activeTab) + int(TopTab::Count) - 1) % int(TopTab::Count));
            RetunedFrontend::SettingsNav.FocusCategories = true;
        } else if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false)) {
            activeTab = static_cast<TopTab>((int(activeTab) + 1) % int(TopTab::Count));
            RetunedFrontend::SettingsNav.FocusCategories = true;
        }
    }

    const float font = ImGui::GetFontSize();
    const float tabHeight = std::max(font * 2.65f, 50.f);

    // Outer rounded window container holding the top tab bar and two-panel split.
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    ImGui::BeginChild("##SettingsContainer", ImVec2(0, 0), ImGuiChildFlags_Border, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    // Top flat tab bar.
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(.082f, .106f, .162f, .92f));
    ImGui::BeginChild("##TopTabBar", ImVec2(0, tabHeight), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const float tabW = std::max(44.f, ImGui::GetContentRegionAvail().x / float(kTabLabels.size()));
    for (int t = 0; t < int(TopTab::Count); ++t) {
        if (t > 0) ImGui::SameLine(0, 0);
        ImGui::PushID(100 + t);
        if (RetunedFrontend::TopTabButton(kTabLabels[t], int(activeTab) == t, tabW, tabHeight)) {
            activeTab = static_cast<TopTab>(t);
            RetunedFrontend::SettingsNav.FocusCategories = true;
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    // Subtle divider under tab bar.
    {
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x;
        draw->AddLine(p, ImVec2(p.x + w, p.y), IM_COL32(96, 134, 186, 135), 1.5f);
        ImGui::Dummy(ImVec2(0, 1.5f));
    }

    const float totalW = ImGui::GetContentRegionAvail().x;
    const float leftW = std::clamp(totalW * 0.42f, font * 15.f, font * 26.f);
    const float panePadX = std::max(26.f, font * 1.35f);
    const float panePadY = std::max(22.f, font * 1.15f);
    const float barGap = std::max(10.f, font * 0.52f);

    static int prevTab = -1, prevRow = -1;
    int& row = selectedRow[int(activeTab)];
    float selectedBarY = 0.f;

    auto drawTabs = [&](const char* label) {
        for (const auto& tab : SnapshotPanelTabs()) {
            if (std::string_view(tab->Label()) == label) {
                ImGui::PushID(tab->Label());
                tab->Draw();
                ImGui::PopID();
            }
        }
    };

    // Helper for Left Panel option bars (focus updates right panel live; click/A enters right panel).
    auto leftBar = [&](int id, const char* key, const char* value, bool accent = false, bool toggleInPlace = false) -> bool {
        char buf[48];
        std::snprintf(buf, sizeof(buf), "##LBar_%d_%d", int(activeTab), id);
        bool focused = false;
        const bool isSelected = (row == id);
        const bool pressed = RetunedFrontend::OptionBar(buf, key, value, isSelected, accent, &focused);
        if (focused && !isSelected) row = id;
        if (isSelected || focused || pressed) {
            RetunedFrontend::SettingsNav.SelectedCategory = ImGui::GetItemID();
            selectedBarY = ImGui::GetItemRectMin().y - ImGui::GetWindowPos().y + font;
        }
        if (pressed) {
            row = id;
            if (!toggleInPlace) RetunedFrontend::SettingsNav.ActivateCategory(ImGui::GetItemID());
        }
        return pressed;
    };

    // Helper for Left Panel inline toggle bars (OFF | ON right on the left bar; right panel shows description).
    auto leftToggleBar = [&](int id, const char* key, bool value, bool disabled = false) -> bool {
        char buf[48];
        std::snprintf(buf, sizeof(buf), "##LBar_%d_%d", int(activeTab), id);
        bool focused = false;
        const bool isSelected = (row == id);
        const bool pressed = RetunedFrontend::OptionToggleBar(buf, key, value, isSelected, &focused, disabled);
        if (focused && !isSelected) row = id;
        if (isSelected || focused || pressed) {
            RetunedFrontend::SettingsNav.SelectedCategory = ImGui::GetItemID();
            selectedBarY = ImGui::GetItemRectMin().y - ImGui::GetWindowPos().y + font;
        }
        if (pressed) row = id;
        return pressed;
    };

    // ---------------- LEFT PANEL (Option Bars) ----------------
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(panePadX, panePadY));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(barGap, barGap));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(.048f, .064f, .104f, .96f));
    ImGui::BeginChild("##LeftPane", ImVec2(leftW, 0), ImGuiChildFlags_AlwaysUseWindowPadding);

    switch (activeTab) {
      case TopTab::General: {
        char scaleVal[24];
        std::snprintf(scaleVal, sizeof(scaleVal), "%.0f%%", RetunedFrontend::MenuSize * 100.f);
        RetunedFrontend::SectionHeading("INTERFACE", true);
        leftBar(0, "Menu size", scaleVal, std::abs(RetunedFrontend::MenuSize - 1.f) > 0.01f);
        leftBar(1, "Language", ">");

        RetunedFrontend::SectionHeading("SAVES");
#ifdef __ANDROID__
        leftBar(2, "Save files", ">");
#endif
        leftBar(3, "Save states", ">");
#ifdef __APPLE__
        const bool cloudAvail = RetunedSaveSyncAvailable();
        const bool cloudOn = cloudAvail && RetunedSaveSyncEnabled();
        if (leftToggleBar(4, "iCloud saves", cloudOn, !cloudAvail)) RetunedSaveSyncSetEnabled(!cloudOn);
#endif
        RetunedFrontend::SectionHeading("SYSTEM");
        leftBar(5, "Game preparation", ">");
        leftBar(6, "About", RetunedFrontend::PreviewVersion);
        if (row == 2) {
#ifndef __ANDROID__
            row = 3;
#endif
        }
        if (row == 4) {
#ifndef __APPLE__
            row = 5;
#endif
        }
        break;
      }

      case TopTab::Graphics: {
        RetunedFrontend::SectionHeading("DUAL SCREEN", true);
        leftBar(0, "Dual-screen display", ">");

        RetunedFrontend::SectionHeading("DISPLAY & PERFORMANCE");
#ifdef RETUNED_SWITCH_DEKO
        leftBar(2, "Frame rate & motion", ">");
        leftBar(4, "Camera distance", ">");
        RetunedFrontend::SectionHeading("VISUALS");
        leftBar(6, "Custom textures", ">");
#else
        if (!mobile) leftBar(1, "Quality preset", ">");
        leftBar(2, "Frame rate & motion", ">");
        leftBar(3, "Display & resolution", ">");
        leftBar(4, "Camera distance", ">");
        leftBar(5, "Anti-aliasing", ">");

        RetunedFrontend::SectionHeading("VISUALS");
        leftBar(6, "Custom textures", ">");
        leftBar(7, "Lighting", ">");
        if (RetunedFrontend::CategoryVisible(SettingsPage::Advanced, mobile, touch, randomizer))
            leftBar(8, "Grass & materials", ">");
#ifdef __ANDROID__
        RetunedFrontend::SectionHeading("DRIVER");
        leftBar(9, "Graphics driver", ">");
#endif
#endif
        break;
      }

      case TopTab::Audio: {
        bool muted = Retuned::OutputMuted.load();
        char volVal[24];
        std::snprintf(volVal, sizeof(volVal), "%.0f%%", Retuned::OutputVolume.load() * 100.f);
        RetunedFrontend::SectionHeading("OUTPUT", true);
        if (leftToggleBar(0, "Mute audio", muted)) {
            muted = !muted;
            Retuned::OutputMuted = muted;
            config->SetBool("Audio.Muted", muted);
            config->Save();
        }
        leftBar(1, "Volume", volVal, std::abs(Retuned::OutputVolume.load() - 1.f) > 0.01f);
        break;
      }

      case TopTab::Controls: {
        RetunedFrontend::SectionHeading("CONTROLLER", true);
        leftBar(0, "Button bindings", ">");
        leftBar(1, "Gyro & aiming", ">");
        leftBar(2, "Devices & calibration", ">");
        leftBar(3, "Control presets", ">");
        RetunedFrontend::SectionHeading("GAMEPLAY");
        leftBar(4, "Game control options", ">");
        if (touch) {
            RetunedFrontend::SectionHeading("TOUCH");
            const bool touchOn = RetunedFrontend::TouchEnabled.load();
            leftBar(5, "Touch controls", touchOn ? "On" : "Off", touchOn);
        } else if (row == 5) {
            row = 0;
        }
        break;
      }

      case TopTab::Gameplay: {
        const std::string dlgWeight = config->GetString("Interface.DialogueFontWeight", "bold");
        RetunedFrontend::SectionHeading("HUD & TEXT", true);
        leftBar(0, "HUD layout & size", ">");
        leftBar(1, "Dialogue font", dlgWeight == "regular" ? "Regular" : "Bold");
        RetunedFrontend::SectionHeading("ENHANCEMENTS");
        leftBar(2, "Quality of life", ">");
        if (randomizer) {
            RetunedFrontend::SectionHeading("MODES");
            leftBar(3, "Randomizer", ">");
        } else if (row == 3) {
            row = 0;
        }
        break;
      }

      case TopTab::Cheats: {
        const int activeCheats = RetunedFrontend::ActiveLiveCheatsCount();
        char cheatVal[24];
        if (activeCheats > 0) std::snprintf(cheatVal, sizeof(cheatVal), "%d active", activeCheats);
        else std::snprintf(cheatVal, sizeof(cheatVal), "Off");
        RetunedFrontend::SectionHeading("LIVE CHEATS", true);
        leftBar(0, "Gameplay cheats", cheatVal, activeCheats > 0);
        RetunedFrontend::SectionHeading("SAVE EDITOR");
        leftBar(1, "Stats & meters", ">");
        leftBar(2, "Inventory & bottles", ">");
        leftBar(3, "Equipment & upgrades", ">");
        leftBar(4, "Quest & dungeons", ">");
        RetunedFrontend::SectionHeading("UTILITIES");
        leftBar(5, "Warp & position", ">");
        break;
      }

      case TopTab::Progress: {
        RetunedFrontend::SaveEditorSnapshot snap;
        {
            std::lock_guard lock(RetunedFrontend::SaveEditor.Mutex);
            snap = RetunedFrontend::SaveEditor.Snapshot;
        }
        const auto prog = RetunedFrontend::ComputeSaveProgress(snap);
        char pctVal[24], questVal[24], songVal[24], invVal[24], eqVal[24], colVal[24];
        if (snap.Ready) {
            int stones = 0, meds = 0, songs = 0, inv = 0, eq = 0;
            for (const auto& s : RetunedFrontend::SaveSpiritualStones) if (snap.QuestItems & (1u << s.Bit)) ++stones;
            for (const auto& m : RetunedFrontend::SaveMedallions) if (snap.QuestItems & (1u << m.Bit)) ++meds;
            for (const auto& s : RetunedFrontend::SaveSongs) if (snap.QuestItems & (1u << s.Bit)) ++songs;
            for (const auto& sp : RetunedFrontend::SaveInventorySpecs) if (snap.Items[sp.Slot] != 0xFF) ++inv;
            for (const auto& e : RetunedFrontend::SaveEquipmentBits) if (snap.Equipment & (1u << e.Bit)) ++eq;
            std::snprintf(pctVal, sizeof(pctVal), "%d%%", prog.Percent);
            std::snprintf(questVal, sizeof(questVal), "%d / 9", stones + meds);
            std::snprintf(songVal, sizeof(songVal), "%d / 12", songs);
            std::snprintf(invVal, sizeof(invVal), "%d / %d", inv, int(RetunedFrontend::SaveInventorySpecs.size()));
            std::snprintf(eqVal, sizeof(eqVal), "%d / %d", eq, int(RetunedFrontend::SaveEquipmentBits.size()));
            std::snprintf(colVal, sizeof(colVal), "%d / 100", int(snap.Skulltulas));
        } else {
            std::snprintf(pctVal, sizeof(pctVal), "--");
            std::snprintf(questVal, sizeof(questVal), "--");
            std::snprintf(songVal, sizeof(songVal), "--");
            std::snprintf(invVal, sizeof(invVal), "--");
            std::snprintf(eqVal, sizeof(eqVal), "--");
            std::snprintf(colVal, sizeof(colVal), "--");
        }
        auto progLeftBar = [&](int id, const char* key, const char* value, bool accent = false) {
            char buf[48];
            std::snprintf(buf, sizeof(buf), "##LBar_%d_%d", int(activeTab), id);
            bool focused = false;
            const bool isSelected = (row == id);
            const bool pressed = RetunedFrontend::ProgressLeftOptionBar(
                buf, key, value, RetunedFrontend::ProgressSectionIconRect(id), isSelected, accent, &focused);
            if (focused && !isSelected) row = id;
            if (isSelected || focused || pressed) {
                RetunedFrontend::SettingsNav.SelectedCategory = ImGui::GetItemID();
                selectedBarY = ImGui::GetItemRectMin().y - ImGui::GetWindowPos().y + font;
            }
            if (pressed) {
                row = id;
                RetunedFrontend::SettingsNav.ActivateCategory(ImGui::GetItemID());
            }
        };
        RetunedFrontend::SectionHeading("COMPLETION", true);
        progLeftBar(0, "Overall completion", pctVal, snap.Ready && prog.Percent > 0);
        progLeftBar(1, "Stones & medallions", questVal);
        progLeftBar(2, "Ocarina songs", songVal);
        progLeftBar(3, "Inventory", invVal);
        progLeftBar(4, "Equipment", eqVal);
        progLeftBar(5, "Collectibles", colVal);
        break;
      }

      case TopTab::Mods: {
        RetunedFrontend::SectionHeading("APPEARANCE", true);
        leftBar(0, "Models", ">");
        break;
      }

      default: break;
    }

    RetunedFrontend::SettingsNav.CategoriesDrawn(selectedBarY);
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);

    // Vertical divider between Left Panel and Right Panel.
    ImGui::SameLine(0, 0);
    {
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float h = ImGui::GetContentRegionAvail().y;
        draw->AddLine(p, ImVec2(p.x, p.y + h), IM_COL32(96, 134, 186, 115), 1.0f);
        ImGui::Dummy(ImVec2(1.f, 0));
    }
    ImGui::SameLine(0, 0);

    // ---------------- RIGHT PANEL (Settings Detail Pane) ----------------
    if (prevTab != int(activeTab) || prevRow != row) {
        ImGui::SetNextWindowScroll(ImVec2(0, 0));
        prevTab = int(activeTab);
        prevRow = row;
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(panePadX * 1.2f, panePadY));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(barGap, barGap * 1.1f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(.058f, .078f, .125f, .96f));
    ImGui::BeginChild("##RightPane", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
    RetunedFrontend::SettingsNav.PageBegun();
    ImGui::PushItemWidth(std::min(ImGui::GetContentRegionAvail().x * 0.50f, font * 16.f));

    auto drawStandalonePage = [&](SettingsPage page) {
        switch (page) {
      case SettingsPage::Mods:
#ifdef __ANDROID__
        RetunedFrontend::DrawAndroidMods();
#else
        if(RetunedFrontend::RequestPlayerModels) {
          ImGui::TextWrapped("Import a player-model PAK for child or adult Link, or restore Original Link.");
          ImGui::BeginDisabled(!RetunedFrontend::StartupVisible);
          if(ImGui::Button("PAK Importer"))RetunedFrontend::RequestPlayerModels();
          ImGui::EndDisabled();
          if(!RetunedFrontend::StartupVisible)ImGui::TextWrapped("Save your game and reopen the app to change models before gameplay.");
        } else {
          ImGui::TextWrapped("Choose child and adult player-model PAKs in desktop game preparation, then install or copy the prepared game to this device.");
        }
#endif
        break;
      case SettingsPage::About:
        ImGui::TextUnformatted("Ocarina ReTuned");
        ImGui::TextDisabled("%s", RetunedFrontend::PreviewVersion);
        ImGui::Spacing();
        ImGui::TextWrapped("Based on TriAevum by coccofresco.");
        ImGui::Spacing();
        if(ImGui::Button("Error report"))RetunedFrontend::OpenStartupReport();
#if !defined(__ANDROID__)
        if(RetunedFrontend::ReportRequested) {
            ImGui::OpenPopup("Settings error report");
            RetunedFrontend::ReportRequested=false;
        }
        if(ImGui::BeginPopupModal("Settings error report",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
            const auto* text=RetunedFrontend::ReportText.empty()?"No error report has been captured.":RetunedFrontend::ReportText.c_str();
            ImGui::BeginChild("SettingsReportDetails",{std::min(ImGui::GetIO().DisplaySize.x*.75f,font*36),std::min(ImGui::GetIO().DisplaySize.y*.6f,font*20)},true);
            ImGui::TextWrapped("%s",text);
            ImGui::EndChild();
#if !defined(__SWITCH__) && !(defined(__APPLE__) && TARGET_OS_TV)
            if(ImGui::Button("Copy"))ImGui::SetClipboardText(text);
            ImGui::SameLine();
#endif
            if(ImGui::Button("Close")||ImGui::IsKeyPressed(ImGuiKey_Escape,false)||ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight,false))ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
#endif
        break;
      default: break;
        }
    };

    switch (activeTab) {
      case TopTab::General: {
        if (row == 0) {
            RetunedFrontend::DetailHeader("Menu size", "Scales the settings interface relative to display height without changing gameplay HUD.");
            float pct = RetunedFrontend::MenuSize * 100.f;
            bool deactivated = false;
            if (RetunedFrontend::SliderRow("##MenuScale", "Interface scale", &pct, 80.f, 125.f, "%.0f%%", &deactivated)) {
                RetunedFrontend::MenuSize = std::clamp(pct / 100.f, 0.8f, 1.25f);
            }
            if (deactivated) {
                config->SetFloat("Interface.Scale", RetunedFrontend::MenuSize);
                config->Save();
            }
        } else if (row == 1) {
            RetunedFrontend::DetailHeader("Language", "Choose the in-game language when supported by your prepared ROM.");
            drawTabs("Language");
        } else if (row == 2) {
            RetunedFrontend::DetailHeader("Save files", "Import, export, or back up your save files.");
#ifdef __ANDROID__
            RetunedFrontend::DrawAndroidSaveFiles();
#endif
        } else if (row == 3) {
            RetunedFrontend::DetailHeader("Save states", "Create and load instant save-state snapshots.");
            RetunedFrontend::DrawDualGameSave(RetunedFrontend::ProbeGuestDualActive.load(), !RetunedFrontend::StartupVisible);
            drawTabs("Save states");
        } else if (row == 4) {
            RetunedFrontend::DetailHeader("iCloud saves", "Sync game saves across your Apple devices. Graphics, controls, and texture folders stay local.");
#ifdef __APPLE__
            const bool cloudAvailable = RetunedSaveSyncAvailable();
            const bool cloudEnabled = cloudAvailable && RetunedSaveSyncEnabled();
            char cloudStatus[384]; RetunedSaveSyncStatus(cloudStatus, sizeof(cloudStatus));
            ImGui::TextWrapped("%s", cloudStatus);
            if (cloudAvailable && cloudEnabled && ImGui::Button("Sync now")) RetunedSaveSyncRequest();
            if (cloudAvailable && RetunedSaveSyncConflict()) {
                ImGui::TextWrapped("Your devices have different progress. Previous saves are backed up before replacement.");
                ImGui::BeginDisabled(!RetunedFrontend::StartupVisible);
                if (ImGui::Button("Use this device's saves")) RetunedSaveSyncResolve(false);
                if (ImGui::Button("Use iCloud saves")) RetunedSaveSyncResolve(true);
                ImGui::EndDisabled();
                if (!RetunedFrontend::StartupVisible) ImGui::TextWrapped("Restart to the app startup screen to choose saves safely.");
            }
#endif
        } else if (row == 5) {
            RetunedFrontend::DetailHeader("Game preparation", "Update or rebuild your prepared game data while preserving saves, settings, and textures.");
#ifdef __ANDROID__
            RetunedFrontend::DrawAndroidRomPreparation();
#endif
            if (RetunedFrontend::RequestGamePreparation) {
                ImGui::BeginDisabled(!RetunedFrontend::StartupVisible);
                if (ImGui::Button("Update game preparation")) RetunedFrontend::RequestGamePreparation();
                ImGui::EndDisabled();
                if (!RetunedFrontend::StartupVisible)
                    ImGui::TextWrapped("Save your game and reopen the app, then choose this option before starting gameplay.");
            }
#if defined(_WIN32)
            if (RetunedFrontend::RequestPortableMode) {
                ImGui::Spacing();
                RetunedFrontend::SectionHeading("PORTABLE MODE");
                if (RetunedFrontend::PortableModeActive) {
                    ImGui::TextWrapped("Portable mode is on. Game data is stored in the user folder beside the app.");
                } else {
                    ImGui::TextWrapped("Copy saves, settings, and prepared game data to a user folder beside the app.");
                    ImGui::BeginDisabled(!RetunedFrontend::StartupVisible);
                    if (ImGui::Button("Enable portable mode...")) ImGui::OpenPopup("Enable portable mode?");
                    ImGui::EndDisabled();
                    if (ImGui::BeginPopupModal("Enable portable mode?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                        ImGui::TextUnformatted("The app will close, copy and verify your data, then reopen.");
                        if (ImGui::Button("Copy data and restart")) { ImGui::CloseCurrentPopup(); RetunedFrontend::RequestPortableMode(); }
                        ImGui::SameLine();
                        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
                        ImGui::EndPopup();
                    }
                }
            }
#endif
        } else {
            RetunedFrontend::DetailHeader("About", "Version information and diagnostic reports.");
            drawStandalonePage(SettingsPage::About);
        }
        break;
      }

      case TopTab::Graphics: {
        if (row == 0) {
            RetunedFrontend::DetailHeader("Dual-screen display", "Configure single-screen vs dual-screen presentation and lower-display controls.");
            RetunedFrontend::DrawPlatformDisplaySettings(config,RetunedFrontend::Toggle);
        } else if (row == 1) {
            RetunedFrontend::DetailHeader("Quality preset", "Choose an overall graphics quality preset.");
#ifndef RETUNED_SWITCH_DEKO
            if (!mobile) DrawPresetSelector();
#endif
        } else if (row == 2) {
            RetunedFrontend::DetailHeader("Frame rate & motion", "Configure frame rate interpolation and motion smoothness.");
            DrawSettingsSections({&GraphicsSettingsPanel::DrawMotionSettings});
#ifdef RETUNED_SWITCH_DEKO
            ImGui::Spacing();
            ImGui::TextWrapped("Switch output: 1280 x 720. Desktop effects and display modes are unavailable.");
#endif
        } else if (row == 3) {
            RetunedFrontend::DetailHeader("Display & resolution", "Adjust internal resolution, presentation scale, and display mode.");
#ifndef RETUNED_SWITCH_DEKO
            DrawSettingsSections({&GraphicsSettingsPanel::DrawDisplaySettings});
#endif
        } else if (row == 4) {
            RetunedFrontend::DetailHeader("Camera distance", "Adjust the third-person exploration camera distance.");
            drawTabs("Camera");
        } else if (row == 5) {
            RetunedFrontend::DetailHeader("Anti-aliasing", "Smooth jagged edges using MSAA and filtering.");
#ifndef RETUNED_SWITCH_DEKO
            DrawSettingsSections({&GraphicsSettingsPanel::DrawAntialiasingSettings});
#endif
        } else if (row == 6) {
            RetunedFrontend::DetailHeader("Custom textures", "Manage HD texture packs and custom texture loading.");
            DrawTextureSettings();
        } else if (row == 7) {
            RetunedFrontend::DetailHeader("Lighting", "Tune scene lighting and atmospheric effects.");
#ifndef RETUNED_SWITCH_DEKO
            std::vector<std::shared_ptr<GraphicsSettingsPanelTab>> lighting;
            for (const auto& tab : SnapshotPanelTabs())
                if (tab->Group() && std::string_view(tab->Group()) == kLightingSettingsGroup) lighting.push_back(tab);
            DrawLightingTab(lighting);
#endif
        } else if (row == 8) {
            RetunedFrontend::DetailHeader("Grass & materials", "Fine-tune grass rendering and material shaders.");
#ifndef RETUNED_SWITCH_DEKO
            DrawGrassSettings();
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
            DrawMaterialsTab();
#endif
        } else if (row == 9) {
            RetunedFrontend::DetailHeader("Graphics driver", "Select a custom Vulkan graphics driver.");
#ifdef __ANDROID__
            RetunedFrontend::DrawAndroidGraphicsDriver();
#endif
        }
        break;
      }

      case TopTab::Audio: {
        if (row == 0) {
            RetunedFrontend::DetailHeader("Mute audio", "Silences all game sound while leaving your system volume unchanged.");
            const bool muted = Retuned::OutputMuted.load();
            ImGui::PushStyleColor(ImGuiCol_Text, muted ? ImVec4(.44f, .89f, .66f, 1.f) : ImVec4(.72f, .78f, .88f, .95f));
            ImGui::TextWrapped("%s", muted
                ? "Game audio is currently muted. Toggle the switch on the left to restore sound."
                : "Game audio is currently active. Toggle the switch on the left to mute.");
            ImGui::PopStyleColor();
        } else {
            RetunedFrontend::DetailHeader("Volume", "Controls all game sound from 0% to 100%. Your device volume remains separate.");
            float volume = Retuned::OutputVolume.load() * 100.f;
            bool deactivated = false;
            if (RetunedFrontend::SliderRow("##AudioVolume", "Game volume", &volume, 0.f, 100.f, "%.0f%%", &deactivated)) {
                Retuned::OutputVolume = std::clamp(volume / 100.f, 0.f, 1.f);
            }
            if (deactivated) {
                config->SetFloat("Audio.Volume", Retuned::OutputVolume.load());
                config->Save();
            }
        }
        break;
      }

      case TopTab::Controls: {
        if (row == 0) {
            RetunedFrontend::ActiveControlsSection = 0;
            RetunedFrontend::DetailHeader("Button bindings", "Select a binding, then press the button or key to assign it.");
            drawTabs("Controls");
        } else if (row == 1) {
            RetunedFrontend::ActiveControlsSection = 1;
            RetunedFrontend::DetailHeader("Gyro & aiming", "Configure motion aiming, gyro sensor priority, and aim sensitivity.");
#if defined(__ANDROID__) || (defined(__APPLE__) && TARGET_OS_IOS && !TARGET_OS_TV)
            int motionMode = RetunedFrontend::MobileMotionSourceMode.load();
            static constexpr const char* kMotionLabels[3]{
                "Automatic (Controller, then device)",
                "Controller only",
                "Device only"
            };
            ImGui::TextUnformatted("Motion sensor");
            ImGui::SetNextItemWidth(-1.f);
            if (ImGui::Combo("##MobMotionSource", &motionMode, kMotionLabels, 3)) {
                RetunedFrontend::MobileMotionSourceMode.store(motionMode);
                config->SetInt("Controls.MobileMotionSource", motionMode);
                config->Save();
            }
            const int activeKind = RetunedFrontend::ActiveMotionSensorKind.load();
            const char* activeLabel = activeKind == 1 ? "Connected controller"
                                    : activeKind == 2 ? "Built-in device sensor"
                                    : "None detected";
            ImGui::PushStyleColor(ImGuiCol_Text, activeKind != 0 ? ImVec4(.44f, .89f, .66f, 1.f) : ImVec4(.72f, .78f, .88f, .95f));
            ImGui::TextWrapped("Active motion sensor: %s", activeLabel);
            ImGui::PopStyleColor();
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::TextWrapped("Automatic prefers a connected controller's gyro and falls back to your device's built-in gyro. Choose Controller only when docked or on a stand, or Device only to ignore controller motion.");
            ImGui::PopStyleColor();
            ImGui::Spacing();
#endif
            drawTabs("Controls");
        } else if (row == 2) {
            RetunedFrontend::ActiveControlsSection = 2;
            RetunedFrontend::DetailHeader("Devices & calibration", "Choose active controllers and calibrate analog stick deadzones.");
            drawTabs("Controls");
        } else if (row == 3) {
            RetunedFrontend::ActiveControlsSection = 3;
            RetunedFrontend::DetailHeader("Control presets", "Switch between built-in control profiles or reset custom bindings.");
            drawTabs("Controls");
        } else if (row == 4) {
            RetunedFrontend::DetailHeader("Game control options", "Configure targeting mode, camera inversion, and motion aiming.");
            drawTabs("Reframed controls");
        } else if (row == 5 && touch) {
            RetunedFrontend::DetailHeader("Touch controls", "Adjust on-screen touch layout, opacity, scale, and item icons.");
            RetunedFrontend::DrawTouchSettings();
        }
        break;
      }

      case TopTab::Gameplay: {
        if (row == 0) {
            RetunedFrontend::DetailHeader("HUD layout & size", "Choose the HUD preset and adjust gameplay icon scaling.");
            drawTabs("HUD");
        } else if (row == 1) {
            RetunedFrontend::DetailHeader("Dialogue font", "Choose Regular or Bold for dialogue text. Applies after restarting the app.");
            int weight = config->GetString("Interface.DialogueFontWeight", "bold") == "regular" ? 0 : 1;
            ImGui::BeginDisabled(!RetunedFrontend::DialogueFontChoicesAvailable);
            if (RetunedFrontend::ChoiceBar("##DlgFont_0", "Regular", weight == 0)) {
                config->SetString("Interface.DialogueFontWeight", "regular"); config->Save(); weight = 0;
            }
            if (RetunedFrontend::ChoiceBar("##DlgFont_1", "Bold", weight == 1)) {
                config->SetString("Interface.DialogueFontWeight", "bold"); config->Save(); weight = 1;
            }
            ImGui::EndDisabled();
            ImGui::Spacing();
            if (!RetunedFrontend::DialogueFontChoicesAvailable)
                ImGui::TextWrapped("Update game setup to enable both dialogue fonts.");
            else if (RetunedFrontend::ActiveDialogueFontWeight != (weight == 0 ? "regular" : "bold"))
                ImGui::TextWrapped("Restart the app to apply your dialogue font. Save your game first.");
            else
                ImGui::TextWrapped("Regular and Bold use the same sharp dialogue rendering.");
        } else if (row == 2) {
            RetunedFrontend::DetailHeader("Quality of life", "Tune Link's movement speed, roll physics, and manual jump.");
            drawTabs("Quality of life");
        } else if (row == 3 && randomizer) {
            RetunedFrontend::DetailHeader("Randomizer", "Configure and launch Randomizer seeds.");
            RetunedFrontend::DrawRandomizerSettings();
        }
        break;
      }

      case TopTab::Cheats: {
        static constexpr std::array<const char*, 6> kCheatTitles{{
            "Gameplay cheats", "Stats & meters", "Inventory & bottles",
            "Equipment & upgrades", "Quest & dungeons", "Warp & position"
        }};
        static constexpr std::array<const char*, 6> kCheatDescs{{
            "Toggle live gameplay cheats and challenge rules.",
            "Edit Link's hearts, magic, rupees, Skulltulas, and time of day.",
            "Grant or clear inventory items and bottle contents.",
            "Toggle swords, tunics, boots, shields, and capacity upgrades.",
            "Toggle Spiritual Stones, Medallions, Songs, and dungeon keys.",
            "Bookmark your position or warp directly to verified entrances."
        }};
        const int idx = std::clamp(row, 0, 5);
        RetunedFrontend::DetailHeader(kCheatTitles[idx], kCheatDescs[idx]);
        RetunedFrontend::DrawCheatsSectionByIndex(idx);
        break;
      }

      case TopTab::Progress: {
        static constexpr std::array<const char*, 6> kProgTitles{{
            "Overall completion", "Stones & medallions", "Ocarina songs",
            "Inventory", "Equipment", "Collectibles"
        }};
        const int idx = std::clamp(row, 0, 5);
        RetunedFrontend::DetailHeader(kProgTitles[idx], "Live progress tracked directly from your active save.");
        RetunedFrontend::DrawProgressSectionByIndex(idx);
        break;
      }

      case TopTab::Mods: {
        RetunedFrontend::DetailHeader("Models", "Import custom child and adult Link player models.");
        drawStandalonePage(SettingsPage::Mods);
        break;
      }

      default: break;
    }

    ImGui::PopItemWidth();
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);

    ImGui::EndChild();
    ImGui::PopStyleVar(2);
}
