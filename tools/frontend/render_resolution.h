// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

namespace RetunedFrontend {
inline constexpr bool AppleMobileResolution =
#if defined(__APPLE__) && (TARGET_OS_IOS || TARGET_OS_TV)
    true;
#else
    false;
#endif
inline constexpr uint32_t AppleMobileGameplayHeight = 720;
inline constexpr float MinimumRenderScale = 1.f / 3.f;
struct GameplayExtent { uint32_t Width, Height; };
inline float GameplayScale(float scale) {
    return std::isfinite(scale) ? std::clamp(scale, MinimumRenderScale, 2.f) : 1.f;
}
inline GameplayExtent GameplayResolution(uint32_t width, uint32_t height, float scale) {
    scale = GameplayScale(scale);
    return {std::max(1U, uint32_t(std::lround(width * scale))),
            std::max(1U, uint32_t(std::lround(height * scale)))};
}
inline float GameplayScaleForHeight(uint32_t height, uint32_t outputHeight) {
    return outputHeight ? GameplayScale(float(height) / outputHeight) : 1.f;
}
inline float DefaultGameplayScale(uint32_t outputHeight = 0) {
    if (outputHeight) return GameplayScaleForHeight(AppleMobileGameplayHeight, outputHeight);
    const char* value = std::getenv("RETUNED_DEFAULT_RENDER_SCALE");
    if (!value) return 1.f;
    char* end = nullptr;
    const float scale = std::strtof(value, &end);
    return end != value && *end == '\0' && std::isfinite(scale) &&
        scale >= MinimumRenderScale - .000001f && scale <= 2.f ? GameplayScale(scale) : 1.f;
}
}
