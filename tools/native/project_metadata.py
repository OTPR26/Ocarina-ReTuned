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


_UNSET = object()


def _windows_memory_status():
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
        return int(status.ullTotalPhys), int(status.ullAvailPhys)
    return None, None


def system_memory_bytes():
    """Return total physical RAM in bytes, or None if unavailable."""
    import os
    import subprocess
    import sys
    if sys.platform == 'win32':
        try:
            return _windows_memory_status()[0]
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


def available_memory_bytes():
    """Return currently available physical RAM in bytes, or None if unavailable."""
    import os
    import re
    import subprocess
    import sys
    if sys.platform == 'win32':
        try:
            return _windows_memory_status()[1]
        except Exception:
            return None
    elif sys.platform == 'darwin':
        try:
            mp = subprocess.check_output(['memory_pressure', '-Q'], text=True, stderr=subprocess.DEVNULL)
            pct = re.search(r'System-wide memory free percentage:\s*(\d+)%', mp)
            total = system_memory_bytes()
            if pct and total:
                return int(total * (int(pct.group(1)) / 100.0))
        except Exception:
            pass
        try:
            out = subprocess.check_output(['vm_stat'], text=True)
            match = re.search(r'page size of (\d+) bytes', out)
            page_size = int(match.group(1)) if match else os.sysconf('SC_PAGE_SIZE')
            reclaimable = 0
            for key in ('Pages free', 'Pages inactive', 'Pages speculative', 'Pages purgeable'):
                m = re.search(rf'^{re.escape(key)}:\s+(\d+)\.', out, re.MULTILINE)
                if m:
                    reclaimable += int(m.group(1))
            if reclaimable > 0 and page_size > 0:
                return reclaimable * page_size
        except Exception:
            return None
    else:
        try:
            values = {}
            for line in Path('/proc/meminfo').read_text().splitlines():
                parts = line.split()
                if len(parts) >= 2 and parts[0].endswith(':'):
                    values[parts[0][:-1]] = int(parts[1]) * 1024
            if 'MemAvailable' in values:
                return values['MemAvailable']
            fallback = sum(values.get(k, 0) for k in ('MemFree', 'Buffers', 'Cached'))
            if fallback > 0:
                return fallback
        except Exception:
            return None
    return None


def default_jobs(cap=16, *, cores=None, memory_bytes=_UNSET, available_bytes=_UNSET):
    """Choose parallel compiler workers from CPU count, total RAM, and available RAM."""
    import os
    cpu = int(cores) if cores is not None else (os.cpu_count() or 4)
    cpu_budget = max(2, cpu - 1)
    total = system_memory_bytes() if memory_bytes is _UNSET else memory_bytes
    if total is None or total <= 0:
        # When RAM cannot be detected, cap conservatively instead of scaling to 16.
        return max(2, min(cap, 4, cpu_budget))
    total_gb = total / (1024 ** 3)
    # Reserve ~2 GiB for OS + UI and ~1 GiB per concurrent compiler worker.
    mem_budget = max(2, int((total_gb - 2.0) // 1.0))
    if available_bytes is _UNSET:
        avail = available_memory_bytes() if memory_bytes is _UNSET else None
    else:
        avail = available_bytes
    if avail is not None and avail > 0:
        avail_gb = avail / (1024 ** 3)
        # Keep >=1.5 GiB headroom and ~0.75 GiB per worker on busy systems.
        avail_budget = max(2, int((avail_gb - 1.5) // 0.75))
        mem_budget = min(mem_budget, avail_budget)
    return max(2, min(cap, cpu_budget, mem_budget))


def can_overlap_randomizer(*, cores=None, memory_bytes=_UNSET, available_bytes=_UNSET):
    """Return True when CPU, total RAM, and available RAM safely allow overlapping main and Randomizer prep."""
    import os
    cpu = int(cores) if cores is not None else (os.cpu_count() or 4)
    if cpu < 4:
        return False
    total = system_memory_bytes() if memory_bytes is _UNSET else memory_bytes
    if total is None or total < 8 * (1024 ** 3):
        return False
    avail = available_memory_bytes() if available_bytes is _UNSET else available_bytes
    if avail is None or avail < 4 * (1024 ** 3):
        return False
    return True
