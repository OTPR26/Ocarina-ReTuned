    if(RetunedFrontend::MobileSettingsPlatform()) {
        bool changed=RetunedFrontend::Toggle("Use custom textures",&settings.LoadCustomTextures);
#if defined(__ANDROID__)
        changed|=RetunedFrontend::Toggle("Adaptive texture memory",&settings.AdaptiveTextureMemory);
        ImGui::PushStyleColor(ImGuiCol_Text,ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("On reduces texture-memory use on devices with limited RAM. Off keeps textures without a cache limit.");
        ImGui::PopStyleColor();
#endif
        RetunedFrontend::SectionHeading("TEXTURE PACK");
        auto& folders=RetunedFrontend::TextureFolders;
        if(folders.TakeSelection){
            const auto selected=folders.TakeSelection();
            if(!selected.empty()){settings.LoadDirectory=selected;settings.LoadCustomTextures=true;changed=true;}
        }
        if(folders.Choose && ImGui::Button("Choose texture folder"))folders.Choose();
        if(folders.Choose && !settings.LoadDirectory.empty()) {
            ImGui::SameLine();
            if(ImGui::Button("Clear folder")) {
                settings.LoadDirectory.clear();
                settings.LoadCustomTextures=false;
                changed=true;
            }
        }
        if(!settings.LoadDirectory.empty() && !RetunedFrontend::TelevisionPlatform()) {
            const auto leaf=std::filesystem::u8path(settings.LoadDirectory).filename().u8string();
            const std::string display(leaf.begin(),leaf.end());
            ImGui::PushStyleColor(ImGuiCol_Text,ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::TextWrapped("Selected folder: %s",display.empty()?settings.LoadDirectory.c_str():display.c_str());
            ImGui::PopStyleColor();
        }
        if(folders.Status){const auto message=folders.Status();if(!message.empty())ImGui::TextWrapped("%s",message.c_str());}
        ImGui::PushStyleColor(ImGuiCol_Text,ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        if(RetunedFrontend::TelevisionPlatform())
            ImGui::TextWrapped("Uses the texture pack bundled with this installation, including subfolders. To replace the pack on Apple TV, include it when preparing and signing the app.");
        else ImGui::TextWrapped("Searches the selected folder and all subfolders. You can change it before or during gameplay.");
        ImGui::PopStyleColor();
        auto& packs=::Oot3d::Renderer::AzaharTexturePackRuntime::Instance();
        if(ImGui::Button("Reload textures"))packs.Reload();
        const auto status=packs.Snapshot();
        if(status.IndexPending)ImGui::TextWrapped("Finding textures...");
        else if(status.IndexedTextures==0)ImGui::TextWrapped(folders.Choose?"No textures found. Choose a texture folder.":"No texture pack found.");
        else ImGui::TextWrapped("%zu textures available; %zu loaded",status.IndexedTextures,status.LoadedTextures);
        if(status.PendingLoads)ImGui::TextWrapped("Loading: %zu",status.PendingLoads);
        if(status.FailedLoads)ImGui::TextWrapped("Could not load: %zu",status.FailedLoads);
        if(!status.LastError.empty())ImGui::TextWrapped("%s",status.LastError.c_str());
        return changed;
    }
