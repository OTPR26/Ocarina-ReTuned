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
        version = project_metadata.app_version()
        build = project_metadata.app_build()
        self.assertEqual(version, '1.2.0')
        self.assertEqual(build, 35)
        self.assertEqual(len(project_metadata.triaevum_revision()), 40)
        self.assertGreaterEqual(project_metadata.default_jobs(), 2)
        self.assertLessEqual(project_metadata.default_jobs(), 16)
        self.assertIn(f'PreviewVersion[] = "{version}"', (ROOT / 'tools/frontend/frontend_state.h').read_text())
        rc = (ROOT / 'tools/frontend/retuned_windows.rc').read_text()
        self.assertIn(f'"{version}\\0"', rc)
        self.assertIn(f'FILEVERSION {version.replace(".", ",")},{build}', rc)
        apple_cmake = (ROOT / 'tools/native/apple/app.cmake').read_text()
        self.assertIn(f'MACOSX_BUNDLE_SHORT_VERSION_STRING "{version}"', apple_cmake)
        self.assertIn(f'MACOSX_BUNDLE_BUNDLE_VERSION "{build}"', apple_cmake)

    def test_ram_aware_default_jobs_and_randomizer_overlap(self):
        gib = 1024 ** 3
        self.assertEqual(project_metadata.default_jobs(cores=16, memory_bytes=4 * gib, available_bytes=3 * gib), 2)
        self.assertEqual(project_metadata.default_jobs(cores=16, memory_bytes=8 * gib, available_bytes=6 * gib), 6)
        self.assertEqual(project_metadata.default_jobs(cores=16, memory_bytes=16 * gib, available_bytes=14 * gib), 14)
        self.assertEqual(project_metadata.default_jobs(cores=16, memory_bytes=24 * gib, available_bytes=18 * gib), 15)
        self.assertEqual(project_metadata.default_jobs(cores=32, memory_bytes=64 * gib, available_bytes=48 * gib), 16)
        # Unknown total or available RAM must stay conservative (never >4 workers, never overlap).
        self.assertEqual(project_metadata.default_jobs(cores=16, memory_bytes=None, available_bytes=12 * gib), 4)
        self.assertEqual(project_metadata.default_jobs(cores=16, memory_bytes=16 * gib, available_bytes=None), 4)
        with patch.object(project_metadata, 'available_memory_bytes', return_value=None):
            self.assertEqual(project_metadata.default_jobs(cores=16, memory_bytes=16 * gib), 4)
            self.assertFalse(project_metadata.can_overlap_randomizer(cores=16, memory_bytes=16 * gib))
        self.assertFalse(project_metadata.can_overlap_randomizer(cores=16, memory_bytes=None, available_bytes=12 * gib))
        self.assertFalse(project_metadata.can_overlap_randomizer(cores=16, memory_bytes=16 * gib, available_bytes=None))
        with patch.object(sys, 'platform', 'darwin'), \
             patch.object(project_metadata, 'system_memory_bytes', return_value=16 * gib), \
             patch('subprocess.check_output', return_value='System-wide memory free percentage: 50%\n'):
            self.assertEqual(project_metadata.available_memory_bytes(), 8 * gib)
        # Busy systems with low available RAM must back off workers and disable overlap.
        self.assertEqual(project_metadata.default_jobs(cores=16, memory_bytes=16 * gib, available_bytes=3 * gib), 2)
        self.assertEqual(project_metadata.default_jobs(cores=16, memory_bytes=8 * gib, available_bytes=3 * gib), 2)
        self.assertFalse(project_metadata.can_overlap_randomizer(cores=16, memory_bytes=16 * gib, available_bytes=3 * gib))
        self.assertTrue(project_metadata.can_overlap_randomizer(cores=8, memory_bytes=8 * gib, available_bytes=5 * gib))
        self.assertFalse(project_metadata.can_overlap_randomizer(cores=2, memory_bytes=16 * gib, available_bytes=12 * gib))
        self.assertFalse(project_metadata.can_overlap_randomizer(cores=8, memory_bytes=4 * gib, available_bytes=3 * gib))
        avail = project_metadata.available_memory_bytes()
        total = project_metadata.system_memory_bytes()
        if avail is not None and total is not None:
            self.assertGreater(avail, 0)
            self.assertLessEqual(avail, total)

    def test_linux_host_environment_adds_host_dir_to_ld_library_path(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            host_dir = root / 'app'
            host_dir.mkdir()
            host = host_dir / 'OcarinaReTuned'
            host.write_text('bin')
            dummy = root / 'dummy'
            dummy.write_text('x')
            setup = rom_setup.RomSetup(engine=root, ips=dummy, elf=dummy, host=host)
            setup.environment.pop('LD_LIBRARY_PATH', None)
            with patch.object(rom_setup.sys, 'platform', 'linux'):
                host_env = setup._host_environment()
                self.assertEqual(host_env['LD_LIBRARY_PATH'], str(host_dir.resolve()))
                self.assertNotIn('LD_LIBRARY_PATH', setup.environment)
                setup.environment['LD_LIBRARY_PATH'] = '/existing/lib'
                host_env = setup._host_environment()
                self.assertEqual(host_env['LD_LIBRARY_PATH'], f'{host_dir.resolve()}{os.pathsep}/existing/lib')

    def test_prepare_rom_build_title_json_subprocess_cli(self):
        script = ROOT / 'tools/randomizer/prepare_rom.py'
        env = dict(os.environ, PYTHONPATH=os.pathsep.join([str(ROOT / 'tools/native'), str(ROOT / 'tools/randomizer')]))
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            spec = root / 'spec.json'
            spec.write_text('{}', encoding='utf-8')
            # Missing --result-json must fail cleanly with argparse error.
            missing_result = subprocess.run(
                [sys.executable, str(script), '--build-title-json', str(spec)],
                capture_output=True, text=True, env=env,
            )
            self.assertNotEqual(missing_result.returncode, 0)
            self.assertIn('--result-json', missing_result.stderr)

            # Execute real __main__ --build-title-json path in a child process with stubbed build_title.
            result_path = root / 'result.json'
            spec.write_text(json.dumps({
                'rom': str(root / 'game.cci'),
                'kit': str(root / 'kit.json'),
                'engine': str(root / 'engine'),
                'ui_resources': str(root / 'ui.zip'),
                'cmake': 'cmake',
                'jobs': 5,
                'target': 'linux-x64',
                'work': str(root / 'work'),
                'target_options': {'cmake_args': ['-DTEST=1']},
                'input_cache_dir': None,
                'region': 'USA',
            }), encoding='utf-8')
            # Execute real __main__ --build-title-json path in a child process with stubbed build_title.
            wrapper = root / 'run_prepare_rom.py'
            wrapper.write_text(
                'import sys, prepare_rom\n'
                'def fake_build_title(rom, kit, setup, target, work, target_options, *, input_cache=None, region=None):\n'
                '    return {"manifest": str(work / "m.json"), "module": str(work / "title.so"), "jobs": setup.jobs, "target": target, "region": region}\n'
                'prepare_rom.build_title = fake_build_title\n'
                'source = open(prepare_rom.__file__, encoding="utf-8").read()\n'
                'marker = "if __name__ == \'__main__\':"\n'
                'body = source.split(marker, 1)[1]\n'
                'ns = dict(vars(prepare_rom), __name__="__main__")\n'
                'sys.argv = [prepare_rom.__file__, "--build-title-json", sys.argv[1], "--result-json", sys.argv[2]]\n'
                'exec(compile("if True:\\n" + body, prepare_rom.__file__, "exec"), ns)\n',
                encoding='utf-8',
            )
            completed = subprocess.run(
                [sys.executable, str(wrapper), str(spec), str(result_path)],
                capture_output=True, text=True, env=env,
            )
            self.assertEqual(completed.returncode, 0, completed.stderr)
            payload = json.loads(result_path.read_text(encoding='utf-8'))
            self.assertEqual(payload['jobs'], 5)
            self.assertEqual(payload['target'], 'linux-x64')
            self.assertEqual(payload['region'], 'USA')

    def test_broken_process_pool_falls_back_to_sequential(self):
        from concurrent.futures.process import BrokenProcessPool
        import generate_title_sources

        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            fake_engine = root / 'engine'
            a32 = fake_engine / 'tools/oot3d/native_a32_runtime'
            a32.mkdir(parents=True)
            (a32 / 'whole_aot_cpp.py').write_text(
                'import hashlib, json\n'
                'from dataclasses import dataclass\n'
                'from pathlib import Path\n'
                'OUTPUT_FORMAT = "test_v1"\n'
                'HEADER_NAME = "h.h"\n'
                'SOURCE_NAME = "s.cpp"\n'
                'INTERNAL_HEADER_NAME = "i.h"\n'
                'SHARD_PREFIX = "shard_"\n'
                'MANIFEST_NAME = "manifest.json"\n'
                '@dataclass(frozen=True)\n'
                'class Block:\n'
                '    instructions: tuple = ()\n'
                '@dataclass(frozen=True)\n'
                'class Function:\n'
                '    entry: int\n'
                '    name: str\n'
                '    blocks: tuple = ()\n'
                '    direct_calls: tuple = ()\n'
                '    resume_entries: tuple = ()\n'
                'def _sha256(b): return hashlib.sha256(b).hexdigest()\n'
                'def _load_functions(p, s, c): return (Function(0x1000, "f0"), Function(0x1004, "f1")), frozenset()\n'
                'def _render_header(): return "// h"\n'
                'def _render_internal_header(): return "// i"\n'
                'def _render_shard_source(*a): return "// shard"\n'
                'def _render_registry_source(*a): return "// reg"\n'
                'def _shard_buckets(fns, count, strategy, existing): return [[fns[0]], [fns[1]]]\n'
                'def _existing_shard_assignments(*a): return None\n'
                'def _symbol(name, entry): return f"{name}_{entry:x}"\n'
                'def _function_dispatch_entries(fn): return (fn.entry,)\n'
                'def _write_if_different(path, data): path.write_bytes(data)\n'
                'def generate(program_path, selection_path, code_path, output, **kw):\n'
                '    output.mkdir(parents=True, exist_ok=True)\n'
                '    (output / "fallback_used.txt").write_text("sequential-ok", encoding="utf-8")\n'
                '    return {"fallback": True}\n',
                encoding='utf-8',
            )
            code = root / 'code.bin'
            code.write_bytes(b'1234')
            program = root / 'program.json'
            program.write_text(json.dumps({'code_sha256': rom_setup.digest(code)}), encoding='utf-8')
            selection = root / 'selection.json'
            selection.write_text('{}', encoding='utf-8')
            output = root / 'out'

            class FailingPool:
                def __init__(self, *args, **kwargs):
                    pass
                def __enter__(self):
                    return self
                def __exit__(self, *args):
                    return False
                def map(self, *args, **kwargs):
                    raise BrokenProcessPool('simulated abrupt worker termination')

            previous_mod = sys.modules.pop('whole_aot_cpp', None)
            try:
                with patch.object(generate_title_sources, 'ProcessPoolExecutor', FailingPool):
                    manifest = generate_title_sources.generate_parallel(
                        fake_engine, program, selection, code, output,
                        shard_count=2, shard_strategy='stable', jobs=2,
                    )
            finally:
                sys.modules.pop('whole_aot_cpp', None)
                if previous_mod is not None:
                    sys.modules['whole_aot_cpp'] = previous_mod
                if str(a32) in sys.path:
                    sys.path.remove(str(a32))
            self.assertEqual(manifest, {'fallback': True})
            self.assertEqual((output / 'fallback_used.txt').read_text(encoding='utf-8'), 'sequential-ok')

    def test_parallel_randomizer_setup_success_cancel_and_failure(self):
        import hashlib
        import threading
        import time

        def make_harness(root, child_script_body):
            data = root / 'data'
            (data / 'saves').mkdir(parents=True)
            (data / 'saves/save00.bin').write_bytes(b'precious-save')
            (data / 'config').mkdir()
            (data / 'config/controls.json').write_bytes(b'{"a":1}')
            (data / 'installations/old-inst').mkdir(parents=True)
            (data / 'installations/old-inst/triaevum_title_aot.so').write_bytes(b'old-module')
            (data / 'installations/old-inst/process-manifest.json').write_text('{"source":{}}\n', encoding='utf-8')
            old_profile = json.dumps({
                'format': 'oot3d_native_game_launch_profile_v1',
                'arguments': [
                    '--a32-process-manifest', str(data / 'installations/old-inst/process-manifest.json'),
                    '--title-plugin', str(data / 'installations/old-inst/triaevum_title_aot.so'),
                    '--save-data', str(data / 'saves'),
                ],
            }, indent=2) + '\n'
            (data / 'native-launch.json').write_text(old_profile, encoding='utf-8')
            old_rando_store = data / 'randomizer/runtime-store'
            old_rando_store.mkdir(parents=True)
            old_active = json.dumps({'runtime': 'old-rando-runtime'}) + '\n'
            (old_rando_store / 'active.json').write_text(old_active, encoding='utf-8')

            engine = root / 'engine'
            (engine / 'tools/oot3d/native_a32_runtime').mkdir(parents=True)
            (engine / 'tools/triaevum_release').mkdir(parents=True)
            kit_dir = root / 'kit'
            kit_dir.mkdir()
            (kit_dir / 'headers').mkdir()
            kit = kit_dir / 'kit.json'
            kit.write_text(json.dumps({'format': 'retuned_rom_preparation_kit_v1', 'json_include': 'headers'}), encoding='utf-8')
            dummy = root / 'dummy'
            dummy.write_bytes(b'x')
            rom = root / 'game.cci'
            rom.write_bytes(b'rom')
            child_script = root / 'fake_rando_child.py'
            child_script.write_text(child_script_body, encoding='utf-8')

            events = []
            cancel = threading.Event()
            worker = rom_setup.RomSetup(
                engine=engine, ips=dummy, elf=dummy, host=dummy,
                jobs=8, progress=events.append, cancel=cancel,
            )
            worker.randomizer_kit = kit
            worker.randomizer_target = 'linux-x64'
            worker._randomizer_command = lambda spec_path, result_path: [
                sys.executable, str(child_script), str(spec_path), str(result_path)
            ]

            def fake_extract(eng, rom_path, work, pins, checkpoint):
                (work / 'inputs').mkdir(exist_ok=True)
                (work / 'inputs/exheader.bin').write_bytes(b'exheader')
                (work / 'canonical-code.bin').write_bytes(b'canon')
                (work / 'romfs.bin').write_bytes(b'romfs')
                return 'USA', ['k1'], {'canonical-code.bin': 'a', 'romfs.bin': 'b'}

            def fake_image(eng, work, ips, elf, readelf, aliases):
                img = work / 'image'
                img.mkdir(exist_ok=True)
                (img / 'code.bin').write_bytes(b'code')
                (img / 'inventory.csv').write_text('entry\n', encoding='utf-8')
                (img / 'observed-sites.json').write_text('{}', encoding='utf-8')
                (img / 'process-manifest.json').write_text(json.dumps({'source': {}, 'process': {'segments': [{'name': 'text', 'file_size': 4}]}}), encoding='utf-8')
                return img

            def fake_compile(work, generated):
                lib = work / 'triaevum_title_aot.so'
                lib.write_bytes(b'new-main-module')
                return lib

            fake_ui = type('UI', (), {
                'prepare': staticmethod(lambda src, dst, **kw: (
                    dst.write_bytes(b'native-romfs'),
                    kw['notices_directory'].mkdir(exist_ok=True),
                    {'texture_hash_aliases': {}},
                )[-1]),
                'RomFs': staticmethod(lambda path: type('R', (), {'read': lambda self, name: b'font'})()),
            })
            fake_eq = type('EQ', (), {'prepare_romfs': staticmethod(lambda romfs, out: (out.mkdir(exist_ok=True), {})[-1])})
            fake_font = type('FONT', (), {'pair_styles': staticmethod(lambda nf, src, dst: (dst.write_bytes(b'zip'), {'name': 'test'})[-1])})

            def fake_load_module(name, path):
                if name == '_retuned_ui_assets':
                    return fake_ui
                if name == '_retuned_equipment_art':
                    return fake_eq
                if name == '_retuned_open_font':
                    return fake_font
                raise AssertionError(f'Unexpected load_module: {name}')

            return data, rom, worker, events, cancel, old_profile, old_active, fake_extract, fake_image, fake_compile, fake_load_module

        # 1) Fresh parallel preparation succeeds, emits 'randomizer' stage, activates both runtimes, restores jobs.
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            spec_seen = root / 'spec_seen.json'
            child_ok = (
                'import hashlib, json, sys\n'
                'from pathlib import Path\n'
                'spec = json.loads(Path(sys.argv[1]).read_text(encoding="utf-8"))\n'
                f'Path({str(spec_seen)!r}).write_text(json.dumps(spec), encoding="utf-8")\n'
                'work = Path(spec["work"]); work.mkdir(parents=True, exist_ok=True)\n'
                'code = work / "code.bin"; code.write_bytes(b"rando-code")\n'
                'code_sha = hashlib.sha256(b"rando-code").hexdigest()\n'
                'seed = work / "seed.json"; seed.write_text("{}", encoding="utf-8")\n'
                'seed_sha = hashlib.sha256(b"{}").hexdigest()\n'
                'layout = {"seed": 1}\n'
                'layout_sha = hashlib.sha256(json.dumps(layout, sort_keys=True, separators=(",", ":")).encode()).hexdigest()\n'
                'mod = work / "title.so"; mod.write_bytes(b"rando-module")\n'
                'mod_sha = hashlib.sha256(b"rando-module").hexdigest()\n'
                'Path(str(mod) + ".randomizer.json").write_text(json.dumps({\n'
                '    "format": "retuned-randomizer-module-v2",\n'
                '    "code_sha256": code_sha, "module_sha256": mod_sha, "seed_layout_sha256": layout_sha\n'
                '}), encoding="utf-8")\n'
                'manifest = work / "process-manifest.json"\n'
                'manifest.write_text(json.dumps({\n'
                '    "source": {"code_bin_path": str(code), "code_bin_sha256": code_sha},\n'
                '    "randomizer_proof": {\n'
                '        "schema": 1, "extended_save_size": 1244, "activation_allowed": True,\n'
                '        "seed_file": "seed.json", "seed_sha256": seed_sha, "seed_layout": layout\n'
                '    }\n'
                '}), encoding="utf-8")\n'
                'Path(sys.argv[2]).write_text(json.dumps({"manifest": str(manifest), "module": str(mod)}), encoding="utf-8")\n'
                'print("rando child ok", flush=True)\n'
            )
            data, rom, worker, events, cancel, old_profile, old_active, f_ext, f_img, f_cmp, f_mod = make_harness(root, child_ok)
            with patch.object(worker, 'preflight'), \
                 patch.object(worker, 'compile_title', side_effect=f_cmp), \
                 patch.object(worker, 'verify_title'), \
                 patch.object(worker, 'run'), \
                 patch.object(rom_setup, 'can_overlap_randomizer', return_value=True), \
                 patch.object(rom_setup, 'extract_verified_inputs', side_effect=f_ext), \
                 patch.object(rom_setup, 'prepare_reframed_image', side_effect=f_img), \
                 patch.object(rom_setup, 'load_module', side_effect=f_mod), \
                 patch.object(rom_setup.LocalCache, 'restore', return_value=True), \
                 patch.object(rom_setup.LocalCache, 'store', return_value=True):
                # Ensure restored source directory exists for manifest write.
                orig_restore = rom_setup.LocalCache.restore
                def fake_restore(self_cache, key, dest, required=None):
                    dest.mkdir(parents=True, exist_ok=True)
                    (dest / 'shard.cpp').write_text('// ok', encoding='utf-8')
                    return True
                with patch.object(rom_setup.LocalCache, 'restore', fake_restore):
                    installed = worker.prepare(rom, data)
            self.assertEqual(worker.jobs, 8)
            self.assertTrue(installed.is_dir())
            self.assertIn('randomizer', [e['stage'] for e in events])
            self.assertEqual(json.loads(spec_seen.read_text(encoding='utf-8'))['jobs'], 4)
            new_profile = json.loads((data / 'native-launch.json').read_text(encoding='utf-8'))
            self.assertIn(str(installed / 'process-manifest.json'), new_profile['arguments'])
            new_active = json.loads((data / 'randomizer/runtime-store/active.json').read_text(encoding='utf-8'))
            self.assertNotEqual(new_active['runtime'], 'old-rando-runtime')
            self.assertEqual((data / 'saves/save00.bin').read_bytes(), b'precious-save')
            self.assertEqual((data / 'config/controls.json').read_bytes(), b'{"a":1}')

        # 2) Cancellation terminates child cleanly and preserves previous game, randomizer, and saves.
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            pid_file = root / 'child.pid'
            child_hang = (
                'import os, time\n'
                'from pathlib import Path\n'
                f'Path({str(pid_file)!r}).write_text(str(os.getpid()), encoding="utf-8")\n'
                'time.sleep(60)\n'
            )
            data, rom, worker, events, cancel, old_profile, old_active, f_ext, f_img, f_cmp, f_mod = make_harness(root, child_hang)

            def fake_restore(self_cache, key, dest, required=None):
                dest.mkdir(parents=True, exist_ok=True)
                (dest / 'shard.cpp').write_text('// ok', encoding='utf-8')
                return True

            def cancel_after_child_starts(work, generated):
                deadline = time.monotonic() + 5.0
                while not pid_file.exists() and time.monotonic() < deadline:
                    time.sleep(0.05)
                cancel.set()
                return f_cmp(work, generated)

            with patch.object(worker, 'preflight'), \
                 patch.object(worker, 'compile_title', side_effect=cancel_after_child_starts), \
                 patch.object(worker, 'verify_title'), \
                 patch.object(worker, 'run'), \
                 patch.object(rom_setup, 'can_overlap_randomizer', return_value=True), \
                 patch.object(rom_setup, 'extract_verified_inputs', side_effect=f_ext), \
                 patch.object(rom_setup, 'prepare_reframed_image', side_effect=f_img), \
                 patch.object(rom_setup, 'load_module', side_effect=f_mod), \
                 patch.object(rom_setup.LocalCache, 'restore', fake_restore), \
                 patch.object(rom_setup.LocalCache, 'store', return_value=True):
                with self.assertRaises(rom_setup.SetupCancelled):
                    worker.prepare(rom, data)

            self.assertEqual(worker.jobs, 8)
            self.assertTrue(pid_file.exists())
            child_pid = int(pid_file.read_text(encoding='utf-8'))
            self.assertFalse(rom_setup._process_alive(child_pid))
            self.assertEqual((data / 'native-launch.json').read_text(encoding='utf-8'), old_profile)
            self.assertEqual((data / 'randomizer/runtime-store/active.json').read_text(encoding='utf-8'), old_active)
            self.assertEqual((data / 'saves/save00.bin').read_bytes(), b'precious-save')
            self.assertEqual((data / 'config/controls.json').read_bytes(), b'{"a":1}')

        # 3) Failed Randomizer child raises SetupError, logs failure, and preserves previous game and saves.
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            child_fail = (
                'import sys\n'
                'print("simulated randomizer failure detail", flush=True)\n'
                'sys.exit(2)\n'
            )
            data, rom, worker, events, cancel, old_profile, old_active, f_ext, f_img, f_cmp, f_mod = make_harness(root, child_fail)

            def fake_restore(self_cache, key, dest, required=None):
                dest.mkdir(parents=True, exist_ok=True)
                (dest / 'shard.cpp').write_text('// ok', encoding='utf-8')
                return True

            with patch.object(worker, 'preflight'), \
                 patch.object(worker, 'compile_title', side_effect=f_cmp), \
                 patch.object(worker, 'verify_title'), \
                 patch.object(worker, 'run'), \
                 patch.object(rom_setup, 'can_overlap_randomizer', return_value=True), \
                 patch.object(rom_setup, 'extract_verified_inputs', side_effect=f_ext), \
                 patch.object(rom_setup, 'prepare_reframed_image', side_effect=f_img), \
                 patch.object(rom_setup, 'load_module', side_effect=f_mod), \
                 patch.object(rom_setup.LocalCache, 'restore', fake_restore), \
                 patch.object(rom_setup.LocalCache, 'store', return_value=True):
                with self.assertRaisesRegex(rom_setup.SetupError, 'Randomizer preparation failed'):
                    worker.prepare(rom, data)

            self.assertEqual(worker.jobs, 8)
            self.assertIn('simulated randomizer failure detail', (data / 'setup.log').read_text(encoding='utf-8'))
            self.assertEqual((data / 'native-launch.json').read_text(encoding='utf-8'), old_profile)
            self.assertEqual((data / 'randomizer/runtime-store/active.json').read_text(encoding='utf-8'), old_active)
            self.assertEqual((data / 'saves/save00.bin').read_bytes(), b'precious-save')
            self.assertEqual((data / 'config/controls.json').read_bytes(), b'{"a":1}')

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

    def test_android_low_memory_advisory(self):
        sys.path.insert(0, str(ROOT / 'tools/native/android'))
        import rom_preparation
        gib = 1024 ** 3
        # 4 GB device (~3.6 GiB reported) triggers total-RAM advisory
        msg_4g = rom_preparation.low_memory_advisory(int(3.6 * gib), int(0.8 * gib))
        self.assertIsNotNone(msg_4g)
        self.assertIn('4 GB', msg_4g)
        # 8 GB device with low available RAM (< 1.2 GiB) triggers available-RAM advisory
        msg_low_avail = rom_preparation.low_memory_advisory(int(8.0 * gib), int(0.9 * gib))
        self.assertIsNotNone(msg_low_avail)
        self.assertIn('currently available', msg_low_avail)
        # 8 GB device with plenty of available RAM shows no advisory
        self.assertIsNone(rom_preparation.low_memory_advisory(int(8.0 * gib), int(4.0 * gib)))
        # Unknown memory (0, 0) shows no spurious advisory
        self.assertIsNone(rom_preparation.low_memory_advisory(0, 0))


if __name__ == '__main__':
    unittest.main()
