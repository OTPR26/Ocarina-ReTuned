void GraphicsSettingsPanel::Draw() {
    using RetunedFrontend::SettingsPage;
    static auto page=SettingsPage::General;
    const bool mobile=RetunedFrontend::MobileSettingsPlatform(),touch=RetunedFrontend::TouchPlatform();
    if(RetunedFrontend::RequestedSettingsPage>=0){
        const auto requested=static_cast<SettingsPage>(RetunedFrontend::RequestedSettingsPage);
        for(const auto& category:RetunedFrontend::SettingsCategories)
            if(category.Page==requested && RetunedFrontend::CategoryVisible(requested,mobile,touch,RetunedFrontend::RandomizerMenu.Available()))page=requested;
        RetunedFrontend::RequestedSettingsPage=-1;
    }
    static auto previousPage=page;
    const float font=ImGui::GetFontSize();
    ImGui::BeginChild("##Navigation",ImVec2(RetunedFrontend::NavigationWidth(ImGui::GetContentRegionAvail().x,font),0),true);
    float selectedCategoryY=0;
    for(const auto& category:RetunedFrontend::SettingsCategories){
        if(!RetunedFrontend::CategoryVisible(category.Page,mobile,touch,RetunedFrontend::RandomizerMenu.Available()))continue;
        const bool selected=page==category.Page;
        if(selected)ImGui::PushStyleColor(ImGuiCol_Button,ImGui::GetStyleColorVec4(ImGuiCol_Header));
        const bool activated=ImGui::Button(category.Label,ImVec2(-1,std::max(font*2.5f,44.f)));
        if(selected || activated){
            RetunedFrontend::SettingsNav.SelectedCategory=ImGui::GetItemID();
            selectedCategoryY=ImGui::GetItemRectMin().y-ImGui::GetWindowPos().y+font;
        }
        if(activated){page=category.Page;RetunedFrontend::SettingsNav.ActivateCategory(ImGui::GetItemID());}
        if(selected)ImGui::PopStyleColor();
    }
    RetunedFrontend::SettingsNav.CategoriesDrawn(selectedCategoryY);
    ImGui::EndChild();ImGui::SameLine();
    if(page!=previousPage){ImGui::SetNextWindowScroll({0,0});previousPage=page;}
    ImGui::BeginChild("##SettingsPage",ImVec2(0,0),true);
    RetunedFrontend::SettingsNav.PageBegun();
    for(const auto& category:RetunedFrontend::SettingsCategories)if(category.Page==page){
        if(RetunedFrontend::InterfaceHeadingFont)ImGui::PushFont(RetunedFrontend::InterfaceHeadingFont);
        ImGui::SetWindowFontScale(RetunedFrontend::InterfaceHeadingSize/RetunedFrontend::InterfaceBodySize);
        ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_CheckMark),"%s",category.Label);
        ImGui::SetWindowFontScale(1.f);
        if(RetunedFrontend::InterfaceHeadingFont)ImGui::PopFont();
        if(*category.Description)ImGui::TextWrapped("%s",category.Description);
    }
    ImGui::Separator();ImGui::Spacing();
    auto drawTabs=[&](const char* label){for(const auto& tab:SnapshotPanelTabs())if(std::string_view(tab->Label())==label){ImGui::PushID(tab->Label());tab->Draw();ImGui::PopID();}};
    ImGui::PushItemWidth(std::min(ImGui::GetContentRegionAvail().x*.58f,font*18));
    switch(page){
      case SettingsPage::General: {
        RetunedFrontend::DrawDualGameSave(RetunedFrontend::ProbeGuestDualActive.load(),!RetunedFrontend::StartupVisible);
        drawTabs("Language");ImGui::Spacing();
#if defined(_WIN32)
        if(RetunedFrontend::RequestPortableMode) {
            ImGui::SeparatorText("Portable mode");
            if(RetunedFrontend::PortableModeActive) {
                ImGui::TextWrapped("Portable mode is on. Game data is stored in the user folder beside the app. Move the whole app folder to keep your game with it.");
            } else {
                ImGui::TextWrapped("Copy saves, settings, and prepared game data to a user folder beside the app. Your original data stays in AppData. External texture folders remain in their current locations.");
                ImGui::BeginDisabled(!RetunedFrontend::StartupVisible);
                if(ImGui::Button("Enable portable mode..."))ImGui::OpenPopup("Enable portable mode?");
                ImGui::EndDisabled();
                if(!RetunedFrontend::StartupVisible)ImGui::TextWrapped("Save and restart the app before changing data storage.");
                if(ImGui::BeginPopupModal("Enable portable mode?",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
                    ImGui::TextUnformatted("The app will close, copy and verify your data, then reopen.\nClose any other Ocarina ReTuned instances first.\nCopying large texture packs may take several minutes.");
                    if(ImGui::Button("Copy data and restart")) {ImGui::CloseCurrentPopup();RetunedFrontend::RequestPortableMode();}
                    ImGui::SameLine();if(ImGui::Button("Cancel"))ImGui::CloseCurrentPopup();
                    ImGui::EndPopup();
                }
            }
        }
#endif
#ifdef __ANDROID__
        RetunedFrontend::DrawAndroidRomPreparation();
#endif
        if(RetunedFrontend::RequestGamePreparation){
            ImGui::SeparatorText("Game preparation");
            ImGui::TextWrapped("Update the prepared game using your ROM or verified local inputs. Saves, settings, and textures are preserved.");
            ImGui::BeginDisabled(!RetunedFrontend::StartupVisible);
            if(ImGui::Button("Update game preparation"))RetunedFrontend::RequestGamePreparation();
            ImGui::EndDisabled();
            if(!RetunedFrontend::StartupVisible)ImGui::TextWrapped("Save your game and reopen the app, then choose this option before starting gameplay.");
        }
#ifdef __APPLE__
        ImGui::SeparatorText("iCloud saves");
        const bool cloudAvailable=RetunedSaveSyncAvailable();
        bool cloudEnabled=cloudAvailable && RetunedSaveSyncEnabled();
        ImGui::BeginDisabled(!cloudAvailable);
        if(RetunedFrontend::Toggle("Sync game saves with iCloud",&cloudEnabled))RetunedSaveSyncSetEnabled(cloudEnabled);
        char cloudStatus[384];RetunedSaveSyncStatus(cloudStatus,sizeof(cloudStatus));
        ImGui::EndDisabled();
        ImGui::TextWrapped("%s",cloudStatus);
        if(cloudAvailable && cloudEnabled && ImGui::Button("Sync now"))RetunedSaveSyncRequest();
        if(cloudAvailable && RetunedSaveSyncConflict()) {
            ImGui::TextWrapped("Your devices have different progress. Previous saves are backed up before replacement.");
            ImGui::BeginDisabled(!RetunedFrontend::StartupVisible);
            if(ImGui::Button("Use this device's saves"))RetunedSaveSyncResolve(false);
            if(ImGui::Button("Use iCloud saves"))RetunedSaveSyncResolve(true);
            ImGui::EndDisabled();
            if(!RetunedFrontend::StartupVisible)ImGui::TextWrapped("Restart to the app startup screen to choose saves safely.");
        }
        ImGui::TextWrapped(cloudAvailable
            ?"Only game saves sync. Graphics, controls and texture folders stay on this device."
            :"iCloud sync is off in unsigned and account-free downloads. Local saves work normally.");
#endif
        auto config=Ship::Context::GetRawInstance()->GetConfig();
        RetunedFrontend::DrawPlatformDisplaySettings(config,RetunedFrontend::Toggle);
        ImGui::SeparatorText("Menu");
        ImGui::SliderFloat("Menu size",&RetunedFrontend::MenuSize,.8f,1.25f,"%.2fx");
        bool saveSize=ImGui::IsItemDeactivatedAfterEdit();
        if(ImGui::Button("Reset menu size")){RetunedFrontend::MenuSize=1.f;saveSize=true;}
        if(saveSize){config->SetFloat("Interface.Scale",RetunedFrontend::MenuSize);config->Save();}
        if(mobile && ImGui::CollapsingHeader("Save states"))drawTabs("Save states");
        break;
      }
      case SettingsPage::Controls:
        if(ImGui::CollapsingHeader("Game control options")){drawTabs("Reframed controls");ImGui::Separator();}
        drawTabs("Controls");break;
      case SettingsPage::Touch:RetunedFrontend::DrawTouchSettings();break;
      case SettingsPage::Graphics:
#ifdef RETUNED_SWITCH_DEKO
        DrawSettingsSections({&GraphicsSettingsPanel::DrawMotionSettings});
        drawTabs("Camera");
        ImGui::TextWrapped("Switch output: 1280 x 720. Desktop effects and display modes are unavailable.");
        ImGui::SeparatorText("Custom textures");DrawTextureSettings();
#else
        if(!mobile)DrawPresetSelector();
        DrawSettingsSections({&GraphicsSettingsPanel::DrawMotionSettings});
        drawTabs("Camera");
        DrawSettingsSections({&GraphicsSettingsPanel::DrawDisplaySettings,&GraphicsSettingsPanel::DrawAntialiasingSettings});
        ImGui::SeparatorText("Custom textures");DrawTextureSettings();
#ifdef __ANDROID__
        RetunedFrontend::DrawAndroidGraphicsDriver();
#endif
        if(ImGui::CollapsingHeader("Lighting")){
            std::vector<std::shared_ptr<GraphicsSettingsPanelTab>> lighting;
            for(const auto& tab:SnapshotPanelTabs())if(tab->Group() && std::string_view(tab->Group())==kLightingSettingsGroup)lighting.push_back(tab);
            DrawLightingTab(lighting);
        }
#endif
        break;
      case SettingsPage::Audio: {
        auto config=Ship::Context::GetRawInstance()->GetConfig();
        bool muted=Retuned::OutputMuted.load();
        if(RetunedFrontend::Toggle("Mute audio",&muted)){
            Retuned::OutputMuted=muted;config->SetBool("Audio.Muted",muted);config->Save();
        }
        float volume=Retuned::OutputVolume.load()*100.f;
        if(ImGui::SliderFloat("Volume",&volume,0.f,100.f,"%.0f%%"))Retuned::OutputVolume=volume/100.f;
        if(ImGui::IsItemDeactivatedAfterEdit()){config->SetFloat("Audio.Volume",Retuned::OutputVolume.load());config->Save();}
        ImGui::TextWrapped("Controls all game sound. Your device volume remains separate.");
        break;
      }
      case SettingsPage::Hud: {
        ImGui::SeparatorText("Dialogue");
        auto config=Ship::Context::GetRawInstance()->GetConfig();
        int weight=config->GetString("Interface.DialogueFontWeight","bold")=="regular" ? 0 : 1;
        ImGui::BeginDisabled(!RetunedFrontend::DialogueFontChoicesAvailable);
        if(ImGui::Combo("Dialogue font (applies after restart)",&weight,"Regular\0Bold\0")) {
            config->SetString("Interface.DialogueFontWeight",weight==0 ? "regular" : "bold");
            config->Save();
        }
        ImGui::EndDisabled();
        if(!RetunedFrontend::DialogueFontChoicesAvailable)
            ImGui::TextWrapped("Update game setup to enable both dialogue fonts.");
        else if(RetunedFrontend::ActiveDialogueFontWeight!=(weight==0 ? "regular" : "bold"))
            ImGui::TextWrapped("Restart the app to apply your dialogue font. Save your game first.");
        else ImGui::TextWrapped("Regular and Bold use the same sharp dialogue rendering.");
        ImGui::Separator();drawTabs("HUD");break;
      }
      case SettingsPage::QualityOfLife:
        ImGui::SeparatorText("Link movement");drawTabs("Quality of life");break;
      case SettingsPage::Cheats:RetunedFrontend::DrawCheats();break;
      case SettingsPage::Randomizer:RetunedFrontend::DrawRandomizerSettings();break;
      case SettingsPage::Mods:
#ifdef __ANDROID__
        RetunedFrontend::DrawAndroidMods();
#else
        ImGui::SeparatorText("Player appearance");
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
      case SettingsPage::SaveStates:drawTabs("Save states");break;
      case SettingsPage::SaveFiles:
#ifdef __ANDROID__
        RetunedFrontend::DrawAndroidSaveFiles();
#endif
        break;
      case SettingsPage::Advanced:DrawGrassSettings();ImGui::Separator();DrawMaterialsTab();break;
    }
    ImGui::PopItemWidth();ImGui::EndChild();
}
