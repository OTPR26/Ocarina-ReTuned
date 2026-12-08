import importlib.util
import hashlib
import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import patch


ENTRY = Path(__file__).resolve().parents[1] / 'tools/native/android/retuned_setup_entry.py'
SPEC = importlib.util.spec_from_file_location('android_setup_entry', ENTRY)
setup = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(setup)


class AndroidRandomizerPreparationTests(unittest.TestCase):
    def test_completion_waits_for_randomizer_configuration(self):
        with TemporaryDirectory() as temporary:
            root = Path(temporary)
            kit = root / 'kit'
            (kit / 'randomizer').mkdir(parents=True)
            (kit / 'randomizer/runtime.elf').touch()
            profile = root / 'profile'
            profile.mkdir()
            launch_profile = profile / 'native-launch.json'
            launch_profile.write_text(json.dumps({
                'arguments': ['--launch-profile', 'normal'],
                'native_input_region': 'usa',
            }))
            config = root / 'randomizer/runtime.json'
            stages = []

            def make_worker(progress, **options):
                return SimpleNamespace(prepare=lambda *args: progress({
                    'stage': 'complete', 'message': 'Ready',
                }))

            def capture(stage, message, *measurements):
                stages.append(stage)
                if stage == 'complete':
                    self.assertEqual(json.loads(config.read_text())['input_region'], 'usa')

            callback = SimpleNamespace(progress=capture, progressDetailed=capture)
            modules = {
                'rom_preparation': SimpleNamespace(AndroidRomSetup=make_worker),
                'rom_setup': SimpleNamespace(FileCancellation=lambda path: None,
                                             SetupCancelled=type('SetupCancelled', (Exception,), {})),
            }
            with patch.dict(sys.modules, modules), patch.object(sys, 'path', sys.path.copy()), \
                    patch.object(sys, 'dont_write_bytecode'), patch.dict(setup.os.environ):
                self.assertTrue(setup.prepare(
                    str(kit), temporary, '', str(root / 'native-data'), str(profile), '', 'fixture', callback))
            self.assertEqual(stages, ['complete'])

    def test_ui_only_toolkit_repack_reuses_randomizer_inputs(self):
        with TemporaryDirectory() as temporary:
            root = Path(temporary)
            randomizer = root / 'randomizer'
            randomizer.mkdir()
            (randomizer / 'runtime.json').write_text('{"input_region":"usa"}')
            first, repacked = root / 'first.zip-hash', root / 'new.zip-hash'
            for kit in (first, repacked):
                (kit / 'randomizer').mkdir(parents=True)
                (kit / 'randomizer/runtime.elf').touch()
            images, keys = [], []

            def prepare_image(rom, engine, elf, ips, ui, image, **kwargs):
                images.append(image)
                image.mkdir(parents=True)

            def prepare_run(config, seed, *, android_setup):
                keys.append((config['image'], android_setup.preparation_identity))
                return {'manifest': 'manifest', 'module': 'module'}

            modules = {
                'rom_preparation': SimpleNamespace(AndroidRomSetup=lambda **kw: SimpleNamespace(
                    **kw, checkpoint=lambda *args: None)),
                'rom_setup': SimpleNamespace(FileCancellation=lambda path: None, write_json=lambda *args: None),
                'prepare_run': SimpleNamespace(prepare=prepare_run),
                'stage_runtime': SimpleNamespace(stage_runtime=lambda *args, **kw: {}),
                'prepare_rom': SimpleNamespace(prepare=prepare_image),
                'preparation_cache': SimpleNamespace(LocalCache=lambda path: None, fingerprint=lambda parts:
                    hashlib.sha256(json.dumps(parts).encode()).hexdigest()),
            }
            callback = SimpleNamespace(progressDetailed=lambda *args: None)
            with patch.dict(sys.modules, modules), patch.object(sys, 'path', sys.path.copy()), \
                    patch.object(sys, 'dont_write_bytecode'), patch.dict(setup.os.environ):
                for kit, content in ((first, 'a' * 64), (repacked, 'a' * 64), (repacked, 'b' * 64)):
                    setup.prepare_randomizer(str(kit), temporary, str(randomizer), temporary, content, callback)

            self.assertEqual(len(images), 2)
            self.assertEqual(keys[0], keys[1])
            self.assertNotEqual(keys[1], keys[2])
