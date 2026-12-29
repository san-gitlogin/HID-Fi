"""Heavy agent work asks for room first: the Mac panicked out of memory and swap (2026-12-06)."""
import os
import subprocess
import sys

import pytest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "tools", "agent"))
import headroom  # noqa: E402

pytestmark = pytest.mark.unit

VM = """Mach Virtual Memory Statistics: (page size of 16384 bytes)
Pages free:                                65536.
Pages active:                            423388.
Pages inactive:                          131072.
Pages speculative:                        65536.
"""


def test_available_memory_counts_free_inactive_and_speculative():
    assert headroom.available_gb(VM) == 4.0


def test_swap_usage_is_read_in_megabytes_or_gigabytes():
    assert headroom.swap_used_gb("total = 2048.00M  used = 1536.00M  free = 512.00M  (encrypted)") == 1.5
    assert headroom.swap_used_gb("total = 0.00M  used = 0.00M  free = 0.00M  (encrypted)") == 0.0


def test_the_panic_state_is_refused():
    # 21:11 on 2026-12-06: 16 swap files, memory gone, the disk 95% full
    assert headroom.verdict(avail_gb=0.4, swap_gb=16, disk_gb=12) is not None


def test_each_limit_refuses_on_its_own_and_room_passes():
    assert "disk" in headroom.verdict(10, 0, 19)
    assert "swap" in headroom.verdict(10, 5, 100)
    assert "memory" in headroom.verdict(2, 0, 100)
    assert "leak" in headroom.verdict(10, 0, 100, leftovers=3)
    assert headroom.verdict(10, 0, 100, leftovers=1) is None


def test_the_benchmark_and_local_model_ask_before_starting():
    root = os.path.join(os.path.dirname(__file__), "..", "..", "tools")
    for f in ("ai_research/bench.py", "agent/local_agent.py"):
        assert "headroom.check()" in open(os.path.join(root, f), encoding="utf-8").read(), f


def test_parallel_test_workers_are_capped_by_free_memory():
    # "-n auto" started 11 Chromium workers (7.4 GB) beside the agent runs on an 18 GB Mac
    sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
    import run
    assert run._workers(cpus=11, avail_gb=30) == 11
    assert run._workers(cpus=11, avail_gb=8) == 4
    assert run._workers(cpus=11, avail_gb=0.5) == 1


def test_the_benchmark_stops_for_a_system_dialog():
    src = open(os.path.join(os.path.dirname(__file__), "..", "..", "tools", "ai_research", "bench.py"),
               encoding="utf-8").read()
    assert "effects.system_dialogs()" in src



def test_the_windows_vm_starts_only_with_room_for_it():
    # the VM is the biggest single thing on the 18 GB Mac that panicked out of memory (2026-12-06)
    src = open(os.path.join(os.path.dirname(__file__), "..", "..", "companion", "tests", "windows", "vm.sh"),
               encoding="utf-8").read()
    qemu = src[src.index("qemu() {"):src.index("\n}\n", src.index("qemu() {"))]
    assert 'memory_room "${HIDFI_WIN_VM_RAM:-6144}"' in qemu
    assert "+ 3072" in src[src.index("memory_room() {"):]


@pytest.mark.parametrize("why, code", [(None, 0), ("4.6 GB of swap in use (limit 4): memory is already short", 1)])
def test_a_refusal_stops_the_next_command(monkeypatch, capsys, why, code):
    """`headroom.py && build` went on building: the word was "no", the exit code 0 (2026-12-29)."""
    import runpy
    real = subprocess.run
    swap = "total = 6144.00M  used = 4680.25M  free = 1463.75M" if why else "total = 0.00M  used = 0.00M  free = 0.00M"

    def run(cmd, *a, **k):
        out = {"vm_stat": VM, "sysctl": swap, "ps": ""}.get(cmd[0])
        return real(cmd, *a, **k) if out is None else subprocess.CompletedProcess(cmd, 0, out, "")
    monkeypatch.setattr(subprocess, "run", run)
    monkeypatch.setattr(os, "statvfs", lambda p: type("S", (), {"f_bavail": 100 * 2**18, "f_frsize": 4096})())
    with pytest.raises(SystemExit) as e:
        runpy.run_path(headroom.__file__, run_name="__main__")
    assert int(e.value.code) == code
    assert capsys.readouterr().out.strip() == (why or "room to work")
