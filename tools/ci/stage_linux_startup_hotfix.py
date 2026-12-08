"""Repair the loader dependency in a checksum-verified Linux Preview package."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'native'))
from stage_desktop_host import binary_architecture


def stage(package, architecture):
    executable = package / 'OcarinaReTuned'
    if binary_architecture(executable, 'linux') != architecture:
        raise ValueError('Unexpected Linux executable architecture')
    dependency = 'triaevum_title_aot.so'
    if any(package.rglob(dependency)):
        raise ValueError('The published package contains an unexpected title module')

    def needed():
        return subprocess.check_output(['patchelf', '--print-needed', executable], text=True).splitlines()

    original = needed()
    if original.count(dependency) != 1:
        raise ValueError('The published executable has an unexpected dependency list')
    subprocess.run(['patchelf', '--remove-needed', dependency, executable], check=True)
    if needed() != [name for name in original if name != dependency]:
        raise ValueError('The hotfix changed an unrelated dependency')

    with TemporaryDirectory(prefix='retuned-clean-start-') as clean:
        environment = dict(os.environ, HOME=clean, XDG_DATA_HOME=clean, XDG_CONFIG_HOME=clean,
                           XDG_CACHE_HOME=clean, LD_LIBRARY_PATH='', LD_BIND_NOW='1')
        product = json.loads(subprocess.check_output(
            [package / 'Ocarina-ReTuned.sh', '--product-info'], cwd=clean, env=environment, text=True))
        if product.get('private_title_loaded') is not False or product.get('whole_aot_plugin_abi') != 2:
            raise ValueError('The host did not start independently of game preparation')

    manifest_path = package / 'package-manifest.json'
    manifest = json.loads(manifest_path.read_text())
    manifest['files'][executable.name] = hashlib.sha256(executable.read_bytes()).hexdigest()
    manifest_path.write_text(json.dumps(manifest, indent=2) + '\n')
    print('Clean Linux startup verified for', architecture)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--package', type=Path, required=True)
    parser.add_argument('--architecture', choices=('x86_64', 'arm64'), required=True)
    args = parser.parse_args()
    stage(args.package.resolve(), args.architecture)
