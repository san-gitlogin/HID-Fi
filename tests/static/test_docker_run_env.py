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
