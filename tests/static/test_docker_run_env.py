"""tests/docker/run.sh runs under `set -u`: an optional setting left unset must not stop it.

2026-12-10 (v4.6 release): HIDFI_OFFLINE_IMAGE unset ended the Linux tier with "unbound variable" before any
test ran. Here a stand-in `docker` answers the checks and refuses the build, so the script stops at the build -
anything it trips over first is a missing default.
"""
import os
import subprocess
import sys

import pytest

pytestmark = pytest.mark.static

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OPTIONAL = ("HIDFI_OFFLINE_IMAGE", "HIDFI_VM_HOME", "HIDFI_K", "HIDFI_RUN_ARGS", "HIDFI_WORKERS", "HIDFI_SHM",
            "TIERS")


@pytest.mark.skipif(sys.platform == "win32", reason="bash script")
def test_run_sh_starts_with_every_optional_setting_unset(tmp_path):
    stub = tmp_path / "docker"
    script = '#!/bin/sh\ncase "$1" in info) exit 0;; image) exit 1;; build) echo BUILD_REACHED; exit 1;; esac\nexit 0\n'
    stub.write_text(script, encoding="utf-8")
    stub.chmod(0o755)
    env = {k: v for k, v in os.environ.items() if k not in OPTIONAL and not k.startswith("DOCKER_")}
    env["PATH"] = f"{tmp_path}:{env.get('PATH', '')}"
    env["TMPDIR"] = str(tmp_path)
    r = subprocess.run(["bash", "tests/docker/run.sh"], cwd=ROOT, env=env, capture_output=True, text=True,
                       timeout=60)
    out = r.stdout + r.stderr
    assert "unbound variable" not in out, out
    assert "BUILD_REACHED" in out, f"run.sh stopped before building the image:\n{out}"


@pytest.mark.skipif(sys.platform == "win32", reason="bash script")
def test_a_failed_image_build_says_why(tmp_path):
    """The build's cause reaches the person: a full VM disk once showed only "exit code 1"."""
    stub = tmp_path / "docker"
    script = ('#!/bin/sh\ncase "$1" in info) exit 0;; image) exit 1;; build) '
              'echo "write /var/lib/x: no space left on device"; exit 1;; esac\nexit 0\n')
    stub.write_text(script, encoding="utf-8")
    stub.chmod(0o755)
    env = {k: v for k, v in os.environ.items() if k not in OPTIONAL and not k.startswith("DOCKER_")}
    env["PATH"] = f"{tmp_path}:{env.get('PATH', '')}"
    env["TMPDIR"] = str(tmp_path)
    r = subprocess.run(["bash", "tests/docker/run.sh"], cwd=ROOT, env=env, capture_output=True, text=True,
                       timeout=60)
    out = r.stdout + r.stderr
    assert r.returncode == 1, out
    assert "no space left on device" in out and "docker builder prune" in out, out


@pytest.mark.skipif(sys.platform != "darwin", reason="vm.sh is the Mac's Windows VM (vm_stat, Apple's hypervisor)")
def test_windows_vm_says_why_it_will_not_start(tmp_path):
    """vm.sh up sends qemu's errors to qemu.log; its memory refusal must still reach the person (2026-12-10 it
    ended silently with exit 1)."""
    home = tmp_path / "win"
    (home / "vm").mkdir(parents=True)
    (home / "vm" / "disk.qcow2").write_text("", encoding="utf-8")
    stub = tmp_path / "qemu-system-aarch64"
    stub.write_text("#!/bin/sh\nexit 0\n", encoding="utf-8")
    stub.chmod(0o755)
    env = dict(os.environ, HIDFI_WIN_VM_HOME=str(home), HIDFI_WIN_VM_RAM="99999999", HIDFI_WIN_VM_STATE=str(tmp_path / "s"),
               PATH=f"{tmp_path}:{os.environ.get('PATH', '')}")
    r = subprocess.run(["bash", "companion/tests/windows/vm.sh", "up"], cwd=ROOT, env=env, capture_output=True,
                       text=True, timeout=60)
    assert r.returncode == 1 and "memory free" in r.stderr, (r.returncode, r.stdout, r.stderr)


@pytest.mark.skipif(sys.platform == "win32", reason="bash script")
def test_windows_vm_up_does_not_hold_the_callers_pipe(tmp_path):
    """A daemonized QEMU kept `vm.sh up`'s stdout open while the VM ran: `vm.sh up | tail -1` never ended
    (2026-12-10, 78 minutes). Here a stand-in QEMU leaves a child holding its stdout; the pipe must still close."""
    home = tmp_path / "win"
    (home / "vm").mkdir(parents=True)
    (home / "vm" / "disk.qcow2").write_text("", encoding="utf-8")
    stub = tmp_path / "qemu-system-aarch64"
    stub.write_text("#!/bin/sh\n(sleep 120) &\nexit 0\n", encoding="utf-8")
    stub.chmod(0o755)
    env = dict(os.environ, HIDFI_WIN_VM_HOME=str(home), HIDFI_WIN_VM_RAM="1", HIDFI_WIN_VM_STATE=str(tmp_path / "s"),
               PATH=f"{tmp_path}:{os.environ.get('PATH', '')}")
    env.pop("HIDFI_WIN_VM_USB", None)
    # It must return at all - well before the stand-in's 120 s, also on a busy Mac (20 s of 30 was not enough: 2026-12-26); a held pipe raises TimeoutExpired here.
    subprocess.run("bash companion/tests/windows/vm.sh up 2>/dev/null | cat", shell=True, cwd=ROOT, env=env,
                   capture_output=True, text=True, timeout=90)
