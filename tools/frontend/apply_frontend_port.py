"""Install the blue unified menu and the shared Reframed option bridge."""
from pathlib import Path
import argparse,re,sys
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'reframed'))
from apply_native_port import edit

def preserve_placed_ui_frames(runtime):
    visual = runtime / 'oot3d_native_pica_visual_frame.cpp'
    edit(visual, 'Oot3dPicaVisualTransitionStats\nAnalyzeVisualTransitionWithMatching(',
         'bool IsDiscretePlacedUi(const Oot3dPicaVulkanDrawPlan& draw) {\n'
         '    return draw.CompositionDomain == Oot3dPicaCompositionDomain::Ui ||\n'
         '           (draw.CompositionDomain == Oot3dPicaCompositionDomain::Unknown &&\n'
         '            draw.Composition.Layer == Oot3dPicaCompositionLayer::Ui);\n'
         '}\n\n'
         'Oot3dPicaVisualTransitionStats\nAnalyzeVisualTransitionWithMatching(')
    # UI vertices and UVs may identify a different action label in the next
    # guest frame. Do not synthesize intermediate positions for placed UI.
    edit(visual, '        VisualDrawDeltaFlags delta;\n        delta.PerInstanceVertex =',
         '        if (IsDiscretePlacedUi(currentDraw)) continue;\n'
         '        VisualDrawDeltaFlags delta;\n        delta.PerInstanceVertex =')
    edit(visual, '    output = current;\n    const bool rigidModelView = InterpolateCompatibleVisualRenderState(',
         '    output = current;\n    if (IsDiscretePlacedUi(current)) return;\n'
         '    const bool rigidModelView = InterpolateCompatibleVisualRenderState(')
    edit(visual, '        auto& sampled = output.Draws[currentIndex];\n        if (match.has_value()) {',
         '        auto& sampled = output.Draws[currentIndex];\n'
         '        if (IsDiscretePlacedUi(currentDraw)) {\n'
         '            sampled = currentDraw;\n'
         '            continue;\n'
         '        }\n'
         '        if (match.has_value()) {')
    edit(visual, '        sampled.HasVertexBindingOverrides = false;\n\n        const auto match = matching.PreviousByCurrent[currentIndex];',
         '        sampled.HasVertexBindingOverrides = false;\n'
         '        if (IsDiscretePlacedUi(currentDraw)) continue;\n\n'
         '        const auto match = matching.PreviousByCurrent[currentIndex];')


def apply(engine):
    source=Path(__file__).parent
    from apply_movement_stick import apply as apply_movement
    apply_movement(engine)
    runtime=engine/'tools/oot3d/native_game_runtime'
    preserve_placed_ui_frames(runtime)
    gui=engine/'runtime/three_ds_recomp/src/fast/Fast3dGui.cpp'
    text=gui.read_text()
    marker='// ReTuned frontend is shared with the Switch OpenGL backend.\n#if defined(__SWITCH__)\n'
    if marker in text:
        start=text.index(marker);end=text.index('#endif',start)+len('#endif')
        text=text[:start]+text[start:end].replace('#if defined(__SWITCH__)\n','').replace('#endif','')+text[end:]
        gui.write_text(text)
    for path in (runtime/'oot3d_native_a32_window_setup.cpp',runtime/'oot3d_native_a32_window_frame.cpp',engine/'runtime/three_ds_recomp/src/fast/Fast3dGui.cpp'):
        seen=set();lines=[]
        for line in path.read_text().splitlines(keepends=True):
            if line.startswith('#include ') and 'retuned_' in line:
                if line in seen:continue
                seen.add(line)
            lines.append(line)
        path.write_text(''.join(lines))
    (runtime/'retuned_reframed_settings.h').write_text((source/'reframed_settings.h').read_text())
    (runtime/'retuned_ocarina_lifecycle.h').write_text((source/'ocarina_lifecycle.h').read_text())
    include=engine/'runtime/three_ds_recomp/include/fast/oot3d'
    (include/'retuned_blue_style.h').write_text((source/'blue_style.h').read_text())
    (include/'retuned_android_save_files.h').write_text((source.parents[1]/'tools/native/android/save_files_ui.h').read_text())
    graphics=engine/'runtime/three_ds_recomp/src/fast/oot3d/graphics_settings_window.cpp'
    from panel_staging import refresh_panel_draw
    refresh_panel_draw(engine)
    edit(graphics,'#include <algorithm>','#include <algorithm>\n#include <atomic>')
    edit(graphics,'#include <algorithm>','#include <algorithm>\n#include "fast/oot3d/retuned_android_save_files.h"')
    edit(graphics,'namespace Fast::Oot3d {','namespace Fast::Oot3d {\nnamespace { std::atomic<bool> UnifiedSettingsRequested{false}; std::atomic<bool> UnifiedSettingsToggleRequested{false}; }\nvoid RequestUnifiedSettings() { UnifiedSettingsRequested.store(true); }\nbool TakeUnifiedSettingsRequest() { return UnifiedSettingsRequested.exchange(false); }\nvoid RequestUnifiedSettingsToggle() { UnifiedSettingsToggleRequested.store(true); }\nbool TakeUnifiedSettingsToggleRequest() { return UnifiedSettingsToggleRequested.exchange(false); }')
    edit(include/'graphics_settings_window.h','void DrawDisplayConfirmation();','void DrawDisplayConfirmation();\nvoid RequestUnifiedSettings();\nbool TakeUnifiedSettingsRequest();\nvoid RequestUnifiedSettingsToggle();\nbool TakeUnifiedSettingsToggleRequest();')
    gui=engine/'runtime/three_ds_recomp/src/fast/Fast3dGui.cpp'
    edit(gui,'#include "fast/oot3d/graphics_settings_window.h"','#include "fast/oot3d/graphics_settings_window.h"\n#include "fast/oot3d/retuned_blue_style.h"')
    text=gui.read_text();start=text.index('    void Draw() override {',text.index('class Oot3dGraphicsSettingsWindow'));end=text.index('\n  protected:',start)
    text=text[:start]+(source/'gui_draw.cpp.inc').read_text()+text[end:];gui.write_text(text)
    edit(gui,'sdlEvent.key.keysym.scancode == SDL_SCANCODE_F1 &&','(sdlEvent.key.keysym.scancode == SDL_SCANCODE_F1 || sdlEvent.key.keysym.scancode == SDL_SCANCODE_AC_BACK ||\n                         (sdlEvent.key.keysym.scancode == SDL_SCANCODE_COMMA && (sdlEvent.key.keysym.mod & (KMOD_GUI|KMOD_CTRL)))) &&')
    setup=runtime/'oot3d_native_a32_window_setup.cpp'
    edit(setup,'#include "oot3d_native_a32_window_session.h"','#include "oot3d_native_a32_window_session.h"\n#include "retuned_reframed_settings.h"\n#include "fast/oot3d/retuned_game_icons.h"')
    if 'RetunedFrontend::ConfigureGameIcons(' not in setup.read_text():
        edit(setup,'  hostConfig.RomFsImageSize = manifest->RomFsImageSize;',
             '  hostConfig.RomFsImageSize = manifest->RomFsImageSize;\n  RetunedFrontend::ConfigureGameIcons(manifest->RomFsImagePath, manifest->RomFsImageOffset, manifest->RomFsImageSize);')
    edit(setup, '  if (!launch.TopScreenTextureOverridePackPath.empty()) {\n    const auto fontPath = launch.TopScreenTextureOverridePackPath.parent_path() / "font_coverage.zip";',
         '  {\n    const auto fontPath = launch.UiProfile == Oot3dNativeGame::Oot3dUiProfile::Reframed\n        ? launch.A32ProcessManifestPath.parent_path() / "font_coverage.zip"\n        : launch.TopScreenTextureOverridePackPath.parent_path() / "font_coverage.zip";')
    if 'hostConfig.OpenFrontendSettings =' not in setup.read_text():
        edit(setup,'  hostConfig.SystemLanguage = languageSettings->SystemId();','  hostConfig.OpenFrontendSettings = [] { Fast::Oot3d::RequestUnifiedSettings(); };\n  hostConfig.SystemLanguage = languageSettings->SystemId();')
    text=setup.read_text()
    text=re.sub(r'  if \(launch\.UiProfile == Oot3dNativeGame::Oot3dUiProfile::Reframed\)\n    for \(const auto\* page : \{[^\n]+\}\)\n      applicationSettingsTabs\.push_back\(std::make_shared<RetunedFrontend::Panel>\(page\)\);\n', '', text)
    marker='  // F1 order: the scene lights join Lighting > Lights & Shadows; then'
    registration='  if (launch.UiProfile == Oot3dNativeGame::Oot3dUiProfile::Reframed)\n    for (const auto* page : {"Camera", "Reframed controls", "HUD", "Quality of life"})\n      applicationSettingsTabs.push_back(std::make_shared<RetunedFrontend::Panel>(page));\n'
    assert marker in text
    setup.write_text(text.replace(marker,registration+marker,1))
    if 'RetunedFrontend::Current().Initialize(launch.A32ProcessManifestPath);' not in setup.read_text():
        edit(setup,'  context = Ship::Context::GetRawInstance();','  context = Ship::Context::GetRawInstance();\n  if (launch.UiProfile == Oot3dNativeGame::Oot3dUiProfile::Reframed) {\n    RetunedFrontend::SetSaveEditorBackupDirectory(saveDataDirectory);\n    RetunedFrontend::Current().Initialize(launch.A32ProcessManifestPath);\n  }')
    frame=runtime/'oot3d_native_a32_window_frame.cpp'
    edit(frame,'#include "oot3d_native_a32_window_session.h"','#include "oot3d_native_a32_window_session.h"\n#include "retuned_reframed_settings.h"')
    edit(frame,'  const auto hidUpdate = hostServices.AdvanceHidToCurrentTick(',
         '  if (launch.UiProfile == Oot3dNativeGame::Oot3dUiProfile::Reframed) RetunedFrontend::Current().Apply(process, inputFrame.Hid.Buttons);\n  const auto hidUpdate = hostServices.AdvanceHidToCurrentTick(')
    edit(runtime/'oot3d_native_a32_ctr_host.h','struct NativeA32CtrHostConfig {','struct NativeA32CtrHostConfig {\n    std::function<void()> OpenFrontendSettings;')
    edit(runtime/'oot3d_native_a32_ctr_host.cpp','    case 0x08: {','    case 0x7E: {\n        event.Name = "OpenFrontendSettings";\n        if (!mConfig.OpenFrontendSettings) return {NativeA32HostAction::Fault};\n        mConfig.OpenFrontendSettings();state.r[0]=kResultSuccess;event.Handled=true;\n        mSvcEvents.push_back(std::move(event));return {NativeA32HostAction::Resume};\n    }\n    case 0x08: {')
    edit(runtime/'oot3d_native_controls_settings_panel.cpp', '"ZL", "ZR", "Select", "Start",', '"ZL", "ZR", "Inventory / pause", "Settings",')
    controls_panel=runtime/'oot3d_native_controls_settings_panel.cpp'
    panel=controls_panel.read_text()
    body=panel.index('  void Draw() override {')
    marker = next(m for m in ('    switch (RetunedFrontend::ActiveControlsSection)', '    ImGui::TextDisabled("Select a binding', '    DrawProfile();') if m in panel)
    start=panel.index(marker,body)
    end=panel.index('    DrawBindingCapture();',start)
    panel=panel[:start]+(source/'controls_sections.cpp.inc').read_text()+panel[end:]
    start=panel.index('    if (mControlDraft != frameStartDraft)',body)
    end=panel.index('    DrawPersistence();',start)
    panel=panel[:start]+(source/'control_changes.cpp.inc').read_text()+panel[end:]
    start=panel.index('  void DrawBindings()');end=panel.index('  void DrawBindingGroup(',start)
    panel=panel[:start]+(source/'bindings_draw.cpp.inc').read_text()+panel[end:]
    start=panel.index('  void DrawBindingGroup(');end=panel.index('\n  void DrawAnalog()',start)
    panel=panel[:start]+(source/'binding_rows.cpp.inc').read_text()+panel[end:]
    controls_panel.write_text(panel)
    for styled in (controls_panel,graphics):
        text=styled.read_text()
        if '#include "fast/oot3d/retuned_blue_style.h"' not in text:
            text='#include "fast/oot3d/retuned_blue_style.h"\n'+text
        styled.write_text(text.replace('ImGui::Checkbox(', 'RetunedFrontend::Toggle('))
    fonts=source.parents[1]/'resources/fonts/interface'
    faces={'InterfaceFont':'FiraSans-Regular.ttf','InterfaceBold':'FiraSans-Bold.ttf',
           'InterfaceHeading':'FiraSansCondensed-Regular.ttf','InterfaceHeadingBold':'FiraSansCondensed-Bold.ttf',
           'InterfaceDisplay':'AlegreyaSC-Regular.ttf'}
    font_header=include/'retuned_interface_font.h'
    font_header.write_text('#pragma once\nnamespace RetunedFrontend {\n'+''.join(
        'inline unsigned char '+symbol+'[] = {'+','.join(str(byte) for byte in (fonts/name).read_bytes())+'};\n'
        for symbol,name in faces.items())+'}\n')
    gui_core=engine/'runtime/three_ds_recomp/src/ship/window/gui/Gui.cpp'
    edit(gui_core,'#include "ship/window/gui/Gui.h"','#include "ship/window/gui/Gui.h"\n#include "fast/oot3d/retuned_interface_font.h"\n#include "fast/oot3d/retuned_interface_metrics.h"')
    edit(gui_core,'    mImGuiIo->Fonts->AddFontDefault();',
         '    ImFontConfig interfaceFont; interfaceFont.FontDataOwnedByAtlas=false;\n    interfaceFont.OversampleH=2; interfaceFont.OversampleV=2;\n    mImGuiIo->Fonts->AddFontFromMemoryTTF(RetunedFrontend::InterfaceFont,sizeof(RetunedFrontend::InterfaceFont),RetunedFrontend::InterfaceFontPixels(),&interfaceFont);\n    mImGuiIo->FontGlobalScale=RetunedFrontend::InterfaceFontScale();')
    edit(gui_core,'                                                          &iconsConfig, sIconsRanges);',
         '                                                          &iconsConfig, sIconsRanges);\n    RetunedFrontend::InterfaceBoldFont=mImGuiIo->Fonts->AddFontFromMemoryTTF(RetunedFrontend::InterfaceBold,sizeof(RetunedFrontend::InterfaceBold),RetunedFrontend::InterfaceFontPixels(),&interfaceFont);')
    extra_fonts='\n'.join('    RetunedFrontend::'+pointer+'=mImGuiIo->Fonts->AddFontFromMemoryTTF(RetunedFrontend::'+symbol+',sizeof(RetunedFrontend::'+symbol+'),RetunedFrontend::InterfaceFontPixels(),&interfaceFont);'
        for pointer,symbol in (('InterfaceHeadingFont','InterfaceHeading'),('InterfaceHeadingBoldFont','InterfaceHeadingBold'),('InterfaceDisplayFont','InterfaceDisplay')))
    if 'RetunedFrontend::InterfaceHeadingFont=' not in gui_core.read_text():
        line='    RetunedFrontend::InterfaceBoldFont=mImGuiIo->Fonts->AddFontFromMemoryTTF(RetunedFrontend::InterfaceBold,sizeof(RetunedFrontend::InterfaceBold),RetunedFrontend::InterfaceFontPixels(),&interfaceFont);'
        edit(gui_core,line,line+'\n'+extra_fonts)
    edit(gui_core,'    float baseFontSize = 13.0f;','    float baseFontSize = RetunedFrontend::InterfaceFontPixels();')
    (include/'retuned_texture_aliases.h').write_text((source/'texture_aliases.h').read_text())
    (runtime/'retuned_load_texture_aliases.h').write_text((source/'load_texture_aliases.h').read_text())
    texture_header=engine/'runtime/three_ds_recomp/include/oot3d/renderer/azahar_texture_pack.h'
    texture_cpp=engine/'runtime/three_ds_recomp/src/fast/oot3d/azahar_texture_pack.cpp'
    edit(texture_header,'#pragma once','#pragma once\n#include "fast/oot3d/retuned_texture_aliases.h"')
    edit(texture_header,'    void Configure(AzaharTexturePackConfiguration configuration);','    void Configure(AzaharTexturePackConfiguration configuration);\n    void SetHashAliases(std::vector<TextureHashAlias> aliases);')
    edit(texture_cpp,'    void Configure(AzaharTexturePackConfiguration configuration) {',
         '    void SetHashAliases(std::vector<TextureHashAlias> aliases) {\n        std::scoped_lock lock(mMutex);\n        if(mHashAliases==aliases)return;\n        mHashAliases=std::move(aliases);\n        if(mConfigured)RequestRebuildLocked();\n    }\n    void Configure(AzaharTexturePackConfiguration configuration) {')
    edit(texture_cpp,'    PackState mPack;','    PackState mPack;\n    std::vector<TextureHashAlias> mHashAliases;')
    edit(texture_cpp,'            index = IndexTexturePack(loadDirectory, pack, unsupported, materials, &error);',
         '            index = IndexTexturePack(loadDirectory, pack, unsupported, materials, &error);\n            {std::scoped_lock lock(mMutex);ApplyTextureHashAliases(index,mHashAliases,pack.UseNewHash);}')
    edit(texture_cpp,'void AzaharTexturePackRuntime::Reload() {',
         'void AzaharTexturePackRuntime::SetHashAliases(std::vector<TextureHashAlias> aliases) { mImpl->SetHashAliases(std::move(aliases)); }\n\nvoid AzaharTexturePackRuntime::Reload() {')
    from apply_hud_items import apply as apply_hud_items
    apply_hud_items(engine)
    if '#include "retuned_load_texture_aliases.h"' not in setup.read_text():
        setup.write_text('#include "retuned_load_texture_aliases.h"\n'+setup.read_text())
    edit(setup,'  hostConfig.WritableHidSharedMemory = launch.UiProfile == Oot3dNativeGame::Oot3dUiProfile::Reframed;',
         '  if(launch.UiProfile == Oot3dNativeGame::Oot3dUiProfile::Reframed)RetunedFrontend::LoadTextureAliases(launch.A32ProcessManifestPath);\n  hostConfig.WritableHidSharedMemory = launch.UiProfile == Oot3dNativeGame::Oot3dUiProfile::Reframed;')
    (include/'retuned_tab_hints.h').write_text((source/'tab_hints.h').read_text())
    (include/'retuned_settings_button.h').write_text((source/'settings_button.h').read_text())
    (include/'retuned_reframed_touch.h').write_text((source/'reframed_touch.h').read_text())
    edit(frame,'#include "retuned_reframed_settings.h"','#include "retuned_reframed_settings.h"\n#include "fast/oot3d/retuned_settings_button.h"\n#include "fast/oot3d/retuned_reframed_touch.h"')
    edit(gui,'#include "fast/oot3d/retuned_blue_style.h"','#include "fast/oot3d/retuned_blue_style.h"\n#include "fast/oot3d/retuned_tab_hints.h"')
    if 'RetunedFrontend::DrawTabHints();' not in gui.read_text():
        edit(gui,'void Fast3dGui::DrawMenu() {\n    Ship::Gui::DrawMenu();',
             'void Fast3dGui::DrawMenu() {\n    Ship::Gui::DrawMenu();\n    if(!GetAnyGuiWindowVisible())RetunedFrontend::DrawTabHints();')
    host=runtime/'oot3d_native_a32_ctr_host.cpp'
    edit(runtime/'oot3d_native_a32_ctr_host.h','    std::function<void()> OpenFrontendSettings;','    std::function<void()> OpenFrontendSettings;\n    std::function<void()> PublishPauseTabHints;')
    if '#include "fast/oot3d/retuned_tab_hints.h"' not in setup.read_text():
        setup.write_text('#include "fast/oot3d/retuned_tab_hints.h"\n'+setup.read_text())
    edit(setup,'  hostConfig.OpenFrontendSettings = [] { Fast::Oot3d::RequestUnifiedSettings(); };','  hostConfig.OpenFrontendSettings = [] { Fast::Oot3d::RequestUnifiedSettings(); };\n  hostConfig.PublishPauseTabHints = [] { RetunedFrontend::PublishTabHints(); };')
    edit(host,'    case 0x7E: {','    case 0x7D: {\n        if(mConfig.PublishPauseTabHints)mConfig.PublishPauseTabHints();state.r[0]=kResultSuccess;\n        event.Name="ShowPauseTabHints";event.Handled=true;mSvcEvents.push_back(std::move(event));\n        return {NativeA32HostAction::Resume};\n    }\n    case 0x7E: {')
    edit(runtime/'oot3d_native_a32_window_session.h','  bool quickSaveKeyWasDown', '  bool reframedSettingsHeld=false;\n  bool quickSaveKeyWasDown')
    edit(frame,'  auto physicalInputFrame =',
         '  {\n'
         '    uint32_t fileSelectState = 0U;\n'
         '    process.Memory().Read32(0x00504FB0U, &fileSelectState);\n'
         '    RetunedFrontend::UpdateSingleScreenTouchState(\n'
         '        launch.UiProfile == Oot3dNativeGame::Oot3dUiProfile::Reframed,\n'
         '        uiLifecycleBridge.NativePresentationActive(oot3d::ui::UiSubsystem::NameEntry),\n'
         '        uiLifecycleBridge.NativePresentationActive(oot3d::ui::UiSubsystem::FileSelect),\n'
         '        uiLifecycleBridge.NativeVersionChoiceBackdropGuestAddress().has_value(),\n'
         '        fileSelectState);\n'
         '  }\n'
         '  auto physicalInputFrame =')
    edit(frame,'  if (physicalInputFrame.Exit || devLabQuit) {',
         '  if(launch.UiProfile == Oot3dNativeGame::Oot3dUiProfile::Reframed) {\n    const auto settingsButton=Oot3dNativeGame::NativeA32HidButtonMask(Oot3dNativeGame::NativeA32HidButton::Start);\n    if(RetunedFrontend::RouteSettingsButton(physicalInputFrame.Hid.Buttons,settingsButton,reframedSettingsHeld,\n        controlConfigRuntime->BindingCaptureStatus().Phase != ThreeDsRecomp::Input::BindingCapturePhase::Idle &&\n        controlConfigRuntime->BindingCaptureStatus().Phase != ThreeDsRecomp::Input::BindingCapturePhase::Cancelled))Fast::Oot3d::RequestUnifiedSettingsToggle();\n  }\n  if (physicalInputFrame.Exit || devLabQuit) {')
    edit(controls_panel,'"Inventory / pause", "Save menu",','"Inventory / pause", "Settings",')
    window_input=runtime/'oot3d_native_a32_window_input.cpp'
    if '#include "fast/oot3d/retuned_reframed_touch.h"' not in window_input.read_text():
        edit(window_input,'#include "oot3d_native_a32_window_shared.h"',
             '#include "oot3d_native_a32_window_shared.h"\n#include "fast/oot3d/retuned_reframed_touch.h"')
    edit(window_input,'  const bool mouseCaptured = hostGuiVisible;',
         '  const bool mouseCaptured = hostGuiVisible || nativeFrontendTouchEnabled;')
    edit(window_input,
         '    const auto touch = Oot3dNativeGame::MapHostPointerToNativeA32Touch(\n'
         '        pointer.x, pointer.y, window.GetWidth(), window.GetHeight(),\n'
         '        window.GetMouseState(Ship::LUS_MOUSE_BTN_LEFT),\n'
         '        topScreenUiProfile\n'
         '            ? Oot3dNativeGame::NativeA32TouchPresentation::TopScreen400x240\n'
         '            : Oot3dNativeGame::NativeA32TouchPresentation::\n'
         '                  NativeLowerScreen320x240);\n'
         '    frame.Hid.TouchX = touch.X;\n'
         '    frame.Hid.TouchY = touch.Y;\n'
         '    frame.Hid.TouchPressed = touch.Pressed;',
         '    if (RetunedFrontend::SingleScreenTouchActive.load(std::memory_order_relaxed) &&\n'
         '        !topScreenUiProfile) {\n'
         '      const auto mapped = RetunedFrontend::MapSingleScreenPointerTouch(\n'
         '          static_cast<float>(pointer.x), static_cast<float>(pointer.y),\n'
         '          window.GetWidth(), window.GetHeight(),\n'
         '          window.GetMouseState(Ship::LUS_MOUSE_BTN_LEFT),\n'
         '          static_cast<RetunedFrontend::SingleScreenTouchMode>(\n'
         '              RetunedFrontend::SingleScreenTouchModeState.load(std::memory_order_relaxed)),\n'
         '          RetunedFrontend::SingleScreenFileSelectReplayBack.load(std::memory_order_relaxed));\n'
         '      frame.Hid.TouchX = mapped.X;\n'
         '      frame.Hid.TouchY = mapped.Y;\n'
         '      frame.Hid.TouchPressed = mapped.Pressed;\n'
         '    } else {\n'
         '      const auto touch = Oot3dNativeGame::MapHostPointerToNativeA32Touch(\n'
         '          pointer.x, pointer.y, window.GetWidth(), window.GetHeight(),\n'
         '          window.GetMouseState(Ship::LUS_MOUSE_BTN_LEFT),\n'
         '          topScreenUiProfile\n'
         '              ? Oot3dNativeGame::NativeA32TouchPresentation::TopScreen400x240\n'
         '              : Oot3dNativeGame::NativeA32TouchPresentation::\n'
         '                    NativeLowerScreen320x240);\n'
         '      frame.Hid.TouchX = touch.X;\n'
         '      frame.Hid.TouchY = touch.Y;\n'
         '      frame.Hid.TouchPressed = touch.Pressed;\n'
         '    }')
    edit(window_input,'  ThreeDsRecomp::Input::SampleSdlController(',
         '  if(hostGuiVisible) {\n    const auto index=static_cast<size_t>(NativeControlAction::Start);\n    host.Actions[index]=ThreeDsRecomp::Input::IsHostBindingHeld(config.Bindings[index],enabledDevices,rawButtonSource);\n  }\n\n  ThreeDsRecomp::Input::SampleSdlController(')
    controls=runtime/'oot3d_native_control_config.cpp'
    edit(controls,'SetKeyboardBinding(config, NativeControlAction::Select,\n                     NativeKeyboardKey::Tab, NativeKeyboardKey::Backspace);\n  SetKeyboardBinding(config, NativeControlAction::Start,\n                     NativeKeyboardKey::Enter);','SetKeyboardBinding(config, NativeControlAction::Select,\n                     NativeKeyboardKey::Enter);\n  SetKeyboardBinding(config, NativeControlAction::Start,\n                     NativeKeyboardKey::Tab, NativeKeyboardKey::Backspace);')
    edit(controls,'SetGamepadBinding(config, NativeControlAction::Select,\n                    NativeGamepadButton::Back);\n  SetGamepadBinding(config, NativeControlAction::Start,\n                    NativeGamepadButton::Start);','SetGamepadBinding(config, NativeControlAction::Select,\n                    NativeGamepadButton::Start);\n  SetGamepadBinding(config, NativeControlAction::Start,\n                    NativeGamepadButton::Back);')

    from apply_product_identity import apply as apply_identity
    apply_identity(engine)

    from apply_mobile_frontend import apply as apply_mobile
    apply_mobile(engine)
    bootstrap=engine/'tools/oot3d/native_game_runtime/oot3d_native_game_bootstrap.cpp'
    edit(bootstrap,'launch.Host.ApplicationName = "TriAevum \\xE2\\x80\\x94 Echoes of Time";',
         'launch.Host.ApplicationName = "Ocarina ReTuned";')
    edit(bootstrap,
         '    if (std::filesystem::is_regular_file(runtimeConfigPath)) {\n'
         '        const auto runtimeConfig = ReadJson(runtimeConfigPath);',
         '    if (std::filesystem::is_regular_file(runtimeConfigPath)) {\n'
         '        nlohmann::json runtimeConfig = nlohmann::json::object();\n'
         '        try { runtimeConfig = ReadJson(runtimeConfigPath); } catch (const std::exception&) {}')
    persistence=engine/'runtime/three_ds_recomp/src/ship/config/ConfigPersistence.cpp'
    edit(persistence,
         '#ifdef _WIN32\n#include <Windows.h>\n#endif',
         '#ifdef _WIN32\n#include <Windows.h>\n#elif !defined(__SWITCH__)\n#include <fcntl.h>\n#include <unistd.h>\n#endif')
    edit(persistence,
         '    if (target.empty()) {\n        return {false, "empty config path"};\n    }',
         '    if (target.empty() || contents.empty()) {\n        return {false, "empty config path or contents"};\n    }')
    edit(persistence,
         '#else\n    std::error_code replaceError;\n    std::filesystem::rename(\n        temporary, target, replaceError);',
         '#else\n    if (const int fd = ::open(temporary.c_str(), O_RDONLY); fd >= 0) {\n        (void)::fsync(fd);\n        ::close(fd);\n    }\n    std::error_code replaceError;\n    std::filesystem::rename(\n        temporary, target, replaceError);')
    timing_patch = '''#if defined(__ANDROID__) || defined(__APPLE__)
    // Existing prepared games request native 30 Hz without interpolation.
    // Allow the Graphics frame-rate setting to control visual interpolation.
    if (launch.UiProfile == Oot3dNativeGame::Oot3dUiProfile::Reframed &&
        launch.GameplayTiming == Oot3dNativeGame::GameplayTimingMode::Native30NoInterpolation &&
        !disableVisualInterpolationExplicit && !simulationRateExplicit) {
        launch.GameplayTiming = Oot3dNativeGame::GameplayTimingMode::Native30Interpolated;
    }
#endif
    const auto timingContract ='''
    previous_timing_patch = timing_patch.replace('#if defined(__ANDROID__) || defined(__APPLE__)', '#if defined(__ANDROID__)')
    if previous_timing_patch in bootstrap.read_text():
        edit(bootstrap, previous_timing_patch, timing_patch)
    else:
        edit(bootstrap, '    const auto timingContract =', timing_patch)
    from apply_startup_report import apply as apply_startup_report
    apply_startup_report(engine)
    import sys
    sys.path.insert(0,str(source.parents[1]/"tools/native/apple"))
    from apply_save_sync import apply as apply_save_sync
    apply_save_sync(engine)
    sys.path.insert(0,str(source.parents[1]/"tools/native/setup"))
    from apply_setup import apply as apply_setup
    apply_setup(engine)
    from apply_graphics_settings_trace import apply as apply_graphics_trace
    apply_graphics_trace(engine)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('engine',type=Path);apply(p.parse_args().engine)
