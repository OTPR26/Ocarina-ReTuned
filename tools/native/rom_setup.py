#!/usr/bin/env python3
"""Local ROM-to-native preparation. Generated files never leave this machine.

The preparation kit contains translation tools and our HUD mod; it must match
this application's tested revision. No prepared title is downloaded. Desktop
Windows packages include their compiler and build tools. Other desktop kits
may require the platform tools described in their setup instructions.
"""
from __future__ import annotations

import argparse
import errno
from contextlib import contextmanager, nullcontext
import hashlib
import gc
import importlib.util
import json
import os
from pathlib import Path
import platform
import re
import signal
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import uuid
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from preparation_cache import LocalCache, fingerprint
try:
    from project_metadata import can_overlap_randomizer, default_jobs, triaevum_revision
except ImportError:
    def default_jobs(cap=4):
        return max(2, min(cap, (os.cpu_count() or 4) - 1))
    def can_overlap_randomizer():
        return False
    def triaevum_revision():
        return '17218b0cfdb944645bb5cde5249f313dca7e53ce'
from region_inputs import active_region, input_plan, normalize as normalize_regional_inputs

PROJECT = Path(__file__).resolve().parents[2]
RUNTIME_REVISION = triaevum_revision()


class SetupError(ValueError):
    pass


class SetupCancelled(SetupError):
    pass


MAC_BUILD_TOOL_PATHS = ('/opt/homebrew/bin', '/usr/local/bin', '/Applications/CMake.app/Contents/bin')


def mac_build_environment(environment):
    """Finder launches do not inherit shell-configured tool paths."""
    result = dict(environment)
    paths = result.get('PATH', os.defpath).split(os.pathsep)
    for directory in MAC_BUILD_TOOL_PATHS:
        if directory not in paths and Path(directory).is_dir():
            paths.append(directory)
    result['PATH'] = os.pathsep.join(paths)
    return result


def linux_build_environment(environment, tools):
    """Resolve packaged tools even when Steam launches the binary directly."""
    result = dict(environment)
    directories = [Path(tools) / 'cmake/bin', Path(tools) / 'ninja']
    for directory, name in zip(directories, ('cmake', 'ninja')):
        executable = directory / name
        if not executable.is_file() or not os.access(executable, os.X_OK):
            raise SetupError(f'Bundled build tool is missing or not executable: {executable}. Re-extract the complete Linux package.')
    compiler = Path(tools) / 'toolchain'
    if compiler.exists():
        try:
            manifest = json.loads((compiler / 'toolchain-manifest.json').read_text())
            machine = {'amd64': 'x86_64', 'arm64': 'aarch64'}.get(platform.machine().lower(), platform.machine().lower())
            if manifest['format'] != 'retuned_linux_toolchain_v1' or manifest['architecture'] != machine:
                raise ValueError('Compiler architecture mismatch')
            for name in ('cc', 'c++'):
                if not (compiler / 'bin' / name).is_file() or not os.access(compiler / 'bin' / name, os.X_OK):
                    raise ValueError('Compiler missing')
        except (OSError, KeyError, ValueError) as error:
            raise SetupError('The bundled Linux compiler is missing, damaged, or for a different architecture. Re-extract the complete matching package.') from error
        for name in ('CC', 'CXX', 'CFLAGS', 'CXXFLAGS', 'CPPFLAGS', 'LDFLAGS', 'CPATH',
                     'C_INCLUDE_PATH', 'CPLUS_INCLUDE_PATH', 'LIBRARY_PATH', 'GCC_EXEC_PREFIX', 'COMPILER_PATH'):
            result.pop(name, None)
        result['CC'], result['CXX'] = str(compiler / 'bin/cc'), str(compiler / 'bin/c++')
        directories.insert(0, compiler / 'bin')
    result['PATH'] = os.pathsep.join([*map(str, directories), result.get('PATH', os.defpath)])
    return result


def windows_build_environment(environment):
    """Discover installed C++ tools for normal GUI launches, without global changes."""
    result = {name.upper(): value for name, value in environment.items()}
    installer = Path(result.get('PROGRAMFILES(X86)', r'C:\Program Files (x86)')) / 'Microsoft Visual Studio/Installer/vswhere.exe'
    if not installer.is_file():
        return result
    probe = subprocess.run([str(installer), '-latest', '-products', '*', '-requires',
        'Microsoft.VisualStudio.Component.VC.Tools.x86.x64', '-property', 'installationPath', '-utf8'],
        capture_output=True, text=True, encoding='utf-8', check=True, env=result)
    location = probe.stdout.strip()
    if not location:
        return result
    installation = Path(location)
    vcvars = installation / 'VC/Auxiliary/Build/vcvars64.bat'
    if vcvars.is_file() and result.get('VSCMD_ARG_TGT_ARCH') != 'x64':
        child = dict(result, RETUNED_VCVARS=str(vcvars))
        # cmd uses its own quote rules; list2cmdline on the batch expression
        # would introduce literal backslashes before its internal quotes.
        command = subprocess.list2cmdline([result.get('COMSPEC', 'cmd.exe')])
        command += ' /d /u /s /c call "%RETUNED_VCVARS%" >nul && set'
        initialized = subprocess.run(command, capture_output=True, text=True,
            encoding='utf-16-le', check=True, env=child)
        for line in initialized.stdout.splitlines():
            name, separator, value = line.partition('=')
            if separator and name and not name.startswith('=') and name.upper() != 'RETUNED_VCVARS':
                result[name.upper()] = value
    cmake_root = installation / 'Common7/IDE/CommonExtensions/Microsoft/CMake'
    for directory, executable in ((cmake_root / 'CMake/bin', 'cmake.exe'), (cmake_root / 'Ninja', 'ninja.exe')):
        if (directory / executable).is_file():
            result['PATH'] = result.get('PATH', '') + ';' + str(directory)
    return result


WINDOWS_COMPILER_TARGETS = {
    'x86_64-llvm-mingw-ucrt-20261006': 'x86_64',
    'aarch64-llvm-mingw-ucrt-20261006': 'aarch64',
}


def desktop_randomizer_target(windows_tools):
    if sys.platform == 'win32':
        if windows_tools is not None:
            compiler = json.loads((windows_tools / 'toolchain-manifest.json').read_text())
            return {'x86_64': 'windows-x64', 'aarch64': 'windows-arm64'}.get(
                WINDOWS_COMPILER_TARGETS.get(compiler['abi']))
        machine = platform.machine().lower()
        return {'amd64': 'windows-x64', 'x86_64': 'windows-x64',
                'arm64': 'windows-arm64', 'aarch64': 'windows-arm64'}.get(machine)
    if sys.platform.startswith('linux') and not hasattr(sys, 'getandroidapilevel'):
        return {'x86_64': 'linux-x64', 'aarch64': 'linux-arm64',
                'arm64': 'linux-arm64'}.get(platform.machine().lower())
    if sys.platform == 'darwin':
        return 'mac-arm64'
    return None


def portable_windows_environment(environment, tools):
    """Use only the app's compiler/build tools and Windows system executables."""
    root = Path(tools).resolve()
    result = {name.upper(): value for name, value in environment.items()}
    for name in ('INCLUDE', 'LIB', 'LIBPATH', 'CC', 'CXX', 'CFLAGS', 'CXXFLAGS',
                 'LDFLAGS', 'CMAKE_TOOLCHAIN_FILE', 'VCTOOLSINSTALLDIR', 'VCINSTALLDIR',
                 'VSINSTALLDIR', 'WINDOWSSDKDIR', 'VSCMD_ARG_TGT_ARCH'):
        result.pop(name, None)
    directories = [root / 'llvm/bin', root / 'cmake/bin', root / 'ninja']
    try:
        metadata = json.loads((root / 'toolchain-manifest.json').read_text())
        target = WINDOWS_COMPILER_TARGETS[metadata['abi']]
    except (OSError, ValueError, KeyError) as error:
        raise SetupError('The bundled Windows compiler manifest is missing or unsupported.') from error
    for executable in (directories[0] / (target + '-w64-mingw32-clang++.exe'),
                       directories[1] / 'cmake.exe', directories[2] / 'ninja.exe'):
        if not executable.is_file():
            raise SetupError('The bundled Windows preparation tools are incomplete.')
    system = Path(result.get('SYSTEMROOT', r'C:\Windows')) / 'System32'
    result['PATH'] = ';'.join(map(str, [*directories, system]))
    return result


def digest(path):
    value = hashlib.sha256()
    with Path(path).open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            value.update(block)
    return value.hexdigest()


def write_json(path, value):
    Path(path).write_text(json.dumps(value, indent=2) + '\n', encoding='utf-8')


def verify_preparation_source(engine):
    """Accept a pinned development checkout or a sealed minimal runtime tree."""
    engine = Path(engine).resolve()
    if (engine / '.git').exists():
        revision = subprocess.check_output(['git', '-C', str(engine), 'rev-parse', 'HEAD'], text=True).strip()
        if revision != RUNTIME_REVISION:
            raise SetupError('The preparation tools do not match this app.')
        return
    try:
        metadata = json.loads((engine / 'preparation-runtime.json').read_text())
        if (metadata.get('format') != 'retuned_preparation_runtime_v1' or
                metadata.get('source_revision') != RUNTIME_REVISION):
            raise ValueError('Unsupported preparation source')
        files = metadata['files']
        if not isinstance(files, dict) or not files:
            raise ValueError('Empty preparation source')
        for name, expected in files.items():
            relative = Path(name)
            path = (engine / relative).resolve()
            if relative.is_absolute() or '..' in relative.parts or not path.is_relative_to(engine):
                raise ValueError('Preparation source path escapes its tree')
            if (engine / relative).is_symlink() or digest(path) != expected:
                raise ValueError('Preparation source checksum mismatch')
        actual = {p.relative_to(engine).as_posix() for p in engine.rglob('*')
                  if p.is_file() and '__pycache__' not in p.parts and p.name != 'preparation-runtime.json'}
        if actual != set(files):
            raise ValueError('Unexpected preparation source files')
    except (OSError, ValueError, TypeError, KeyError) as error:
        raise SetupError('The preparation source is incomplete or failed its integrity check.') from error


def load_module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


def storage_error_message(error, data_root):
    """Identify the write volume, which may differ from the selected ROM volume."""
    if not isinstance(error, OSError) or error.errno not in (errno.ENOSPC, getattr(errno, 'EDQUOT', errno.ENOSPC)):
        return str(error)
    root = Path(data_root).expanduser().absolute()
    locations = [('Preparation folder', root), ('Temporary folder', Path(tempfile.gettempdir()))]
    if error.filename:
        locations.insert(0, ('Failed write', Path(os.fsdecode(error.filename)).absolute()))
    message = ['Preparation ran out of storage space or exceeded a storage quota.']
    for label, location in locations:
        try:
            probe = location
            while not probe.exists() and probe != probe.parent:
                probe = probe.parent
            if probe.is_file():
                probe = probe.parent
            free = f'{shutil.disk_usage(probe).free / 1048576:.0f} MiB available'
        except OSError:
            free = 'available space could not be checked'
        message.append(f'{label}: {location} ({free})')
    message.append('The ROM may be on a different drive. Check free space and quotas on the preparation and temporary drives.')
    return '\n'.join(message)


@contextmanager
def desktop_preparation_guard(root):
    """Keep a stable advisory lock for desktop Unix preparation workers."""
    if os.name != 'posix' or hasattr(sys, 'getandroidapilevel'):
        yield False
        return
    import fcntl
    path = root / '.desktop-preparation.lock'
    descriptor = os.open(path, os.O_CREAT | os.O_RDWR | os.O_NOFOLLOW, 0o600)
    try:
        try:
            fcntl.flock(descriptor, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError as error:
            raise SetupError('Another game preparation or model import is running.') from error
        yield True
    finally:
        os.close(descriptor)


def _process_alive(pid):
    if type(pid) is not int or pid <= 0:
        return False
    if os.name == 'nt':
        import ctypes
        PROCESS_QUERY_LIMITED_INFORMATION = 0x1000
        STILL_ACTIVE = 259
        kernel32 = ctypes.windll.kernel32
        handle = kernel32.OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, False, pid)
        if not handle:
            return False
        try:
            code = ctypes.c_ulong()
            if kernel32.GetExitCodeProcess(handle, ctypes.byref(code)):
                return code.value == STILL_ACTIVE
            return False
        finally:
            kernel32.CloseHandle(handle)
    try:
        os.kill(pid, 0)
        return True
    except ProcessLookupError:
        return False
    except (PermissionError, OverflowError):
        return True


def recover_desktop_lock(lock, guarded=False):
    if lock.is_symlink():
        raise SetupError('Invalid preparation lock file.')
    try:
        owner = json.loads(lock.read_text())
    except FileNotFoundError:
        return
    except (ValueError, UnicodeError):
        return
    if not isinstance(owner, dict):
        return
    # A previous guarded worker cannot still hold the advisory lock.
    if guarded and owner.get('desktop_guard') is True:
        lock.unlink(missing_ok=True)
        return
    # Reclaim a lock left behind by a crashed/terminated worker when its PID is gone.
    pid = owner.get('pid')
    if type(pid) is int and pid > 0 and not _process_alive(pid):
        lock.unlink(missing_ok=True)


@contextmanager
def installation_transaction(data_root):
    """Serialize setup and never expose partially prepared game data."""
    root = Path(data_root).expanduser().absolute()
    try:
        root.mkdir(parents=True, exist_ok=True)
        lock = root / '.rom-setup.lock'
        with desktop_preparation_guard(root) as guarded:
            if guarded or os.name == 'nt':
                recover_desktop_lock(lock, guarded=guarded)
            try:
                descriptor = os.open(lock, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
            except FileExistsError as error:
                raise SetupError(f'Another setup is running. If it was interrupted, close the app and remove {lock} before retrying.') from error
            try:
                with os.fdopen(descriptor, 'w') as stream:
                    json.dump({'pid': os.getpid(), 'started': time.time(), 'desktop_guard': guarded}, stream)
                with tempfile.TemporaryDirectory(prefix='.rom-setup-', dir=root) as temporary:
                    yield root, Path(temporary)
            finally:
                lock.unlink(missing_ok=True)
    except OSError as error:
        if error.errno not in (errno.ENOSPC, getattr(errno, 'EDQUOT', errno.ENOSPC)):
            raise
        raise SetupError(storage_error_message(error, root)) from error


def activate(root, stage, installation_id, make_profile, profile_root=None):
    """Publish immutable prepared data, then atomically switch the launch profile.

    Preferences, controls and saves are outside this tree and are never written.
    The previous launch profile remains valid if preparation or activation fails.
    """
    if not installation_id.isalnum():
        raise SetupError('Invalid installation identity')
    installations = root / 'installations'
    if installations.is_symlink():
        raise SetupError('Installation directory must not be a symbolic link')
    installations.mkdir(exist_ok=True)
    target = installations / installation_id
    if target.exists() or target.is_symlink():
        raise SetupError('This installation already exists')
    profile_root = Path(profile_root) if profile_root is not None else root
    profile_root.mkdir(parents=True, exist_ok=True)
    profile = profile_root / 'native-launch.json'
    if profile.is_symlink():
        raise SetupError('Launch profile must not be a symbolic link')
    temporary_profile = profile_root / ('.launch-' + uuid.uuid4().hex + '.json')
    try:
        write_json(temporary_profile, make_profile(target))
        # Windows _commit requires a writable descriptor. Read-only fsync works
        # on Unix but fails with EBADF after otherwise successful preparation.
        with temporary_profile.open('r+b') as stream:
            os.fsync(stream.fileno())
        stage.rename(target)
        try:
            os.replace(temporary_profile, profile)
        except BaseException:
            target.rename(stage)
            raise
    finally:
        temporary_profile.unlink(missing_ok=True)
    return target


def extract_verified_inputs(engine, rom, work, input_pins, checkpoint):
    inputs = work / "inputs"
    release = engine / "tools/triaevum_release"
    extract = load_module('_retuned_prepare_inputs', PROJECT / 'tools/native/prepare_inputs.py')
    verified = extract.prepare(engine, rom, inputs)
    input_region = verified['region']
    input_keys, expected_inputs = input_plan(input_pins, input_region)
    checkpoint('normalizing', 'Preparing compatible game resources…')
    adapter = load_module('_retuned_copy_adapter', release / 'input_copy_adapter.py')
    region = load_module('_retuned_region', release / 'oot3d_region_assets.py')
    normalize_regional_inputs(inputs, work, input_region, copy_adapter=adapter,
        usa_resources=region, recipe=json.loads((release /
            'input_coverage/recipes/adapters/oot3d-usa-ef210566-copies.json').read_text()))
    if any(digest(work / name) != expected for name, expected in expected_inputs.items()):
        raise SetupError('The ROM could not be normalized to the supported version.')
    return input_region, input_keys, expected_inputs


def prepare_reframed_image(engine, work, ips, elf, readelf, aliases):
    a32 = engine / "tools/oot3d/native_a32_runtime"
    inputs = work / "inputs"
    process_tool = load_module('_retuned_process_manifest', a32 / 'build_process_manifest.py')
    base_manifest = process_tool.build_manifest(
        inputs / 'exheader.bin', work / 'canonical-code.bin', work / 'romfs.bin')
    # The ReFramed atlas needs the original pack's texture identities.
    base_manifest['texture_hash_aliases'] = aliases
    write_json(work / 'base-manifest.json', base_manifest)
    inventory_tool = load_module('_retuned_inventory', a32 / 'generate_aot.py')
    inventory_tool.add_local_entry_intervals(a32 / 'upstream/analysis/codebin_function_inventory.csv',
        a32 / 'runtime_discovered_entries.csv', work / 'inventory.csv', 0x100000)
    image = work / 'image'
    patcher = load_module('_retuned_mod_image', PROJECT / 'tools/reframed/prepare_native_image.py')
    patcher.prepare(argparse.Namespace(code=work / 'canonical-code.bin', ips=ips, elf=elf,
        inventory=work / 'inventory.csv', manifest=work / 'base-manifest.json', readelf=readelf,
        output=image, native_frontend=True, save_context=0x587958))
    return image


class RomSetup:
    def __init__(self, *, engine, ips, elf, host, readelf='arm-none-eabi-readelf',
                 cmake='cmake', cmake_args=(), jobs=None, progress=None, cancel=None, profile_root=None,
                 windows_tools=None, linux_tools=None, ui_resources=None, hd_font_coverage=None, dialogue_font=None, preparation_identity=None):
        if preparation_identity is not None and (len(preparation_identity) != 64 or any(c not in "0123456789abcdef" for c in preparation_identity)):
            raise SetupError("Invalid preparation identity")
        self.preparation_identity = preparation_identity
        self.engine = Path(engine).resolve()
        self.ips, self.elf, self.host = map(lambda p: Path(p).resolve(), (ips, elf, host))
        self.ui_resources = Path(ui_resources).resolve() if ui_resources is not None else self.ips.with_name('native-ui.zip')
        self.hd_font_coverage = Path(hd_font_coverage).resolve() if hd_font_coverage is not None else None
        self.dialogue_font = Path(dialogue_font).resolve() if dialogue_font is not None else PROJECT / 'resources/fonts/ReTunedDialogue.qbf'
        self.bundled_dialogue_styles = dialogue_font is None
        self.readelf, self.cmake = str(readelf), str(cmake)
        resolved_jobs = default_jobs() if jobs is None else int(jobs)
        self.cmake_args, self.jobs = list(cmake_args), max(1, min(resolved_jobs, 16))
        self.progress = progress or (lambda event: None)
        self.cancel = cancel or threading.Event()
        self.log = None
        self.profile_root = Path(profile_root).resolve() if profile_root is not None else None
        self.windows_tools = Path(windows_tools).resolve() if windows_tools is not None else None
        self.linux_tools = Path(linux_tools).resolve() if linux_tools is not None else None
        self.environment = mac_build_environment(os.environ) if sys.platform == 'darwin' else dict(os.environ)
        if linux_tools is not None:
            if not sys.platform.startswith('linux'):
                raise SetupError('This preparation kit requires Linux.')
            self.environment = linux_build_environment(self.environment, linux_tools)
            if (Path(linux_tools) / 'toolchain').exists():
                self.cmake_args.append('-DCMAKE_CXX_COMPILER=' + self.environment['CXX'])
        self.environment['PYTHONDONTWRITEBYTECODE'] = '1'
        if sys.platform == 'win32':
            self.environment = (portable_windows_environment(self.environment, windows_tools)
                if windows_tools is not None else windows_build_environment(self.environment))
        if sys.platform == 'darwin':
            self.environment['RETUNED_MAC_BOOTSTRAPPED'] = '1'

    def checkpoint(self, stage, message):
        if self.cancel.is_set():
            raise SetupCancelled('Setup cancelled. Existing game data and saves were preserved.')
        self.progress({'stage': stage, 'message': message})

    def _terminate_process(self, process):
        if os.name == 'nt':
            subprocess.run(['taskkill', '/PID', str(process.pid), '/T', '/F'],
                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        else:
            try:
                os.killpg(process.pid, signal.SIGTERM)
            except ProcessLookupError:
                return
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            if os.name == 'nt':
                process.kill()
            else:
                try:
                    os.killpg(process.pid, signal.SIGKILL)
                except ProcessLookupError:
                    return
            process.wait()

    def run(self, command, cwd=None, ninja_stage=None, env=None):
        if self.cancel.is_set():
            raise SetupCancelled('Setup cancelled. Existing game data and saves were preserved.')
        process_env = self.environment if env is None else env
        if ninja_stage is not None:
            pattern = re.compile(r'^\[(\d+)/(\d+)\]')
            with subprocess.Popen(list(map(str, command)), cwd=cwd, stdout=subprocess.PIPE,
                                  stderr=subprocess.STDOUT, env=process_env,
                                  start_new_session=os.name != 'nt', text=True, errors='replace') as process:
                def reader():
                    for line in process.stdout:
                        if self.log is not None:
                            self.log.write(line)
                        match = pattern.match(line)
                        if match:
                            done, total = int(match.group(1)), int(match.group(2))
                            self.progress({'stage': ninja_stage,
                                'message': f'Building native game module ({done} of {total})…',
                                'completed': done, 'total': total})
                pump = threading.Thread(target=reader, daemon=True)
                pump.start()
                while process.poll() is None:
                    if self.cancel.wait(0.2):
                        self._terminate_process(process)
                        pump.join(timeout=2)
                        raise SetupCancelled('Setup cancelled. Existing game data and saves were preserved.')
                pump.join(timeout=2)
                if self.log is not None:
                    self.log.flush()
                if process.returncode:
                    raise SetupError('A local preparation step failed. See setup.log for details; your existing game data and saves were preserved.')
            return
        with subprocess.Popen(list(map(str, command)), cwd=cwd, stdout=self.log,
                              stderr=subprocess.STDOUT, env=process_env, start_new_session=os.name != 'nt') as process:
            while process.poll() is None:
                observer = getattr(self, 'observe_process', None)
                if observer is not None:
                    observer(process, command)
                if self.cancel.wait(0.2):
                    self._terminate_process(process)
                    raise SetupCancelled('Setup cancelled. Existing game data and saves were preserved.')
            if process.returncode:
                raise SetupError('A local preparation step failed. See setup.log for details; your existing game data and saves were preserved.')

    def preflight(self):
        if not (PROJECT / 'tools/native/prepare_ui_assets.py').is_file():
            raise SetupError('The preparation toolkit lacks native UI asset support. Install the matching toolkit update.')
        for path in (self.ips, self.elf, self.host):
            if not path.is_file():
                raise SetupError('The local preparation kit is incomplete.')
        verify_preparation_source(self.engine)
        if self.windows_tools is not None:
            try:
                compiler = json.loads((self.windows_tools / 'toolchain-manifest.json').read_text())
                host = json.loads(self.host.with_name('preparation-abi.json').read_text())
                if (compiler['abi'] not in WINDOWS_COMPILER_TARGETS or
                        host['abi'] != compiler['abi'] or host['host_sha256'] != digest(self.host)):
                    raise ValueError('Compiler ABI mismatch')
            except (OSError, ValueError, KeyError) as error:
                raise SetupError('The bundled preparation tools do not match this Windows app.') from error
        try:
            assets = load_module('_retuned_ui_preflight', PROJECT / 'tools/native/prepare_ui_assets.py')
            assets.read_pack(self.ui_resources)
            if self.hd_font_coverage is not None:
                assets.verify_font_coverage(self.hd_font_coverage)
            else:
                open_font = load_module('_retuned_open_font_preflight', PROJECT / 'tools/native/prepare_open_font.py')
                if self.bundled_dialogue_styles:
                    open_font.read_styles(PROJECT / 'resources/fonts')
                else:
                    open_font.parse(self.dialogue_font.read_bytes())
                (PROJECT / 'resources/fonts/LICENSE.txt').read_bytes()
        except (OSError, ValueError, KeyError, TypeError, zipfile.BadZipFile) as error:
            raise SetupError('The bundled HUD/font resources are missing or damaged. Install the complete matching app package.') from error
        try:
            import capstone
        except ImportError as error:
            raise SetupError('The preparation runtime is missing its Capstone dependency.') from error
        self.verify_host()
        for tool in (self.cmake, 'ninja'):
            if shutil.which(tool, path=self.environment.get('PATH')) is None:
                raise SetupError('Required local build tool is missing: ' + Path(tool).name)
        if sys.platform.startswith('linux'):
            self.verify_linux_compiler()
        elif sys.platform == 'darwin':
            self.verify_macos_compiler()

    def verify_macos_compiler(self):
        try:
            compiler = subprocess.run(['xcrun', '--find', 'clang++'], env=self.environment,
                capture_output=True, text=True, timeout=15)
            sdk = subprocess.run(['xcrun', '--show-sdk-path'], env=self.environment,
                capture_output=True, text=True, timeout=15)
        except (OSError, subprocess.TimeoutExpired) as error:
            raise SetupError('Apple Command Line Tools are required to compile the game on Mac. Run "xcode-select --install" in Terminal and retry.') from error
        if compiler.returncode != 0 or sdk.returncode != 0 or not compiler.stdout.strip() or not sdk.stdout.strip():
            raise SetupError('Apple Command Line Tools (clang++ and macOS SDK) were not found. Run "xcode-select --install" in Terminal, accept the license if prompted, and retry.')

    def verify_linux_compiler(self):
        # Use CMake so compiler wrappers, toolchains, and flags match the title build.
        log = getattr(self, 'log', None) or sys.stderr
        diagnostic = 'setup.log' if getattr(self, 'log', None) else 'the diagnostic output'
        with tempfile.TemporaryDirectory(prefix='retuned-compiler-check-') as temporary:
            command = [self.cmake, '-S', PROJECT / 'tools/native/title', '-B', temporary,
                '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', *self.cmake_args,
                '-DRETUNED_CHECK_COMPILER_ONLY=ON']
            try:
                result = subprocess.run(list(map(str, command)), env=self.environment,
                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60)
            except (OSError, subprocess.TimeoutExpired) as error:
                output = getattr(error, 'output', None) or b''
                if isinstance(output, bytes):
                    output = output.decode('utf-8', errors='replace')
                log.write('Linux compiler check failed: ' + str(error) + '\n' + output + '\n')
                log.flush()
                raise SetupError('Could not run the Linux C++ compiler check. See ' + diagnostic + ' for the actual error.') from error
            output = result.stdout.decode('utf-8', errors='replace')
            log.write('Linux compiler check:\n' + output + '\n')
            log.flush()
            if result.returncode:
                raise SetupError('Linux C++ compiler check failed. A compatible GCC or Clang with libstdc++ and development headers is required. See ' + diagnostic + ' for the actual compiler error.')

    def _randomizer_command(self, spec_path, result_path):
        return [sys.executable, str(PROJECT / 'tools/randomizer/prepare_rom.py'),
                '--build-title-json', str(spec_path), '--result-json', str(result_path)]

    def _host_environment(self):
        if not sys.platform.startswith('linux'):
            return self.environment
        env = dict(self.environment)
        host_dir = str(self.host.parent)
        existing = env.get('LD_LIBRARY_PATH', '')
        entries = [p for p in existing.split(os.pathsep) if p]
        if host_dir not in entries:
            env['LD_LIBRARY_PATH'] = os.pathsep.join([host_dir, *entries])
        return env

    def verify_host(self):
        subprocess.run([str(self.host), '--product-info'], check=True, env=self._host_environment(),
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    def prepare(self, rom, data_root):
        self.checkpoint('checking', 'Checking the ROM and local preparation tools…')
        rom = Path(rom).expanduser().resolve() if rom is not None else None
        if rom is not None and not rom.is_file():
            raise SetupError('Choose a supported decrypted Ocarina of Time 3D cartridge dump (.3ds or .cci).')
        with installation_transaction(data_root) as (root, work):
            with (root / 'setup.log').open('w', encoding='utf-8') as log:
                self.log = log
                try:
                    self.preflight()
                    self.cache = LocalCache(root / 'preparation-cache', limit=768 * 1024 * 1024)
                    self.source_cache = LocalCache(root / 'preparation-sources', limit=512 * 1024 * 1024)
                    self.input_cache = LocalCache(root / 'verified-inputs', limit=512 * 1024 * 1024)
                    return self._prepare(rom, root, work)
                finally:
                    self.log = None

    def _prepare(self, rom, root, work):
        engine = self.engine
        a32 = engine / 'tools/oot3d/native_a32_runtime'
        release = engine / 'tools/triaevum_release'
        # Explicit import roots prevent upstream operational-input defaults from
        # locating a developer's private game files.
        sys.path[:0] = [str(a32), str(release), str(PROJECT / 'tools/reframed')]
        inputs = work / 'inputs'
        input_pins = json.loads((PROJECT / 'resources/native-inputs.json').read_text())
        if rom is None:
            input_region = active_region(self.profile_root or root)
            input_keys, expected_inputs = input_plan(input_pins, input_region)
            self.checkpoint('extracting', 'Checking the verified game inputs already on this device…')
            if not any(self.input_cache.restore(key, work, expected_inputs) for key in input_keys):
                raise SetupError('Verified game inputs are unavailable or damaged. Choose your ROM once to refresh them; your existing game and saves are unchanged.')
        else:
            self.checkpoint('extracting', 'Extracting and verifying your ROM…')
            input_region, input_keys, expected_inputs = extract_verified_inputs(engine, rom, work, input_pins, self.checkpoint)
            self.input_cache.store(input_keys[0], {name: work / name for name in expected_inputs})
        self.checkpoint('assets', 'Installing the bundled HUD and menu resources…')
        ui_assets = load_module('_retuned_ui_assets', PROJECT / 'tools/native/prepare_ui_assets.py')
        asset_receipt = ui_assets.prepare(work / 'romfs.bin', work / 'native-romfs.bin',
            resources=self.ui_resources, notices_directory=work / 'ui-notices')
        (work / 'native-romfs.bin').replace(work / 'romfs.bin')
        selected_models = {}
        available_models = {}
        profile_root = Path(self.profile_root or root)
        if (profile_root / 'native-launch.json').is_file():
            from player_models.install import apply_to_preparation, profile_manifest, selection
            _, _, previous_manifest = profile_manifest(profile_root)
            available_models = selection(previous_manifest, 'available_player_models')
            selected_models = apply_to_preparation(profile_root, work / 'romfs.bin',
                                                   work / 'model-romfs.bin', previous_manifest)
            if selected_models:
                (work / 'model-romfs.bin').replace(work / 'romfs.bin')
        self.checkpoint('patching', 'Applying the ReTuned HUD and menu integration…')
        image = prepare_reframed_image(engine, work, self.ips, self.elf, self.readelf, asset_receipt['texture_hash_aliases'])
        kit = getattr(self, 'randomizer_kit', None)
        randomizer_proc = None
        randomizer_log = None
        randomizer_log_path = None
        randomizer_result_path = None
        randomizer_temp = None
        randomizer_build_root = None
        original_jobs = self.jobs
        if kit is not None and self.jobs >= 4 and can_overlap_randomizer():
            target = self.randomizer_target
            rando_jobs = max(2, self.jobs // 2)
            self.jobs = max(2, self.jobs - rando_jobs)
            if target.startswith('windows-'):
                target_options = {'cmake_args': self.cmake_args}
                randomizer_temp = tempfile.TemporaryDirectory(prefix='retuned-')
                randomizer_build_root = Path(randomizer_temp.name)
            elif target.startswith('linux-'):
                target_options = {'cmake_args': self.cmake_args}
                randomizer_build_root = work / 'randomizer'
            else:
                headers = kit.parent / json.loads(kit.read_text())['json_include']
                target_options = {'json_headers': str(headers)}
                randomizer_build_root = work / 'randomizer'
            spec_path = work / 'randomizer-spec.json'
            randomizer_result_path = work / 'randomizer-result.json'
            randomizer_log_path = work / 'randomizer-setup.log'
            write_json(spec_path, {
                'rom': str(rom) if rom is not None else None,
                'kit': str(kit),
                'engine': str(self.engine),
                'ui_resources': str(self.ui_resources),
                'cmake': self.cmake,
                'jobs': rando_jobs,
                'target': target,
                'work': str(randomizer_build_root),
                'target_options': target_options,
                'input_cache_dir': str(self.input_cache.root) if rom is None else None,
                'region': input_region,
            })
            child_env = dict(self.environment)
            py_entries = [str(PROJECT / 'tools/native'), str(PROJECT / 'tools/randomizer')]
            if child_env.get('PYTHONPATH'):
                py_entries.append(child_env['PYTHONPATH'])
            child_env['PYTHONPATH'] = os.pathsep.join(py_entries)
            randomizer_log = randomizer_log_path.open('w', encoding='utf-8')
            randomizer_proc = subprocess.Popen(
                self._randomizer_command(spec_path, randomizer_result_path),
                stdout=randomizer_log, stderr=subprocess.STDOUT,
                env=child_env, start_new_session=os.name != 'nt',
            )
        try:
            generated = work / 'title-source'
            translation_inputs = {p.relative_to(a32).as_posix(): digest(p) for p in a32.rglob('*')
                if p.is_file() and p.suffix in ('.py', '.json', '.csv') and '__pycache__' not in p.parts}
            source_key = fingerprint({'format': 'retuned-title-sources-v1', 'runtime': RUNTIME_REVISION,
                'tools': translation_inputs, 'generator': digest(PROJECT / 'tools/native/generate_title_sources.py'),
                'shards': getattr(self, 'title_shards', 64), 'strategy': getattr(self, 'title_shard_strategy', 'stable'),
                'image': {name: digest(image / name) for name in ('code.bin', 'inventory.csv', 'observed-sites.json')}})
            # Source trees are large enough to evict reusable object files from a
            # shared LRU. Keep one bounded source generation in a separate pool.
            source_cache = getattr(self, 'source_cache', self.cache)
            restored = source_cache.restore(source_key, generated)
            if not restored and source_cache is not self.cache:
                restored = self.cache.restore(source_key, generated)
                if restored and source_cache.store(source_key, {
                        p.relative_to(generated).as_posix(): p for p in generated.rglob('*') if p.is_file()}):
                    self.cache.discard(source_key)
            if restored:
                self.checkpoint('generating', 'Reusing verified native game code from this device…')
            else:
                if generated.exists():
                    shutil.rmtree(generated)
                self.checkpoint('translating', 'Translating your game locally. This may take several minutes…')
                # The generator reads instruction words from code.bin. The IR
                # only needs the control-flow and function records.
                self.run([sys.executable, a32 / 'whole_aot_program.py', '--code', image / 'code.bin',
                    '--inventory', image / 'inventory.csv', '--boundary-audit',
                    a32 / 'upstream/analysis/codebin_callable_boundary_residue_audit_166.csv',
                    '--observed-sites', image / 'observed-sites.json',
                    '--executable-size', str(next(s['file_size'] for s in json.loads((image / 'process-manifest.json').read_text())['process']['segments'] if s['name'] == 'text')),
                    '--output', work / 'aot-program.json'])
                program = json.loads((work / 'aot-program.json').read_text())
                if any(program['counts'].get(name, 0) for name in ('unclaimed_blocks', 'unresolved_static_edges')):
                    raise SetupError('Translation did not cover the complete game; setup was not activated.')
                external = json.loads((a32 / 'whole_aot_functions.json').read_text())['external_functions']
                excluded = {f['entry'] for f in external}
                functions = [f for f in program['functions'] if f['entry'] not in excluded]
                write_json(work / 'selection.json', {'format': 'oot3d_whole_aot_function_selection_v1',
                    'selection_mode': 'all_lowerable', 'functions': [{'entry': f['entry'], 'name': f['name'],
                    'reason': 'closed ReTuned native translation'} for f in functions],
                    'external_functions': external, 'performance_exclusions': [], 'selection_conflicts': [], 'closure_groups': []})
                del program, functions
                gc.collect()
                self.run([sys.executable, PROJECT / 'tools/native/generate_title_sources.py', '--engine', engine,
                    '--program', work / 'aot-program.json',
                    '--selection', work / 'selection.json', '--code', image / 'code.bin', '--output', generated,
                    '--observed-sites', image / 'observed-sites.json',
                    '--shards', str(getattr(self, 'title_shards', 64)),
                    '--shard-strategy', getattr(self, 'title_shard_strategy', 'stable'),
                    '--jobs', str(self.jobs)])
                source_cache.store(source_key, {p.name: p for p in generated.iterdir() if p.suffix in ('.cpp', '.h')})
            sources = {p.name: digest(p) for p in generated.iterdir() if p.suffix in ('.cpp', '.h')}
            write_json(generated / 'TITLE_SOURCE_MANIFEST.json', {
                'format': 'triaevum_translated_title_source_v1', 'private_local_artifact': True,
                'redistributable': False, 'files': sources})
            self.checkpoint('compiling', 'Building the native game module…')
            library = self.compile_title(work, generated)
            self.checkpoint('verifying', 'Verifying the native module before activating setup…')
            self.verify_title(library)
            stage = work / 'installation'
            stage.mkdir()
            for source, name in ((work / 'canonical-code.bin', 'canonical-code.bin'), (image / 'code.bin', 'code.bin'), (inputs / 'exheader.bin', 'exheader.bin'),
                                 (work / 'romfs.bin', 'romfs.bin'), (library, library.name)):
                shutil.move(source, stage / name)
            installation_id = uuid.uuid4().hex
            final = root / 'installations' / installation_id
            manifest = json.loads((image / 'process-manifest.json').read_text())
            if selected_models:
                manifest['player_models'] = selected_models
            if available_models:
                manifest['available_player_models'] = available_models
            manifest['source'].update(code_bin_path=str(final / 'code.bin'),
                exheader_path=str(final / 'exheader.bin'), romfs_image_path=str(final / 'romfs.bin'))
            write_json(stage / 'process-manifest.json', manifest)
            equipment_art = load_module('_retuned_equipment_art', PROJECT / 'tools/native/prepare_lower_equipment_art.py')
            asset_receipt['lower_equipment'] = equipment_art.prepare_romfs(
                stage / 'romfs.bin', stage / 'lower-equipment')
            shutil.move(work / 'ui-notices', stage / 'ui-notices')
            if self.hd_font_coverage is not None:
                asset_receipt['hd_font_coverage'] = ui_assets.verify_font_coverage(self.hd_font_coverage)
                shutil.copyfile(self.hd_font_coverage, stage / 'font_coverage.zip')
            else:
                open_font = load_module('_retuned_open_font', PROJECT / 'tools/native/prepare_open_font.py')
                native_font = ui_assets.RomFs(stage / 'romfs.bin').read('message/eu/ltn16.qbf')
                if self.bundled_dialogue_styles:
                    font_manifest = open_font.pair_styles(native_font, PROJECT / 'resources/fonts', stage / 'font_coverage.zip')
                else:
                    font_manifest = open_font.pair(native_font, self.dialogue_font.read_bytes(),
                        stage / 'font_coverage.zip', PROJECT / 'resources/fonts/LICENSE.txt')
                asset_receipt['dialogue_font'] = {'name': font_manifest['name'], 'license': 'OFL-1.1',
                    'source_sha256': digest(PROJECT / 'resources/fonts/ReTunedDialogue-Styles.json'
                        if self.bundled_dialogue_styles else self.dialogue_font),
                    'styles': ['regular','bold'] if self.bundled_dialogue_styles else ['custom'],
                    'pack_sha256': digest(stage / 'font_coverage.zip')}
            write_json(stage / 'ui-assets-receipt.json', asset_receipt)
            write_json(stage / 'setup-receipt.json', {'format': 'retuned_local_setup_v1',
                'input_region': input_region,
                'preparation_identity': self.preparation_identity,
                'runtime_revision': RUNTIME_REVISION, 'platform': platform.system(), 'architecture': platform.machine(),
                'private_local_artifact': True, 'redistributable': False,
                'files': {p.relative_to(stage).as_posix(): digest(p) for p in stage.rglob('*') if p.is_file()}})
            pending_randomizer_active = None
            if kit is not None:
                sys.path.insert(0, str(PROJECT / 'tools/randomizer'))
                from prepare_rom import build_title
                from stage_runtime import stage_runtime
                self.checkpoint('randomizer', 'Finishing Randomizer module…' if randomizer_proc is not None else 'Preparing Randomizer…')
                target = self.randomizer_target
                store = profile_root / 'randomizer/runtime-store'
                if randomizer_proc is not None:
                    while randomizer_proc.poll() is None:
                        if self.cancel.wait(0.2):
                            self._terminate_process(randomizer_proc)
                            raise SetupCancelled('Setup cancelled. Existing game data and saves were preserved.')
                    if randomizer_log is not None:
                        randomizer_log.close()
                        randomizer_log = None
                    if self.log is not None and randomizer_log_path is not None and randomizer_log_path.is_file():
                        self.log.write('\n--- Randomizer preparation ---\n')
                        self.log.write(randomizer_log_path.read_text(encoding='utf-8', errors='replace'))
                        self.log.flush()
                    if randomizer_proc.returncode:
                        if sys.platform == 'win32' and randomizer_build_root is not None:
                            build_log = randomizer_build_root / 'build/build.log'
                            if build_log.is_file() and self.log is not None:
                                self.log.write(build_log.read_text(encoding='utf-8', errors='replace'))
                                self.log.flush()
                        raise SetupError('Randomizer preparation failed. See setup.log for details; your existing game data and saves were preserved.')
                    result = json.loads(randomizer_result_path.read_text(encoding='utf-8'))
                    if target.startswith(('windows-', 'linux-')):
                        self.run([self.host, '--verify-title-plugin', result['module']], env=self._host_environment())
                    retained = stage_runtime(result['manifest'], result['module'], store)
                else:
                    if target.startswith('windows-'):
                        target_options = {'cmake_args': self.cmake_args}
                        build_directory = tempfile.TemporaryDirectory(prefix='retuned-')
                    elif target.startswith('linux-'):
                        target_options = {'cmake_args': self.cmake_args}
                        build_directory = nullcontext(work / 'randomizer')
                    else:
                        headers = kit.parent / json.loads(kit.read_text())['json_include']
                        target_options = {'json_headers': headers}
                        build_directory = nullcontext(work / 'randomizer')
                    # Windows tools can hit MAX_PATH when the build lives under the data directory.
                    with build_directory as build_root:
                        build_root = Path(build_root)
                        try:
                            result = build_title(rom, kit, self, target, build_root, target_options,
                                                 input_cache=self.input_cache if rom is None else None,
                                                 region=input_region)
                        except (OSError, ValueError, subprocess.CalledProcessError):
                            if sys.platform == 'win32':
                                build_log = build_root / 'build/build.log'
                                if build_log.is_file():
                                    self.log.write(build_log.read_text(encoding='utf-8', errors='replace'))
                            raise
                        if target.startswith(('windows-', 'linux-')):
                            self.run([self.host, '--verify-title-plugin', result['module']], env=self._host_environment())
                        retained = stage_runtime(result['manifest'], result['module'], store)
                pending_randomizer_active = (store, Path(retained['manifest']).parent.name)
        finally:
            self.jobs = original_jobs
            if randomizer_proc is not None and randomizer_proc.poll() is None:
                self._terminate_process(randomizer_proc)
            if randomizer_log is not None:
                randomizer_log.close()
            if randomizer_temp is not None:
                randomizer_temp.cleanup()
        self.checkpoint('activating', 'Finishing setup…')
        target = activate(root, stage, installation_id,
            lambda target: launch_profile(self.profile_root or root, target, input_region=input_region), profile_root=self.profile_root)
        if pending_randomizer_active is not None:
            store, runtime_id = pending_randomizer_active
            active = work / 'randomizer-active.json'
            write_json(active, {'runtime': runtime_id})
            os.replace(active, store / 'active.json')
        self.progress({'stage': 'complete', 'message': 'Setup complete. Your game is ready.', 'installation': str(target)})
        return target


    def compile_title(self, work, generated):
        engine = self.engine
        build = work / 'build'
        self.module_cache_key = None
        cache = getattr(self, 'cache', None)
        if cache is not None:
            compiler = self.environment.get('CXX', 'cl' if os.name == 'nt' and self.windows_tools is None else 'c++')
            if self.windows_tools is not None:
                manifest = json.loads((self.windows_tools / 'toolchain-manifest.json').read_text())
                target = WINDOWS_COMPILER_TARGETS[manifest['abi']]
                compiler = str(self.windows_tools / 'llvm/bin' / (target + '-w64-mingw32-clang++.exe'))
            for argument in self.cmake_args:
                name, _, value = argument.partition('=')
                if name.split(':')[0] == '-DCMAKE_CXX_COMPILER':
                    compiler = value
            executable = shutil.which(compiler, path=self.environment.get('PATH'))
            sources = {}
            for directory in (engine / 'tools/oot3d/native_game_runtime', engine / 'tools/oot3d/native_a32_runtime'):
                for path in directory.rglob('*'):
                    if path.is_file() and path.suffix in ('.h', '.hpp', '.cpp', '.inc') :
                        sources[path.relative_to(engine).as_posix()] = digest(path)
            try:
                version = subprocess.check_output([compiler, '--version'], env=self.environment,
                    stderr=subprocess.STDOUT, timeout=15).decode(errors='replace')
            except (OSError, subprocess.SubprocessError):
                version = None
            sdk_version = None
            if sys.platform == 'darwin':
                try:
                    sdk_version = subprocess.check_output(['xcrun', '--show-sdk-version'],
                        env=self.environment, timeout=15).decode().strip()
                except (OSError, subprocess.SubprocessError):
                    version = None
            for argument in self.cmake_args:
                if argument.startswith('-DRETUNED_JSON_INCLUDE_DIR='):
                    directory = Path(argument.split('=', 1)[1])
                    sources.update({'json/' + p.relative_to(directory).as_posix(): digest(p)
                        for p in directory.rglob('*.hpp') if p.is_file()})
            for path in (engine / 'tools/triaevum_release/cmake').glob('*.cmake'):
                sources[path.relative_to(engine).as_posix()] = digest(path)
            self.module_cache_key = fingerprint({'format': 'retuned-desktop-module-v1',
                'compiler_version': version, 'sdk_version': sdk_version,
                'platform': platform.system(), 'machine': platform.machine(),
                'compiler': digest(executable) if executable else compiler,
                'windows_tools': digest(self.windows_tools / 'toolchain-manifest.json') if self.windows_tools else None,
                **({'linux_tools': digest(self.linux_tools / 'toolchain/toolchain-manifest.json')}
                   if self.linux_tools and (self.linux_tools / 'toolchain/toolchain-manifest.json').is_file() else {}),
                'environment': {name: self.environment.get(name) for name in
                    ('CXX', 'CC', 'CXXFLAGS', 'LDFLAGS', 'SDKROOT', 'MACOSX_DEPLOYMENT_TARGET')},
                'cmake_args': self.cmake_args, 'runtime_sources': sources,
                'cmake': digest(PROJECT / 'tools/native/title/CMakeLists.txt'),
                'generated': {p.name: digest(p) for p in generated.iterdir() if p.suffix in ('.cpp', '.h')}})
            extension = '.dylib' if sys.platform == 'darwin' else '.dll' if os.name == 'nt' else '.so'
            library = build / ('triaevum_title_aot' + extension)
            if version is None or not any(a.startswith('-DRETUNED_JSON_INCLUDE_DIR=') for a in self.cmake_args):
                self.module_cache_key = None
            if self.module_cache_key is not None and cache.restore(self.module_cache_key, build, required={library.name}):
                self.checkpoint('compiling', 'Reusing the verified native game module on this device…')
                return library
        args = [self.cmake, '-S', PROJECT / 'tools/native/title', '-B', build, '-G', 'Ninja',
            '-DCMAKE_BUILD_TYPE=Release', '-DRETUNED_RUNTIME_SOURCE=' + str(engine),
            '-DTRIAEVUM_TRANSLATED_TITLE_DIR=' + str(generated)]
        if sys.platform == 'darwin':
            args.append('-DCMAKE_OSX_ARCHITECTURES=arm64')
        self.run([*args, *self.cmake_args])
        self.run([self.cmake, '--build', build, '--parallel', str(self.jobs)], ninja_stage='compiling')
        extension = '.dylib' if sys.platform == 'darwin' else '.dll' if os.name == 'nt' else '.so'
        library = build / ('triaevum_title_aot' + extension)
        return library

    def verify_title(self, library):
        self.run([self.host, '--verify-title-plugin', library], env=self._host_environment())
        if getattr(self, 'module_cache_key', None) is not None:
            self.cache.store(self.module_cache_key, {library.name: library})


def launch_profile(root, installation, *, input_region=None):
    existing = root / 'native-launch.json'
    extension = '.dylib' if sys.platform == 'darwin' else '.dll' if os.name == 'nt' else '.so'
    replacements = {'--a32-process-manifest': str(installation / 'process-manifest.json'),
                    '--title-plugin': str(installation / ('triaevum_title_aot' + extension))}
    if existing.exists():
        previous = json.loads(existing.read_text())
        arguments = previous.get('arguments')
        if previous.get('format') != 'oot3d_native_game_launch_profile_v1' or not isinstance(arguments, list) or not all(isinstance(v, str) for v in arguments):
            raise SetupError('Existing launch settings are invalid; preserving them for recovery.')
        arguments = list(arguments)
        for flag, value in replacements.items():
            if flag in arguments:
                index = arguments.index(flag) + 1
                if index == len(arguments):
                    raise SetupError('Existing launch settings are incomplete; preserving them.')
                arguments[index] = value
            else:
                arguments.extend([flag, value])
        return {**previous, 'arguments': arguments,
                **({'native_input_region': input_region} if input_region is not None else {})}
    desktop_interpolation = sys.platform in ('win32', 'darwin') or (
        sys.platform.startswith('linux') and not hasattr(sys, 'getandroidapilevel'))
    timing = 'native30_interpolated' if desktop_interpolation else 'native30_no_interpolation'
    arguments = ['--a32-process-manifest', str(installation / 'process-manifest.json'),
        '--title-plugin', str(installation / ('triaevum_title_aot' + ('.dylib' if sys.platform == 'darwin' else '.dll' if os.name == 'nt' else '.so'))),
        '--resource-root', str(root), '--renderer', 'nri', '--ui-profile', 'reframed',
        '--config', str(root / 'config/native-game.json'), '--controls-config', str(root / 'config/controls.json'),
        '--save-data', str(root / 'saves'), '--renderer-cache-directory', str(root / 'cache'),
        '--gameplay-timing', timing, '--presentation-rate', '30',
        '--width', '1280', '--height', '720', '--output', str(root / 'logs/native-summary.json')]
    return {'format': 'oot3d_native_game_launch_profile_v1', 'arguments': arguments,
            **({'native_input_region': input_region} if input_region is not None else {})}


def load_kit(path, host=None):
    path = Path(path).resolve()
    kit = json.loads(path.read_text())
    if kit.get('format') != 'retuned_rom_preparation_kit_v1':
        raise SetupError('Unsupported preparation kit')
    def asset(name):
        relative = Path(kit[name])
        if relative.is_absolute() or '..' in relative.parts:
            raise SetupError('Preparation kit path escapes its directory')
        result = (path.parent / relative).resolve()
        if not result.is_relative_to(path.parent):
            raise SetupError('Preparation kit link escapes its directory')
        return result
    cmake_args = list(kit.get('cmake_args', []))
    if 'json_include' in kit:
        cmake_args.append('-DRETUNED_JSON_INCLUDE_DIR=' + str(asset('json_include')))
    tools = {}
    if 'windows_tools' in kit:
        if sys.platform != 'win32':
            raise SetupError('This preparation kit requires Windows.')
        root = asset('windows_tools')
        tools = {'windows_tools': root, 'cmake': root / 'cmake/bin/cmake.exe'}
        cmake_args.append('-DCMAKE_TOOLCHAIN_FILE=' + str(root / 'windows-toolchain.cmake'))
    if sys.platform.startswith('linux') and (path.parent / 'build-tools').exists():
        kit['linux_tools'] = 'build-tools'
        root = asset('linux_tools')
        tools = {'linux_tools': root, 'cmake': root / 'cmake/bin/cmake'}
        cmake_args.append('-DCMAKE_MAKE_PROGRAM=' + str(root / 'ninja/ninja'))
    optional = {name: asset(name) for name in ('ui_resources', 'hd_font_coverage', 'dialogue_font') if name in kit}
    if kit.get('preparation_identity') is not None:
        optional['preparation_identity'] = kit['preparation_identity']
    return {**tools, **optional, 'engine': asset('engine'), 'ips': asset('ips'), 'elf': asset('elf'),
        'host': Path(host).resolve() if host is not None else asset('host'),
        'readelf': asset('readelf') if 'readelf' in kit else 'unused',
        'cmake_args': cmake_args}


class FileCancellation:
    def __init__(self, path):
        self.path = Path(path)

    def is_set(self):
        return self.path.exists()

    def wait(self, seconds):
        time.sleep(seconds)
        return self.is_set()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ('rom', 'data-root'):
        parser.add_argument('--' + field, type=Path)
    parser.add_argument('--kit', type=Path)
    parser.add_argument('--reuse-inputs', action='store_true', help='Update using previously verified local game inputs without selecting a ROM')
    parser.add_argument('--check-kit', action='store_true', help='Verify local preparation tools without reading a ROM or changing game data')
    for field in ('engine', 'ips', 'elf', 'host'):
        parser.add_argument('--' + field, type=Path)
    parser.add_argument('--readelf', default='arm-none-eabi-readelf')
    parser.add_argument('--cmake-arg', action='append', default=[])
    parser.add_argument('--jobs', type=int, default=default_jobs())
    parser.add_argument('--progress-file', type=Path)
    parser.add_argument('--cancel-file', type=Path)
    args = parser.parse_args()
    if not args.check_kit and (args.data_root is None or (args.rom is None and not args.reuse_inputs)):
        parser.error('--data-root and either --rom or --reuse-inputs are required')
    if args.rom is not None and args.reuse_inputs:
        parser.error('Choose either --rom or --reuse-inputs')
    started = time.time()
    stage_started = started
    active_stage = None
    timing_path = args.data_root / 'preparation-times.json' if args.data_root else None
    try:
        durations = json.loads(timing_path.read_text()) if timing_path else {}
    except (OSError, ValueError):
        durations = {}
    def progress(value):
        nonlocal stage_started, active_stage
        now = time.time()
        stage = value.get('stage')
        if stage != active_stage:
            if active_stage and stage not in ('error', 'cancelled'):
                durations[active_stage] = round((now - stage_started) * 1000)
            stage_started, active_stage = now, stage
        value = dict(value, started_at=round(started*1000), updated_at=round(now*1000),
                     stage_started_at=round(stage_started*1000), previous_duration=durations.get(stage, -1))
        if stage == 'complete' and timing_path:
            try:
                write_json(timing_path, durations)
            except OSError:
                pass
        print(json.dumps(value), flush=True)
        if args.progress_file:
            temporary = args.progress_file.with_suffix('.partial')
            write_json(temporary, value)
            os.replace(temporary, args.progress_file)
    try:
        options = load_kit(args.kit, host=args.host) if args.kit else dict(engine=args.engine, ips=args.ips,
            elf=args.elf, host=args.host, readelf=args.readelf, cmake_args=args.cmake_arg)
        if any(options[name] is None for name in ('engine', 'ips', 'elf', 'host')):
            raise SetupError('The local preparation kit is incomplete.')
        setup = RomSetup(**options, jobs=args.jobs, progress=progress,
            cancel=FileCancellation(args.cancel_file) if args.cancel_file else None)
        if args.kit and (args.kit.parent / 'randomizer/runtime.elf').is_file():
            target = desktop_randomizer_target(setup.windows_tools)
            if target is not None:
                setup.randomizer_kit = args.kit.resolve()
                setup.randomizer_target = target
        if args.check_kit:
            setup.preflight()
            progress({'stage': 'checked', 'message': 'Local preparation tools are ready.'})
        else:
            setup.prepare(args.rom, args.data_root)
    except SetupCancelled as cancelled:
        progress({'stage': 'cancelled', 'message': str(cancelled)})
        return 1
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        progress({'stage': 'error', 'message': storage_error_message(error, args.data_root or tempfile.gettempdir())})
        return 1
    return 0


if __name__ == '__main__':
    sys.dont_write_bytecode = True
    raise SystemExit(main())
