    void Draw() override {
        if (Oot3d::TakeUnifiedSettingsRequest()) SetVisibility(true);
        if (Oot3d::TakeUnifiedSettingsToggleRequest()) SetVisibility(!IsVisible());
        if (!IsVisible()) {
            Oot3d::GraphicsSettingsRuntime::Instance().SavePending();
            Oot3d::EndGraphicsSettingsPreviews();
            return;
        }
        RetunedFrontend::SettingsNav.Begin(RetunedFrontend::TelevisionPlatform());
        auto& runtime=Oot3d::GraphicsSettingsRuntime::Instance();
        if(!ImGui::IsAnyItemActive())runtime.SavePending();
        const ImGuiStyle previous=ImGui::GetStyle();
        const float previousFontScale=ImGui::GetIO().FontGlobalScale;
        RetunedFrontend::BlueStyle(ImGui::GetStyle());
        const auto* viewport=ImGui::GetMainViewport();
        const float scale=RetunedFrontend::MenuScale(viewport->WorkSize.y);
        ImGui::GetIO().FontGlobalScale=RetunedFrontend::InterfaceFontScale(scale);
        ImGui::GetStyle().ScaleAllSizes(scale);
        ImGui::PushFont(ImGui::GetFont());
        ImGui::SetNextWindowPos(viewport->WorkPos,ImGuiCond_Always);
        ImGui::SetNextWindowSize(viewport->WorkSize,ImGuiCond_Always);
        const float rootPadX=std::max(34.f*scale,ImGui::GetStyle().WindowPadding.x);
        const float rootPadY=std::max(22.f*scale,ImGui::GetStyle().WindowPadding.y);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(rootPadX,rootPadY));
        constexpr auto flags=ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoDocking;
        if(ImGui::Begin("Settings",nullptr,flags)) {
            ImGui::PopStyleVar();
            ImGui::SetWindowFontScale(1.12f);
            if(RetunedFrontend::InterfaceHeadingFont)ImGui::PushFont(RetunedFrontend::InterfaceHeadingFont);
            ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_Text),"Settings");
            if(RetunedFrontend::InterfaceHeadingFont)ImGui::PopFont();
            ImGui::SetWindowFontScale(1.0f);
            const char* hint="L / R: Tabs   Stick / D-pad: Move   Right / A: Edit   B: Back";
            const float hintW=ImGui::CalcTextSize(hint).x;
            const float availRight=ImGui::GetWindowContentRegionMax().x;
            if(availRight-hintW>ImGui::GetItemRectMax().x-ImGui::GetWindowPos().x+24.f) {
                ImGui::SameLine(availRight-hintW);
                ImGui::TextDisabled("%s",hint);
            }
            ImGui::Dummy(ImVec2(0,std::max(8.f,6.f*scale)));
            ImGui::BeginChild("##UnifiedContents",ImVec2(0,0),false);mPanel.Draw();ImGui::EndChild();
        } else {
            ImGui::PopStyleVar();
        }
        ImGui::End();ImGui::GetStyle()=previous;ImGui::GetIO().FontGlobalScale=previousFontScale;ImGui::PopFont();
        RetunedFrontend::SettingsNav.End();
        if(RetunedFrontend::SettingsNav.Close)SetVisibility(false);
        if(RetunedFrontend::GameSave.Pending())SetVisibility(false);
        if(!IsVisible())Oot3d::EndGraphicsSettingsPreviews();
    }
