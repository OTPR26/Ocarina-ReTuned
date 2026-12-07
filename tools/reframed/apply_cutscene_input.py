"""Keep pause inputs out of scripted gameplay sequences."""
import argparse
from pathlib import Path


def apply(root):
    path = Path(root) / 'src/input_remap.c'
    text = path.read_text()
    anchor = '    pad_t* const hidPad = &real_hid.pad.pads[real_hid.pad.index];\n'
    guard = '''
#if UNIFIED_MENU_PROTOTYPE && (defined(Version_USA) || defined(Version_EUR))
    // The pause hooks assume an interactive play state. During a cutscene a
    // rejected menu open can leave the dialogue renderer in the pause layout.
    const u32 pauseButtons = BUTTON_START | BUTTON_SELECT;
    if (gSaveContext.gameMode == 0 && (rInputCtx.cur.val & pauseButtons) &&
        (gSaveContext.cutsceneIndex >= 0xFFF0 ||
         (*(Player* const*)((u8*)globalCtx + 0x20AC) &&
          ((u32 (*)(GlobalContext*))ADDR(0x0036A7A0))(globalCtx)))) {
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
#endif
'''
    if guard in text:
        return
    if text.count(anchor) != 1:
        raise ValueError('Cutscene input hook context changed')
    path.write_text(text.replace(anchor, anchor + guard))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    apply(parser.parse_args().source)
