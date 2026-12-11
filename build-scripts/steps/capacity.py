"""
HOW MUCH THE TESTS MAY RUN AT ONCE, decided from the memory that is free right now - in one place.

A compile (the compiler is a Sharp program) takes up to about 600 MB. Tests run side by side (TEST_GROUPS of them) and
inside each one compiles and programs run side by side too (TEST_JOBS), so a careless run asks for
groups x jobs x 600 MB: with 16 jobs inside each of 4 tests that is 38 GB, and a PC with 31 GB is killed by it.

    free_memory_mb()      the memory that is free now. Windows: GlobalMemoryStatusEx. Linux: /proc/meminfo's MemAvailable.
                          In WSL the lesser of that and what Windows has free (WSL takes its memory from Windows; it is read
                          through powershell.exe, and left out when that does not answer)
    test_jobs()           compiles and programs at once inside a test
    test_groups()         tests at once
    describe()            the line a run prints:  "running 2 tests at once, 3 jobs inside each: 3.1 GB free"

TEST_JOBS=<n> and TEST_GROUPS=<n> are CAPS: the run never uses more than they say (and never fewer than 1). Without them the
cores and the free memory decide. Nothing else in the build scripts decides this: everything that starts tests asks here.
"""
import os
import subprocess
import sys

MB_PER_JOB = 600            # a compile process
SHARE = 0.8                 # of the free memory a run may plan on (the rest is for the machine)


def cores():
    return os.cpu_count() or 2


def _linux_available_mb():
    try:
        for line in open("/proc/meminfo"):
            if line.startswith("MemAvailable:"):
                return int(line.split()[1]) // 1024
    except OSError:
        pass
    return None


def _windows_free_mb():
    """Windows: the free memory (ctypes, GlobalMemoryStatusEx)."""
    import ctypes

    class Status(ctypes.Structure):
        _fields_ = [("length", ctypes.c_ulong), ("load", ctypes.c_ulong), ("total", ctypes.c_ulonglong),
                    ("available", ctypes.c_ulonglong), ("total_page", ctypes.c_ulonglong), ("avail_page", ctypes.c_ulonglong),
                    ("total_virtual", ctypes.c_ulonglong), ("avail_virtual", ctypes.c_ulonglong), ("extended", ctypes.c_ulonglong)]
    status = Status()
    status.length = ctypes.sizeof(Status)
    if ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(status)):
        return int(status.available // (1024 * 1024))
    return None


def _in_wsl():
    try:
        return "microsoft" in open("/proc/version").read().lower()
    except OSError:
        return False


def _windows_free_from_wsl_mb():
    """In WSL: what Windows has free, through its PowerShell (None when that is not there or does not answer)."""
    try:
        done = subprocess.run(["powershell.exe", "-NoProfile", "-Command",
                               "[int]((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory/1024)"],
                              stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, stdin=subprocess.DEVNULL, timeout=20)
        return int(done.stdout.decode().strip())
    except (OSError, ValueError, subprocess.SubprocessError):
        return None


_cache = {}


def free_memory_mb(fresh=False):
    """Free memory in MB now (looked up once per run unless `fresh`); 2048 when nothing can be read."""
    if "free" in _cache and not fresh:
        return _cache["free"]
    if os.name == "nt":
        found = _windows_free_mb()
    else:
        found = _linux_available_mb()
        if found is not None and _in_wsl():
            host = _windows_free_from_wsl_mb()
            if host is not None:
                found = min(found, host)
    _cache["free"] = found if found is not None else 2048
    return _cache["free"]


def _cap(name):
    value = os.environ.get(name)
    return max(1, int(value)) if value and value.isdigit() else None


def plan(free_mb=None, core_count=None, jobs_cap=None, groups_cap=None, most_groups=4):
    """(tests at once, jobs inside each) for this much free memory. A pure function: the tests of build-scripts/tests call it."""
    free_mb = free_memory_mb() if free_mb is None else free_mb
    core_count = core_count or cores()
    usable = max(MB_PER_JOB, int(free_mb * SHARE))
    # tests at once: as many as four, but each needs room for at least two jobs of its own
    groups = max(1, min(most_groups, usable // (2 * MB_PER_JOB)))
    if groups_cap:
        groups = max(1, min(groups, groups_cap))
    jobs = max(1, min(core_count, usable // (groups * MB_PER_JOB)))
    if jobs_cap:
        jobs = max(1, min(jobs, jobs_cap))
    return groups, jobs


def test_groups():
    return plan(jobs_cap=_cap("TEST_JOBS"), groups_cap=_cap("TEST_GROUPS"))[0]


def test_jobs():
    return plan(jobs_cap=_cap("TEST_JOBS"), groups_cap=_cap("TEST_GROUPS"))[1]


def jobs_for_one_thing():
    """Compiles at once when ONE thing runs alone (one group, one compile): the whole memory is for its jobs."""
    usable = max(MB_PER_JOB, int(free_memory_mb() * SHARE))
    jobs = max(1, min(cores(), usable // MB_PER_JOB))
    cap = _cap("TEST_JOBS")
    return max(1, min(jobs, cap)) if cap else jobs


def describe(groups=None, jobs=None):
    groups = test_groups() if groups is None else groups
    jobs = test_jobs() if jobs is None else jobs
    gb = free_memory_mb() / 1024.0
    caps = [name for name in ("TEST_JOBS", "TEST_GROUPS") if _cap(name)]
    return "running %d test%s at once, %d job%s inside each: %.1f GB free%s" % (
        groups, "" if groups == 1 else "s", jobs, "" if jobs == 1 else "s", gb,
        ("   (capped by " + " and ".join(caps) + ")") if caps else "")
