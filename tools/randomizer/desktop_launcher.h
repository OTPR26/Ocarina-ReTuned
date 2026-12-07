#pragma once
#include "desktop_documents.h"
#if defined(_WIN32) || defined(__linux__)
#include "desktop_timing.h"
#endif
#include "launch_arguments.h"
#include "native_launcher.h"
#include "retuned_frontend_state.h"
#include <cstdlib>
#include <fstream>
#include <memory>
#include <nlohmann/json.hpp>

namespace RetunedRandomizer {
class DesktopLauncher {
    NativeLauncher launcher_;
    DesktopDocuments documents_;
public:
    DesktopLauncher(const std::filesystem::path& runs, const PreparedRun& installed,
                const std::vector<std::string>& normal)
        : launcher_(runs, runs / "artifacts", installed, RetunedFrontend::RandomizerMenu,
            [] { return RetunedFrontend::StartupVisible; },
            [runs, normal](const LaunchRequest& request) {
                return RetunedFrontend::RequestGameLaunch &&
                    RetunedFrontend::RequestGameLaunch(LaunchArguments(runs, normal, request),
                        request.menuSlot, !std::filesystem::exists(request.run.profile / "native/save00.bin"));
            }, false, {}, runs / "runtime-store", {}, true),
          documents_(RetunedFrontend::RandomizerMenu, runs, [] { return RetunedFrontend::StartupVisible; }) {
        auto& menu = RetunedFrontend::RandomizerMenu;
        menu.StartNormal = [normal] {
            if (!RetunedFrontend::RequestGameLaunch || !RetunedFrontend::RequestGameLaunch(normal, -1, false))
                RetunedFrontend::RandomizerMenu.Status = "Could not open the normal game.";
        };
        if (const char* active = std::getenv("RETUNED_RANDOMIZER_ACTIVE_SLOT")) {
            menu.ActiveSlot = std::stoi(active);
            menu.ActiveSeed = RunCatalog(runs).Read(menu.ActiveSlot).seed;
            menu.SelectedAtStartup = true;
            RetunedFrontend::StartupVisible = false;
        } else if (std::getenv("RETUNED_RANDOMIZER_START_NORMAL")) {
            RetunedFrontend::StartupVisible = false;
        }
    }
    void Poll() { launcher_.Poll(); }
};

inline void TickDesktopLauncher() {
    static std::unique_ptr<DesktopLauncher> host;
    static bool initialized = false;
    if (!initialized) {
        initialized = true;
#if defined(_WIN32)
        const auto* location = _wgetenv(L"RETUNED_NORMAL_LAUNCH_PROFILE");
        constexpr auto moduleName = "title.dll";
#else
        const auto* location = std::getenv("RETUNED_NORMAL_LAUNCH_PROFILE");
#if defined(__linux__)
        constexpr auto moduleName = "title.so";
#else
        constexpr auto moduleName = "title.dylib";
#endif
#endif
        if (!location) return;
        try {
            const std::filesystem::path profile(location);
            const auto runs = profile.parent_path() / "randomizer";
            const auto store = runs / "runtime-store";
            std::ifstream current(store / "active.json");
            if (!current) return;
            const auto id = nlohmann::json::parse(current).at("runtime").get<std::string>();
            if (id.size() != 64 || id.find_first_not_of("0123456789abcdef") != std::string::npos)
                throw std::runtime_error("Invalid installed Randomizer runtime");
            const auto path = store / "runtimes" / id;
            auto normal = nlohmann::json::parse(std::ifstream(profile)).at("arguments").get<std::vector<std::string>>();
#if defined(_WIN32) || defined(__linux__)
            RetunedSetup::EnableDesktopFrameRateSettings(profile, normal);
#endif
            host = std::make_unique<DesktopLauncher>(runs,
                PreparedRun{path / "process-manifest.json", path / moduleName}, normal);
        } catch (const std::exception& error) {
            std::fprintf(stderr, "Randomizer setup: %s\n", error.what());
        }
    }
    if (host) host->Poll();
}
}
