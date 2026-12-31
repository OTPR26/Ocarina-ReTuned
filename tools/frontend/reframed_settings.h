#pragma once
#include "fast/oot3d/retuned_cheats.h"
#include "fast/oot3d/retuned_save_editor.h"
#include "oot3d_native_a32_process.h"
#include "retuned_ocarina_lifecycle.h"
#include "fast/oot3d/retuned_game_save.h"
#include "fast/oot3d/retuned_native_save_menu.h"
#include "fast/oot3d/lower_equipment_state.h"
#include "retuned_touch_hud_runtime.h"
#include "fast/oot3d/retuned_blue_style.h"
#include "fast/oot3d/graphics_settings_window.h"
#include "ship/Context.h"
#include "ship/config/Config.h"
#include <nlohmann/json.hpp>
#include <imgui.h>
#include <array>
#include <algorithm>
#include <filesystem>
#include <stdexcept>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <string>

namespace RetunedFrontend {
inline constexpr std::array<const char*,9> Keys{
    "targeting", "first_person_camera", "motion_control", "hud_size", "camera_distance",
    "camera_inversion", "movement_speed", "roll_speed", "roll_recovery"};
inline constexpr std::array<int,9> Counts{2,2,2,4,7,4,3,3,3};
inline bool Valid(const std::array<int,9>& values) {
    for(size_t i=0;i<values.size();++i) if(values[i]<0 || values[i]>=Counts[i])return false;
    return true;
}
class Settings {
  public:
    void Initialize(const std::filesystem::path& manifest) {
        std::lock_guard lock(mMutex);
        GameSave.SetAvailable(false);
        mHudPreset=0;mHudPresetApplied=-1;TouchHudPreset=0;
        mGroupSizes={100,100};mGroupSizesApplied={0,0};
        {
            std::lock_guard cheatsLock(Cheats.Mutex);
            std::lock_guard seLock(SaveEditor.Mutex);
            Cheats.Snapshot={};Cheats.Edit={};Cheats.Message.clear();Cheats.Options={};
            SaveEditor.Snapshot={};SaveEditor.Pending.clear();SaveEditor.Status.clear();SaveEditor.Options={};
            const auto config=Ship::Context::GetRawInstance()->GetConfig()->GetNestedJson();
            if(config.contains("Cheats")&&config["Cheats"].is_object()) {
                const auto& saved=config["Cheats"];
                auto enabled=[&](const char* key){return saved.contains(key)&&saved[key].is_boolean()&&saved[key].get<bool>();};
                Cheats.Options.Health=enabled("health");Cheats.Options.Magic=enabled("magic");Cheats.Options.Rupees=enabled("rupees");
                Cheats.Options.Ammo.fill(enabled("ammo"));
                if(saved.contains("ammo")&&saved["ammo"].is_array()&&saved["ammo"].size()==Cheats.Options.Ammo.size())
                    for(size_t i=0;i<Cheats.Options.Ammo.size();++i)
                        Cheats.Options.Ammo[i]=saved["ammo"][i].is_boolean()&&saved["ammo"][i].get<bool>();
                SaveEditor.Options.MoonJump=enabled("moon_jump");
                SaveEditor.Options.InfiniteSmallKeys=enabled("infinite_keys");
                SaveEditor.Options.FreezeTimers=enabled("freeze_timers");
                SaveEditor.Options.FreezeTime=enabled("freeze_time");
                SaveEditor.Options.UnbreakableKnife=enabled("unbreakable_knife");
                if(saved.contains("heart_cap")&&saved["heart_cap"].is_number_integer())
                    SaveEditor.Options.HeartCap=std::clamp(saved["heart_cap"].get<int>(),0,2);
                if(saved.contains("backup_before_edits")&&saved["backup_before_edits"].is_boolean())
                    SaveEditor.Options.BackupBeforeEdits=saved["backup_before_edits"].get<bool>();
            }
        }
        try {
            std::ifstream stream(manifest);
            nlohmann::json root;stream>>root;
            mBridge=root.at("reframed_frontend");
            auto config=Ship::Context::GetRawInstance()->GetConfig()->GetNestedJson();
            if(config.contains("Reframed")) {
                const auto& stored=config.at("Reframed");
                if(stored.at("schema")!=1)throw std::runtime_error("Unsupported Reframed settings version");
                for(size_t i=0;i<Keys.size();++i)mValues[i]=stored.at(Keys[i]).get<int>();
                if(!Valid(mValues))throw std::runtime_error("Invalid Reframed settings");
                mHudPreset=stored.value("hud_preset",0);
                if(mHudPreset<0 || mHudPreset>1)mHudPreset=0;
                for(size_t i=0;i<mGroupSizes.size();++i) {
                    const auto key=i==0?"dpad_size":"action_button_size";
                    if(stored.contains(key)&&stored[key].is_number_integer()) {
                        const int value=stored[key].get<int>();
                        if(ValidGroupSize(i,value))mGroupSizes[i]=value;
                    }
                }
                mManualJump=stored.value("manual_jump",0);
                if(mManualJump<0 || mManualJump>2)mManualJump=0;
                mConfigured=true;
            }
            mReady=true;
            TouchManualJumpMode=0;
            TouchHudPreset=0;
        } catch(const std::exception& e){mError=e.what();}
    }
    bool Ready()const{std::lock_guard lock(mMutex);return mReady;}
    std::string Error()const{std::lock_guard lock(mMutex);return mError;}
    int Value(size_t index)const{std::lock_guard lock(mMutex);return mValues.at(index);}
    void Set(size_t index,int value) {
        std::lock_guard lock(mMutex);
        auto changed=mValues;changed.at(index)=value;
        if(!Valid(changed))return;
        if(!PersistLocked(changed,mManualJump,mHudPreset,mGroupSizes))return;
        mValues=changed;mConfigured=true;mError.clear();
    }
    bool HasManualJump()const {
        std::lock_guard lock(mMutex);
        return mReady && mBridge.at("functions").contains("ManualJump_Set");
    }
    int ManualJump()const{std::lock_guard lock(mMutex);return mManualJump;}
    void SetManualJump(int value) {
        std::lock_guard lock(mMutex);
        if(value<0 || value>2)return;
        if(!PersistLocked(mValues,value,mHudPreset,mGroupSizes))return;
        mManualJump=value;mError.clear();
    }
    bool HasHudPreset()const {
        std::lock_guard lock(mMutex);
        return mReady && mBridge.at("functions").contains("HudPreset_Set") && HasManualJump();
    }
    int HudPreset()const{std::lock_guard lock(mMutex);return mHudPreset;}
    void SetHudPreset(int value) {
        std::lock_guard lock(mMutex);
        if(value<0 || value>1 || value==mHudPreset || !HasHudPreset())return;
        int jump=mManualJump;
        if(value==1) {
            mManualJumpBeforeRemake=mManualJump;
            jump=2;
        } else if(mManualJumpBeforeRemake>=0) {
            jump=mManualJumpBeforeRemake;
            mManualJumpBeforeRemake=-1;
        }
        if(!PersistLocked(mValues,jump,value,mGroupSizes))return;
        mHudPreset=value;mManualJump=jump;mError.clear();
    }
    bool HasGroupSizes()const {
        std::lock_guard lock(mMutex);
        return mReady && mBridge.at("functions").contains("NativeHud_SetGroupScale");
    }
    int GroupSize(size_t group)const {std::lock_guard lock(mMutex);return mGroupSizes.at(group);}
    void SetGroupSize(size_t group,int value) {
        std::lock_guard lock(mMutex);
        if(group>=mGroupSizes.size() || !ValidGroupSize(group,value) || !HasGroupSizes())return;
        auto changed=mGroupSizes;changed[group]=value;
        if(!PersistLocked(mValues,mManualJump,mHudPreset,changed))return;
        mGroupSizes=changed;mError.clear();
    }
    void Apply(Oot3dNativeGame::NativeA32Process& process,uint32_t hidButtons=0) {
        std::lock_guard lock(mMutex);
        auto& memory=process.Memory();
        uint8_t touchPause=0,touchInstrument=0;
        const bool touchLayoutKnown=NativeTouchHud.Ready() &&
            memory.Read8(NativeTouchHud.PauseLayout,&touchPause) &&
            memory.Read8(NativeTouchHud.OcarinaLayout,&touchInstrument);
        TouchGuestInventory=touchLayoutKnown && touchPause!=0;
        if(!mReady){GameSave.SetAvailable(false);GameSave.SetDialog(false);NativeLowerUiReady=false;InvalidateCheats();InvalidateSaveEditor();return;}
        uint32_t context=0;
        if(!memory.Read32(mBridge.at("context_pointer").get<uint32_t>(),&context) || !context){GameSave.SetAvailable(false);GameSave.SetDialog(false);NativeLowerUiReady=false;InvalidateCheats();InvalidateSaveEditor();return;}
        const auto save=mBridge.at("save_context").get<uint32_t>();
        uint16_t health=0;uint32_t pause=0;uint8_t type=0,subtype=0;
        const bool gameplay=memory.Read16(save+0x44,&health) && health &&
            memory.Read32(0x0050af68,&pause) &&
            memory.Read8(context+0x100,&type) && type==3 &&
            memory.Read8(context+0x101,&subtype) && subtype==2;
        uint8_t trigger=1,transition=1;uint32_t saveMode=0,saveState=0;
        const bool sceneSettled=gameplay && memory.Read8(context+0x5C2D,&trigger) && !trigger &&
            memory.Read8(context+0x7F12,&transition) && !transition;
        const bool liveAction=sceneSettled&&pause==2;
        UpdateCheats(memory,save,gameplay,liveAction);
        auto requestWarp=[&](uint32_t playState,uint16_t entrance)->bool{
            constexpr uint32_t kRequestTransition=0x003348E8U;
            constexpr uint32_t kPrepareTransitionEffect=0x0035DA3CU;
            constexpr uint32_t kDirectCallReturn=0x60000000U;
            constexpr uint32_t kTransitionTriggerStart=20U;
            if(!memory.IsExecutable(kRequestTransition,4)||!memory.IsExecutable(kPrepareTransitionEffect,4))return false;
            const std::array<uint32_t,3> args{playState,entrance,kTransitionTriggerStart};
            uint32_t result=0;std::string err;
            if(!process.InvokeFunctionWithResult(kRequestTransition,args,kDirectCallReturn,&result,&err)||result==0)return false;
            const std::array<uint32_t,1> prepare{playState};
            return process.InvokeFunction(kPrepareTransitionEffect,prepare,kDirectCallReturn,&err);
        };
        UpdateSaveEditorImpl(memory,context,save,gameplay,liveAction,hidButtons,requestWarp);
        const bool saveDialog=gameplay && pause==0 && memory.Read32(0x0050A530,&saveMode) && saveMode==2 &&
            memory.Read32(0x0050A52C,&saveState) && saveState<=1;
        NativeLowerUiReady=LowerUiSettled(pause,sceneSettled,saveDialog);
        GameSave.SetDialog(GameSave.Dual() && saveDialog);
        GameSave.SetAvailable(sceneSettled && pause==2);
        if(GameSave.Dual() && saveDialog)HideNativeSaveOptions(memory);
        const auto invoke=[&](const char* name,std::span<const uint32_t> args={}) {
            const auto entry=mBridge.at("functions").at(name).get<uint32_t>();
            uint32_t result=0;std::string error;
            if(!memory.IsExecutable(entry,4) || !process.InvokeFunctionWithResult(entry,args,0xFFFF0000U,&result,&error))
                throw std::runtime_error(std::string("Reframed setting could not be applied: ")+name+" "+error);
            return result;
        };
        try {
            if(mBridge.at("functions").contains("InputRemap_IsOcarinaUiReady")) {
                const bool open=invoke("InputRemap_IsOcarinaUiOpen")!=0;
                const bool ready=open && invoke("InputRemap_IsOcarinaUiReady")!=0;
                if(mOcarina.Finished(open,ready))invoke("InputRemap_CloseOcarinaUi");
            }
            if(!mConfigured) {
                constexpr std::array<uint32_t,3> offsets{0x2D,0x13D8,0xF};
                for(size_t i=0;i<3;++i){uint8_t v=0;if(!memory.Read8(save+offsets[i],&v))return;mValues[i]=v&1;}
                const auto hud=invoke("NativeHud_GetScalePercent");
                mValues[3]=hud==0?0:hud==75?1:hud==125?3:2;
                mValues[4]=invoke("Camera_GetDistanceOption");mValues[5]=invoke("Camera_GetControlMode");
                for(uint32_t i=0;i<3;++i)mValues[6+i]=invoke("MovementOptions_Get",std::span<const uint32_t>(&i,1));
                if(!Valid(mValues))throw std::runtime_error("Invalid settings returned by Reframed");
                Set(0,mValues[0]);
                if(!mConfigured)return;
            }
            constexpr std::array<uint32_t,3> offsets{0x2D,0x13D8,0xF};
            for(size_t i=0;i<3;++i)if(!memory.Write8(save+offsets[i],static_cast<uint8_t>(mValues[i])))
                throw std::runtime_error("Game options are not writable");
            if(!mApplied || mValues!=mPrevious) {
                constexpr std::array<uint32_t,4> sizes{0,75,100,125};
                uint32_t value=sizes[mValues[3]];invoke("NativeHud_SetScalePercent",{&value,1});
                value=mValues[4];invoke("Camera_SetDistanceOption",{&value,1});
                value=mValues[5];invoke("Camera_SetControlMode",{&value,1});
                for(uint32_t i=0;i<3;++i){const std::array<uint32_t,2> args{i,uint32_t(mValues[6+i])};invoke("MovementOptions_Set",args);}
                mPrevious=mValues;mApplied=true;
            }
            if(mBridge.at("functions").contains("ManualJump_Set") && mManualJumpApplied!=mManualJump) {
                uint32_t value=static_cast<uint32_t>(mManualJump);
                invoke("ManualJump_Set",{&value,1});mManualJumpApplied=mManualJump;
            }
            if(mBridge.at("functions").contains("HudPreset_Set") && mHudPresetApplied!=mHudPreset) {
                uint32_t value=static_cast<uint32_t>(mHudPreset);
                invoke("HudPreset_Set",{&value,1});mHudPresetApplied=mHudPreset;
            }
            TouchHudPreset=mHudPresetApplied>=0?mHudPresetApplied:0;
            // Native inventory/instrument controls retain their original meaning.
            const bool jumpGameplay=touchLayoutKnown && !touchPause && !touchInstrument;
            TouchManualJumpMode=jumpGameplay && mManualJumpApplied>=0?mManualJumpApplied:0;
            const bool touchHud=NativeTouchHud.Ready()&&TouchHudActive.load();
            if(HasGroupSizes())for(size_t i=0;i<mGroupSizes.size();++i) {
                const int value=touchHud?100:mGroupSizes[i];
                if(mGroupSizesApplied[i]!=value) {
                    const std::array<uint32_t,2> args{uint32_t(i),uint32_t(value)};
                    invoke("NativeHud_SetGroupScale",args);mGroupSizesApplied[i]=value;
                }
            }
            // NativeTouchHud::PlaceItems zeroes the guest HUD item quads after copying
            // them to the touch overlay, so NativeHud_SetScalePercent (which calls
            // NativeHud_RebuildPositions) must run every frame while touchHud is active
            // and once when turning it off to restore native HUD geometry.
            if(touchHud||mTouchHudApplied){
                constexpr std::array<uint32_t,4> sizes{0,75,100,125};
                uint32_t value=sizes[mValues[3]];invoke("NativeHud_SetScalePercent",{&value,1});
            }
            mTouchHudApplied=touchHud;
            mError.clear();
        }catch(const std::exception& e){mError=e.what();}
    }
  private:
    bool PersistLocked(const std::array<int,9>& values,int manualJump,int hudPreset,const std::array<int,2>& groupSizes) {
        nlohmann::json saved{{"schema",1},{"manual_jump",manualJump},{"hud_preset",hudPreset}};
        for(size_t i=0;i<Keys.size();++i)saved[Keys[i]]=values[i];
        SaveGroupSizes(saved,groupSizes);
        if(!Ship::Context::GetRawInstance()->GetConfig()->SetBlock("Reframed",saved)) {
            mError="Could not save settings. Your previous selection remains active.";return false;
        }
        return true;
    }
    static bool ValidGroupSize(size_t group,int value){return group<2&&value>=50&&value<=125&&value%25==0;}
    static void SaveGroupSizes(nlohmann::json& saved,const std::array<int,2>& values) {
        saved["dpad_size"]=values[0];saved["action_button_size"]=values[1];
    }
    std::array<int,2> mGroupSizes{100,100},mGroupSizesApplied{0,0};
    OcarinaShortcutLifecycle mOcarina;
    mutable std::recursive_mutex mMutex;
    nlohmann::json mBridge;
    std::array<int,9> mValues{0,0,0,2,2,0,0,0,0},mPrevious{};
    int mManualJump=0,mManualJumpApplied=-1,mManualJumpBeforeRemake=-1;
    int mHudPreset=0,mHudPresetApplied=-1;
    bool mReady=false,mConfigured=false,mApplied=false,mTouchHudApplied=false;
    std::string mError;
};
inline Settings& Current(){static Settings instance;return instance;}
class Panel final:public Fast::Oot3d::GraphicsSettingsPanelTab {
  public:
    explicit Panel(std::string page):mPage(std::move(page)){}
    const char* Label()const noexcept override{return mPage.c_str();}
    void Draw()override {
        auto& settings=Current();
        if(!settings.Error().empty())ImGui::TextWrapped("%s",settings.Error().c_str());
        ImGui::BeginDisabled(!settings.Ready());
        auto choiceList=[&](size_t index,const char* label,std::initializer_list<const char*> options,const char* help,bool first=false){
            SectionHeading(label,first);
            if(help && *help){
                ImGui::PushStyleColor(ImGuiCol_Text,ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                ImGui::TextWrapped("%s",help);
                ImGui::PopStyleColor();
            }
            int value=settings.Value(index);
            if(index==2){
                bool enabled=value==0;
                if(Toggle("Motion aiming",&enabled))settings.Set(index,enabled?0:1);
                return;
            }
            int i=0;
            for(const char* opt:options){
                char id[64];
                std::snprintf(id,sizeof(id),"##ReframedOpt_%zu_%d",index,i);
                if(ChoiceBar(id,opt,value==i))settings.Set(index,i);
                ++i;
            }
        };
        if(mPage=="Camera") {
            choiceList(4,"CAMERA DISTANCE",{"75%","87.5%","100%","112.5%","125%","137.5%","150%"},
                "Exploration camera distance; walls still limit camera distance.",true);
        }else if(mPage=="Reframed controls") {
            choiceList(0,"TARGETING MODE",{"Hold","Switch"},"Choose how targeting stays active.",true);
            choiceList(1,"FIRST-PERSON CAMERA",{"Normal","Inverted"},"Vertical controls for looking and aiming.");
            choiceList(2,"MOTION CONTROL",{"On","Off"},"Motion aiming when a supported device supplies it.");
            choiceList(5,"FREE-CAMERA INVERSION",{"Normal","Invert X","Invert Y","Invert both"},"Right-stick exploration camera.");
        }else if(mPage=="HUD") {
            int preset=settings.HudPreset();
            SectionHeading("HUD PRESET",true);
            ImGui::BeginDisabled(!settings.HasHudPreset());
            if(ChoiceBar("##HudPreset_0","ReFramed",preset==0))settings.SetHudPreset(0);
            if(ChoiceBar("##HudPreset_1","Remake",preset==1))settings.SetHudPreset(1);
            ImGui::EndDisabled();
            ImGui::PushStyleColor(ImGuiCol_Text,ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            if(settings.HasHudPreset())
                ImGui::TextWrapped("Remake: Ocarina left, Navi right, Item I up, and Item II down. Sword uses Y (west); the Y item uses B (south). Selecting it sets manual jump to X and moves the X item to ZR.");
            else ImGui::TextWrapped("Update game preparation to enable HUD presets.");
            ImGui::PopStyleColor();
            choiceList(3,"HUD SIZE",{"Hidden","75%","100%","125%"},"Changes gameplay HUD size independently of this menu.");
            const bool touchHudOwnsScale=TouchHudActive.load();
            ImGui::BeginDisabled(!settings.HasGroupSizes() || touchHudOwnsScale);
            for(size_t group=0;group<2;++group) {
                SectionHeading(group==0?"D-PAD SIZE":"ACTION-BUTTON SIZE");
                const int current=settings.GroupSize(group);
                constexpr std::array<int,4> kSizes{50,75,100,125};
                constexpr std::array<const char*,4> kLabels{"50%","75%","100% (default)","125%"};
                for(int k=0;k<4;++k){
                    char id[64];
                    std::snprintf(id,sizeof(id),"##HudGrp_%zu_%d",group,k);
                    if(ChoiceBar(id,kLabels[k],current==kSizes[k]))settings.SetGroupSize(group,kSizes[k]);
                }
            }
            ImGui::EndDisabled();
            ImGui::PushStyleColor(ImGuiCol_Text,ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            if(touchHudOwnsScale)
                ImGui::TextWrapped("Managed by Touch controls while Item icons on touch controls is active. Resize buttons under Controls > Touch.");
            else
                ImGui::TextWrapped("Adjusts each group on top of HUD size. Action buttons include ZR. Touch-control sizes are separate.");
            if(!settings.HasGroupSizes())ImGui::TextWrapped("Update game preparation to enable individual HUD sizes.");
            ImGui::PopStyleColor();
        }else if(mPage=="Quality of life") {
            choiceList(6,"MOVEMENT SPEED",{"Normal","+10%","+20%"},"Walking and running; other actions stay normal.",true);
            choiceList(7,"ROLL SPEED",{"Normal","+10%","+20%"},"Increases roll speed and distance.");
            choiceList(8,"ROLL RECOVERY",{"Normal","-10%","-20%"},"Shortens the final recovery of a forward roll.");
            if(settings.HasManualJump()) {
                int jump=settings.ManualJump();
                SectionHeading("MANUAL JUMP");
                ImGui::PushStyleColor(ImGuiCol_Text,ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                ImGui::TextWrapped("Jump while standing or moving on the ground. Choosing X moves its equipped item to ZR.");
                ImGui::PopStyleColor();
                if(ChoiceBar("##ManJump_0","Off",jump==0))settings.SetManualJump(0);
                if(ChoiceBar("##ManJump_1","ZR",jump==1))settings.SetManualJump(1);
                if(ChoiceBar("##ManJump_2","X",jump==2))settings.SetManualJump(2);
            }
        }
        ImGui::EndDisabled();
    }
  private:std::string mPage;
};
}
