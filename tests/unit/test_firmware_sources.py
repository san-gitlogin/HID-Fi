"""The board tier flashes this checkout's firmware when the board runs another build: that is only true if every source counts."""
import pytest

from support import firmware, paths

pytestmark = pytest.mark.unit


def test_every_file_the_firmware_is_made_of_counts():
    names = {p.relative_to(paths.SKETCH).as_posix() for p in firmware.sources()}
    assert {"hid_fi.ino", "mini.h", "mini_net.cpp", "partitions.csv", "src/mini/link.h", "build_opt.h"} <= names
    assert not any(n.startswith("build/") for n in names)
    code = {p.relative_to(paths.SKETCH).as_posix() for p in paths.SKETCH.rglob("*.[ch]*") if "build" not in p.relative_to(paths.SKETCH).parts
            and p.suffix in (".c", ".cpp", ".h", ".hpp", ".csv")}
    assert code <= names, sorted(code - names)
