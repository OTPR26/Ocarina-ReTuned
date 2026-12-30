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


def system_memory_bytes():
    """Return total physical RAM in bytes, or None if unavailable."""
    import os
    import subprocess
    import sys
    if sys.platform == 'win32':
        try:
            import ctypes
            class MEMORYSTATUSEX(ctypes.Structure):
                _fields_ = [
                    ('dwLength', ctypes.c_ulong),
                    ('dwMemoryLoad', ctypes.c_ulong),
                    ('ullTotalPhys', ctypes.c_ulonglong),
                    ('ullAvailPhys', ctypes.c_ulonglong),
                    ('ullTotalPageFile', ctypes.c_ulonglong),
                    ('ullAvailPageFile', ctypes.c_ulonglong),
                    ('ullTotalVirtual', ctypes.c_ulonglong),
                    ('ullAvailVirtual', ctypes.c_ulonglong),
                    ('ullAvailExtendedVirtual', ctypes.c_ulonglong),
                ]
            status = MEMORYSTATUSEX(dwLength=ctypes.sizeof(MEMORYSTATUSEX))
            if ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(status)):
                return int(status.ullTotalPhys)
        except Exception:
            return None
    elif sys.platform == 'darwin':
        try:
            out = subprocess.check_output(['sysctl', '-n', 'hw.memsize'], text=True).strip()
            return int(out)
        except Exception:
            return None
    else:
        try:
            for line in Path('/proc/meminfo').read_text().splitlines():
                if line.startswith('MemTotal:'):
                    return int(line.split()[1]) * 1024
        except Exception:
            pass
        try:
            pages = os.sysconf('SC_PHYS_PAGES')
            page_size = os.sysconf('SC_PAGE_SIZE')
            if pages > 0 and page_size > 0:
                return int(pages * page_size)
        except Exception:
            pass
    return None


def default_jobs(cap=16, *, cores=None, memory_bytes=None):
    """Choose parallel compiler workers from both CPU count and physical RAM."""
    import os
    cpu = int(cores) if cores is not None else (os.cpu_count() or 4)
    cpu_budget = max(2, cpu - 1)
    mem = system_memory_bytes() if memory_bytes is None else memory_bytes
    if mem is not None and mem > 0:
        ram_gb = mem / (1024 ** 3)
        # Reserve ~2 GiB for OS + UI and ~1 GiB per concurrent compiler worker.
        mem_budget = max(2, int((ram_gb - 2.0) // 1.0))
        return max(2, min(cap, cpu_budget, mem_budget))
    return max(2, min(cap, cpu_budget))


def can_overlap_randomizer(*, cores=None, memory_bytes=None):
    """Return True when the machine has enough CPU and RAM to overlap main and Randomizer prep."""
    import os
    cpu = int(cores) if cores is not None else (os.cpu_count() or 4)
    if cpu < 4:
        return False
    mem = system_memory_bytes() if memory_bytes is None else memory_bytes
    return mem is None or mem >= 8 * (1024 ** 3)
