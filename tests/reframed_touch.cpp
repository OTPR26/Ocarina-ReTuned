// SPDX-License-Identifier: GPL-2.0-or-later
#include "../tools/frontend/reframed_touch.h"
#include <cassert>
#include <iostream>

using namespace RetunedFrontend;

int main() {
    // 1. File Select: relocated bottom-left B BACK button on 1920x1080
    {
        // Center of B BACK button (~4.8% X, ~95% Y)
        const auto back = MapSingleScreenPointerTouch(
            92.0F, 1026.0F, 1920U, 1080U, true,
            SingleScreenTouchMode::FileSelect, true);
        assert(back.Pressed);
        assert(back.X >= 10U && back.X <= 45U);
        assert(back.Y >= 210U && back.Y <= 235U);

        // Edge tolerance (right/top edge of B BACK) still lands inside native B BACK
        const auto edge = MapSingleScreenPointerTouch(
            196.0F, 956.0F, 1920U, 1080U, true,
            SingleScreenTouchMode::FileSelect, true);
        assert(edge.Pressed);
        assert(edge.X <= 58U && edge.Y >= 202U);

        // Excluded original Back corner on the main board does not trigger when replayBack=true
        const auto excluded = MapSingleScreenPointerTouch(
            120.0F, 880.0F, 1920U, 1080U, true,
            SingleScreenTouchMode::FileSelect, true);
        assert(!excluded.Pressed);

        // Same corner IS active when replayBack=false
        const auto included = MapSingleScreenPointerTouch(
            120.0F, 880.0F, 1920U, 1080U, true,
            SingleScreenTouchMode::FileSelect, false);
        assert(included.Pressed);

        // File 1 center (~31% X, ~39% Y on 1920x1080) maps near native (160, 71)
        const auto file1 = MapSingleScreenPointerTouch(
            595.0F, 421.0F, 1920U, 1080U, true,
            SingleScreenTouchMode::FileSelect, true);
        assert(file1.Pressed);
        assert(file1.X >= 150U && file1.X <= 170U);
        assert(file1.Y >= 60U && file1.Y <= 80U);

        // Right-side background / Link area is ignored
        const auto rightSide = MapSingleScreenPointerTouch(
            1500.0F, 540.0F, 1920U, 1080U, true,
            SingleScreenTouchMode::FileSelect, true);
        assert(!rightSide.Pressed);
    }

    // 2. Name Entry: centered 320x240 inside 400x240
    {
        const auto center = MapSingleScreenPointerTouch(
            960.0F, 540.0F, 1920U, 1080U, true,
            SingleScreenTouchMode::NameEntry);
        assert(center.Pressed && center.X == 160U && center.Y == 120U);
        const auto leftMargin = MapSingleScreenPointerTouch(
            50.0F, 540.0F, 1920U, 1080U, true,
            SingleScreenTouchMode::NameEntry);
        assert(!leftMargin.Pressed);
    }

    // 3. Version Choice: left and right quest cards
    {
        const auto normal = MapSingleScreenPointerTouch(
            210.0F, 900.0F, 1920U, 1080U, true,
            SingleScreenTouchMode::VersionChoice);
        assert(normal.Pressed && normal.X < 160U && normal.Y >= 120U);
        const auto master = MapSingleScreenPointerTouch(
            1710.0F, 900.0F, 1920U, 1080U, true,
            SingleScreenTouchMode::VersionChoice);
        assert(master.Pressed && master.X > 160U && master.Y >= 120U);
    }

    // 4. FullWindow (Pause Menu): maps full window to 0..319 x 0..239
    {
        const auto topLeft = MapSingleScreenPointerTouch(
            0.0F, 0.0F, 1920U, 1080U, true,
            SingleScreenTouchMode::FullWindow);
        assert(topLeft.Pressed && topLeft.X == 0U && topLeft.Y == 0U);
        const auto unpressed = MapSingleScreenPointerTouch(
            960.0F, 540.0F, 1920U, 1080U, false,
            SingleScreenTouchMode::FullWindow);
        assert(!unpressed.Pressed);
    }

    // 5. State updates
    {
        UpdateSingleScreenTouchState(true, false, true, false, 5U);
        assert(SingleScreenTouchActive.load());
        assert(SingleScreenTouchModeState.load() ==
               static_cast<int>(SingleScreenTouchMode::FileSelect));
        assert(SingleScreenFileSelectReplayBack.load());

        UpdateSingleScreenTouchState(true, false, true, false, 15U);
        assert(SingleScreenFileSelectReplayBack.load());

        UpdateSingleScreenTouchState(true, false, true, false, 24U);
        assert(!SingleScreenFileSelectReplayBack.load());

        UpdateSingleScreenTouchState(true, false, true, false, 37U);
        assert(SingleScreenFileSelectReplayBack.load());

        UpdateSingleScreenTouchState(true, false, true, false, 41U);
        assert(!SingleScreenFileSelectReplayBack.load());

        UpdateSingleScreenTouchState(false, false, true, false, 5U);
        assert(!SingleScreenTouchActive.load());
    }

    std::cout << "reframed_touch tests passed\n";
    return 0;
}
