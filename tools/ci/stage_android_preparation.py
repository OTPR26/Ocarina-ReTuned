"""Refresh the public Android preparation kit using checksum-pinned release inputs."""
import argparse
from copy import copy
import io
import json
from pathlib import Path, PurePosixPath
import shutil
import sys
import tarfile
from tempfile import TemporaryDirectory
import zipfile

PROJECT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(PROJECT / 'tools/native'))
from build_android_capstone import SOURCE_SHA256
from preparation_identity import stream_hash
from stage_preparation_sources import stage

BASE_SHA256 = '4def033c0fb75d2c60c9a66ab69c5a21f8e1876cc80f2cde60a5aafdbf3728eb'
NATIVE_TOOLS = ('libcapstone.so', 'libretuned_clang.so', 'libretuned_lld.so')
KIT_PREFIX = 'assets/retuned/'
ROOT_FILES = {'hud.elf', 'hud.ips', 'native-ui.zip'}


def require_checksum(path, expected):
    with path.open('rb') as source:
        if stream_hash(source) != expected:
            raise ValueError(f'Unexpected source checksum for {path.name}')


def stage_kit(engine, base_apk, capstone, guest_patch, *, project=PROJECT):
    require_checksum(base_apk, BASE_SHA256)
    require_checksum(capstone, SOURCE_SHA256)
    sys.path.insert(0, str(project / 'tools/randomizer'))
    from stage_recipe import HUD, IPS, RUNTIME
    recipe = guest_patch.parent / 'randomizer'
    for name, expected in [('hud.elf', HUD), ('hud.ips', IPS), ('runtime.elf', RUNTIME)]:
        require_checksum(recipe / name, expected)
    receipt = json.loads((recipe / 'runtime-receipt.json').read_text())
    if receipt.get('hud_sha256') != HUD or receipt.get('elf_sha256') != RUNTIME:
        raise ValueError('Randomizer runtime receipt does not match the reviewed recipe')
    app = engine / 'ports/android/app/src/main'
    assets = app / 'assets/retuned'
    library_dir = app / 'jniLibs/arm64-v8a'
    python_dir = app / 'python/capstone'
    notices = app / 'assets/licenses'
    for path in (assets, library_dir, python_dir, notices):
        path.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(base_apk) as apk, TemporaryDirectory() as temporary:
        for name in NATIVE_TOOLS:
            with apk.open(f'lib/arm64-v8a/{name}') as source, (library_dir / name).open('wb') as dest:
                shutil.copyfileobj(source, dest)
        for name in apk.namelist():
            if name.startswith('assets/licenses/') and not name.endswith('/'):
                relative = PurePosixPath(name).relative_to('assets/licenses')
                if '..' in relative.parts or '\\' in name:
                    raise ValueError('Unsafe notice path')
                dest = notices / relative
                if not dest.exists():
                    dest.parent.mkdir(parents=True, exist_ok=True)
                    dest.write_bytes(apk.read(name))
        current = Path(temporary)
        for name in ('engine', 'randomizer-engine'):
            stage(engine, current / name, randomizer=name == 'randomizer-engine')
        metadata = json.loads(apk.read(KIT_PREFIX + 'preparation-kit.json'))
        with zipfile.ZipFile(io.BytesIO(apk.read(KIT_PREFIX + 'preparation-kit.zip'))) as base:
            bundle = assets / 'preparation-kit.zip'
            with zipfile.ZipFile(bundle, 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=6) as new:
                for entry in base.infolist():
                    if entry.is_dir():
                        continue
                    name = entry.filename
                    relative = PurePosixPath(name)
                    if relative.is_absolute() or '..' in relative.parts or '\\' in name:
                        raise ValueError('Unsafe preparation path')
                    if name.startswith('project/'):
                        path = project / relative.relative_to('project')
                        if not path.is_file() or path.is_symlink():
                            raise ValueError(f'Shipped preparation source is missing: {relative.name}')
                        new.write(path, name)
                    elif name in {'hud.elf', 'hud.ips'}:
                        patch = guest_patch / name
                        magic = b'\x7fELF' if name.endswith('.elf') else b'PATCH'
                        with patch.open('rb') as source:
                            if source.read(len(magic)) != magic:
                                raise ValueError('Invalid ReFramed patch component')
                        new.write(patch, name)
                    elif name in {'randomizer/hud.elf', 'randomizer/hud.ips',
                                  'randomizer/runtime.elf', 'randomizer/runtime-receipt.json'}:
                        new.write(guest_patch.parent / name, name)
                    elif name in ROOT_FILES or name.startswith(('sdk/', 'randomizer/')):
                        with base.open(entry) as source, new.open(copy(entry), 'w') as dest:
                            shutil.copyfileobj(source, dest)
                for extra in (
                    'tools/reframed/apply_cutscene_input.py',
                    'tools/native/project_metadata.py',
                    'resources/version.json',
                ):
                    if 'project/' + extra not in new.namelist():
                        new.write(project / extra, 'project/' + extra)
                for root in ('engine', 'randomizer-engine'):
                    for path in sorted((current / root).rglob('*')):
                        if path.is_file():
                            new.write(path, path.relative_to(current).as_posix())
        with bundle.open('rb') as source:
            metadata['sha256'] = stream_hash(source)
        with zipfile.ZipFile(bundle) as updated:
            metadata['unpacked_bytes'] = sum(item.file_size for item in updated.infolist())
        (assets / 'preparation-kit.json').write_text(json.dumps(metadata, sort_keys=True) + '\n')

    with tarfile.open(capstone) as archive:
        prefix = PurePosixPath('capstone-5.0.6/capstone')
        for member in archive:
            path = PurePosixPath(member.name)
            if not path.is_relative_to(prefix) or path.suffix != '.py' or not member.isfile():
                continue
            relative = path.relative_to(prefix)
            if '..' in relative.parts or '\\' in member.name:
                raise ValueError('Unsafe decoder binding path')
            dest = python_dir / relative
            dest.parent.mkdir(parents=True, exist_ok=True)
            with archive.extractfile(member) as source, dest.open('wb') as output:
                shutil.copyfileobj(source, output)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('engine', 'base-apk', 'capstone', 'guest-patch'):
        parser.add_argument('--' + name, type=Path, required=True)
    args = parser.parse_args()
    stage_kit(args.engine, args.base_apk, args.capstone, args.guest_patch)
