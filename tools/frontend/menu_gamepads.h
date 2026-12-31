// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ship/Context.h"
#include "ship/controller/controldeck/ControlDeck.h"
#include <backends/imgui_impl_sdl2.h>
#include <algorithm>
#include <cmath>
#include <vector>
namespace RetunedFrontend {
// Borrow the gameplay device manager's live handles. ImGui's independent auto
// discovery can miss controllers during startup or after reconnecting.
inline void UpdateMenuGamepads() {
 auto* context=Ship::Context::GetRawInstance();
 auto deck=context?context->GetControlDeck():nullptr;
 auto devices=deck?deck->GetConnectedPhysicalDeviceManager():nullptr;
 if(!devices)return;
 devices->RefreshConnectedSDLGamepads();
 std::vector<SDL_GameController*> pads;
 for(const auto& [id,pad]:devices->GetConnectedSDLGamepadsForPort(0))
  if(pad && SDL_GameControllerGetAttached(pad))pads.push_back(pad);
 // Manual mode copies the list and does not close the borrowed handles.
 ImGui_ImplSDL2_SetGamepadMode(ImGui_ImplSDL2_GamepadMode_Manual,
                             pads.empty()?nullptr:pads.data(),static_cast<int>(pads.size()));
}

// Dear ImGui uses GamepadDpad* for item focus and GamepadLStick* only for window
// scrolling. Merge Left Stick cardinal deflection into GamepadDpad* after
// ImGui_ImplSDL2_NewFrame() so both Left Stick and D-pad navigate menus cleanly,
// and route Right Stick Y to smooth window scroll.
inline void ApplyLeftStickMenuNav(bool menuVisible) {
 auto* context=Ship::Context::GetRawInstance();
 auto deck=context?context->GetControlDeck():nullptr;
 auto devices=deck?deck->GetConnectedPhysicalDeviceManager():nullptr;
 if(!devices)return;
 auto& io=ImGui::GetIO();
 if(!menuVisible)return;

 bool dpadLeft=false,dpadRight=false,dpadUp=false,dpadDown=false;
 float lx=0.f,ly=0.f,ry=0.f;
 bool anyPad=false;
 for(const auto& [id,pad]:devices->GetConnectedSDLGamepadsForPort(0)) {
  if(!pad || !SDL_GameControllerGetAttached(pad))continue;
  anyPad=true;
  dpadLeft|=SDL_GameControllerGetButton(pad,SDL_CONTROLLER_BUTTON_DPAD_LEFT)!=0;
  dpadRight|=SDL_GameControllerGetButton(pad,SDL_CONTROLLER_BUTTON_DPAD_RIGHT)!=0;
  dpadUp|=SDL_GameControllerGetButton(pad,SDL_CONTROLLER_BUTTON_DPAD_UP)!=0;
  dpadDown|=SDL_GameControllerGetButton(pad,SDL_CONTROLLER_BUTTON_DPAD_DOWN)!=0;
  const float x=std::clamp(SDL_GameControllerGetAxis(pad,SDL_CONTROLLER_AXIS_LEFTX)/32767.f,-1.f,1.f);
  const float y=std::clamp(SDL_GameControllerGetAxis(pad,SDL_CONTROLLER_AXIS_LEFTY)/32767.f,-1.f,1.f);
  const float r=std::clamp(SDL_GameControllerGetAxis(pad,SDL_CONTROLLER_AXIS_RIGHTY)/32767.f,-1.f,1.f);
  if(std::abs(x)>std::abs(lx))lx=x;
  if(std::abs(y)>std::abs(ly))ly=y;
  if(std::abs(r)>std::abs(ry))ry=r;
 }
 if(!anyPad)return;

 // Hysteresis deadzone with dominant cardinal axis lock so slight diagonals do not double-fire.
 static int activeDir=-1; // -1=none, 0=left, 1=right, 2=up, 3=down
 constexpr float kEnter=0.52f,kRelease=0.34f;
 const float ax=std::abs(lx),ay=std::abs(ly);
 auto heldFor=[&](int dir)->float {
  switch(dir){case 0:return -lx;case 1:return lx;case 2:return -ly;case 3:return ly;default:return 0.f;}
 };
 if(activeDir>=0 && heldFor(activeDir)<kRelease)activeDir=-1;
 if(activeDir<0) {
  if(ax>=kEnter && ax>=ay) activeDir=lx<0.f?0:1;
  else if(ay>=kEnter) activeDir=ly<0.f?2:3;
 } else {
  // Allow crisp snap to the stronger perpendicular axis if pushed past enter threshold.
  if((activeDir<=1) && ay>=kEnter && ay>ax*1.25f) activeDir=ly<0.f?2:3;
  else if((activeDir>=2) && ax>=kEnter && ax>ay*1.25f) activeDir=lx<0.f?0:1;
 }

 io.AddKeyEvent(ImGuiKey_GamepadDpadLeft,dpadLeft || activeDir==0);
 io.AddKeyEvent(ImGuiKey_GamepadDpadRight,dpadRight || activeDir==1);
 io.AddKeyEvent(ImGuiKey_GamepadDpadUp,dpadUp || activeDir==2);
 io.AddKeyEvent(ImGuiKey_GamepadDpadDown,dpadDown || activeDir==3);

 // Suppress raw LStick window-scroll jitter; route Right Stick Y to smooth pane scroll instead.
 const float scrollDead=0.25f;
 const float scrollUp=ry<-scrollDead?std::clamp((-ry-scrollDead)/(1.f-scrollDead),0.f,1.f):0.f;
 const float scrollDown=ry>scrollDead?std::clamp((ry-scrollDead)/(1.f-scrollDead),0.f,1.f):0.f;
 io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickLeft,false,0.f);
 io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickRight,false,0.f);
 io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickUp,scrollUp>0.f,scrollUp);
 io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickDown,scrollDown>0.f,scrollDown);
}
}
