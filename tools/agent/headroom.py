"""Room to work: memory, swap and disk, checked before anything heavy starts.

The owner's 18 GB Mac panicked on 2026-12-06 at 21:11 ("watchdog timeout ... compressor 100%
of segments limit (BAD) with 16 swapfiles and LOW swap space") during a night of agent runs:
memory full, and swap unable to grow because the disk was 95% full. macOS gives no warning
before that point, so heavy work (a benchmark, a model, a VM, a build) asks here first and
does not start, or stops, when the room is gone. A refusal is the safe answer, never a bug.
"""
import os
import re
import subprocess

MIN_AVAIL_GB = 3.0      # free + inactive + speculative memory
MAX_SWAP_GB = 4.0       # swap already in use means memory is already short
MIN_DISK_GB = 20.0      # swap files live on the data volume; without room they cannot grow
LEAK_MAX = 2            # agent MCP servers left alive by finished runs


def available_gb(vm_stat_text):
    pages = {}
    for line in vm_stat_text.splitlines()[1:]:
        if ":" in line:
            k, v = line.split(":", 1)
            try:
                pages[k.strip()] = int(v.strip().rstrip("."))
            except ValueError:
                pass
    m = re.search(r"page size of (\d+)", vm_stat_text)
    size = int(m.group(1)) if m else 16384
    free = pages.get("Pages free", 0) + pages.get("Pages inactive", 0) + pages.get("Pages speculative", 0)
    return free * size / 2**30


def swap_used_gb(swapusage_text):
    m = re.search(r"used = ([\d.]+)([MG])", swapusage_text)
    if not m:
        return 0.0
    v = float(m.group(1))
    return v / 1024 if m.group(2) == "M" else v


def verdict(avail_gb, swap_gb, disk_gb, leftovers=0):
    """None when there is room, else the reason in a person's words."""
    if disk_gb < MIN_DISK_GB:
        return f"only {disk_gb:.0f} GB free on the disk (need {MIN_DISK_GB:.0f}): swap could not grow"
    if swap_gb > MAX_SWAP_GB:
        return f"{swap_gb:.1f} GB of swap in use (limit {MAX_SWAP_GB:.0f}): memory is already short"
    if avail_gb < MIN_AVAIL_GB:
        return f"only {avail_gb:.1f} GB of memory available (need {MIN_AVAIL_GB:.0f})"
    if leftovers > LEAK_MAX:
        return f"{leftovers} agent servers from earlier runs are still alive (a leak): clean up first"
    return None


def leftover_servers():
    out = subprocess.run(["ps", "-axo", "command="], capture_output=True, text=True).stdout
    return sum(1 for l in out.splitlines()
               if ("tools/agent/mcp_server.py" in l or "tools/agent/baseline_server.py" in l) and "python" in l)


def check():
    vm = subprocess.run(["vm_stat"], capture_output=True, text=True).stdout
    sw = subprocess.run(["sysctl", "-n", "vm.swapusage"], capture_output=True, text=True).stdout
    st = os.statvfs(os.path.expanduser("~"))
    disk = st.f_bavail * st.f_frsize / 2**30
    return verdict(available_gb(vm), swap_used_gb(sw), disk, leftover_servers())


if __name__ == "__main__":
    why = check()
    print(why or "room to work")
    raise SystemExit(bool(why))     # so that `headroom.py && build` and a waiting loop stop too (until 2026-12-29 it always said 0)
