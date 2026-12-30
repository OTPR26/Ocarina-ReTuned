"""Content identities for shipped preparation inputs, independent of APK/UI versions."""
from pathlib import Path, PurePosixPath
import argparse
import hashlib
import json
import zipfile

NATIVE_TOOLS = ('libretuned_clang.so', 'libretuned_lld.so', 'libc++_shared.so')


def stream_hash(stream):
    value = hashlib.sha256()
    for block in iter(lambda: stream.read(1024 * 1024), b''):
        value.update(block)
    return value.hexdigest()


ANDROID_EXCLUDED_PREFIXES = (
    'project/tools/frontend/',
    'project/resources/fonts/interface/',
    'project/tools/native/apple/',
    'project/tools/native/switch/',
    'project/tools/native/setup/',
    'project/tools/native/windows-cross-ports/',
    'project/tools/native/windows-triplets/',
)
ANDROID_EXCLUDED_FILES = frozenset({
    'project/tools/native/package_macos.py',
    'project/tools/native/prepare_android_app.py',
    'project/tools/native/prepare_apple_app.py',
    'project/tools/native/build_windows_cross.py',
    'project/tools/native/portable_data.py',
    'project/tools/native/manage_player_models.py',
    'project/tools/native/prepare_icons.py',
    'project/tools/native/prepare_android_icon.swift',
})
DESKTOP_EXCLUDED_NATIVE_DIRS = frozenset({
    'android', 'apple', 'switch', 'setup', 'windows-cross-ports', 'windows-triplets',
})
DESKTOP_EXCLUDED_NATIVE_FILES = frozenset({
    'package_macos.py', 'prepare_android_app.py', 'prepare_apple_app.py',
    'build_windows_cross.py', 'prepare_icons.py', 'prepare_android_icon.swift',
})


def _android_irrelevant(name):
    return (
        name.startswith(ANDROID_EXCLUDED_PREFIXES)
        or name in ANDROID_EXCLUDED_FILES
        or (name.startswith('project/') and name.endswith('.java'))
    )


def archive_identity(archive, native_tools):
    files = {}
    seen = set()
    with zipfile.ZipFile(archive) as bundle:
        for entry in bundle.infolist():
            if entry.is_dir():
                continue
            name = entry.filename
            path = PurePosixPath(name)
            if path.is_absolute() or '..' in path.parts or name in seen:
                raise ValueError('Invalid preparation archive path')
            seen.add(name)
            if _android_irrelevant(name):
                continue
            with bundle.open(entry) as stream:
                files[name] = stream_hash(stream)
    for name in NATIVE_TOOLS:
        with Path(native_tools[name]).open('rb') as stream:
            files['native/' + name] = stream_hash(stream)
    identity = hashlib.sha256(json.dumps(files, sort_keys=True, separators=(',', ':')).encode()).hexdigest()
    return identity


def stamp_android(assets, compiler_directory, runtime_directory):
    from android_runtime import verify_runtime
    from audit_frontend_settings import verify as verify_frontend_settings
    assets = Path(assets)
    tools = {name: Path(compiler_directory) / name for name in NATIVE_TOOLS}
    tools['libc++_shared.so'] = Path(runtime_directory) / 'libc++_shared.so'
    libraries = {path.name: path for path in Path(runtime_directory).glob('*.so')}
    verify_runtime(libraries | tools)
    verify_frontend_settings(libraries['libTriAevum.so'], require_dual=True)
    identity = archive_identity(assets / 'preparation-kit.zip', tools)
    path = assets / 'preparation-kit.json'
    metadata = json.loads(path.read_text())
    if metadata.get('format') != 'retuned_preparation_asset_v1':
        raise ValueError('Unsupported preparation asset')
    with (assets / 'preparation-kit.zip').open('rb') as stream:
        metadata['sha256'] = stream_hash(stream)
    with zipfile.ZipFile(assets / 'preparation-kit.zip') as bundle:
        metadata['unpacked_bytes'] = sum(entry.file_size for entry in bundle.infolist())
        metadata['randomizer'] = 'randomizer/runtime.elf' in bundle.namelist()
    metadata['preparation_identity'] = identity
    path.write_text(json.dumps(metadata, sort_keys=True) + '\n')
    return identity


def stamp_desktop(kit):
    kit = Path(kit).resolve()
    base = kit.parent
    metadata = json.loads(kit.read_text())
    if metadata.get('format') != 'retuned_rom_preparation_kit_v1':
        raise ValueError('Unsupported preparation kit')
    files = {}
    def collect(path):
        path = path.resolve()
        if not path.is_relative_to(base):
            raise ValueError('Preparation input escapes kit')
        if path.is_dir():
            for child in sorted(path.rglob('*')):
                if child.is_file() and '__pycache__' not in child.parts:
                    collect(child)
        else:
            with path.open('rb') as stream:
                files[path.relative_to(base).as_posix()] = stream_hash(stream)
    for name in ('engine', 'ips', 'elf', 'ui_resources', 'hd_font_coverage', 'dialogue_font', 'json_include'):
        if name in metadata:
            collect(base / metadata[name])
    project = (base / metadata['script']).resolve().parents[2]
    native_root = (project / 'tools/native').resolve()
    for child in sorted(native_root.rglob('*')):
        if not child.is_file() or '__pycache__' in child.parts:
            continue
        rel = child.relative_to(native_root)
        if rel.parts[0] in DESKTOP_EXCLUDED_NATIVE_DIRS or rel.as_posix() in DESKTOP_EXCLUDED_NATIVE_FILES:
            continue
        collect(child)
    collect(project / 'tools/reframed')
    if (base / 'randomizer').is_dir():
        collect(base / 'randomizer')
        collect(project / 'tools/randomizer')
    for path in (project / 'resources').rglob('*'):
        if path.is_file() and 'interface' not in path.relative_to(project / 'resources').parts:
            collect(path)
    if 'windows_tools' in metadata:
        collect(base / metadata['windows_tools'] / 'toolchain-manifest.json')
    linux_manifest = base / 'build-tools/toolchain/toolchain-manifest.json'
    if linux_manifest.is_file():
        collect(linux_manifest)
    payload = {'files': files, 'cmake_args': metadata.get('cmake_args', [])}
    identity = hashlib.sha256(json.dumps(payload, sort_keys=True, separators=(',', ':')).encode()).hexdigest()
    metadata['preparation_identity'] = identity
    kit.write_text(json.dumps(metadata, indent=2) + '\n')
    return identity


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    target = parser.add_mutually_exclusive_group(required=True)
    target.add_argument('--assets', type=Path)
    target.add_argument('--kit', type=Path)
    parser.add_argument('--compiler-directory', type=Path)
    parser.add_argument('--runtime-directory', type=Path)
    args = parser.parse_args()
    if args.kit:
        stamp_desktop(args.kit)
    elif args.compiler_directory and args.runtime_directory:
        stamp_android(args.assets, args.compiler_directory, args.runtime_directory)
    else:
        parser.error("Android identities require compiler and runtime directories")
