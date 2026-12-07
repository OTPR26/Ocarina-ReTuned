"""Reuse the audited macOS 15 library closure when linking a new hosted app."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

BASE_DIGEST = '62ff8c89b1bff1247552f305271470b304972532292b92ba19b9ac503d553a36'
FAMILIES = {
    'GLEW': 'libGLEW.2.3.1.dylib',
    'SDL2': 'libSDL2-2.0.0.dylib',
    'SDL3': 'libSDL3.dylib',
    'fmt': 'libfmt.12.2.0.dylib',
    'lzma': 'liblzma.5.dylib',
    'shaderc_shared': 'libshaderc_shared.1.dylib',
    'spdlog': 'libspdlog.1.17.0.dylib',
    'tinyxml2': 'libtinyxml2.11.0.0.dylib',
    'vulkan': 'libvulkan.1.dylib',
    'zip': 'libzip.5.5.dylib',
    'zstd': 'libzstd.1.5.7.dylib',
}


def stage(archive, output):
    with archive.open('rb') as stream:
        if hashlib.file_digest(stream, 'sha256').hexdigest() != BASE_DIGEST:
            raise ValueError('macOS dependency archive checksum changed')
    output.mkdir()
    with tempfile.TemporaryDirectory() as temporary:
        subprocess.run(['ditto', '-x', '-k', archive, temporary], check=True)
        base = Path(temporary) / 'Ocarina ReTuned.app/Contents'
        shutil.copytree(base / 'Frameworks', output / 'Frameworks', symlinks=True)
        for name in ('vulkan', 'licenses'):
            shutil.copytree(base / 'Resources' / name, output / name)
    for name in FAMILIES.values():
        if not (output / 'Frameworks' / name).is_file():
            raise ValueError('Missing compatible macOS dependency ' + name)


def link_arguments(arguments, frameworks):
    result = []
    for argument in arguments:
        path = Path(argument)
        family = None
        if path.is_absolute() and path.suffix == '.dylib' and path.is_relative_to('/opt/homebrew'):
            match = re.match(r'lib([A-Za-z_0-9]+)(?:[.-]|$)', path.name)
            if match:
                family = match[1]
            if family not in FAMILIES:
                raise ValueError('No compatible release library for ' + path.name)
        elif argument.startswith('-l') and argument[2:] in FAMILIES:
            family = argument[2:]
        if family is not None:
            argument = str(frameworks / FAMILIES[family])
        result.append(argument)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='action', required=True)
    unpack = commands.add_parser('stage')
    unpack.add_argument('archive', type=Path)
    unpack.add_argument('destination', type=Path)
    link = commands.add_parser('link')
    link.add_argument('frameworks', type=Path)
    link.add_argument('command', nargs=argparse.REMAINDER)
    args = parser.parse_args()
    if args.action == 'stage':
        stage(args.archive, args.destination)
    else:
        command = link_arguments(args.command, args.frameworks)
        os.execvp(command[0], command)


if __name__ == '__main__':
    main()
