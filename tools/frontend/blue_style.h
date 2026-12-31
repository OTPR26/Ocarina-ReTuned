// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <imgui.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
namespace RetunedFrontend {
inline void BlueStyle(ImGuiStyle& style) {
    style.WindowPadding={22,18};style.FramePadding={16,10};style.ItemSpacing={12,11};
    style.ItemInnerSpacing={10,8};style.ScrollbarSize=10;style.GrabMinSize=20;
    style.WindowRounding=0;style.ChildRounding=14;style.FrameRounding=10;
    style.PopupRounding=12;style.ScrollbarRounding=6;style.GrabRounding=9;
    style.WindowBorderSize=0;style.ChildBorderSize=1;style.FrameBorderSize=0;
    auto& c=style.Colors;
    c[ImGuiCol_Text]={.945f,.953f,.972f,1};c[ImGuiCol_TextDisabled]={.60f,.67f,.77f,1};
    c[ImGuiCol_WindowBg]={.035f,.045f,.075f,1};c[ImGuiCol_ChildBg]={.055f,.072f,.115f,1};
    c[ImGuiCol_PopupBg]={.070f,.092f,.145f,1};c[ImGuiCol_Border]={.24f,.33f,.46f,.55f};
    c[ImGuiCol_FrameBg]={.086f,.122f,.192f,1};c[ImGuiCol_FrameBgHovered]={.125f,.195f,.310f,1};
    c[ImGuiCol_FrameBgActive]={.110f,.265f,.445f,1};c[ImGuiCol_Button]={.095f,.138f,.215f,1};
    c[ImGuiCol_ButtonHovered]={.125f,.235f,.385f,1};c[ImGuiCol_ButtonActive]={.150f,.310f,.515f,1};
    c[ImGuiCol_Header]={.110f,.255f,.430f,1};c[ImGuiCol_HeaderHovered]={.135f,.305f,.505f,1};
    c[ImGuiCol_HeaderActive]={.160f,.355f,.580f,1};
    c[ImGuiCol_CheckMark]=c[ImGuiCol_SliderGrab]=c[ImGuiCol_NavCursor]={.50f,.75f,1.00f,1};
    c[ImGuiCol_SliderGrabActive]={.74f,.88f,1,1};c[ImGuiCol_Separator]={.20f,.28f,.40f,.65f};
    c[ImGuiCol_ScrollbarBg]={0,0,0,0};c[ImGuiCol_ScrollbarGrab]={.30f,.39f,.52f,.70f};
    c[ImGuiCol_ScrollbarGrabHovered]={.40f,.54f,.72f,.90f};c[ImGuiCol_ScrollbarGrabActive]={.50f,.70f,.95f,1};
}

// Inline pill toggle: both OFF and ON remain visible.
inline bool Toggle(const char* label,bool* value) {
    const float f=ImGui::GetFontSize(),width=ImGui::GetContentRegionAvail().x,height=std::max(f*2.55f,44.f);
    const auto p=ImGui::GetCursorScreenPos();
    const bool pressed=ImGui::InvisibleButton(label,{width,height},ImGuiButtonFlags_EnableNav);if(pressed)*value=!*value;
    auto* draw=ImGui::GetWindowDrawList();
    const bool focused=ImGui::IsItemFocused();
    const bool hovered=ImGui::IsItemHovered();
    const ImU32 fill=hovered||focused?IM_COL32(34,68,116,210):IM_COL32(18,28,46,225);
    draw->AddRectFilled(p,{p.x+width,p.y+height},fill,12);
    draw->AddRect(p,{p.x+width,p.y+height},focused?IM_COL32(128,192,255,255):IM_COL32(92,126,174,78),12,0,focused?2.f:1.f);
    const float pillW=f*5.1f,pillH=f*1.48f;
    const ImVec2 pillA{p.x+width-pillW-f*.85f,p.y+(height-pillH)*.5f};
    const ImVec2 pillB{pillA.x+pillW,pillA.y+pillH};
    const float mid=pillA.x+pillW*.5f;
    draw->PushClipRect(p,{pillA.x-f*.5f,p.y+height},true);
    draw->AddText({p.x+f*1.0f,p.y+(height-f)*.5f},ImGui::GetColorU32(ImGuiCol_Text),label);
    draw->PopClipRect();
    draw->AddRectFilled(pillA,pillB,IM_COL32(10,16,28,225),8);
    draw->AddRect(pillA,pillB,IM_COL32(84,114,158,120),8,0,1);
    const ImU32 activeOn=IM_COL32(46,162,108,235);
    const ImU32 activeOff=IM_COL32(70,88,116,220);
    const ImU32 dimText=IM_COL32(146,160,182,155);
    const ImU32 brightText=IM_COL32(248,251,255,255);
    if(*value) draw->AddRectFilled({mid+1,pillA.y+2},{pillB.x-2,pillB.y-2},activeOn,6);
    else draw->AddRectFilled({pillA.x+2,pillA.y+2},{mid-1,pillB.y-2},activeOff,6);
    const ImVec2 offSz=ImGui::CalcTextSize("OFF"),onSz=ImGui::CalcTextSize("ON");
    draw->AddText({pillA.x+(pillW*.5f-offSz.x)*.5f,pillA.y+(pillH-offSz.y)*.5f},*value?dimText:brightText,"OFF");
    draw->AddText({mid+(pillW*.5f-onSz.x)*.5f,pillA.y+(pillH-onSz.y)*.5f},*value?brightText:dimText,"ON");
    return pressed;
}

// Flat top tab bar item with soft vertical fade glow and active bottom bar.
inline bool TopTabButton(const char* label,bool selected,float width,float height) {
    const auto p=ImGui::GetCursorScreenPos();
    const bool pressed=ImGui::InvisibleButton(label,{width,height},ImGuiButtonFlags_EnableNav);
    auto* draw=ImGui::GetWindowDrawList();
    const bool focused=ImGui::IsItemFocused();
    const bool hovered=ImGui::IsItemHovered();
    if(selected||hovered||focused) {
        const ImU32 topCol=IM_COL32(84,154,244,0);
        const ImU32 botCol=selected?IM_COL32(84,154,244,64):IM_COL32(84,154,244,36);
        draw->AddRectFilledMultiColor(p,{p.x+width,p.y+height},topCol,topCol,botCol,botCol);
    }
    if(selected) {
        draw->AddRectFilled({p.x+8.f,p.y+height-3.5f},{p.x+width-8.f,p.y+height},IM_COL32(122,190,255,255),2.f);
    } else if(focused) {
        draw->AddRectFilled({p.x+12.f,p.y+height-2.5f},{p.x+width-12.f,p.y+height},IM_COL32(122,190,255,170),2.f);
    }
    const ImVec2 sz=ImGui::CalcTextSize(label);
    const ImU32 fg=selected?IM_COL32(252,254,255,255):(hovered||focused?IM_COL32(228,238,252,240):IM_COL32(158,174,198,175));
    draw->PushClipRect({p.x+6,p.y},{p.x+width-6,p.y+height},true);
    draw->AddText({p.x+std::max(6.f,(width-sz.x)*.5f),p.y+(height-sz.y)*.5f-1.f},fg,label);
    draw->PopClipRect();
    return pressed;
}

// Section heading inside left/right settings panes.
inline void SectionHeading(const char* title,bool first=false) {
    if(!first) ImGui::Dummy(ImVec2(0,std::max(10.f,ImGui::GetFontSize()*.65f)));
    ImGui::PushStyleColor(ImGuiCol_Text,ImVec4(.55f,.68f,.86f,.82f));
    ImGui::TextUnformatted(title);
    ImGui::PopStyleColor();
    ImGui::Dummy(ImVec2(0,std::max(2.f,ImGui::GetFontSize()*.15f)));
}

// Left-pane option bar with generous padding and accent focus.
inline bool OptionBar(const char* id,const char* key,const char* value,bool selected,
                      bool valueAccent=false,bool* outFocused=nullptr,bool disabled=false) {
    const float f=ImGui::GetFontSize();
    const float width=ImGui::GetContentRegionAvail().x;
    const float height=std::max(f*2.55f,46.f);
    const auto p=ImGui::GetCursorScreenPos();
    if(disabled) ImGui::BeginDisabled();
    const bool pressed=ImGui::InvisibleButton(id,{width,height},ImGuiButtonFlags_EnableNav);
    const bool focused=ImGui::IsItemFocused();
    const bool hovered=ImGui::IsItemHovered();
    if(disabled) ImGui::EndDisabled();
    if(outFocused) *outFocused=focused;
    auto* draw=ImGui::GetWindowDrawList();
    const ImU32 fill=disabled?IM_COL32(14,20,34,130)
        :(selected?IM_COL32(36,84,146,165)
        :(hovered||focused?IM_COL32(30,62,108,145):IM_COL32(16,24,40,210)));
    const ImU32 border=disabled?IM_COL32(72,96,132,45)
        :(focused?IM_COL32(144,206,255,255)
        :(selected?IM_COL32(114,176,248,225)
        :(hovered?IM_COL32(112,168,236,165):IM_COL32(90,122,168,68))));
    const float borderW=(focused||selected)?2.0f:1.0f;
    draw->AddRectFilled(p,{p.x+width,p.y+height},fill,12.f);
    draw->AddRect(p,{p.x+width,p.y+height},border,12.f,0,borderW);
    if(selected && !disabled) {
        draw->AddRectFilled({p.x+4.f,p.y+9.f},{p.x+7.5f,p.y+height-9.f},IM_COL32(132,198,255,255),2.f);
    }
    const float padX=f*1.05f;
    const float valueW=(value&&*value)?ImGui::CalcTextSize(value).x:0.f;
    const float rightLimit=p.x+width-padX-(valueW>0.f?valueW+f*.75f:0.f);
    const ImU32 keyCol=disabled?IM_COL32(138,150,170,130)
        :(selected||focused?IM_COL32(252,254,255,255):IM_COL32(230,238,248,240));
    draw->PushClipRect({p.x+padX,p.y},{std::max(p.x+padX+4.f,rightLimit),p.y+height},true);
    draw->AddText({p.x+padX+(selected?f*.28f:0.f),p.y+(height-f)*.5f},keyCol,key);
    draw->PopClipRect();
    if(value && *value) {
        const ImU32 valCol=disabled?IM_COL32(138,150,170,120)
            :(valueAccent?IM_COL32(112,228,168,255)
            :(selected||focused?IM_COL32(198,226,255,255):IM_COL32(158,180,210,220)));
        draw->AddText({p.x+width-padX-valueW,p.y+(height-f)*.5f},valCol,value);
    }
    return pressed;
}

// Left-pane option bar with an inline OFF | ON pill switch.
inline bool OptionToggleBar(const char* id,const char* key,bool value,bool selected,
                            bool* outFocused=nullptr,bool disabled=false) {
    const float f=ImGui::GetFontSize();
    const float width=ImGui::GetContentRegionAvail().x;
    const float height=std::max(f*2.55f,46.f);
    const auto p=ImGui::GetCursorScreenPos();
    if(disabled) ImGui::BeginDisabled();
    const bool pressed=ImGui::InvisibleButton(id,{width,height},ImGuiButtonFlags_EnableNav);
    const bool focused=ImGui::IsItemFocused();
    const bool hovered=ImGui::IsItemHovered();
    if(disabled) ImGui::EndDisabled();
    if(outFocused) *outFocused=focused;
    auto* draw=ImGui::GetWindowDrawList();
    const ImU32 fill=disabled?IM_COL32(14,20,34,130)
        :(selected?IM_COL32(36,84,146,165)
        :(hovered||focused?IM_COL32(30,62,108,145):IM_COL32(16,24,40,210)));
    const ImU32 border=disabled?IM_COL32(72,96,132,45)
        :(focused?IM_COL32(144,206,255,255)
        :(selected?IM_COL32(114,176,248,225)
        :(hovered?IM_COL32(112,168,236,165):IM_COL32(90,122,168,68))));
    draw->AddRectFilled(p,{p.x+width,p.y+height},fill,12.f);
    draw->AddRect(p,{p.x+width,p.y+height},border,12.f,0,(focused||selected)?2.0f:1.0f);
    if(selected && !disabled)
        draw->AddRectFilled({p.x+4.f,p.y+9.f},{p.x+7.5f,p.y+height-9.f},IM_COL32(132,198,255,255),2.f);

    const float padX=f*1.05f;
    const float pillH=std::max(f*1.48f,26.f),pillW=std::max(f*4.5f,78.f);
    const ImVec2 pill{p.x+width-padX-pillW,p.y+(height-pillH)*.5f};
    const float half=pillW*.5f;
    draw->AddRectFilled(pill,{pill.x+pillW,pill.y+pillH},IM_COL32(12,18,32,235),7.f);
    draw->AddRect(pill,{pill.x+pillW,pill.y+pillH},IM_COL32(104,142,194,105),7.f,0,1.f);
    const ImVec2 segA=value?ImVec2{pill.x+half+2.f,pill.y+2.f}:ImVec2{pill.x+2.f,pill.y+2.f};
    const ImVec2 segB=value?ImVec2{pill.x+pillW-2.f,pill.y+pillH-2.f}:ImVec2{pill.x+half-2.f,pill.y+pillH-2.f};
    const ImU32 segFill=disabled?IM_COL32(50,62,82,140):(value?IM_COL32(46,166,102,245):IM_COL32(68,84,112,230));
    draw->AddRectFilled(segA,segB,segFill,5.f);
    const ImVec2 offSz=ImGui::CalcTextSize("OFF"),onSz=ImGui::CalcTextSize("ON");
    draw->AddText({pill.x+(half-offSz.x)*.5f,pill.y+(pillH-offSz.y)*.5f},
        value?IM_COL32(150,166,192,155):IM_COL32(252,254,255,255),"OFF");
    draw->AddText({pill.x+half+(half-onSz.x)*.5f,pill.y+(pillH-onSz.y)*.5f},
        value?IM_COL32(252,254,255,255):IM_COL32(150,166,192,155),"ON");

    const ImU32 keyCol=disabled?IM_COL32(138,150,170,130)
        :(selected||focused?IM_COL32(252,254,255,255):IM_COL32(230,238,248,240));
    draw->PushClipRect({p.x+padX,p.y},{std::max(p.x+padX+4.f,pill.x-f*.55f),p.y+height},true);
    draw->AddText({p.x+padX+(selected?f*.28f:0.f),p.y+(height-f)*.5f},keyCol,key);
    draw->PopClipRect();
    return pressed;
}

// Full-width slider with label and live value header above the bar (never clips).
inline bool SliderRow(const char* id,const char* label,float* value,float minVal,float maxVal,
                      const char* fmt="%.0f%%",bool* outDeactivated=nullptr) {
    const float f=ImGui::GetFontSize();
    const float width=ImGui::GetContentRegionAvail().x;
    char valBuf[64];
    std::snprintf(valBuf,sizeof(valBuf),fmt,*value);
    const float valW=ImGui::CalcTextSize(valBuf).x;
    const auto headerP=ImGui::GetCursorScreenPos();
    auto* draw=ImGui::GetWindowDrawList();
    draw->PushClipRect(headerP,{std::max(headerP.x+4.f,headerP.x+width-valW-f*.6f),headerP.y+f*1.3f},true);
    draw->AddText(headerP,IM_COL32(230,238,248,245),label);
    draw->PopClipRect();
    draw->AddText({headerP.x+width-valW,headerP.y},IM_COL32(138,204,255,255),valBuf);
    ImGui::Dummy({width,f*1.15f});
    ImGui::SetNextItemWidth(-1.f);
    const bool changed=ImGui::SliderFloat(id,value,minVal,maxVal,"");
    if(outDeactivated) *outDeactivated=ImGui::IsItemDeactivatedAfterEdit();
    ImGui::Dummy({0,std::max(2.f,f*.15f)});
    return changed;
}

inline bool SliderIntRow(const char* id,const char* label,int* value,int minVal,int maxVal,
                         const char* valueText=nullptr) {
    const float f=ImGui::GetFontSize();
    const float width=ImGui::GetContentRegionAvail().x;
    char valBuf[64];
    if(valueText) std::snprintf(valBuf,sizeof(valBuf),"%s",valueText);
    else std::snprintf(valBuf,sizeof(valBuf),"%d",*value);
    const float valW=ImGui::CalcTextSize(valBuf).x;
    const auto headerP=ImGui::GetCursorScreenPos();
    auto* draw=ImGui::GetWindowDrawList();
    draw->PushClipRect(headerP,{std::max(headerP.x+4.f,headerP.x+width-valW-f*.6f),headerP.y+f*1.3f},true);
    draw->AddText(headerP,IM_COL32(230,238,248,245),label);
    draw->PopClipRect();
    draw->AddText({headerP.x+width-valW,headerP.y},IM_COL32(138,204,255,255),valBuf);
    ImGui::Dummy({width,f*1.15f});
    ImGui::SetNextItemWidth(-1.f);
    const bool changed=ImGui::SliderInt(id,value,minVal,maxVal,"");
    ImGui::Dummy({0,std::max(2.f,f*.15f)});
    return changed;
}

// Right-pane selectable choice bar.
inline bool ChoiceBar(const char* id,const char* label,bool active,const char* badge=nullptr) {
    const float f=ImGui::GetFontSize();
    const float width=ImGui::GetContentRegionAvail().x;
    const float height=std::max(f*2.45f,44.f);
    const auto p=ImGui::GetCursorScreenPos();
    const bool pressed=ImGui::InvisibleButton(id,{width,height},ImGuiButtonFlags_EnableNav);
    const bool focused=ImGui::IsItemFocused();
    const bool hovered=ImGui::IsItemHovered();
    auto* draw=ImGui::GetWindowDrawList();
    const ImU32 fill=active?IM_COL32(36,92,158,200):(hovered||focused?IM_COL32(30,62,108,165):IM_COL32(18,28,46,215));
    const ImU32 border=focused?IM_COL32(148,208,255,255):(active?IM_COL32(116,184,252,235):IM_COL32(90,122,168,72));
    draw->AddRectFilled(p,{p.x+width,p.y+height},fill,12.f);
    draw->AddRect(p,{p.x+width,p.y+height},border,12.f,0,(focused||active)?2.f:1.f);
    const float padX=f*1.05f;
    const char* rightText=badge?badge:(active?"ACTIVE":nullptr);
    const float rightW=rightText?ImGui::CalcTextSize(rightText).x:0.f;
    draw->PushClipRect({p.x+padX,p.y},{p.x+width-padX-(rightW>0.f?rightW+f*.75f:0.f),p.y+height},true);
    draw->AddText({p.x+padX,p.y+(height-f)*.5f},active||focused?IM_COL32(252,254,255,255):IM_COL32(226,235,246,238),label);
    draw->PopClipRect();
    if(rightText) {
        draw->AddText({p.x+width-padX-rightW,p.y+(height-f)*.5f},
            active?IM_COL32(112,228,168,255):IM_COL32(160,180,208,210),rightText);
    }
    return pressed;
}

inline int ActiveControlsSection = 0;
inline std::atomic<int> MobileMotionSourceMode{0}; // 0=Automatic, 1=Controller only, 2=Device only
inline std::atomic<int> ActiveMotionSensorKind{0}; // 0=None, 1=Controller, 2=Device

// Right-pane detail heading and description.
inline void DetailHeader(const char* title,const char* description=nullptr) {
    ImGui::SetWindowFontScale(1.16f);
    ImGui::PushStyleColor(ImGuiCol_Text,ImVec4(.56f,.80f,1.0f,1.0f));
    ImGui::TextUnformatted(title);
    ImGui::PopStyleColor();
    ImGui::SetWindowFontScale(1.0f);
    if(description && *description) {
        ImGui::Dummy(ImVec2(0,4.f));
        ImGui::PushStyleColor(ImGuiCol_Text,ImVec4(.72f,.78f,.88f,.95f));
        ImGui::TextWrapped("%s",description);
        ImGui::PopStyleColor();
    }
    ImGui::Dummy(ImVec2(0,8.f));
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0,10.f));
}
}
