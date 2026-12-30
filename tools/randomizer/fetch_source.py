#!/usr/bin/env python3
"""Fetch pinned randomizer source text, excluding binaries and game resources."""
import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import subprocess
import tarfile

REVISION = '40703bf55b05ab2dda0933a5c5007730b05cebe2'
URL = f'https://codeload.github.com/tgacquin/oot3d-sariaui/tar.gz/{REVISION}'
PREFIX = 'externals/oot3d-randomizer/'

def fetch(output, runtime=False, expected_sha256=None):
    output = Path(output)
    if output.exists():
        raise ValueError('Source destination must not already exist')
    output.mkdir(parents=True)
    files = {}
    proc = subprocess.Popen(['curl', '--fail', '--location', '--silent', '--show-error', URL], stdout=subprocess.PIPE)
    tarball_hash = hashlib.sha256()
    class HashingStream:
        def __init__(self, stream):
            self._stream = stream
        def read(self, size=-1):
            chunk = self._stream.read(size)
            if chunk:
                tarball_hash.update(chunk)
            return chunk
    try:
        with tarfile.open(fileobj=HashingStream(proc.stdout), mode='r|gz') as archive:
            for member in archive:
                parts = PurePosixPath(member.name).parts[1:]
                if not parts or '..' in parts or not member.isfile():
                    continue
                name = '/'.join(parts)
                allowed = (name.startswith(PREFIX + ('code/' if runtime else 'source/')) or name.startswith(PREFIX + 'shared/') or
                           (runtime and name.startswith('tools/oot3d/randomizer/guest_include/')) or
                           name in (PREFIX + 'LICENSE.md', PREFIX + 'UPSTREAM.txt', 'license.txt',
                                    'tools/oot3d/randomizer/host/3ds.h'))
                if not allowed or member.size > 4 * 1024 * 1024:
                    continue
                data = archive.extractfile(member).read()
                dest = output / name
                dest.parent.mkdir(parents=True, exist_ok=True)
                dest.write_bytes(data)
                files[name] = hashlib.sha256(data).hexdigest()
        # Drain any trailing gzip bytes before checking digest/exit status.
        while True:
            tail = proc.stdout.read(65536)
            if not tail:
                break
            tarball_hash.update(tail)
        if proc.wait():
            raise RuntimeError('Source download failed')
        archive_digest = tarball_hash.hexdigest()
        if expected_sha256 and archive_digest != expected_sha256.lower():
            raise RuntimeError(f'Randomizer archive SHA-256 mismatch: expected {expected_sha256}, got {archive_digest}')
        required = 'code/src/item_override.c' if runtime else 'source/fill.cpp'
        if not (output / PREFIX / required).is_file():
            raise RuntimeError('Incomplete generator source')
        (output / 'source-receipt.json').write_text(json.dumps({
            'revision': REVISION, 'url': URL, 'archive_sha256': archive_digest, 'files': files}, indent=2)+'\n')
        print(f'Fetched {len(files)} source files at {REVISION}')
    finally:
        if proc.poll() is None:
            proc.terminate()
            proc.wait()

if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('output', type=Path)
    parser.add_argument('--runtime', action='store_true')
    parser.add_argument('--expected-sha256', help='Optional expected SHA-256 digest of the downloaded archive')
    args = parser.parse_args()
    fetch(args.output, args.runtime, expected_sha256=args.expected_sha256)
