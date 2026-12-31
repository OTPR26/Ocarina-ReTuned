import importlib.util
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
PATCH = ROOT / 'tools/reframed/guest/native-overlay.patch'
SCRIPT = ROOT / 'tools/reframed/apply_cutscene_input.py'

spec = importlib.util.spec_from_file_location('apply_cutscene_input', SCRIPT)
cutscene_input = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cutscene_input)


def _extract_post_patch_file(patch_text, rel_path):
    """Reconstruct the post-patch lines for a file from native-overlay.patch."""
    marker = f'diff --git a/{rel_path} b/{rel_path}'
    start = patch_text.index(marker)
    next_diff = patch_text.find('\ndiff --git ', start + len(marker))
    section = patch_text[start:] if next_diff == -1 else patch_text[start:next_diff]
    lines = []
    in_hunk = False
    for raw in section.splitlines():
        if raw.startswith('@@ '):
            in_hunk = True
            continue
        if not in_hunk:
            continue
        if raw.startswith('+'):
            lines.append(raw[1:])
        elif raw.startswith(' '):
            lines.append(raw[1:])
    return '\n'.join(lines) + '\n'


class CutsceneDialogueModalTests(unittest.TestCase):
    def test_applies_cleanly_and_idempotently_to_overlay_sources(self):
        patch_text = PATCH.read_text(encoding='utf-8')
        input_remap_src = _extract_post_patch_file(patch_text, 'src/input_remap.c')
        single_screen_src = _extract_post_patch_file(patch_text, 'src/single_screen.c')
        native_hud_src = _extract_post_patch_file(patch_text, 'src/native_hud.c')

        with tempfile.TemporaryDirectory() as tmp:
            guest = Path(tmp)
            (guest / 'src').mkdir()
            (guest / 'src/input_remap.c').write_text(input_remap_src, encoding='utf-8')
            (guest / 'src/single_screen.c').write_text(single_screen_src, encoding='utf-8')
            (guest / 'src/native_hud.c').write_text(native_hud_src, encoding='utf-8')

            cutscene_input.apply(guest)
            first_remap = (guest / 'src/input_remap.c').read_text(encoding='utf-8')
            first_screen = (guest / 'src/single_screen.c').read_text(encoding='utf-8')
            first_hud = (guest / 'src/native_hud.c').read_text(encoding='utf-8')

            # Idempotent on second application.
            cutscene_input.apply(guest)
            self.assertEqual((guest / 'src/input_remap.c').read_text(encoding='utf-8'), first_remap)
            self.assertEqual((guest / 'src/single_screen.c').read_text(encoding='utf-8'), first_screen)
            self.assertEqual((guest / 'src/native_hud.c').read_text(encoding='utf-8'), first_hud)

            # Save menu open is gated on interactive state, dialogue, and cutscenes.
            self.assertIn('InputRemap_CanOpenGameplayMenu(globalCtx)', first_remap)
            self.assertIn('InputRemap_IsGameplayDialogueOpen()', first_remap)
            self.assertIn('InputRemap_IsNativeSaveActive()', first_remap)
            self.assertIn('((rInputCtx.cur.val | rInputCtx.pressed.val) & pauseButtons)', first_remap)

            # Unconfirmed Save state is bounded by a watchdog and never triggers
            # the full-screen exclude scissor or secondary UI replay.
            self.assertIn('++sSaveOpenWatchdog >= 6', first_remap)
            self.assertIn('return sSaveMenuOpen && InputRemap_IsNativeSaveActive();', first_remap)
            self.assertIn('return InputRemap_IsSaveMenuOpen() && !InputRemap_IsGameOverUiOpen()', first_remap)

            # Leaving gameplay / entering Game Over clears stale Save modal state.
            self.assertIn('sPauseOpenWatchdog = 0;\n        sPauseCloseWatchdog = 0;\n        sSuspendedPageState = 0;\n        InputRemap_CloseSaveMenu();', first_remap)

            # Gameplay dialogue explicitly clears any stray exclude scissor.
            self.assertIn('SetViewport(0, 40, 384, 320);\n    SetScissor(0, 0, 0, 479, 399);', first_screen)

            # File Select timestamp does not accumulate across non-animated states,
            # heading boxes are sized cleanly, and replayBack stays active through
            # B BACK transitions while disabling for bottom warning banners (21..28, 40..44).
            self.assertIn('sLastTimestampNode[slot]', first_screen)
            self.assertIn('const float width = (fileState <= 10 || (fileState >= 36 && fileState <= 38)) ?', first_screen)
            self.assertIn('(fileState >= 21 && fileState <= 28) ||', first_screen)
            self.assertIn('(fileState >= 40 && fileState <= 44)', first_screen)

            # ABXY diamond tightening helper is idempotent and shifts action prompt Y.
            hud_text = (guest / 'src/native_hud.c').read_text()
            self.assertIn('static void NativeHud_TightenActionDiamond(void)', hud_text)
            self.assertEqual(hud_text.count('NativeHud_TightenActionDiamond();'), 1)
            self.assertIn('float targetCenterY = (isActionText ? 36.5f : 33.5f) * hudScale;', hud_text)


if __name__ == '__main__':
    unittest.main()
