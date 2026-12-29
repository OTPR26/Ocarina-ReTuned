#!/usr/bin/env python3
"""Apply Switch-specific integration to an already prepared ReTuned engine."""
from pathlib import Path
import argparse
import sys


def write_if_changed(path, text):
    if path.read_text() != text:
        path.write_text(text)


def replace_checked(text, anchor, replacement, *, label='', count=1):
    if replacement in text:
        return text
    found = text.count(anchor)
    if found == 0 or (count is not None and found != count):
        raise ValueError(f'Switch patch anchor mismatch ({label or anchor[:60]!r}): found {found}')
    return text.replace(anchor, replacement, count) if count is not None else text.replace(anchor, replacement)


def apply(engine):
    engine = Path(engine)
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
    from project_metadata import app_version
    from apply_neutral_shaders import apply as apply_neutral_shaders
    apply_neutral_shaders(engine)
    from rendering import apply_rendering, apply_exclude_scissor
    apply_rendering(engine)
    apply_exclude_scissor(engine)
    from shader_cache import apply as apply_shader_cache
    apply_shader_cache(engine)
    gui = engine / 'runtime/three_ds_recomp/src/fast/Fast3dGui.cpp'
    text = gui.read_text()
    marker = '// ReTuned frontend is shared with the Switch OpenGL backend.'
    if marker not in text:
        headers = ('graphics_settings_runtime.h', 'graphics_settings_window.h',
                   'retuned_blue_style.h', 'retuned_touch_overlay.h',
                   'retuned_startup_draw.h', 'retuned_tab_hints.h')
        text = replace_checked(text, '#include <SDL_vulkan.h>', '#include <SDL_vulkan.h>\n' + marker +
            '\n#if defined(__SWITCH__)\n' + ''.join(
                '#include "fast/oot3d/' + name + '"\n' for name in headers) + '#endif', label='Fast3dGui includes')
        write_if_changed(gui, text)
    dlss_header = engine / 'runtime/three_ds_recomp/include/fast/oot3d/dlss_module_loader.h'
    text = dlss_header.read_text()
    if 'struct TriaevumDlssModule;' not in text:
        text = replace_checked(text, '#include "triaevum/dlss_module.h"',
        '#if defined(__SWITCH__)\nstruct TriaevumDlssModule;\n#else\n#include "triaevum/dlss_module.h"\n#endif',
        label='dlss_module_loader.h')
    write_if_changed(dlss_header, text)
    dlss = engine / 'runtime/three_ds_recomp/src/fast/oot3d/dlss_module_loader.cpp'
    text = dlss.read_text()
    if not text.startswith('#if defined(__SWITCH__)'):
        dlss.write_text('#if defined(__SWITCH__)\n#include "fast/oot3d/dlss_module_loader.h"\n'
            'namespace Fast::Oot3d {\nconst TriaevumDlssModule* DlssModule() { return nullptr; }\n'
            'const std::string& DlssModuleUnavailableReason() {\n'
            'static const std::string reason="DLSS is unavailable on Switch"; return reason; }\n}\n'
            '#else\n' + text + '\n#endif\n')
    panel = engine / 'runtime/three_ds_recomp/src/fast/oot3d/graphics_settings_antialiasing_panel.cpp'
    text = panel.read_text()
    attribution = ('            if (const auto* module = DlssModule(); module != nullptr && module->Attribution != nullptr)\n'
                   '                ImGui::TextWrapped("%s", module->Attribution);')
    if '#if !defined(__SWITCH__)' not in text:
        text = replace_checked(text, attribution, '#if !defined(__SWITCH__)\n' + attribution + '\n#endif',
            label='antialiasing DLSS attribution')
    write_if_changed(panel, text)
    immerse_header = engine / 'runtime/three_ds_recomp/include/fast/oot3d/immerse_module_loader.h'
    text = immerse_header.read_text()
    if 'struct TriaevumImmerseModule;' not in text:
        text = replace_checked(text, '#include "triaevum/immerse_module.h"',
            '#if defined(__SWITCH__)\nstruct TriaevumImmerseModule;\n#else\n#include "triaevum/immerse_module.h"\n#endif',
            label='immerse_module_loader.h')
    write_if_changed(immerse_header, text)
    stubs = {
        'nri_ngx_vulkan_requirements.cpp': '#include "fast/oot3d/nri_ngx_vulkan_requirements.h"\n'
            'namespace Fast::Oot3d {\nconst NriNgxVulkanRequirements& GetNriNgxVulkanRequirements() {\n'
            'static const NriNgxVulkanRequirements requirements{false, {}, {}, "unavailable", "DLSS is unavailable on Switch"};\n'
            'return requirements; }\n}\n',
        'immerse_module_loader.cpp': '#include "fast/oot3d/immerse_module_loader.h"\n'
            'namespace Fast::Oot3d {\nconst TriaevumImmerseModule* ImmerseModule() { return nullptr; }\n'
            'const std::string& ImmerseModuleUnavailableReason() {\n'
            'static const std::string reason="MXAO is unavailable on Switch"; return reason; }\n}\n',
        'mxao_settings_panel.cpp': '#include "fast/oot3d/graphics_settings_window.h"\n'
            'namespace Fast::Oot3d {\n'
            'bool GraphicsSettingsPanel::DrawMxaoSettings(EffectsSettings&) { return false; }\n'
            'void GraphicsSettingsPanel::DrawMxaoCredits() {}\n}\n',
    }
    for name, stub in stubs.items():
        path = engine / 'runtime/three_ds_recomp/src/fast/oot3d' / name
        text = path.read_text()
        if not text.startswith('#if defined(__SWITCH__)'):
            path.write_text('#if defined(__SWITCH__)\n' + stub + '#else\n' + text + '\n#endif\n')
    main = engine / 'tools/oot3d/native_game_runtime/oot3d_native_game.cpp'
    text = main.read_text()
    start = text.index('        std::array<char*, 21> homebrewArguments{')
    end = text.index('        if (argc <= 1)', start)
    block = text[start:end]
    block = replace_checked(block, 'const_cast<char*>("topscreen")', 'const_cast<char*>("reframed")', label='switch profile')
    block = replace_checked(block, '"--topscreen-config"', '"--config"', label='switch config flag')
    block = replace_checked(block, '"sdmc:/switch/oot3dre/config/topscreen_ui.json"', '"sdmc:/switch/oot3dre/config/native-game.json"', label='switch config path')
    block = replace_checked(block, '"--topscreen-texture-overrides"', '"--renderer-cache-directory"', label='switch cache flag')
    block = replace_checked(block, '"sdmc:/switch/oot3dre/config/atlas_overrides.o3tu"', '"sdmc:/switch/oot3dre/cache"', label='switch cache path')
    text = text[:start] + block + text[end:]
    if 'WriteSwitchBootStatus("entered");' not in text:
        text = replace_checked(text, '    try {\n#if defined(RETUNED_DESKTOP_SETUP)',
            '    try {\n#if defined(__SWITCH__)\n        WriteSwitchBootStatus("entered");\n#endif\n#if defined(RETUNED_DESKTOP_SETUP)',
            label='switch boot status')
    if 'Switch presentation stays on its OpenGL context thread.' not in text:
        text = replace_checked(text, '        SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "1");',
            '        SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "1");\n'
            '        // Switch presentation stays on its OpenGL context thread.\n'
            '        launch.ParallelPresentation = false;', label='switch parallel presentation')
    text = text.replace("whole_aot_functions=12419", "whole_aot_functions=unmeasured").replace("host_boundaries=3", "host_boundaries=unmeasured").replace("residual_a32=0", "residual_a32=unmeasured")
    write_if_changed(main, text)
    window = engine / 'tools/oot3d/native_game_runtime/oot3d_native_a32_window.cpp'
    text = window.read_text()
    stack_session = ('  Oot3dA32Window::NativeA32WindowSession session(launch);\n'
                     '  session.Run();')
    if 'make_unique<Oot3dA32Window::NativeA32WindowSession>' not in text:
        text = replace_checked(text, stack_session,
            '#if defined(__SWITCH__)\n'
            '  // Keep the large renderer/session state off the homebrew main stack.\n'
            '  auto session = std::make_unique<Oot3dA32Window::NativeA32WindowSession>(launch);\n'
            '  session->Run();\n#else\n' + stack_session + '\n#endif', label='switch heap session')
    text = text.replace("whole_aot_functions=12419", "whole_aot_functions=unmeasured").replace("host_boundaries=3", "host_boundaries=unmeasured").replace("residual_a32=0", "residual_a32=unmeasured")
    write_if_changed(window, text)
    bootstrap = engine / 'tools/oot3d/native_game_runtime/oot3d_native_game_bootstrap.cpp'
    text = bootstrap.read_text()
    if 'RetunedSwitchAbsolutePath' not in text:
        text = replace_checked(text, 'std::filesystem::absolute(', 'RetunedSwitchAbsolutePath(', label='switch absolute path', count=None)
        helper = ('namespace {\nstd::filesystem::path RetunedSwitchAbsolutePath(const std::filesystem::path& path) {\n'
            '#if defined(__SWITCH__)\nif(path.generic_string().find(":/")!=std::string::npos)return path.lexically_normal();\n#endif\n'
            'return std::filesystem::absolute(path);\n}\n')
        text = replace_checked(text, 'namespace {\n', helper, label='switch bootstrap helper')
    write_if_changed(bootstrap, text)
    context = engine / 'tools/oot3d/native_demo_host/oot3d_demo_host_context.cpp'
    text = context.read_text()
    if 'PollSwitchLaunchMarkerForDemo' not in text:
        text = replace_checked(text, 'void ArmLaunchMarker(const std::string& configurationPath) {',
            'std::chrono::steady_clock::time_point SwitchLaunchMarkerDeadline{};\n'
            'void ArmLaunchMarker(const std::string& configurationPath) {', label='switch launch marker')
        text = replace_checked(text, '    std::thread([marker] {',
            '#if defined(__SWITCH__)\n'
            '    SwitchLaunchMarkerDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);\n'
            '#else\n    std::thread([marker] {', label='switch marker thread')
        text = replace_checked(text, '    }).detach();', '    }).detach();\n#endif', label='switch marker detach')
        marker = 'void InitContextForDemo(const Args& args) {'
        poll = ('void PollSwitchLaunchMarkerForDemo() {\n#if defined(__SWITCH__)\n'
            '    if(SwitchLaunchMarkerDeadline != std::chrono::steady_clock::time_point{} &&\n'
            '       std::chrono::steady_clock::now() >= SwitchLaunchMarkerDeadline) {\n'
            '        ClearLaunchMarkerForDemo();\n'
            '        SwitchLaunchMarkerDeadline = {};\n    }\n#endif\n}\n\n')
        text = replace_checked(text, marker, poll + marker, label='switch marker poll')
    write_if_changed(context, text)
    header = engine / 'tools/oot3d/native_demo_host/oot3d_demo_host_context.h'
    text = header.read_text()
    if 'PollSwitchLaunchMarkerForDemo' not in text:
        text = replace_checked(text, 'void ClearLaunchMarkerForDemo() noexcept;',
            'void ClearLaunchMarkerForDemo() noexcept;\nvoid PollSwitchLaunchMarkerForDemo();', label='switch marker header')
    write_if_changed(header, text)
    frame = engine / 'tools/oot3d/native_game_runtime/oot3d_native_a32_window_frame.cpp'
    text = frame.read_text()
    if 'PollSwitchLaunchMarkerForDemo' not in text:
        text = replace_checked(text, 'bool NativeA32WindowSession::RunFrame() {',
            'bool NativeA32WindowSession::RunFrame() {\n#if defined(__SWITCH__)\n'
            '  PollSwitchLaunchMarkerForDemo();\n#endif', label='switch runframe poll')
    write_if_changed(frame, text)
    game = engine / 'CMake/oot3d/game.cmake'
    version = app_version()
    text = game.read_text()
    if 'NAME "The Legend of Zelda: Ocarina of Time 3D Recompiled"' in text:
        text = replace_checked(text,
            'NAME "The Legend of Zelda: Ocarina of Time 3D Recompiled"\n        AUTHOR "OoT3D Recompiled contributors"',
            'NAME "Ocarina ReTuned"\n        AUTHOR "OTPR26"', label='switch nacp identity')
    nacp_old = '    nx_generate_nacp(oot3d_native_game.nacp\n        NAME "Ocarina ReTuned"\n        AUTHOR "OTPR26"\n        VERSION "0.1.0")'
    nacp_new = (f'    add_custom_command(OUTPUT "${{CMAKE_CURRENT_BINARY_DIR}}/oot3d_native_game.nacp"\n'
                f'        COMMAND "${{NX_NACPTOOL_EXE}}" --create "Ocarina ReTuned" "OTPR26" "{version}"\n'
                f'            "${{CMAKE_CURRENT_BINARY_DIR}}/oot3d_native_game.nacp" --titleid=0100F0260A000000\n'
                f'        VERBATIM)')
    if nacp_old in text:
        text = replace_checked(text, nacp_old, nacp_new, label='switch nacp command')
    write_if_changed(game, text)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--engine', type=Path, required=True)
    apply(parser.parse_args().engine)
