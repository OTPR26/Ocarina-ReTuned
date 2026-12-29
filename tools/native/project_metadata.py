"""Single source of truth for release version, build number, and pinned revisions."""
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
VERSION_FILE = ROOT / 'resources/version.json'
PINS_FILE = ROOT / 'resources/source-pins.json'


def load_version_metadata():
    return json.loads(VERSION_FILE.read_text())


def app_version():
    return str(load_version_metadata()['version'])


def app_build():
    return int(load_version_metadata()['build'])


def triaevum_revision():
    return str(load_version_metadata()['triaevum_revision'])


def default_jobs(cap=8):
    import os
    cores = os.cpu_count() or 4
    return max(2, min(cap, cores // 2))
