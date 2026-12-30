from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[1]


def _find_jdk():
    java_home = os.environ.get('JAVA_HOME')
    javac = str(Path(java_home) / 'bin/javac') if java_home else shutil.which('javac')
    if not javac or subprocess.run([javac, '-version'], capture_output=True).returncode:
        return None, None
    return javac, str(Path(javac).with_name('java'))


class PreparationSessionTests(unittest.TestCase):
    def test_workers_serialize_and_release_the_session(self):
        javac, java = _find_jdk()
        if not javac:
            self.skipTest('Set JAVA_HOME to an installed JDK')
        with tempfile.TemporaryDirectory() as td:
            subprocess.run([javac,'-d',td,str(ROOT/'tools/native/android/PreparationSession.java'),
                            str(ROOT/'tests/android/PreparationSessionCheck.java')],check=True,capture_output=True)
            result=subprocess.run([java,'-cp',td,'org.triaevum.android.PreparationSessionCheck',str(Path(td)/'data')],
                                  check=True,capture_output=True,text=True)
            self.assertEqual(result.stdout.strip(),'PASS')
            root = Path(td) / 'data'
            command=[java,'-cp',td,'org.triaevum.android.PreparationSessionCheck',str(root)]
            lockfile = root / '.rom-setup.lock'
            lockfile.write_text('interrupted')
            partial = root / '.rom-setup-abcd_123'
            partial.mkdir()
            save = root / 'saves' / 'existing.bin'
            save.parent.mkdir()
            save.write_bytes(b'existing save')
            (partial / 'link').symlink_to(save)
            rom = root.parent / '.rom-input-12345678-abcd-4321-abcd-abcdef123456.cci'
            rom.write_bytes(b'temporary')
            unrelated = root / '.rom-setup-manual-backup'
            unrelated.mkdir()
            owner=subprocess.Popen(command+['hold'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
            try:
                self.assertEqual(owner.stdout.readline().strip(),'READY')
                peer=subprocess.run(command+['probe'],check=True,capture_output=True,text=True,timeout=10)
                self.assertEqual(peer.stdout.strip(),'BLOCKED')
                self.assertTrue(lockfile.exists())
            finally:
                owner.kill()
                owner.communicate(timeout=10)
            result = subprocess.run(command+['recover'],check=True,capture_output=True,text=True,timeout=10)
            self.assertEqual(result.stdout.strip(),'RECOVERED')
            self.assertFalse(lockfile.exists())
            self.assertFalse(partial.exists())
            self.assertFalse(rom.exists())
            self.assertTrue(unrelated.is_dir())
            self.assertEqual(save.read_bytes(), b'existing save')
