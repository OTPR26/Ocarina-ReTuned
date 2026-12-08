"""Check the APK's Android activity classes against the last known-good package."""
import argparse
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory
from zipfile import ZipFile


def android_classes(apk, dexdump):
    classes = set()
    strings = set()
    with ZipFile(apk) as archive, TemporaryDirectory() as directory:
        for name in archive.namelist():
            if not re.fullmatch(r'classes\d*\.dex', name):
                continue
            path = Path(archive.extract(name, directory))
            dump = subprocess.check_output([dexdump, path], text=True)
            classes.update(re.findall(r"Class descriptor\s+: 'Lorg/triaevum/android/([^$';]+);'", dump))
            data = path.read_bytes()
            strings.update(marker for marker in ('RETUNED_SCREEN_PROBE', 'android-dual')
                           if marker.encode() + b'\0' in data)
    return classes, strings


def verify(apk, baseline, dexdump):
    original, _ = android_classes(baseline, dexdump)
    packaged, strings = android_classes(apk, dexdump)
    if 'RetunedDualScreen' not in original:
        raise ValueError('Baseline must contain the working Android dual-display code')
    if missing := original - packaged:
        raise ValueError('Missing Android activity classes: ' + ', '.join(sorted(missing)))
    if strings != {'RETUNED_SCREEN_PROBE', 'android-dual'}:
        raise ValueError('Android activity is missing the Dual Screen startup setting')
    print(f'APK retains all {len(original)} Android activity classes and Dual Screen startup wiring.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('apk', type=Path)
    parser.add_argument('--baseline', required=True, type=Path)
    parser.add_argument('--dexdump', required=True, type=Path)
    args = parser.parse_args()
    verify(args.apk, args.baseline, args.dexdump)
