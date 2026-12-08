"""The Windows assistant's download carries the Mac's address and a one-time token, and reports need it."""
import http.server
import json
import sys
import threading
import urllib.request

import pytest

from support import paths

pytestmark = pytest.mark.unit
sys.path.insert(0, str(paths.TESTS.parent / "tools" / "agent"))
import windows_setup  # noqa: E402


def test_the_download_ends_with_the_setup_the_assistant_reads():
    b = windows_setup.bundle(b"MZ program", "192.168.1.20", 8765, "ab12")
    assert b.startswith(b"MZ program")
    cfg = json.loads(b[b.rindex(b"HIDFI-CFG") + 9:])
    assert cfg == {"host": "192.168.1.20", "port": 8765, "token": "ab12"}


def test_a_report_is_kept_only_with_the_token(tmp_path):
    log = tmp_path / "r.jsonl"
    h = windows_setup.make_handler(b"MZ", "127.0.0.1", 0, "tok", str(log))
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), h)
    port = srv.server_address[1]
    threading.Thread(target=srv.handle_request, daemon=True).start()
    body = json.dumps({"step": "board on USB", "ok": True, "detail": "d", "fix": ""}).encode()
    r = urllib.request.urlopen(urllib.request.Request(f"http://127.0.0.1:{port}/report?token=tok", data=body,
                                                      method="POST"), timeout=5)
    assert r.status == 204 and json.loads(log.read_text(encoding="utf-8").splitlines()[0])["step"] == "board on USB"
    threading.Thread(target=srv.handle_request, daemon=True).start()
    with pytest.raises(urllib.error.HTTPError):
        urllib.request.urlopen(urllib.request.Request(f"http://127.0.0.1:{port}/report?token=no", data=body,
                                                      method="POST"), timeout=5)
    srv.server_close()



def test_commands_are_handed_out_once_and_only_the_safe_three(tmp_path):
    q = tmp_path / "q.jsonl"
    q.write_text('{"id": 1, "do": "status", "mac": "X"}\n{"id": 2, "do": "rm -rf"}\n{"id": 3, "do": "keys"}\n',
                 encoding="utf-8")
    done = set()
    assert json.loads(windows_setup.next_command(str(q), done))["id"] == 1
    assert json.loads(windows_setup.next_command(str(q), done))["id"] == 3
    assert windows_setup.next_command(str(q), done) == "{}"
