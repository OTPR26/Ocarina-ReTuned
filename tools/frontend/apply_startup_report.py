"""Connect native error reporting to the shared startup menu."""
from pathlib import Path
from apply_native_port import edit


def apply(engine):
    engine = Path(engine)
    header = engine / 'runtime/three_ds_recomp/include/fast/oot3d/retuned_startup_report.h'
    header.write_text(Path(__file__).with_name('startup_report.h').read_text())
    graphics = engine / 'runtime/three_ds_recomp/src/fast/oot3d/graphics_settings_window.cpp'
    edit(graphics, '#include <algorithm>',
         '#include <algorithm>\n#include "fast/oot3d/retuned_startup_report.h"')
    main = engine / 'tools/oot3d/native_game_runtime/oot3d_native_game.cpp'
    edit(main, '#include "oot3d_demo_host_context.h"',
         '#include "oot3d_demo_host_context.h"\n#include "fast/oot3d/retuned_startup_report.h"')
    edit(main, '        ConfigurePicaAotShaders(launch);', '''#if !defined(__ANDROID__)
        if (launch.UiProfile == Oot3dNativeGame::Oot3dUiProfile::Reframed)
            RetunedFrontend::StartupReport::Initialize(launch.Host.ConfigurationPath);
#endif
        ConfigurePicaAotShaders(launch);''')
    edit(main, '        LogFatalErrorForDemo(ex.what());', '''#if !defined(__ANDROID__)
        RetunedFrontend::StartupReport::Record(ex.what());
#endif
        LogFatalErrorForDemo(ex.what());''')
    crash = engine / 'runtime/three_ds_recomp/src/ship/debug/CrashHandler.cpp'
    edit(crash, '#include "ship/Context.h"',
         '#include "ship/Context.h"\n#include "fast/oot3d/retuned_startup_report.h"')
    edit(crash, '    SPDLOG_CRITICAL(mOutBuffer.get());', '''#if !defined(__ANDROID__)
    RetunedFrontend::StartupReport::Record(mOutBuffer.get());
#endif
    SPDLOG_CRITICAL(mOutBuffer.get());''')
    edit(crash, '    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, (Context::GetRawInstance()->GetName() + " has crashed").c_str(),',
         '    crashHandler->PrintCommon();\n    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, (Context::GetRawInstance()->GetName() + " has crashed").c_str(),')
    edit(crash, '    free(symbols);\n    crashHandler->PrintCommon();\n\n    Context::GetRawInstance()',
         '    free(symbols);\n\n    Context::GetRawInstance()')
