"""Keep pause inputs out of scripted/non-interactive states and guard modal state.

Prevents a rejected Start/Select press (during cutscenes, dialogue, transitions,
climbing, mid-air, etc.) from leaving sSaveMenuOpen stuck on, which would clip
dialogue text/boards/fades via the full-screen exclude scissor and replay the
secondary UI every frame during live gameplay (issues #24 and #42).
"""
import argparse
from pathlib import Path


def _replace_once(text, before, after, label):
    if after in text:
        return text
    if text.count(before) != 1:
        raise ValueError(f'{label} context changed')
    return text.replace(before, after, 1)


def _apply_input_remap(root):
    path = Path(root) / 'src/input_remap.c'
    text = path.read_text()

    # 1. Add watchdogs for unconfirmed Save open and pause open/close states.
    text = _replace_once(
        text,
        'static u8 sPauseClosing;\nstatic u8 sPauseCloseSettled;\n',
        'static u8 sPauseClosing;\nstatic u8 sPauseCloseSettled;\n'
        'static u8 sPauseOpenWatchdog;\nstatic u8 sPauseCloseWatchdog;\n',
        'Pause watchdog declarations',
    )
    text = _replace_once(
        text,
        'static u8 sSaveDismissFrames = 0;\nstatic u8 sSaveDismissPulseFrames = 0;\n',
        'static u8 sSaveDismissFrames = 0;\nstatic u8 sSaveDismissPulseFrames = 0;\n'
        'static u8 sSaveOpenWatchdog = 0;\n',
        'Save watchdog declaration',
    )

    # 2. Reset the Save watchdog inside InputRemap_CloseSaveMenu().
    text = _replace_once(
        text,
        'void InputRemap_CloseSaveMenu(void) {\n    sSaveMenuOpen = 0;\n',
        'void InputRemap_CloseSaveMenu(void) {\n    sSaveMenuOpen = 0;\n'
        '    sSaveOpenWatchdog = 0;\n',
        'InputRemap_CloseSaveMenu reset',
    )

    # 3. Add native state helpers right before InputRemap_Update().
    helpers = '''#if UNIFIED_MENU_PROTOTYPE && (defined(Version_USA) || defined(Version_EUR))
static u8 InputRemap_IsCutsceneActive(GlobalContext* globalCtx) {
    return gSaveContext.cutsceneIndex >= 0xFFF0 ||
        (globalCtx != 0 &&
         *(Player* const*)((u8*)globalCtx + 0x20AC) != 0 &&
         ((u32 (*)(GlobalContext*))ADDR(0x0036A7A0))(globalCtx) != 0);
}

static u8 InputRemap_IsGameplayDialogueOpen(void) {
    return *(const volatile u8*)(0x005C1878 + 0xF38) != 0;
}

static u8 InputRemap_IsNativeSaveActive(void) {
    return sDirectOptions != 0 ||
        ((const volatile u32*)0x0050A508)[0x28 / 4] != 0;
}

static u8 InputRemap_CanOpenGameplayMenu(GlobalContext* globalCtx) {
    return gSaveContext.gameMode == 0 &&
        *(const volatile u32*)0x0050AF68 == 2 &&
        !InputRemap_IsGameplayDialogueOpen() &&
        !InputRemap_IsCutsceneActive(globalCtx) &&
        !InputRemap_IsGameOverUiOpen();
}
#endif

void InputRemap_Update(GlobalContext* globalCtx) {'''
    text = _replace_once(
        text,
        'void InputRemap_Update(GlobalContext* globalCtx) {',
        helpers,
        'InputRemap_Update helper anchor',
    )

    # 4. Suppress Start/Select during cutscenes, dialogue, or non-interactive
    #    states, and run the unconfirmed-Save watchdog every frame.
    anchor = '    pad_t* const hidPad = &real_hid.pad.pads[real_hid.pad.index];\n'
    guard = '''
#if UNIFIED_MENU_PROTOTYPE && (defined(Version_USA) || defined(Version_EUR))
    // If Start was pressed in a state the native menu manager rejected, clear
    // the pending flag before it can stall gameplay or hide dialogue.
    if (sSaveMenuOpen && !sDirectOptions && !sFooterReturnPage &&
        !sFooterTransition) {
        const u32 nativeMode = *(const volatile u32*)0x0050AF68;
        const u32 saveState = ((const volatile u32*)0x0050A508)[0x28 / 4];
        if (nativeMode == 0x0E || saveState != 0) {
            sSaveOpenWatchdog = 0;
        } else if (++sSaveOpenWatchdog >= 6) {
            InputRemap_CloseSaveMenu();
        }
    } else {
        sSaveOpenWatchdog = 0;
    }

    // The pause hooks assume an interactive play state. During a cutscene,
    // dialogue, or non-interactive menu-manager state, a rejected menu open
    // must not leave the dialogue renderer in the pause layout.
    const u32 pauseButtons = BUTTON_START | BUTTON_SELECT;
    const u8 anyMenuActive = sItemsMenuOpen || sSaveMenuOpen || sOcarinaUiOpen ||
        sDirectOptions || sFooterTransition || sPauseOpening || sPauseClosing;
    const u8 cutsceneActive = InputRemap_IsCutsceneActive(globalCtx);
    if (gSaveContext.gameMode == 0 &&
        ((rInputCtx.cur.val | rInputCtx.pressed.val) & pauseButtons) &&
        (cutsceneActive ||
         (!anyMenuActive && !InputRemap_CanOpenGameplayMenu(globalCtx)))) {
        InputRemap_ClearButtonMasks(
            hidPad, gameHeld, gamePressed, gameReleased, pauseButtons);
        rInputCtx.cur.val &= ~pauseButtons;
        rInputCtx.pressed.val &= ~pauseButtons;
        rInputCtx.up.val &= ~pauseButtons;
        volatile u32* cached = (volatile u32*)0x0050AF0C;
        cached[2] &= ~pauseButtons;
        cached[3] &= ~pauseButtons;
        cached[8] &= ~pauseButtons;
        cached[9] &= ~pauseButtons;
    }
    if (cutsceneActive && sSaveMenuOpen && !InputRemap_IsNativeSaveActive()) {
        InputRemap_CloseSaveMenu();
    }
#endif
'''
    text = _replace_once(
        text,
        anchor,
        anchor + guard,
        'Cutscene input hook',
    )

    # 5. Bound sPauseOpening / sPauseClosing with watchdogs and close any stale
    #    Save modal state when leaving gameplay or entering Game Over.
    before_pause_reset = '''    /* Poll from the input tick, including native submenu-only frames. */
    if (sPauseOpening > 1) --sPauseOpening;
    else if (sPauseOpening && (*(volatile u32*)0x0050672C == 2 ||
                               *(volatile u32*)0x0050672C == 8))
        sPauseOpening = 0;
    if (InputRemap_IsGameOverUiOpen() || gSaveContext.gameMode != 0) {
        sFooterTransition = 0;
        sFooterReturnPage = 0;
        sFooterFocus = 0;
        sFooterOpenOptions = 0;
        sFooterNavigationLatch = 0;
        sDirectOptions = 0;
        sDialogEntryLatch = 0;
        sPauseClosing = sPauseCloseSettled = 0;
        sPauseOpening = 0;
        sSuspendedPageState = 0;
    }'''
    after_pause_reset = '''    /* Poll from the input tick, including native submenu-only frames. */
    if (sPauseOpening > 1) {
        --sPauseOpening;
        sPauseOpenWatchdog = 0;
    } else if (sPauseOpening) {
        const u32 nativeMode = *(const volatile u32*)0x0050AF68;
        if (*(volatile u32*)0x0050672C == 2 ||
            *(volatile u32*)0x0050672C == 8 ||
            nativeMode == 2 ||
            ++sPauseOpenWatchdog >= 30) {
            sPauseOpening = 0;
            sPauseOpenWatchdog = 0;
        }
    } else {
        sPauseOpenWatchdog = 0;
    }
    if (sPauseClosing) {
        const u32 nativeMode = *(const volatile u32*)0x0050AF68;
        ++sPauseCloseWatchdog;
        if ((nativeMode == 2 && sPauseCloseWatchdog >= 6) ||
            sPauseCloseWatchdog >= 45) {
            sPauseClosing = sPauseCloseSettled = 0;
            sPauseCloseWatchdog = 0;
        }
    } else {
        sPauseCloseWatchdog = 0;
    }
    if (InputRemap_IsGameOverUiOpen() || gSaveContext.gameMode != 0) {
        sFooterTransition = 0;
        sFooterReturnPage = 0;
        sFooterFocus = 0;
        sFooterOpenOptions = 0;
        sFooterNavigationLatch = 0;
        sDirectOptions = 0;
        sDialogEntryLatch = 0;
        sPauseClosing = sPauseCloseSettled = 0;
        sPauseOpening = 0;
        sPauseOpenWatchdog = 0;
        sPauseCloseWatchdog = 0;
        sSuspendedPageState = 0;
        InputRemap_CloseSaveMenu();
    }'''
    text = _replace_once(
        text,
        before_pause_reset,
        after_pause_reset,
        'Pause opening/closing watchdog and gameMode reset',
    )

    # 6. Gate legacy Save navigation/button handlers on confirmed Save state so
    #    a pending or rejected Start press cannot consume gameplay A/B presses.
    for before_cond, after_cond, label in (
        ('    if (sSaveMenuOpen && sSaveConfirmPressCount == 0) {',
         '    if (InputRemap_IsSaveMenuOpen() && sSaveConfirmPressCount == 0) {',
         'Save menu dpad navigation'),
        ('    if (sSaveMenuOpen && sSaveConfirmPressCount == 0 &&\n'
         '        sSaveOptionsSelected && NativeModsMenu_IsSelected() &&',
         '    if (InputRemap_IsSaveMenuOpen() && sSaveConfirmPressCount == 0 &&\n'
         '        sSaveOptionsSelected && NativeModsMenu_IsSelected() &&',
         'Save menu mods button'),
        ('    if (sSaveMenuOpen && (rInputCtx.pressed.val & BUTTON_A)) {',
         '    if (InputRemap_IsSaveMenuOpen() && (rInputCtx.pressed.val & BUTTON_A)) {',
         'Save menu A confirmation'),
        ('    if (sSaveMenuOpen && (rInputCtx.pressed.val & BUTTON_B)) {',
         '    if (InputRemap_IsSaveMenuOpen() && (rInputCtx.pressed.val & BUTTON_B)) {',
         'Save menu B cancel'),
    ):
        text = _replace_once(text, before_cond, after_cond, label)

    # 7. Gate BUTTON_START setting sSaveMenuOpen = 1 on interactive gameplay.
    before_start = '''    if (gSaveContext.gameMode == 0 &&
        !sItemsMenuOpen && !sOcarinaUiOpen &&
        (rInputCtx.pressed.val & BUTTON_START)) {
        if (sSaveMenuOpen) {
            InputRemap_ReplaceButtonMasks(hidPad, gameHeld, gamePressed,
                                          gameReleased, BUTTON_START,
                                          BUTTON_B);
            InputRemap_CloseSaveMenu();
        } else {
            sSaveMenuOpen = 1;
            sSaveConfirmPressCount = 0;
            sSaveOptionsSelected = 0;
            sSaveOptionsOpen = 0;
            sSaveModsOpen = 0;
            NativeModsMenu_Reset();
            sSaveDismissFrames = 0;
            sSaveDismissPulseFrames = 0;
        }
    }'''
    after_start = '''    if (gSaveContext.gameMode == 0 &&
        !sItemsMenuOpen && !sOcarinaUiOpen &&
        (rInputCtx.pressed.val & BUTTON_START)) {
        if (sSaveMenuOpen) {
            if (InputRemap_IsSaveMenuOpen()) {
                InputRemap_ReplaceButtonMasks(hidPad, gameHeld, gamePressed,
                                              gameReleased, BUTTON_START,
                                              BUTTON_B);
            }
            InputRemap_CloseSaveMenu();
        } else
#if UNIFIED_MENU_PROTOTYPE && (defined(Version_USA) || defined(Version_EUR))
        if (InputRemap_CanOpenGameplayMenu(globalCtx))
#endif
        {
            sSaveMenuOpen = 1;
            sSaveOpenWatchdog = 0;
            sSaveConfirmPressCount = 0;
            sSaveOptionsSelected = 0;
            sSaveOptionsOpen = 0;
            sSaveModsOpen = 0;
            NativeModsMenu_Reset();
            sSaveDismissFrames = 0;
            sSaveDismissPulseFrames = 0;
        }
    }'''
    text = _replace_once(text, before_start, after_start, 'Start save-menu gate')

    # 8. Also check for rejected Start in InputRemap_SyncNativeMenu().
    before_sync = '''        if (mode == 0x0E) ((volatile u32*)menuManager)[0x17] = 3;
        volatile u32* save = (volatile u32*)0x0050A508;
        if (mode == 0 && save[0x28/4] == 1) {
            extern GlobalContext* gGlobalContext;
            save[0x28/4] = 2;
            save[0x24/4] = 0;
            save[0x2C/4] = 4;
            ((void (*)(GlobalContext*))ADDR(0x004392A8))(gGlobalContext);
            sDirectOptions = 3;
            sDialogEntryLatch = 1;
            sSuspendedPageState = 0;
        }'''
    after_sync = '''        if (mode == 0x0E) {
            ((volatile u32*)menuManager)[0x17] = 3;
            sSaveOpenWatchdog = 0;
        }
        volatile u32* save = (volatile u32*)0x0050A508;
        if (mode == 0 && save[0x28/4] == 1) {
            extern GlobalContext* gGlobalContext;
            save[0x28/4] = 2;
            save[0x24/4] = 0;
            save[0x2C/4] = 4;
            ((void (*)(GlobalContext*))ADDR(0x004392A8))(gGlobalContext);
            sDirectOptions = 3;
            sDialogEntryLatch = 1;
            sSuspendedPageState = 0;
            sSaveOpenWatchdog = 0;
        } else if (mode != 0x0E && save[0x28/4] == 0 && !sFooterTransition &&
                   ++sSaveOpenWatchdog >= 6) {
            InputRemap_CloseSaveMenu();
        }'''
    text = _replace_once(text, before_sync, after_sync, 'SyncNativeMenu watchdog')

    # 9. Require native confirmation before reporting Save menu / dialog page
    #    active to the single-screen renderer (prevents full-screen exclude
    #    scissor and secondary UI replay on rejected Start presses).
    before_getters = '''u32 InputRemap_IsSaveMenuOpen(void) {
    return sSaveMenuOpen;
}

unsigned UnifiedMenu_GetDialogPage(void) {
#if UNIFIED_MENU_PROTOTYPE && (defined(Version_USA) || defined(Version_EUR))
    /* Presentation selector, not the navigation return target. Start has
     * no suspended tab, but must use the same modal render path. Keep the
     * actual sFooterReturnPage at zero so cancel returns to gameplay. */
    return sSaveMenuOpen && !InputRemap_IsGameOverUiOpen()
        ? (sFooterReturnPage ? sFooterReturnPage : 1) : 0;'''
    after_getters = '''u32 InputRemap_IsSaveMenuOpen(void) {
#if UNIFIED_MENU_PROTOTYPE && (defined(Version_USA) || defined(Version_EUR))
    return sSaveMenuOpen && InputRemap_IsNativeSaveActive();
#else
    return sSaveMenuOpen;
#endif
}

unsigned UnifiedMenu_GetDialogPage(void) {
#if UNIFIED_MENU_PROTOTYPE && (defined(Version_USA) || defined(Version_EUR))
    /* Presentation selector, not the navigation return target. Start has
     * no suspended tab, but must use the same modal render path. Keep the
     * actual sFooterReturnPage at zero so cancel returns to gameplay. */
    return InputRemap_IsSaveMenuOpen() && !InputRemap_IsGameOverUiOpen()
        ? (sFooterReturnPage ? sFooterReturnPage : 1) : 0;'''
    text = _replace_once(text, before_getters, after_getters, 'Save modal getters')

    path.write_text(text)


def _apply_single_screen(root):
    path = Path(root) / 'src/single_screen.c'
    if not path.exists():
        return
    text = path.read_text()
    before = '''    /* 400x240 -> 320x192, horizontally centered and bottom anchored.
     * GPU coordinates are rotated and the vertical axis is doubled. */
    SetViewport(0, 40, 384, 320);
}'''
    after = '''    /* 400x240 -> 320x192, horizontally centered and bottom anchored.
     * GPU coordinates are rotated and the vertical axis is doubled. */
    SetViewport(0, 40, 384, 320);
    SetScissor(0, 0, 0, 479, 399);
}'''
    text = _replace_once(text, before, after, 'Dialogue viewport scissor reset')
    # Prevent the file-select timestamp offset from accumulating on frames
    # where FileSelect_UpdateSlotAnimations (0x2EE5E4) does not regenerate the
    # node translation (e.g. states 39..42 transitioning from Delete to final
    # confirmation), which otherwise sends the date line flying out of the box.
    text = _replace_once(
        text,
        '    for (u32 slot = 0; slot < 3; ++slot) {\n'
        '        u32* text = ((u32**)0x0055B554)[slot];\n'
        '        if (!text || text[0x40/4] != 3) continue;\n'
        '        float* node = (float*)text[0x10/4];\n'
        '        if (!node) continue;\n'
        '        node[0x3C/4] += 11.0f;\n'
        '        node[0x40/4] -= 4.0f;\n'
        '        node[0x48/4] = 0.8f;\n'
        '        node[0x4C/4] = 0.8f;\n'
        '    }',
        '    static float* sLastTimestampNode[3];\n'
        '    static float sLastTimestampX[3];\n'
        '    static float sLastTimestampY[3];\n'
        '    for (u32 slot = 0; slot < 3; ++slot) {\n'
        '        u32* text = ((u32**)0x0055B554)[slot];\n'
        '        if (!text || text[0x40/4] != 3) { sLastTimestampNode[slot] = 0; continue; }\n'
        '        float* node = (float*)text[0x10/4];\n'
        '        if (!node) { sLastTimestampNode[slot] = 0; continue; }\n'
        '        if (node != sLastTimestampNode[slot] ||\n'
        '            node[0x3C/4] != sLastTimestampX[slot] ||\n'
        '            node[0x40/4] != sLastTimestampY[slot]) {\n'
        '            node[0x3C/4] += 11.0f;\n'
        '            node[0x40/4] -= 4.0f;\n'
        '            sLastTimestampNode[slot] = node;\n'
        '            sLastTimestampX[slot] = node[0x3C/4];\n'
        '            sLastTimestampY[slot] = node[0x40/4];\n'
        '        }\n'
        '        node[0x48/4] = 0.8f;\n'
        '        node[0x4C/4] = 0.8f;\n'
        '    }',
        'File Select timestamp accumulation guard',
    )
    # Size File Select heading boxes symmetrically around their text:
    # short prompts ("Please select a file.", "Delete this file?") use 0.60f;
    # longer Copy/Delete confirmation prompts use 0.90f (~3.85% side padding).
    text = _replace_once(
        text,
        '            const float width = fileState >= 35 && fileState <= 42 ?\n'
        '                1.12f : fileState >= 11 ? 1.0f : 0.60f;',
        '            const float width = (fileState <= 10 || (fileState >= 36 && fileState <= 38)) ?\n'
        '                0.60f : 0.90f;',
        'File Select heading box width',
    )
    # Keep B BACK anchored at bottom-left through its slide-out/in transitions
    # (including states 36..38), and disable the corner cut-out only during states
    # that draw full-width bottom warning banners (Copy overwrite/writing 21..28
    # and Delete final warning/deleting 40..44).
    text = _replace_once(
        text,
        '        const u8 replayBack = fileState <= 10 || fileState >= 43;',
        '        const u8 replayBack = !((fileState >= 21 && fileState <= 28) ||\n'
        '                                (fileState >= 40 && fileState <= 44));',
        'File Select replayBack state range',
    )
    path.write_text(text)


def _apply_tight_abxy_diamond(root):
    path = Path(root) / 'src/native_hud.c'
    if not path.exists():
        return
    text = path.read_text()
    if 'static void NativeHud_TightenActionDiamond(void)' not in text:
        helper = '''static void NativeHud_TightenActionDiamond(void) {
    /* Match Project Restoration / Twilight Princess HD compact diamond spacing
     * (R = 13.5px on 16px circles, R/D = 0.844, anchored at top-right bounds). */
    const u8 remakeSwap = HudPreset_Get() == 1 && !sNativeHudDualMenuLayout && !sNativeHudOcarinaLayout;
    if (!sManualJumpBumper) {
        NativeHud_TranslateQuad(2, 3.5f, 0.0f);   /* X base */
        NativeHud_TranslateQuad(6, 3.5f, 0.0f);   /* X item */
        NativeHud_TranslateQuad(28, 3.5f, 0.0f);  /* X ammo */
    }
    NativeHud_TranslateQuad(1, 3.5f, -7.0f);      /* B base */
    NativeHud_TranslateQuad(3, 7.0f, -3.5f);      /* Y base */
    if (remakeSwap) {
        NativeHud_TranslateQuad(5, 7.0f, -3.5f);  /* Sword at Y */
        NativeHud_TranslateQuad(7, 3.5f, -7.0f);  /* Y item at B */
        NativeHud_TranslateQuad(29, 3.5f, -7.0f); /* Y ammo at B */
    } else {
        NativeHud_TranslateQuad(5, 3.5f, -7.0f);  /* Sword at B */
        NativeHud_TranslateQuad(7, 7.0f, -3.5f);  /* Y item at Y */
        NativeHud_TranslateQuad(29, 7.0f, -3.5f); /* Y ammo at Y */
    }
    if (sNativeHudDualMenuLayout) {
        NativeHud_TranslateQuad(0, 0.0f, -3.5f);  /* East A base in dual menu */
    }
}
'''
        text = _replace_once(
            text,
            'static void NativeHud_ScaleGroups(void) {',
            helper + 'static void NativeHud_ScaleGroups(void) {',
            'Tight ABXY diamond helper',
        )
    if 'NativeHud_TightenActionDiamond();' not in text:
        text = _replace_once(
            text,
            '    NativeHud_ScaleGroups();',
            '    NativeHud_TightenActionDiamond();\n    NativeHud_ScaleGroups();',
            'Tight ABXY diamond call',
        )
    text = _replace_once(
        text,
        '        float targetCenterY = (isActionText ? 40.0f : 37.0f) * hudScale;',
        '        float targetCenterY = (isActionText ? 36.5f : 33.5f) * hudScale;',
        'Tight ABXY action-prompt Y',
    )
    path.write_text(text)


def apply(root):
    _apply_input_remap(root)
    _apply_single_screen(root)
    _apply_tight_abxy_diamond(root)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    apply(parser.parse_args().source)
