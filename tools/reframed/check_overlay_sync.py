#!/usr/bin/env python3
"""Check that standalone tools/reframed C/H sources have not drifted from guest/native-overlay.patch."""
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parent
PATCH = ROOT / 'guest/native-overlay.patch'


def extract_added_files(patch_text):
    """Extract newly added files (`--- /dev/null` -> `+++ b/<path>`) from a unified diff."""
    files = {}
    current = None
    lines = []
    in_hunk = False
    is_new = False
    for raw in patch_text.splitlines():
        if raw.startswith('diff --git '):
            if current is not None and is_new:
                files[current] = '\n'.join(lines) + '\n'
            current = None
            lines = []
            in_hunk = False
            is_new = False
        elif raw == '--- /dev/null':
            is_new = True
        elif raw.startswith('+++ b/'):
            current = raw[6:]
        elif raw.startswith('@@ '):
            in_hunk = True
        elif in_hunk and is_new and raw.startswith('+'):
            lines.append(raw[1:])
    if current is not None and is_new:
        files[current] = '\n'.join(lines) + '\n'
    return files


def check_sync(root=ROOT):
    patch_text = (root / 'guest/native-overlay.patch').read_text(encoding='utf-8')
    added = extract_added_files(patch_text)
    mismatches = []
    by_name = {Path(rel).name: (rel, content) for rel, content in added.items()}
    for local in sorted(root.iterdir()):
        if not local.is_file() or local.suffix not in ('.c', '.h'):
            continue
        if local.name not in by_name:
            continue
        rel, patched = by_name[local.name]
        if local.read_text(encoding='utf-8') != patched:
            mismatches.append((local.name, rel))
    return mismatches


def main():
    mismatches = check_sync()
    if mismatches:
        for local, rel in mismatches:
            print(f'Drift detected: tools/reframed/{local} differs from {rel} in native-overlay.patch', file=sys.stderr)
        return 1
    print('tools/reframed standalone files match guest/native-overlay.patch.')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
