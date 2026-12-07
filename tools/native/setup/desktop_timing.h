#pragma once

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

namespace RetunedSetup {
inline void EnableDesktopFrameRateSettings(const std::filesystem::path& profile,
                                           std::vector<std::string>& arguments) {
    if (profile.filename() != "native-launch.json") return;

    const auto timing = std::find(arguments.begin(), arguments.end(), "--gameplay-timing");
    if (timing == arguments.end() || timing + 1 == arguments.end() ||
        timing[1] != "native30_no_interpolation") return;

    const auto rate = std::find(arguments.begin(), arguments.end(), "--presentation-rate");
    if (rate != arguments.end() && rate + 1 != arguments.end() && rate[1] == "30")
        timing[1] = "native30_interpolated";
}
}
