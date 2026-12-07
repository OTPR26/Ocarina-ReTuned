"""Add verified Randomizer preparation inputs to a staged desktop kit."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil

from stage_recipe import HUD, IPS, RUNTIME


PROJECT = Path(__file__).resolve().parents[2]
RECIPE_FILES = ('runtime.elf', 'runtime-receipt.json', 'hud.elf', 'hud.ips', 'bootstrap.json')
RANDOMIZER_FILES = ('prepare_resources.py', 'prepare_run.py', 'prepare_rom.py', 'stage_runtime.py',
                    'compose_image.py', 'plan_hooks.py', 'audit_runtime.py', 'validate_seed.py',
                    'hook_policy.json', 'NOTICE.md', 'COPYING', 'UPSTREAM-LICENSE.md',
                    'assets/zelda_ootr_assets.zar')


def stage(kit, recipe):
    from preparation_identity import stamp_desktop
    from rom_setup import verify_preparation_source

    kit = kit.resolve()
    metadata = json.loads(kit.read_text(encoding='utf-8'))
    if metadata.get('format') != 'retuned_rom_preparation_kit_v1':
        raise ValueError('Unsupported desktop preparation kit')
    base = kit.parent
    engine = (base / metadata['engine']).resolve()
    project = (base / metadata['script']).resolve().parents[2]
    if not engine.is_relative_to(base) or not project.is_relative_to(base):
        raise ValueError('Preparation paths must stay within the kit')
    verify_preparation_source(engine)
    manifest = json.loads((engine / 'preparation-runtime.json').read_text(encoding='utf-8'))
    if 'tools/randomizer/apply_translation.py' not in manifest.get('local_patches', {}):
        raise ValueError('Stage the Randomizer preparation engine before adding its recipe')
    if any(not (recipe / name).is_file() or (recipe / name).is_symlink() for name in RECIPE_FILES):
        raise ValueError('The Randomizer recipe is incomplete')
    for name, expected in (('runtime.elf', RUNTIME), ('hud.elf', HUD), ('hud.ips', IPS)):
        if hashlib.sha256((recipe / name).read_bytes()).hexdigest() != expected:
            raise ValueError('The Randomizer recipe failed verification')
    proof = json.loads((recipe / 'runtime-receipt.json').read_text(encoding='utf-8'))
    if proof.get('elf_sha256') != RUNTIME or proof.get('hud_sha256') != HUD:
        raise ValueError('The Randomizer receipt does not match the recipe')
    source = PROJECT / 'tools/randomizer'
    destination = project / 'tools/randomizer'
    for name in RANDOMIZER_FILES:
        target = destination / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source / name, target)
    (base / 'randomizer').mkdir(exist_ok=True)
    for name in RECIPE_FILES:
        shutil.copy2(recipe / name, base / 'randomizer' / name)
    return stamp_desktop(kit)


if __name__ == '__main__':
    import sys
    sys.path.insert(0, str(PROJECT / 'tools/native'))
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kit', type=Path, required=True)
    parser.add_argument('--recipe', type=Path, required=True)
    args = parser.parse_args()
    print(stage(args.kit, args.recipe))
