#pragma once
#include "transfer_files.h"
#include "menu_binding.h"
#include <imgui.h>
#include <algorithm>
#include <array>

namespace RetunedRandomizer {
// Draws inside the existing frontend; no secondary application or subprocess.
class DesktopDocuments {
public:
    DesktopDocuments(RetunedFrontend::RandomizerMenuState& menu,std::filesystem::path directory,
                     std::function<bool()> startup)
      :menu_(menu),directory_(std::move(directory)),startup_(std::move(startup)) {
        menu_.ChooseImport=[this](unsigned slot){Open(slot,false);};
        menu_.ChooseExport=[this](unsigned slot){Open(slot,true);};
        menu_.DrawTransfer=[this]{Draw();};
    }
    ~DesktopDocuments(){menu_.ChooseImport={};menu_.ChooseExport={};menu_.DrawTransfer={};}
    DesktopDocuments(const DesktopDocuments&)=delete;
private:
    static std::string Text(const std::filesystem::path& p) {
        const auto text=p.u8string();return {text.begin(),text.end()};
    }
    static std::filesystem::path Path(const char* text) {return std::filesystem::u8path(text);}
    static std::filesystem::path HomeDirectory() {
#if defined(_WIN32)
        const char* home = std::getenv("USERPROFILE");
#else
        const char* home = std::getenv("HOME");
#endif
        std::error_code error;
        if (home && *home && std::filesystem::is_directory(Path(home), error) && !error)
            return Path(home);
        return {};
    }
    static std::vector<std::filesystem::path> DriveRoots() {
        std::vector<std::filesystem::path> roots;
        std::error_code error;
#if defined(_WIN32)
        for (char drive = 'A'; drive <= 'Z'; ++drive) {
            const auto path = Path((std::string(1, drive) + ":\\").c_str());
            if (std::filesystem::is_directory(path, error) && !error) roots.push_back(path);
            error.clear();
        }
#elif defined(__APPLE__)
        for (const char* root : {"/", "/Volumes"}) {
            const auto path = Path(root);
            if (std::filesystem::is_directory(path, error) && !error) roots.push_back(path);
            error.clear();
        }
#elif defined(__SWITCH__)
        roots.push_back(Path("/"));
        roots.push_back(Path("/switch/oot3dre"));
#else
        for (const char* root : {"/", "/run/media", "/media", "/mnt"}) {
            const auto path = Path(root);
            if (std::filesystem::is_directory(path, error) && !error) roots.push_back(path);
            error.clear();
        }
#endif
        return roots;
    }
    void Open(unsigned slot,bool exporting) {
        if(exporting ? !menu_.CanStart(slot,startup_()) : !menu_.CanCreate(slot,startup_()))return;
        slot_=slot;exporting_=exporting;open_=true;pending_=true;error_.clear();
        pendingImport_.reset();
        std::snprintf(filename_.data(),filename_.size(),"randomizer-slot-%u.retuned-run",slot+1);
        Refresh();
    }
    void Refresh() {
        entries_.clear();error_.clear();pendingImport_.reset();
        std::snprintf(location_.data(),location_.size(),"%s",Text(directory_).c_str());
        std::error_code error;
        std::filesystem::directory_iterator it(directory_,error),end;
        unsigned count=0;
        for(;!error && it!=end;it.increment(error)) {
            if(++count>4096){error_="Large folder; enter the file path directly.";break;}
            std::error_code entryError;
            const bool folder=it->is_directory(entryError);
            if(!entryError && (folder || (!exporting_ && it->path().extension()==".retuned-run")))
                entries_.push_back({it->path(),folder});
        }
        if(error)error_="Cannot read this folder.";
        std::sort(entries_.begin(),entries_.end(),[](const Entry& a,const Entry& b){
            return a.folder!=b.folder?a.folder>b.folder:a.path.filename()<b.path.filename();
        });
    }
    void Complete(const std::filesystem::path& path) {
        try {
            if(exporting_) {
                WriteRunDocument(path,menu_.Export(slot_));
            } else {
                if(!menu_.CanCreate(slot_,startup_()))throw std::runtime_error("This slot is no longer empty");
                menu_.Import(slot_,ReadRunDocument(path));
            }
            pendingImport_.reset();
            open_=false;ImGui::CloseCurrentPopup();
        }catch(const std::exception& error){error_=error.what();}
    }
    void Draw() {
        if(pending_){ImGui::OpenPopup("Randomizer run file");pending_=false;}
        ImGui::SetNextWindowSize({ImGui::GetFontSize()*30,ImGui::GetFontSize()*24},ImGuiCond_Appearing);
        if(!ImGui::BeginPopupModal("Randomizer run file",nullptr,ImGuiWindowFlags_NoSavedSettings))return;
        if(!open_ || !startup_()){open_=false;pendingImport_.reset();ImGui::CloseCurrentPopup();ImGui::EndPopup();return;}
        ImGui::TextUnformatted(exporting_?"Export run":"Import run");
        ImGui::SetNextItemWidth(-1);
        const bool entered=ImGui::InputText("##location",location_.data(),location_.size(),ImGuiInputTextFlags_EnterReturnsTrue);
        if(ImGui::Button("Open path") || entered) {
            const auto path=Path(location_.data());std::error_code error;
            if(std::filesystem::is_directory(path,error)){directory_=path;Refresh();}
            else if(!exporting_)pendingImport_=path;
            else error_="Choose a folder for export.";
        }
        ImGui::SameLine();if(ImGui::Button("Up")){directory_=directory_.parent_path();Refresh();}
        const auto home = HomeDirectory();
        if (!home.empty()) {
            ImGui::SameLine();
            if (ImGui::Button("Home")) { directory_ = home; Refresh(); }
        }
        const auto roots = DriveRoots();
        if (!roots.empty()) {
            ImGui::SameLine();
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7.f);
            if (ImGui::BeginCombo("##drives", "Drives")) {
                for (const auto& root : roots) {
                    if (ImGui::Selectable(Text(root).c_str())) { directory_ = root; Refresh(); }
                }
                ImGui::EndCombo();
            }
        }
        std::optional<std::filesystem::path> selected;
        const float footer=ImGui::GetFrameHeightWithSpacing()*(exporting_?3.5f:3.f)+ImGui::GetFontSize()*2;
        const float height=std::max(ImGui::GetFontSize()*3,ImGui::GetContentRegionAvail().y-footer);
        if(ImGui::BeginChild("Files",{0,height},true)) {
            for(const auto& entry:entries_) {
                const auto label=(entry.folder?"[Folder] ":"")+Text(entry.path.filename());
                const bool isChosen = !entry.folder && pendingImport_ && *pendingImport_ == entry.path;
                if(ImGui::Selectable(label.c_str(), isChosen)){selected=entry.path;break;}
            }
        }
        ImGui::EndChild();
        if(selected) {
            std::error_code error;
            if(std::filesystem::is_directory(*selected,error)){directory_=*selected;Refresh();}
            else pendingImport_=*selected;
        }
        if(exporting_) {
            ImGui::InputText("Filename",filename_.data(),filename_.size());
            if(ImGui::Button("Export")) {
                const auto name=Path(filename_.data());
                if(name.empty() || name.has_parent_path() || name.extension()!=".retuned-run")
                    error_="Use a filename ending in .retuned-run.";
                else Complete(directory_/name);
            }
            ImGui::SameLine();
        } else {
            if (pendingImport_) {
                ImGui::TextWrapped("Selected: %s", Text(pendingImport_->filename()).c_str());
            }
            ImGui::BeginDisabled(!pendingImport_.has_value());
            if (ImGui::Button("Import selected file") && pendingImport_) Complete(*pendingImport_);
            ImGui::EndDisabled();
            ImGui::SameLine();
        }
        const bool cancelKey = !ImGui::IsAnyItemActive() &&
            (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false));
        if(ImGui::Button("Cancel") || cancelKey){open_=false;pendingImport_.reset();ImGui::CloseCurrentPopup();}
        if(!error_.empty())ImGui::TextWrapped("%s",error_.c_str());
        ImGui::EndPopup();
    }
    struct Entry {std::filesystem::path path;bool folder;};
    RetunedFrontend::RandomizerMenuState& menu_;
    std::filesystem::path directory_;
    std::function<bool()> startup_;
    std::vector<Entry> entries_;
    std::array<char,2048> location_{};
    std::array<char,256> filename_{};
    std::optional<std::filesystem::path> pendingImport_;
    std::string error_;
    unsigned slot_=0;
    bool exporting_=false,open_=false,pending_=false;
};
}
