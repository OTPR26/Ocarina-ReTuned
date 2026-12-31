// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace RetunedFrontend {

enum class SingleScreenTouchMode : int {
    FullWindow = 0,   // Pause menu / gameplay: full-window 0..319 x 0..239 (guest MenuTouch_X scales x*5/4)
    FileSelect = 1,   // Single-screen File Select: board at (12,44,224,168) + optional relocated B BACK
    NameEntry = 2,    // Single-screen Name Entry: centered 320x240 at (40,0,320,240)
    VersionChoice = 3 // Single-screen Title Quest Choices: left (6,147,150,89) / right (244,147,150,89)
};

struct MappedSingleScreenTouch {
    uint16_t X = 0;
    uint16_t Y = 0;
    bool Pressed = false;
};

inline std::atomic<bool> SingleScreenTouchActive{false};
inline std::atomic<int> SingleScreenTouchModeState{0};
inline std::atomic<bool> SingleScreenFileSelectReplayBack{true};

inline void UpdateSingleScreenTouchState(
    bool singleScreenReframed, bool nameEntryActive, bool fileSelectActive,
    bool versionChoiceActive, uint32_t fileSelectState) noexcept {
    SingleScreenTouchActive.store(singleScreenReframed, std::memory_order_relaxed);
    if (!singleScreenReframed) {
        SingleScreenTouchModeState.store(
            static_cast<int>(SingleScreenTouchMode::FullWindow), std::memory_order_relaxed);
        SingleScreenFileSelectReplayBack.store(true, std::memory_order_relaxed);
        return;
    }
    SingleScreenTouchMode mode = SingleScreenTouchMode::FullWindow;
    if (nameEntryActive) {
        mode = SingleScreenTouchMode::NameEntry;
    } else if (fileSelectActive) {
        mode = SingleScreenTouchMode::FileSelect;
    } else if (versionChoiceActive) {
        mode = SingleScreenTouchMode::VersionChoice;
    }
    SingleScreenTouchModeState.store(static_cast<int>(mode), std::memory_order_relaxed);
    const bool bottomWarning =
        (fileSelectState >= 21U && fileSelectState <= 28U) ||
        (fileSelectState >= 40U && fileSelectState <= 44U);
    SingleScreenFileSelectReplayBack.store(
        !bottomWarning, std::memory_order_relaxed);
}

inline MappedSingleScreenTouch MapSingleScreenPointerTouch(
    float pointerX, float pointerY, uint32_t windowWidth, uint32_t windowHeight,
    bool pressed, SingleScreenTouchMode mode, bool fileSelectReplayBack = true) noexcept {
    if (!pressed || windowWidth == 0U || windowHeight == 0U ||
        !std::isfinite(pointerX) || !std::isfinite(pointerY) ||
        pointerX < 0.0F || pointerY < 0.0F ||
        pointerX >= static_cast<float>(windowWidth) ||
        pointerY >= static_cast<float>(windowHeight)) {
        return {};
    }
    const float u = pointerX / static_cast<float>(windowWidth);
    const float v = pointerY / static_cast<float>(windowHeight);
    const float sx = u * 400.0F;
    const float sy = v * 240.0F;

    auto makeTouch = [](float nx, float ny) noexcept -> MappedSingleScreenTouch {
        const float cx = std::clamp(nx, 0.0F, 319.0F);
        const float cy = std::clamp(ny, 0.0F, 239.0F);
        return {static_cast<uint16_t>(cx + 0.5F),
                static_cast<uint16_t>(cy + 0.5F), true};
    };

    switch (mode) {
    case SingleScreenTouchMode::FullWindow:
        return makeTouch(u * 319.0F, v * 239.0F);

    case SingleScreenTouchMode::FileSelect:
        // Relocated B BACK button: SetViewport(0, 176, 336, 224) + SetScissor(3, 0, 360, 51, 399)
        // Logical 400x240 rect: x in [0, 40], y in [214, 240). Clamp slight inner tolerance
        // squarely inside native B BACK (nx in [0, 56], ny in [204, 239]).
        if (fileSelectReplayBack && sx <= 42.0F && sy >= 212.0F) {
            const float bx = std::min(sx, 39.0F);
            const float by = std::max(sy, 215.0F);
            return makeTouch(bx * (320.0F / 224.0F), (by - 72.0F) * (240.0F / 168.0F));
        }
        // Main File Select board: SetViewport(56, 164, 336, 224) -> left=12, top=44, w=224, h=168.
        // Original Back corner excluded when replayBack is active: SetScissor(1, 54, 346, 109, 399)
        // -> sx < 54 && sy >= 186.
        if (sx >= 12.0F && sx < 236.0F && sy >= 44.0F && sy < 212.0F) {
            if (fileSelectReplayBack && sx < 54.0F && sy >= 186.0F) {
                return {};
            }
            return makeTouch((sx - 12.0F) * (320.0F / 224.0F),
                             (sy - 44.0F) * (240.0F / 168.0F));
        }
        return {};

    case SingleScreenTouchMode::NameEntry:
        // SetViewport(0, 40, 480, 320) -> left=40, top=0, w=320, h=240.
        if (sx >= 40.0F && sx < 360.0F) {
            return makeTouch(sx - 40.0F, sy);
        }
        return {};

    case SingleScreenTouchMode::VersionChoice:
        // Left card (Normal): SetViewport(8, 244, 178, 150) + SetScissor(3, 8, 319, 151, 393)
        if (sx >= 6.0F && sx <= 82.0F && sy >= 164.0F && sy <= 236.0F) {
            return makeTouch((sx - 6.0F) * (320.0F / 150.0F),
                             (sy - 147.0F) * (240.0F / 89.0F));
        }
        // Right card (Master Quest): SetViewport(8, 6, 178, 150) + SetScissor(3, 8, 6, 151, 81)
        if (sx >= 318.0F && sx <= 394.0F && sy >= 164.0F && sy <= 236.0F) {
            return makeTouch((sx - 244.0F) * (320.0F / 150.0F),
                             (sy - 147.0F) * (240.0F / 89.0F));
        }
        return {};
    }
    return {};
}

} // namespace RetunedFrontend
