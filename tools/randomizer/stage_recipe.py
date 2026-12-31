"""Stage the neutral inputs used to prepare a player's local Randomizer module."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

from prepare_resources import DEFAULT_ARCHIVE, ARCHIVE_SHA256

RUNTIME = '67901c4228e235e8b536a72fd963a019d5a9ed708a139db881fcbbe0b8756070'
HUD = '7e6887d84a72e27c601e15f785b0f01bbe574bd6396ad7e026092dc05cabd363'
IPS = '791dfb6ca8443d9941a31ef9816c700517afc9be5dd81297ade5f91b63222be5'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def verify_recipe(recipe):
    proof = json.loads((recipe / 'runtime-receipt.json').read_text())
    for name, expected in [('hud.elf', HUD), ('hud.ips', IPS), ('runtime.elf', RUNTIME)]:
        if digest(recipe / name) != expected:
            raise ValueError(f'Update reviewed Randomizer recipe after verifying {name}')
    if proof.get('hud_sha256') != HUD or proof.get('elf_sha256') != RUNTIME:
        raise ValueError('Randomizer receipt does not match the reviewed recipe')


def stage(runtime, receipt, hud, ips, objcopy, generator, output):
    if output.exists():
        raise ValueError('Choose a new recipe directory')
    proof = json.loads(receipt.read_text())
    if (digest(hud) != HUD or digest(ips) != IPS or proof['hud_sha256'] != HUD
            or proof['elf_sha256'] != digest(runtime) or digest(DEFAULT_ARCHIVE) != ARCHIVE_SHA256):
        raise ValueError('The preparation inputs do not match the reviewed Randomizer recipe')
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as temp:
        root = Path(temp)
        result = root/'recipe'
        result.mkdir()
        subprocess.run([objcopy, '--strip-debug', runtime, result/'runtime.elf'], check=True)
        if digest(result/'runtime.elf') != RUNTIME:
            raise ValueError('Unexpected stripped Randomizer runtime')
        proof['elf_sha256'] = RUNTIME
        (result/'runtime-receipt.json').write_text(json.dumps(proof, indent=2)+'\n')
        shutil.copyfile(hud, result/'hud.elf')
        shutil.copyfile(ips, result/'hud.ips')
        subprocess.run([generator, 'ReTuned-bootstrap', root/'bootstrap'], check=True)
        (root/'bootstrap/seed.json').rename(result/'bootstrap.json')
        result.rename(output)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('runtime','receipt','hud','ips','objcopy','generator','output'):
        parser.add_argument('--'+name, type=Path, required=True)
    stage(**vars(parser.parse_args()))
