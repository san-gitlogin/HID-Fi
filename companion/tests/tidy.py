"""A temporary folder that is gone when the test ends, failed or not (the tests had left 5 GB behind, 2026-12-24)."""
import atexit
import shutil
import tempfile


def mkdtemp(prefix):
    d = tempfile.mkdtemp(prefix=prefix)
    atexit.register(shutil.rmtree, d, ignore_errors=True)
    return d
