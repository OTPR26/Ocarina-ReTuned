import importlib.util
import errno
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import threading
import unittest
from unittest.mock import patch
from types import SimpleNamespace

MODULE = Path(__file__).resolve().parents[1] / 'tools/native/rom_setup.py'
spec = importlib.util.spec_from_file_location('rom_setup', MODULE)
setup = importlib.util.module_from_spec(spec)
spec.loader.exec_module(setup)


class RomSetupTransactions(unittest.TestCase):
    def test_randomizer_selects_the_matching_desktop_architecture(self):
        manifest = self.root / 'toolchain-manifest.json'
        with patch.object(setup.sys, 'platform', 'win32'):
            for abi, expected in [('aarch64', 'windows-arm64'), ('x86_64', 'windows-x64')]:
                with self.subTest(abi=abi):
                    manifest.write_text(json.dumps({'abi': f'{abi}-llvm-mingw-ucrt-20261006'}))
                    self.assertEqual(setup.desktop_randomizer_target(self.root), expected)
            for machine, expected in [('AMD64', 'windows-x64'), ('ARM64', 'windows-arm64'), ('sparc', None)]:
                with self.subTest(machine=machine), patch.object(setup.platform, 'machine', return_value=machine):
                    self.assertEqual(setup.desktop_randomizer_target(None), expected)
        with patch.object(setup.sys, 'platform', 'linux'):
            for machine, expected in [('aarch64', 'linux-arm64'), ('x86_64', 'linux-x64')]:
                with self.subTest(machine=machine), patch.object(setup.platform, 'machine', return_value=machine):
                    self.assertEqual(setup.desktop_randomizer_target(None), expected)
            with patch.object(setup.sys, 'getandroidapilevel', create=True):
                self.assertIsNone(setup.desktop_randomizer_target(None))

    def test_prepare_releases_log_before_export_or_retry(self):
        worker = setup.RomSetup(engine=self.root, ips='unused', elf='unused', host='unused')
        with patch.object(worker, 'preflight'), patch.object(worker, '_prepare') as prepare:
            prepare.side_effect = setup.SetupError('preparation failed')
            with self.assertRaises(setup.SetupError):
                worker.prepare(None, self.root)
            self.assertIsNone(worker.log)
            prepare.side_effect = None
            worker.prepare(None, self.root)
            self.assertIsNone(worker.log)

    def test_mac_finder_environment_discovers_tools_without_changing_parent(self):
        import os
        import shutil
        with tempfile.TemporaryDirectory() as temporary:
            tools = Path(temporary) / 'tools'
            tools.mkdir()
            for name in ('cmake', 'ninja'):
                executable = tools / name
                executable.write_text('#!/bin/sh\nexit 0\n')
                executable.chmod(0o755)
            existing = Path(temporary) / 'existing-path'
            existing.mkdir()
            parent = {'PATH': str(existing), 'CUSTOM': 'preserved'}
            with patch.object(setup, 'MAC_BUILD_TOOL_PATHS', (str(tools),)):
                result = setup.mac_build_environment(parent)
                self.assertEqual(setup.mac_build_environment(result), result)
            self.assertEqual(parent['PATH'], str(existing))
            self.assertEqual(result['CUSTOM'], 'preserved')
            self.assertTrue(result['PATH'].startswith(parent['PATH'] + os.pathsep))
            for name in ('cmake', 'ninja'):
                self.assertEqual(shutil.which(name, path=result['PATH']), str(tools / name))

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        (self.root / 'saves').mkdir()
        (self.root / 'saves/save.bin').write_bytes(b'saved progress')
        (self.root / 'config').mkdir()
        (self.root / 'config/controls.json').write_bytes(b'{"custom":true}')
        self.old_profile = json.dumps({'format': 'oot3d_native_game_launch_profile_v1', 'arguments': ['--save-data', str(self.root / 'saves'), '--presentation-rate', '90', '--title-plugin', 'old.so', '--a32-process-manifest', 'old.json']}).encode()
        (self.root / 'native-launch.json').write_bytes(self.old_profile)

    def unchanged(self):
        self.assertEqual((self.root / 'saves/save.bin').read_bytes(), b'saved progress')
        self.assertEqual((self.root / 'config/controls.json').read_bytes(), b'{"custom":true}')

    def test_failure_leaves_existing_profile_and_cleans_partial_data(self):
        with self.assertRaises(RuntimeError):
            with setup.installation_transaction(self.root) as (root, work):
                (work / 'partial').write_bytes(b'partial')
                raise RuntimeError('simulated extraction failure')
        self.assertEqual((self.root / 'native-launch.json').read_bytes(), self.old_profile)
        self.assertFalse(list(self.root.glob('.rom-setup*')))
        self.unchanged()

    def test_full_preparation_volume_reports_destination_and_preserves_game(self):
        failed = self.root / 'new-output.bin'
        with self.assertRaises(setup.SetupError) as caught:
            with setup.installation_transaction(self.root) as (root, work):
                (work / 'partial').write_bytes(b'partial')
                raise OSError(errno.ENOSPC, 'No space left on device', str(failed))
        message = str(caught.exception)
        self.assertIn(str(failed), message)
        self.assertIn('Preparation folder:', message)
        self.assertIn('Temporary folder:', message)
        self.assertIn('different drive', message)
        self.assertFalse((self.root / '.rom-setup.lock').exists())
        self.assertFalse(list(self.root.glob('.rom-setup-*')))
        self.assertEqual((self.root / 'native-launch.json').read_bytes(), self.old_profile)
        self.unchanged()

    def test_storage_quota_and_unavailable_space_query(self):
        error = OSError(getattr(errno, 'EDQUOT', errno.ENOSPC), 'Quota exceeded')
        with patch.object(setup.shutil, 'disk_usage', side_effect=OSError('unavailable')):
            message = setup.storage_error_message(error, self.root / 'not-created')
        self.assertIn('quota', message)
        self.assertIn('available space could not be checked', message)

    def test_non_storage_errors_keep_their_original_type(self):
        with self.assertRaises(PermissionError):
            with setup.installation_transaction(self.root):
                raise PermissionError(errno.EACCES, 'Denied')

    def test_simultaneous_setup_is_rejected_without_unlocking_first(self):
        with setup.installation_transaction(self.root):
            with self.assertRaises(setup.SetupError):
                with setup.installation_transaction(self.root):
                    self.fail('second writer admitted')
            self.assertTrue((self.root / '.rom-setup.lock').exists())
        self.unchanged()

    @unittest.skipUnless(os.name == 'posix', 'Unix advisory locking')
    def test_interrupted_desktop_setup_recovers_without_removing_user_data(self):
        script = (
            'import sys, time; '
            'sys.path.insert(0, sys.argv[1]); '
            'from rom_setup import installation_transaction; '
            'with_context = installation_transaction(sys.argv[2]); '
            'root, work = with_context.__enter__(); '
            'print("ready", flush=True); time.sleep(60)'
        )
        with subprocess.Popen([sys.executable, '-c', script, str(MODULE.parent), str(self.root)],
                              stdout=subprocess.PIPE, text=True) as process:
            try:
                self.assertEqual(process.stdout.readline().strip(), 'ready')
                with self.assertRaises(setup.SetupError):
                    with setup.installation_transaction(self.root):
                        self.fail('second writer admitted')
            finally:
                process.kill()
                process.wait(timeout=10)
        self.assertTrue((self.root / '.rom-setup.lock').exists())
        with setup.installation_transaction(self.root):
            self.unchanged()
            self.assertEqual((self.root / 'native-launch.json').read_bytes(), self.old_profile)
        self.assertFalse((self.root / '.rom-setup.lock').exists())

    @unittest.skipUnless(os.name == 'posix', 'Unix advisory locking')
    def test_legacy_desktop_lock_recovery_requires_dead_process(self):
        marker = self.root / '.rom-setup.lock'
        marker.write_text(json.dumps({'pid': os.getpid(), 'started': 1}))
        with self.assertRaises(setup.SetupError):
            with setup.installation_transaction(self.root):
                self.fail('active legacy writer admitted')
        with patch.object(setup.os, 'kill', side_effect=ProcessLookupError):
            with setup.installation_transaction(self.root):
                self.unchanged()
        self.assertFalse(marker.exists())

    def test_atomic_activation_and_user_preferences_preserved(self):
        with setup.installation_transaction(self.root) as (root, work):
            stage = work / 'stage'
            stage.mkdir()
            (stage / 'verified.dat').write_bytes(b'verified')
            target = setup.activate(root, stage, 'abc123', lambda p: setup.launch_profile(root, p))
            profile = json.loads((root / 'native-launch.json').read_text())
            self.assertTrue((target / 'verified.dat').exists())
            args = profile['arguments']
            self.assertEqual(args[args.index('--save-data') + 1], str(root / 'saves'))
            self.assertIn(str(target / 'process-manifest.json'), args)
            self.assertIn('--title-plugin', args)
            self.assertEqual(args[args.index('--presentation-rate') + 1], '90')
        self.unchanged()

    def test_new_desktop_profiles_allow_interpolation_at_native_game_speed(self):
        (self.root / 'native-launch.json').unlink()
        for platform, timing in (
            ('win32', 'native30_interpolated'),
            ('linux', 'native30_interpolated'),
            ('darwin', 'native30_interpolated'),
            ('android', 'native30_no_interpolation'),
        ):
            with self.subTest(platform=platform), patch.object(setup.sys, 'platform', platform):
                args = setup.launch_profile(self.root, self.root / 'game')['arguments']
                self.assertEqual(args[args.index('--gameplay-timing') + 1], timing)
                self.assertEqual(args[args.index('--presentation-rate') + 1], '30')

    def test_activation_flush_supports_windows_writable_descriptor_requirement(self):
        original_sync = setup.os.fsync
        def windows_sync(descriptor):
            # A zero-byte write validates descriptor access without changing data.
            # This raises EBADF for read-only descriptors on Unix too.
            setup.os.write(descriptor, b'')
            original_sync(descriptor)
        with setup.installation_transaction(self.root) as (root, work):
            stage = work / 'stage'
            stage.mkdir()
            (stage / 'module').write_bytes(b'verified')
            with patch.object(setup.os, 'fsync', side_effect=windows_sync):
                target = setup.activate(root, stage, 'flushcheck', lambda p: setup.launch_profile(root, p))
            self.assertTrue((target / 'module').is_file())
        self.unchanged()

    def test_failed_profile_switch_rolls_back_installation(self):
        with setup.installation_transaction(self.root) as (root, work):
            stage = work / 'stage'
            stage.mkdir()
            with patch.object(setup.os, 'replace', side_effect=OSError('disk full')):
                with self.assertRaises(OSError):
                    setup.activate(root, stage, 'abc123', lambda p: {})
            self.assertTrue(stage.exists())
            self.assertFalse((root / 'installations/abc123').exists())
            self.assertEqual((root / 'native-launch.json').read_bytes(), self.old_profile)
        self.unchanged()

    def test_internal_module_and_separate_userdata_profile(self):
        internal = self.root / 'internal'
        with setup.installation_transaction(internal) as (root, work):
            stage = work / 'stage'
            stage.mkdir()
            (stage / 'module.so').write_bytes(b'local native module')
            target = setup.activate(root, stage, 'separate',
                lambda p: setup.launch_profile(self.root, p), profile_root=self.root)
        profile = json.loads((self.root / 'native-launch.json').read_text())
        self.assertTrue(target.is_relative_to(internal))
        self.assertFalse((internal / 'native-launch.json').exists())
        arguments = profile['arguments']
        self.assertEqual(arguments[arguments.index('--save-data') + 1], str(self.root / 'saves'))
        self.assertIn(str(target / 'process-manifest.json'), arguments)
        self.unchanged()

    def test_refuses_profile_symlink(self):
        (self.root / 'native-launch.json').unlink()
        outside = self.root / 'unrelated.json'
        outside.write_bytes(b'keep')
        (self.root / 'native-launch.json').symlink_to(outside)
        with setup.installation_transaction(self.root) as (root, work):
            stage = work / 'stage'
            stage.mkdir()
            with self.assertRaises(setup.SetupError):
                setup.activate(root, stage, 'abc123', lambda p: {})
        self.assertEqual(outside.read_bytes(), b'keep')

    def test_cancel_before_preflight_does_not_create_installation(self):
        cancel = threading.Event()
        cancel.set()
        worker = setup.RomSetup(engine=self.root, ips='missing', elf='missing', host='missing', cancel=cancel)
        with self.assertRaises(setup.SetupCancelled):
            worker.prepare('missing.3ds', self.root)
        self.assertFalse((self.root / 'installations').exists())
        self.unchanged()


if __name__ == '__main__':
    unittest.main()


class PreparationSourceIntegrity(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        (self.root / 'translator.py').write_text('def translate(value): return value\n')
        self.metadata = {'format': 'retuned_preparation_runtime_v1',
            'source_revision': setup.RUNTIME_REVISION,
            'files': {'translator.py': setup.digest(self.root / 'translator.py')}}
        self.save_manifest()

    def save_manifest(self):
        (self.root / 'preparation-runtime.json').write_text(json.dumps(self.metadata))

    def test_minimal_tree_without_git_and_python_caches(self):
        setup.verify_preparation_source(self.root)
        cache = self.root / '__pycache__'
        cache.mkdir()
        (cache / 'translator.cpython.pyc').write_bytes(b'local interpreter cache')
        setup.verify_preparation_source(self.root)

    def test_modified_or_extra_source_is_rejected(self):
        (self.root / 'translator.py').write_text('changed source\n')
        with self.assertRaises(setup.SetupError):
            setup.verify_preparation_source(self.root)
        (self.root / 'translator.py').write_text('def translate(value): return value\n')
        (self.root / 'extra.py').write_text('unexpected source\n')
        with self.assertRaises(setup.SetupError):
            setup.verify_preparation_source(self.root)

    def test_source_paths_cannot_escape_tree(self):
        self.metadata['files'] = {'../outside.py': '0' * 64}
        self.save_manifest()
        with self.assertRaises(setup.SetupError):
            setup.verify_preparation_source(self.root)


class PreparationKitHost(unittest.TestCase):
    def test_linux_compiler_is_relocatable_and_ignores_external_toolchain_settings(self):
        with tempfile.TemporaryDirectory(prefix='Linux tools ') as temporary:
            root = Path(temporary).resolve() / 'original'
            for name in ('cmake/bin/cmake', 'ninja/ninja', 'toolchain/bin/cc', 'toolchain/bin/c++'):
                path = root / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text('#!/bin/sh\nexit 0\n')
                path.chmod(0o755)
            manifest = root / 'toolchain/toolchain-manifest.json'
            manifest.write_text(json.dumps({'format': 'retuned_linux_toolchain_v1', 'architecture': 'x86_64'}))
            parent = {'PATH': '/unavailable', 'CXX': 'wrong-c++', 'CPATH': '/wrong-headers', 'CXXFLAGS': '-stdlib=libc++'}
            for folder in (root, root.with_name('moved with spaces')):
                if folder != root:
                    root.rename(folder)
                with patch.object(setup.platform, 'machine', return_value='x86_64'):
                    env = setup.linux_build_environment(parent, folder)
                self.assertEqual(env['CXX'], str(folder / 'toolchain/bin/c++'))
                self.assertNotIn('CPATH', env)
                self.assertNotIn('CXXFLAGS', env)
                self.assertEqual(parent['CXX'], 'wrong-c++')
                with patch.object(setup.platform, 'machine', return_value='aarch64'):
                    with self.assertRaisesRegex(setup.SetupError, 'architecture'):
                        setup.linux_build_environment(parent, folder)

    def test_linux_direct_launch_and_relocation_find_bundled_tools(self):
        import os
        import shutil
        with tempfile.TemporaryDirectory(prefix='Linux app ') as temporary:
            app = Path(temporary).resolve() / 'Original app'
            kit = app / 'setup/kit.json'
            kit.parent.mkdir(parents=True)
            kit.write_text(json.dumps({'format': 'retuned_rom_preparation_kit_v1',
                'engine': 'engine', 'ips': 'hud.ips', 'elf': 'hud.elf'}))
            for relative in ('cmake/bin/cmake', 'ninja/ninja'):
                tool = kit.parent / 'build-tools' / relative
                tool.parent.mkdir(parents=True)
                tool.write_text('#!/bin/sh\nexit 0\n')
                tool.chmod(0o755)
            parent = {'PATH': '/usr/bin:/bin', 'CUSTOM': 'unchanged'}
            for folder in (app, app.with_name('Moved app')):
                if folder != app:
                    app.rename(folder)
                with patch.object(setup.sys, 'platform', 'linux'), patch.dict(os.environ, parent, clear=True):
                    options = setup.load_kit(folder / 'setup/kit.json', host=folder / 'OcarinaReTuned')
                    runner = setup.RomSetup(**options)
                tools = folder / 'setup/build-tools'
                self.assertEqual(Path(runner.cmake), tools / 'cmake/bin/cmake')
                self.assertIn('-DCMAKE_MAKE_PROGRAM=' + str(tools / 'ninja/ninja'), runner.cmake_args)
                self.assertEqual(shutil.which('ninja', path=runner.environment['PATH']), str(tools / 'ninja/ninja'))
                self.assertEqual(runner.environment['CUSTOM'], 'unchanged')
                self.assertEqual(parent['PATH'], '/usr/bin:/bin')
                runner.run([runner.cmake, '--version'])

    def test_linux_incomplete_tools_fail_before_preparation(self):
        with tempfile.TemporaryDirectory() as temporary:
            with self.assertRaisesRegex(setup.SetupError, 'Re-extract'):
                setup.linux_build_environment({'PATH': '/usr/bin'}, Path(temporary))

    def test_linux_bundled_tool_links_cannot_escape_kit(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            kit = root / 'setup/kit.json'
            kit.parent.mkdir()
            (root / 'outside').mkdir()
            (kit.parent / 'build-tools').symlink_to(root / 'outside', target_is_directory=True)
            kit.write_text(json.dumps({'format': 'retuned_rom_preparation_kit_v1',
                'engine': 'engine', 'ips': 'hud.ips', 'elf': 'hud.elf'}))
            with patch.object(setup.sys, 'platform', 'linux'), self.assertRaisesRegex(setup.SetupError, 'escapes'):
                setup.load_kit(kit, host=root / 'app')

    def test_running_host_override_needs_no_duplicate_binary_in_kit(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            kit = root / 'setup/kit.json'
            kit.parent.mkdir()
            kit.write_text(json.dumps({'format': 'retuned_rom_preparation_kit_v1',
                'engine': 'engine', 'ips': 'hud.ips', 'elf': 'hud.elf'}))
            options = setup.load_kit(kit, host=root / 'app')
            self.assertEqual(options['host'], root / 'app')
            self.assertEqual(options['engine'], root / 'setup/engine')
            self.assertEqual(options['readelf'], 'unused')

    def test_kit_metadata_still_cannot_point_outside_its_tree(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            kit = root / 'kit.json'
            kit.write_text(json.dumps({'format': 'retuned_rom_preparation_kit_v1',
                'engine': '../outside', 'ips': 'hud.ips', 'elf': 'hud.elf'}))
            with self.assertRaises(setup.SetupError):
                setup.load_kit(kit, host=root / 'app')

    def test_bundled_headers_are_resolved_without_machine_specific_paths(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            kit = root / 'kit.json'
            metadata = {'format': 'retuned_rom_preparation_kit_v1', 'engine': 'engine',
                'ips': 'hud.ips', 'elf': 'hud.elf', 'json_include': 'headers'}
            kit.write_text(json.dumps(metadata))
            options = setup.load_kit(kit, host=root / 'app')
            self.assertEqual(options['cmake_args'], ['-DRETUNED_JSON_INCLUDE_DIR=' + str(root / 'headers')])
            metadata['json_include'] = '../outside'
            kit.write_text(json.dumps(metadata))
            with self.assertRaises(setup.SetupError):
                setup.load_kit(kit, host=root / 'app')

class WindowsGuiBuildEnvironment(unittest.TestCase):
    def test_portable_kit_rejects_an_unmatched_host_before_loading_a_game(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            for name in ('host.exe', 'hud.ips', 'hud.elf'):
                (root / name).write_bytes(b'fixture')
            (root / 'tools').mkdir()
            (root / 'tools/toolchain-manifest.json').write_text(json.dumps({
                'abi': 'x86_64-llvm-mingw-ucrt-20261006'}))
            instance = setup.RomSetup(engine=root, ips=root / 'hud.ips', elf=root / 'hud.elf',
                host=root / 'host.exe', windows_tools=root / 'tools')
            with patch.object(setup, 'verify_preparation_source'):
                with self.assertRaisesRegex(setup.SetupError, 'do not match'):
                    instance.preflight()
                (root / 'preparation-abi.json').write_text(json.dumps({
                    'abi': 'x86_64-llvm-mingw-ucrt-20261006', 'host_sha256': 'incorrect'}))
                with self.assertRaisesRegex(setup.SetupError, 'do not match'):
                    instance.preflight()

    def test_portable_tools_ignore_installed_sdk_and_do_not_change_parent(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            for name in ('llvm/bin/x86_64-w64-mingw32-clang++.exe', 'cmake/bin/cmake.exe', 'ninja/ninja.exe'):
                file = root / name
                file.parent.mkdir(parents=True, exist_ok=True)
                file.write_bytes(b'tool fixture')
            original = {'PATH': 'untrusted-sdk-path', 'INCLUDE': 'installed-vs', 'LIB': 'installed-vs',
                        'CXX': 'cl.exe', 'SYSTEMROOT': r'C:\Windows', 'TEMP': 'keep-me'}
            (root / 'toolchain-manifest.json').write_text(json.dumps({
                'abi': 'x86_64-llvm-mingw-ucrt-20261006'}))
            saved = dict(original)
            result = setup.portable_windows_environment(original, root)
            self.assertEqual(original, saved)
            self.assertNotIn('untrusted-sdk-path', result['PATH'])
            self.assertNotIn('INCLUDE', result)
            self.assertNotIn('LIB', result)
            self.assertNotIn('CXX', result)
            self.assertEqual(result['TEMP'], 'keep-me')
            self.assertIn(str(root / 'llvm/bin'), result['PATH'])
            (root / 'ninja/ninja.exe').unlink()
            with self.assertRaises(setup.SetupError):
                setup.portable_windows_environment(original, root)

    def test_arm64_tools_cannot_fall_back_to_x64_compiler(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            for name in ('llvm/bin/x86_64-w64-mingw32-clang++.exe', 'cmake/bin/cmake.exe', 'ninja/ninja.exe'):
                file = root / name
                file.parent.mkdir(parents=True, exist_ok=True)
                file.write_bytes(b'fixture')
            (root / 'toolchain-manifest.json').write_text(json.dumps({
                'abi': 'aarch64-llvm-mingw-ucrt-20261006'}))
            with self.assertRaisesRegex(setup.SetupError, 'incomplete'):
                setup.portable_windows_environment({}, root)
            (root / 'llvm/bin/aarch64-w64-mingw32-clang++.exe').write_bytes(b'fixture')
            self.assertIn(str(root / 'llvm/bin'), setup.portable_windows_environment({}, root)['PATH'])

    def test_portable_kit_resolves_compiler_tools_within_kit_only(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            kit = root / 'kit.json'
            metadata = {'format': 'retuned_rom_preparation_kit_v1', 'engine': 'engine',
                        'ips': 'hud.ips', 'elf': 'hud.elf', 'windows_tools': 'tools'}
            kit.write_text(json.dumps(metadata))
            with patch.object(setup.sys, 'platform', 'win32'):
                options = setup.load_kit(kit, host=root / 'app.exe')
                self.assertEqual(options['cmake'], root / 'tools/cmake/bin/cmake.exe')
                self.assertEqual(options['windows_tools'], root / 'tools')
                self.assertIn('-DCMAKE_TOOLCHAIN_FILE=' + str(root / 'tools/windows-toolchain.cmake'), options['cmake_args'])
                metadata['windows_tools'] = '../outside'
                kit.write_text(json.dumps(metadata))
                with self.assertRaises(setup.SetupError):
                    setup.load_kit(kit, host=root / 'app.exe')

    def test_gui_launch_discovers_buildtools_and_preserves_parent_environment(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            installer = root / 'Microsoft Visual Studio/Installer/vswhere.exe'
            installation = root / 'Build Tools & SDK'
            vcvars = installation / 'VC/Auxiliary/Build/vcvars64.bat'
            cmake = installation / 'Common7/IDE/CommonExtensions/Microsoft/CMake'
            for file in (installer, vcvars, cmake / 'CMake/bin/cmake.exe', cmake / 'Ninja/ninja.exe'):
                file.parent.mkdir(parents=True, exist_ok=True)
                file.touch()
            original = {'ProgramFiles(x86)': str(root), 'PATH': 'existing', 'CUSTOM': 'preserved'}
            outputs = [SimpleNamespace(stdout=str(installation) + '\n'),
                SimpleNamespace(stdout='Path=compiler-tools\nINCLUDE=sdk-headers\nVSCMD_ARG_TGT_ARCH=x64\n=value\n')]
            with patch.object(setup.subprocess, 'run', side_effect=outputs) as run:
                result = setup.windows_build_environment(original)
            self.assertEqual(original['PATH'], 'existing')
            self.assertEqual(result['CUSTOM'], 'preserved')
            self.assertEqual(result['INCLUDE'], 'sdk-headers')
            self.assertTrue(result['PATH'].startswith('compiler-tools;'))
            self.assertIn(str(cmake / 'Ninja'), result['PATH'])
            call = run.call_args_list[1]
            self.assertEqual(call.kwargs['env']['RETUNED_VCVARS'], str(vcvars))
            self.assertTrue(call.args[0].endswith(' /c call "%RETUNED_VCVARS%" >nul && set'))
            self.assertNotIn('\\"', call.args[0])
            self.assertNotIn('RETUNED_VCVARS', result)

    def test_missing_tools_make_no_machine_changes(self):
        with tempfile.TemporaryDirectory() as temporary:
            environment = {'PROGRAMFILES(X86)': temporary, 'PATH': 'existing'}
            with patch.object(setup.subprocess, 'run') as run:
                self.assertEqual(setup.windows_build_environment(environment), environment)
            run.assert_not_called()
