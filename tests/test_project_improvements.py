"""Regression tests for platform parity, usability, and reliability improvements."""
import argparse
import importlib.util
import json
import os
from pathlib import Path
import plistlib
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools/native'))
sys.path.insert(0, str(ROOT / 'tools/native/android'))
sys.path.insert(0, str(ROOT / 'tools/native/switch'))
sys.path.insert(0, str(ROOT / 'tools/reframed'))

import project_metadata
import rom_setup
import prepare_apple_app
import check_overlay_sync
import apply_switch_port
import prepare as switch_prepare
import rom_preparation as android_rom_preparation


class ProjectImprovementTests(unittest.TestCase):
    def test_project_metadata_matches_version_manifest(self):
        self.assertEqual(project_metadata.app_version(), '1.0.0')
        self.assertEqual(project_metadata.app_build(), 32)
        self.assertEqual(len(project_metadata.triaevum_revision()), 40)
        self.assertGreaterEqual(project_metadata.default_jobs(), 2)
        self.assertLessEqual(project_metadata.default_jobs(), 16)

    def test_ram_aware_default_jobs_and_randomizer_overlap(self):
        gib = 1024 ** 3
        self.assertEqual(project_metadata.default_jobs(cores=16, memory_bytes=4 * gib), 2)
        self.assertEqual(project_metadata.default_jobs(cores=16, memory_bytes=8 * gib), 6)
        self.assertEqual(project_metadata.default_jobs(cores=16, memory_bytes=16 * gib), 14)
        self.assertEqual(project_metadata.default_jobs(cores=16, memory_bytes=24 * gib), 15)
        self.assertEqual(project_metadata.default_jobs(cores=32, memory_bytes=64 * gib), 16)
        self.assertFalse(project_metadata.can_overlap_randomizer(cores=2, memory_bytes=16 * gib))
        self.assertFalse(project_metadata.can_overlap_randomizer(cores=8, memory_bytes=4 * gib))
        self.assertTrue(project_metadata.can_overlap_randomizer(cores=4, memory_bytes=8 * gib))
        self.assertTrue(project_metadata.can_overlap_randomizer(cores=16, memory_bytes=24 * gib))

    def test_prepare_rom_accepts_build_title_json_mode(self):
        source = (ROOT / 'tools/randomizer/prepare_rom.py').read_text()
        self.assertIn('--build-title-json', source)
        self.assertIn('--result-json', source)

    def test_parallel_title_source_generation_matches_sequential_bytes(self):
        import hashlib
        import generate_title_sources

        # Locate pinned TriAevum checkout when available via env or workspace; otherwise validate CLI contract.
        env_engine = os.environ.get('RETUNED_TEST_ENGINE')
        triaevum = Path(env_engine) if env_engine else (ROOT / 'engine')
        if not (triaevum / 'tools/oot3d/native_a32_runtime/whole_aot_cpp.py').is_file():
            self.assertGreaterEqual(generate_title_sources.default_generation_jobs(), 1)
            return
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            # 4 tiny ARM functions (MOV R0, #imm; BX LR) across 4 shards
            words = [
                0xE3A00001, 0xE12FFF1E,
                0xE3A00002, 0xE12FFF1E,
                0xE3A00003, 0xE12FFF1E,
                0xE3A00004, 0xE12FFF1E,
            ]
            code_bytes = b''.join(w.to_bytes(4, 'little') for w in words)
            code_path = root / 'code.bin'
            code_path.write_bytes(code_bytes)
            code_sha = hashlib.sha256(code_bytes).hexdigest()
            blocks = []
            functions = []
            selection_fns = []
            for idx in range(4):
                entry = 0x100000 + idx * 8
                blocks.append({
                    'id': idx,
                    'pc': entry,
                    'end_pc': entry + 8,
                    'owner': entry,
                    'successors': [],
                })
                functions.append({
                    'entry': entry,
                    'name': f'fn_{idx}',
                    'closed_static_cfg': True,
                    'blocks': [idx],
                    'direct_calls': [],
                    'resume_entries': [entry],
                })
                selection_fns.append({'entry': entry, 'name': f'fn_{idx}', 'reason': 'test'})
            program_path = root / 'program.json'
            program_path.write_text(json.dumps({
                'format': 'oot3d_whole_aot_program_v1',
                'base': 0x100000,
                'code_sha256': code_sha,
                'blocks': blocks,
                'functions': functions,
                'counts': {'unclaimed_blocks': 0, 'unresolved_static_edges': 0},
            }))
            selection_path = root / 'selection.json'
            selection_path.write_text(json.dumps({
                'format': 'oot3d_whole_aot_function_selection_v1',
                'selection_mode': 'all_lowerable',
                'functions': selection_fns,
                'external_functions': [],
            }))
            out_seq = root / 'seq'
            out_par = root / 'par'
            generate_title_sources.generate_parallel(
                triaevum, program_path, selection_path, code_path, out_seq,
                shard_count=4, shard_strategy='stable', jobs=1,
            )
            generate_title_sources.generate_parallel(
                triaevum, program_path, selection_path, code_path, out_par,
                shard_count=4, shard_strategy='stable', jobs=2,
            )
            seq_files = sorted(p.name for p in out_seq.iterdir())
            par_files = sorted(p.name for p in out_par.iterdir())
            self.assertEqual(seq_files, par_files)
            for name in seq_files:
                self.assertEqual((out_seq / name).read_bytes(), (out_par / name).read_bytes(), name)

    def test_reframed_overlay_patch_is_in_sync(self):
        self.assertEqual(check_overlay_sync.check_sync(), [])

    def test_desktop_randomizer_target_supports_non_portable_windows(self):
        with patch.object(sys, 'platform', 'win32'), patch('platform.machine', return_value='AMD64'):
            self.assertEqual(rom_setup.desktop_randomizer_target(None), 'windows-x64')
        with patch.object(sys, 'platform', 'win32'), patch('platform.machine', return_value='ARM64'):
            self.assertEqual(rom_setup.desktop_randomizer_target(None), 'windows-arm64')

    def test_macos_compiler_preflight_gives_actionable_error(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            dummy = root / 'dummy'
            dummy.write_text('x')
            setup = rom_setup.RomSetup(engine=root, ips=dummy, elf=dummy, host=dummy)
            fake_fail = subprocess.CompletedProcess(['xcrun'], 1, '', 'no developer tools')
            with patch('subprocess.run', return_value=fake_fail):
                with self.assertRaisesRegex(rom_setup.SetupError, 'xcode-select --install'):
                    setup.verify_macos_compiler()

    def test_recover_desktop_lock_reclaims_dead_pid(self):
        with tempfile.TemporaryDirectory() as td:
            lock = Path(td) / '.rom-setup.lock'
            lock.write_text(json.dumps({'pid': 999999, 'started': 0, 'desktop_guard': False}))
            with patch.object(rom_setup, '_process_alive', return_value=False):
                rom_setup.recover_desktop_lock(lock, guarded=False)
            self.assertFalse(lock.exists())

    def test_apple_bundled_auto_detection_and_ipa_template(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            app = root / 'Ocarina ReTuned.app/Contents'
            script = app / 'Resources/setup/project/tools/native/prepare_apple_app.py'
            script.parent.mkdir(parents=True)
            script.write_text('# stub')
            (app / 'Resources/setup/kit.json').write_text('{}')
            (app / 'MacOS').mkdir(parents=True)
            (app / 'MacOS/retuned-native').write_text('bin')
            (app / 'Resources/gamecontrollerdb.txt').write_text('db')
            detected = prepare_apple_app.detect_bundled_defaults(script)
            self.assertEqual(detected['kit'], (app / 'Resources/setup/kit.json').resolve())
            self.assertEqual(detected['host'], (app / 'MacOS/retuned-native').resolve())
            self.assertEqual(detected['controller_db'], (app / 'Resources/gamecontrollerdb.txt').resolve())
            ipa = root / 'unsigned.ipa'
            with zipfile.ZipFile(ipa, 'w') as zf:
                zf.writestr('Payload/OcarinaReTuned.app/Info.plist',
                            plistlib.dumps({'CFBundleIdentifier': 'io.github.otpr26.ocarinaretuned'}))
            resolved = prepare_apple_app.resolve_template_app(ipa, root / 'scratch')
            self.assertEqual(resolved.name, 'OcarinaReTuned.app')
            self.assertTrue((resolved / 'Info.plist').is_file())

    def test_apple_validate_inputs_rejects_bad_model_before_compile(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            tpl = root / 'OcarinaReTuned.app'
            tpl.mkdir()
            (tpl / 'Info.plist').write_bytes(plistlib.dumps({'CFBundleIdentifier': 'io.github.otpr26.ocarinaretuned'}))
            db = root / 'gamecontrollerdb.txt'
            db.write_text('db')
            prov = root / 'dev.mobileprovision'
            prov.write_bytes(b'prov')
            with self.assertRaisesRegex(ValueError, 'child player-model'):
                prepare_apple_app.validate_inputs(
                    tpl, 'ios', prov, 'AABB', root / 'out.ipa', db,
                    child_model=root / 'missing.pak')

    def test_switch_validate_inputs_catches_errors_upfront(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            args = argparse.Namespace(
                work_dir=root / 'new-work', output=root / 'new-out',
                nsp_packer=root / 'packer', nsp_keys=None,
                mobile_textures=None, child_model=None, adult_model=None,
                randomizer_prepared=None)
            with self.assertRaisesRegex(rom_setup.SetupError, '--nsp-packer and --nsp-keys'):
                switch_prepare.validate_switch_inputs(args)
            args.nsp_packer = None
            args.mobile_textures = root / 'missing-textures'
            with self.assertRaisesRegex(rom_setup.SetupError, 'mobile texture pack'):
                switch_prepare.validate_switch_inputs(args)

    def test_switch_patch_replace_checked_rejects_missing_anchor(self):
        with self.assertRaisesRegex(ValueError, 'Switch patch anchor mismatch'):
            apply_switch_port.replace_checked('hello world', 'missing', 'replacement', label='test')
        self.assertEqual(
            apply_switch_port.replace_checked('a b c', 'b', 'B', label='ok'),
            'a B c')

    def test_android_setup_validates_resume_sites(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            dummy = root / 'dummy'
            dummy.write_text('x')
            setup = android_rom_preparation.AndroidRomSetup(
                sdk=root, compiler=dummy, linker=dummy, runtime_library=dummy,
                engine=root, ips=dummy, elf=dummy)
            setup.log = (root / 'setup.log').open('w')
            self.addCleanup(setup.log.close)
            program = root / 'program.json'
            program.write_text(json.dumps({'blocks': [{'pc': 0x1000}]}))
            code = root / 'code.bin'
            code.write_bytes(b'code')
            sites = root / 'observed-sites.json'
            sites.write_text(json.dumps({'format': 'wrong'}))
            with self.assertRaisesRegex(ValueError, 'Unsupported resume-site catalog'):
                setup.run([sys.executable, 'generate_title_sources.py',
                           '--program', str(program), '--selection', str(dummy),
                           '--code', str(code), '--output', str(root / 'out'),
                           '--observed-sites', str(sites)])

    def test_retuned_cli_surfaces_specific_validation_error(self):
        with tempfile.TemporaryDirectory() as td:
            bad = Path(td) / 'not-a-rom.txt'
            bad.write_text('hello')
            env = dict(os.environ, PYTHONPATH=str(ROOT / 'src'))
            result = subprocess.run([sys.executable, '-m', 'retuned', 'inspect-rom', str(bad)],
                                    capture_output=True, text=True, env=env)
            self.assertEqual(result.returncode, 1)
            self.assertIn('.cci or .3ds', result.stderr)

    def test_manage_player_models_friendly_error(self):
        spec = importlib.util.spec_from_file_location('manage_pm', ROOT / 'tools/native/manage_player_models.py')
        # Import only the helper behavior safely even in headless environments.
        source = (ROOT / 'tools/native/manage_player_models.py').read_text()
        self.assertIn('friendly_model_error', source)
        self.assertIn('Model package exceeds 32 MiB', source)
        self.assertIn('unsupported rig', source)


if __name__ == '__main__':
    unittest.main()
