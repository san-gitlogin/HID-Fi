"""Rules that hold for the source tree itself. Needs only Python (and Node for one check).

Each of these exists because the thing it checks was once wrong, or because
getting it wrong is invisible until a user hits it.
"""
import py_compile
import re
import subprocess
import sys

import pytest

from support import firmware, paths

pytestmark = pytest.mark.static


def test_dashboard_is_well_formed():
    """The dashboard is a PROGMEM string: a JS error compiles fine and serves a blank page."""
    r = subprocess.run([sys.executable, str(paths.TESTS / "test_dashboard_static.py")],
                       capture_output=True, text=True, timeout=300)
    assert r.returncode == 0, r.stdout[-3000:] + r.stderr[-2000:]
    assert "all checks passed" in r.stdout


def test_every_firmware_command_is_documented():
    doc = (paths.DOCS / "COMMANDS.md").read_text(encoding="utf-8")
    documented = set(re.findall(r'"cmd"\s*:\s*"([a-z_0-9]+)"', doc)) | set(re.findall(r"`([a-z_0-9]+)`", doc))
    missing = [c for c in firmware.dispatch_commands() if c not in documented]
    assert not missing, f"commands the firmware accepts but docs/COMMANDS.md never mentions: {missing}"


def test_docs_name_no_command_the_firmware_lacks():
    doc = (paths.DOCS / "COMMANDS.md").read_text(encoding="utf-8")
    stale = sorted(set(re.findall(r'"cmd"\s*:\s*"([a-z_0-9]+)"', doc)) - set(firmware.dispatch_commands()))
    assert not stale, f"docs/COMMANDS.md documents commands the firmware does not dispatch: {stale}"


def test_firmware_version_matches_changelog():
    top = re.search(r"^## (v[\d.]+)", paths.CHANGELOG.read_text(encoding="utf-8"), re.M)
    assert top, "CHANGELOG.md has no '## vX.Y' heading"
    assert firmware.fw_version() == f"hid_fi_{top.group(1)}", \
        f"FW_VERSION is {firmware.fw_version()} but the newest CHANGELOG entry is {top.group(1)}"


def test_build_settings_agree_everywhere():
    """flash_esp.sh, flash_esp.ps1 and docs/FLASHING.md must build the same thing."""
    fq = firmware.fqbn()
    ps1 = (paths.REPO / "flash_esp.ps1").read_text(encoding="utf-8")
    flashing = (paths.DOCS / "FLASHING.md").read_text(encoding="utf-8")
    assert fq in ps1, "flash_esp.ps1 builds with a different FQBN than flash_esp.sh"
    assert fq in flashing, "docs/FLASHING.md quotes a different FQBN than flash_esp.sh"
    assert "USBMode=default" in fq, "USBMode must be USB-OTG (TinyUSB) or the board never types"
    assert "CDCOnBoot=default" in fq, "CDC on boot must be off - serial runs over the CH343 UART"


@pytest.mark.parametrize("script", ["flash_esp.sh", "flash_esp.ps1"])
def test_flashers_never_write_merged_bin(script):
    """merged.bin at 0x0 erases NVS: every saved setting and password."""
    code = [l for l in (paths.REPO / script).read_text(encoding="utf-8").splitlines()
            if not l.lstrip().startswith("#") and "merged" in l]
    assert not code, f"{script} references merged.bin outside a comment: {code}"


def test_dashboard_has_no_emoji():
    """Icons are SVG sprite symbols - an emoji renders differently on every phone."""
    # Emoji blocks plus the emoji-presentation selector and joiner. Typographic
    # symbols are fine: the Mac modifier glyphs (command, option, control, shift)
    # are deliberate key caps, not emoji.
    html = (paths.WEB_UI).read_text(encoding="utf-8")
    emoji = lambda c: (0x1F000 <= ord(c) <= 0x1FAFF or 0x2600 <= ord(c) <= 0x27BF
                       or ord(c) in (0xFE0F, 0x200D, 0x2B50, 0x2B55, 0x2B1B, 0x2B1C))
    found = sorted({c for c in html if emoji(c)})
    assert not found, f"emoji/symbol characters in web_ui.h: {found} - use an SVG sprite icon"


def test_test_scripts_compile():
    bad = []
    for f in list(paths.TESTS.rglob("*.py")):
        if ".build" in f.parts:
            continue
        try:
            py_compile.compile(str(f), doraise=True)
        except py_compile.PyCompileError as e:
            bad.append(f"{f.relative_to(paths.REPO)}: {e.msg.splitlines()[-1]}")
    assert not bad, "\n".join(bad)


def test_deps_manifest_is_complete():
    import json
    m = json.loads(paths.DEPS.read_text(encoding="utf-8"))
    for k in ("esp32:esp32", "ArduinoJson", "WebSockets"):
        assert re.fullmatch(r"\d+\.\d+\.\d+", m["firmware"].get(k, "")), f"tests/deps.json: firmware pin for {k} must be an exact x.y.z"


# ---- the test coverage contract for commands -------------------------------------------
# A command an AI (or anyone) adds to the firmware is not done until it is
# documented, modelled in the simulated board the dashboard scenarios run
# against, and sent by at least one test. Each of the three has been missed
# before: six commands had no test at all when this rule was written.
def _command_uses():
    """Every place a test sends a command by name, across tests/ (the model excluded)."""
    # sent directly, or asserted as sent by the dashboard: received("x"), receive "x"
    pat = re.compile(r"""["']cmd["']\s*:\s*["']([a-z_0-9]+)["']|cmd=["']([a-z_0-9]+)["']"""
                     r"""|received\(["']([a-z_0-9]+)["']|receives? ["]([a-z_0-9]+)["]""")
    used = {}
    for f in list(paths.TESTS.rglob("*.py")) + list(paths.TESTS.rglob("*.feature")):
        if ".build" in f.parts or f.name == "board_sim.py":
            continue
        for m in pat.finditer(f.read_text(encoding="utf-8", errors="ignore")):
            name = next(g for g in m.groups() if g)
            used.setdefault(name, set()).add(f.relative_to(paths.TESTS).as_posix())
    return used


def test_every_firmware_command_is_sent_by_a_test():
    used = _command_uses()
    missing = [c for c in firmware.dispatch_commands() if c not in used]
    assert not missing, (f"commands no test ever sends: {missing}. Add a scenario under tests/ui/bdd/features/ "
                         f"(dashboard) or tests/board/ (serial-only) - see .claude/skills/hidfi-feature")


def test_every_firmware_command_is_modelled_by_the_simulated_board():
    sim = (paths.TESTS / "support" / "board_sim.py").read_text(encoding="utf-8")
    modelled = set(re.findall(r'c == "([a-z_0-9]+)"', sim)) | set(re.findall(r'"([a-z_0-9]+)"', sim))
    missing = [c for c in firmware.dispatch_commands() if c not in modelled]
    assert not missing, (f"tests/support/board_sim.py does not model {missing}, so the dashboard scenarios "
                         f"cannot exercise them. Model the reply exactly (tests/board/test_sim_contract.py checks it)")


# ---- the responsive matrix measures every sheet and overlay ----------------------------
# tests/support/responsive_run.py opens each one on all 500+ screens. One added to
# the dashboard but not to that list would never be measured anywhere.
def _dashboard_js():
    from support import dashboard
    return dashboard.extract_html()


def test_every_sheet_is_measured_on_every_screen():
    from support import responsive_run
    js = _dashboard_js()
    opened = " ".join(e for _, e in responsive_run.SHEET_STATES)
    # Sheets built inline in a handler, by title: each needs a state that reaches it.
    inline = {"Wake did not work": "sheet wake failed"}
    missing = []
    for m in re.finditer(r"function (\w+)\([^)]*\)\{", js):
        body = js[m.end():]
        nxt = re.search(r"\nfunction \w+\(", body)
        body = body[:nxt.start()] if nxt else body
        calls = re.findall(r"\bsheet\(\s*([^,]+),", body)
        if not calls or m.group(1) in ("sheet", "closeSheet") or m.group(1) + "(" in opened:
            continue
        if all(any(t in c for t in inline) for c in calls):
            continue                      # only inline sheets, checked by title below
        missing.append(m.group(1))
    names = {n for n, _ in responsive_run.SHEET_STATES}
    missing += [t for t, st in inline.items() if t in js and st not in names]
    assert not missing, (f"sheets the responsive matrix never opens: {missing} - add them to SHEET_STATES in "
                         f"tests/support/responsive_run.py")


def test_every_overlay_is_measured_on_every_screen():
    from support import responsive_run
    js = _dashboard_js()
    overlays = set(re.findall(r"\$\('(\w+)'\)\.classList\.add\('on'\)", js)) - {"sheet"}
    covered = " ".join(e for _, e, _ in responsive_run.OVERLAY_STATES)
    starters = {"boot": "bootStart(", "apnew": "apStart(", "asw": "aswOpen("}
    missing = sorted(o for o in overlays if starters.get(o, o) not in covered)
    assert not missing, (f"overlays the responsive matrix never shows: {missing} - add them to OVERLAY_STATES "
                         f"in tests/support/responsive_run.py")


def test_the_screen_viewer_matches_the_companion_copy():
    """watchScreen() lives in the dashboard and in companion/web/viewer.js, where
    the companion app's own browser tests run it. One copy edited without the
    other would test code the dashboard does not ship."""
    import re as _re
    js = _dashboard_js()
    src = (paths.REPO / "companion" / "web" / "viewer.js").read_text(encoding="utf-8")
    grab = lambda t: _re.search(r"^function watchScreen\(.*?^}", t, _re.S | _re.M)
    a, b = grab(js), grab(src)
    assert a and b, "watchScreen() missing from the dashboard or companion/web/viewer.js"
    assert a.group(0) == b.group(0), "watchScreen() in web_ui.h and companion/web/viewer.js differ - change both"


def test_every_board_action_matches_its_dashboard_shortcut():
    """{"cmd":"do","a":NAME} and the dashboard's shortcut tiles must press the same
    keys for the same thing on every OS. Each firmware ACTIONS row needs a dashboard
    SC row with the same label and the same three combos."""
    from support.board_sim import ACTIONS
    ui = paths.WEB_UI.read_text(encoding="utf-8") if hasattr(paths, "WEB_UI") else \
        (paths.TESTS.parent / "hid_fi" / "web_ui.h").read_text(encoding="utf-8")
    sc = ui[ui.index("const SC=["):ui.index("const SC_COL=")]
    rows = set(re.findall(r"\['([^']*)','([^']*)','([^']*)','([^']*)'\]", sc))
    assert len(ACTIONS) >= 80, f"the firmware table parsed to {len(ACTIONS)} rows"
    bad = [f"{name}: {row}" for name, row in ACTIONS.items() if tuple(row) not in rows]
    assert not bad, "board actions that differ from the dashboard's shortcut table:\n  " + "\n  ".join(bad)
    assert len(set(ACTIONS)) == len(ACTIONS)
    assert all(re.fullmatch(r"[a-z_]+", n) for n in ACTIONS), "action names are lower_snake words"


AGENT_FILES = ["AGENTS.md", ".claude/CLAUDE.md", ".github/copilot-instructions.md", "GEMINI.md"]


@pytest.mark.parametrize("name", AGENT_FILES)
def test_every_agent_instruction_file_leads_to_the_shared_brief(name):
    """Codex reads AGENTS.md, Copilot its own file, Claude CLAUDE.md, Gemini GEMINI.md.
    Each must lead to AGENTS.md and know how to run the Linux tier locally, or an
    agent on that tool works without the rules."""
    text = (paths.TESTS.parent / name).read_text(encoding="utf-8")
    if name != "AGENTS.md":
        assert "AGENTS.md" in text, f"{name} does not point to AGENTS.md"
    for route in ("tests/setup_linux.sh", "tests/docker/run.sh"):
        assert route in text, f"{name} does not give the Linux-tier route {route} - agents on Linux, WSL and macOS each need theirs"
    assert re.search(r"python tests[/\\]run\.py", text), f"{name} does not give the test command"


def test_the_local_linux_scripts_exist_and_run():
    import os
    for script in ("tests/docker/run.sh", "tests/docker/vm.sh", "tests/setup_linux.sh"):
        f = paths.TESTS.parent / script
        assert f.exists(), f"{script} is missing"
        # On Windows "bash" is usually the WSL launcher, which with no Linux
        # installed prints an install hint instead of checking anything. These are
        # macOS/Linux scripts; the jobs on those systems check them.
        if sys.platform == "win32":
            continue
        assert os.access(f, os.X_OK), f"{script} is not executable"
        r = subprocess.run(["bash", "-n", str(f)], capture_output=True, text=True)
        assert r.returncode == 0, f"{script}: {r.stderr}"


def test_every_linux_route_installs_what_ci_installs():
    """One package list (tests/setup_linux.sh) for WSL, Linux, cloud sandboxes, the
    Docker image and Copilot's setup. CI must not need anything it lacks, or a
    contributor's local run passes where CI fails."""
    root = paths.TESTS.parent
    script = (root / "tests" / "setup_linux.sh").read_text(encoding="utf-8")
    block = re.search(r"APT_PACKAGES=\(\n(.*?)\n\)", script, re.S).group(1)
    ours = set(" ".join(l.split("#")[0] for l in block.splitlines()).split())
    ci = (root / ".github" / "workflows" / "tests.yml").read_text(encoding="utf-8")
    ci_pkgs = set()
    for block in re.findall(r"apt-get install -y -qq --no-install-recommends \\\n\s*([^\n]+)", ci):
        ci_pkgs |= set(block.split())
    assert ci_pkgs, "could not find CI's apt-get install line"
    missing = ci_pkgs - ours
    assert not missing, f"CI installs {sorted(missing)} but tests/setup_linux.sh does not"
    assert "setup_linux.sh" in (root / "tests" / "docker" / "Dockerfile").read_text(encoding="utf-8")
    copilot = (root / ".github" / "workflows" / "copilot-setup-steps.yml").read_text(encoding="utf-8")
    assert "\n  copilot-setup-steps:" in copilot and "tests/setup_linux.sh" in copilot, \
        "Copilot only runs a job named exactly copilot-setup-steps"


def test_the_board_model_never_drives_playwright_from_a_thread():
    """A Playwright object belongs to its own thread. The model once closed sockets
    from threading.Timer threads; Playwright 1.64 stopped tolerating it and six
    reconnect scenarios failed. Delays go through later()/tick() instead."""
    lines = (paths.TESTS / "support" / "board_sim.py").read_text(encoding="utf-8").splitlines()
    src = "\n".join(l.split("#")[0] for l in lines)           # code, not the comment explaining why
    assert "threading.Timer" not in src and "Thread(" not in src, \
        "board_sim.py starts a thread - schedule it with self.later() instead"


def test_the_github_workflows_only_run_when_started_by_hand():
    """The owner asked for no runs (and no failure mails) on push: the local run is
    the gate. A push, pull-request or schedule trigger must not come back."""
    for wf in (paths.TESTS.parent / ".github" / "workflows").glob("*.yml"):
        text = wf.read_text(encoding="utf-8")
        block = re.search(r"^on:\s*\n((?:[ \t]+.*\n)+)", text, re.M)
        triggers = set(re.findall(r"^[ \t]{2}([a-z_]+):", block.group(1), re.M)) if block else set()
        # workflow_call starts nothing on its own: it lets a manual run call this one.
        assert "workflow_dispatch" in triggers and triggers <= {"workflow_dispatch", "workflow_call"}, \
            f"{wf.name} runs on {sorted(triggers)} - manual only"


def test_the_version_number_has_the_release_format():
    """vMAJOR.MINOR or vMAJOR.MINOR.PATCH (RELEASING.md). That FW_VERSION and the
    newest CHANGELOG entry agree is test_firmware_version_matches_changelog."""
    v = firmware.fw_version()
    assert re.fullmatch(r"hid_fi_v\d+\.\d+(\.\d+)?", v), f"{v} is not hid_fi_vMAJOR.MINOR(.PATCH)"
    # Test builds claiming a newer patch are "hid_fi_v" FW_SERIES "." N: a series
    # left behind at a release makes every update test offer an older version.
    s = re.search(r'#define\s+FW_SERIES\s+"([^"]+)"', firmware.ino_text())
    assert s and s.group(1) == firmware.fw_series(), \
        f"FW_SERIES {s and s.group(1)} is not the MAJOR.MINOR of {v}"


SCENARIO_TITLE = re.compile(r"^\s*(?:Scenario Outline|Scenario Template|Scenario|Example):\s*(.+?)\s*$", re.M)


def scenario_name_clashes(text):
    """Pairs of titles in one feature file that become the same pytest-bdd test."""
    from pytest_bdd.scenario import make_python_name
    seen, clashes = {}, []
    for title in SCENARIO_TITLE.findall(text):
        name = make_python_name(title)
        if name in seen:
            clashes.append((seen[name], title, name))
        seen[name] = title
    return clashes


def test_no_two_scenarios_in_a_feature_share_a_test_name():
    """pytest-bdd names each scenario's test from its title, punctuation and <params>
    dropped. Two titles that come out the same make one test function, and the later
    one silently replaces the earlier: a recovery outline titled like the window's
    layout outline once took 44 layout cases down to its own 10, with every run green.
    Read from the text: pytest-bdd's own parser keys scenarios by title, so it has
    already dropped an exact repeat."""
    pytest.importorskip("pytest_bdd", reason="pytest-bdd is installed with the ui tier")
    found = [f"{p.relative_to(paths.TESTS)}: {a!r} and {b!r} are both test_{n}"
             for p in sorted(paths.TESTS.rglob("*.feature"))
             for a, b, n in scenario_name_clashes(p.read_text(encoding="utf-8"))]
    assert not found, "\n".join(found)


def test_the_scenario_name_rule_sees_a_repeat():
    pytest.importorskip("pytest_bdd", reason="pytest-bdd is installed with the ui tier")
    text = ('Feature: f\n  Scenario Outline: "<state>" fits a <width> px window\n  Scenario: B\n'
            '  Scenario Outline: <state> fits a <width> px window!\n  Example: B\n  Scenario: C\n')
    assert [n for _, _, n in scenario_name_clashes(text)] == ["state_fits_a_width_px_window", "b"]


def test_a_serial_line_is_one_write():
    """println(text) is two writes, and the update worker logs from the other core:
    its line once landed between a reply and its "\\r\\n", joining them so the host
    parsed neither (3 of 1230 echo replies lost across six update checks, on hardware).
    A built line (JSON) goes out through serialLine(); ota.h, which runs on the
    worker, never uses println at all."""
    ino = paths.INO.read_text(encoding="utf-8")
    built = [f"hid_fi.ino:{ino.count(chr(10), 0, m.start()) + 1}: {m.group(0)}"
             for m in re.finditer(r"(?:COM_SERIAL|replySerial|recoverySerial)\s*(?:\.|->)\s*println\(\s*(?![\"')]|F\()[^;]*", ino)]
    ota = (paths.SKETCH / "ota.h").read_text(encoding="utf-8")
    worker = [f"ota.h:{ota.count(chr(10), 0, m.start()) + 1}" for m in re.finditer(r"\bprintln\s*\(", ota)]
    assert not built and not worker, "use serialLine() / one print with \\r\\n:\n" + "\n".join(built + worker)
    assert "void serialLine(Print& p, const String& line)" in ino and "p.write(" in ino


COUNT_USE = re.compile(r"\$([A-Za-z_]\w*)\.Count\b")


def ps_count_without_array(text):
    """Variables whose .Count is read but that are assigned something other than @(...)."""
    bad = []
    for name in sorted(set(COUNT_USE.findall(text))):
        for m in re.finditer(r"\$" + name + r"\s*=(?!=)\s*([^\n]*)", text):
            if not m.group(1).strip().startswith("@("):
                bad.append(f"line {text.count(chr(10), 0, m.start()) + 1}: ${name} = {m.group(1).strip()[:60]}")
    return bad


def test_powershell_counts_only_arrays():
    """Windows PowerShell 5.1 - what every Windows has - unwraps a one-item result to a
    single object, and a single PSCustomObject there has no .Count (PowerShell 7 gives
    it one, so every test passed). flash_esp.ps1 -Recover read one board in recovery
    mode as none on a real Windows 11. So a variable whose .Count is read is always
    assigned @(...)."""
    found = []
    for rel in ("flash_esp.ps1", "companion/package/install-windows.ps1"):
        found += [f"{rel} {b}" for b in ps_count_without_array((paths.REPO / rel).read_text(encoding="utf-8"))]
    assert not found, "wrap in @(...):\n" + "\n".join(found)


def test_the_powershell_count_rule_sees_the_bug():
    old = "$rec = if ($namedCom) { @() } else { @(Get-RecoveryLinks $ports) }\nif ($rec.Count -eq 1) { }\n"
    assert ps_count_without_array(old) and not ps_count_without_array(old.replace(
        "$rec = if ($namedCom) { @() } else { @(Get-RecoveryLinks $ports) }", "$rec = @(if (-not $namedCom) { Get-RecoveryLinks $ports })"))


def test_the_asking_socket_is_only_trusted_for_websocket_commands():
    """wsClientNum names the last browser that sent a command and is never cleared. A
    command that came over USB or HTTP still sees it, so reading it without checking
    the source once made "move now" skip a signed-in page and tell the owner fewer
    people were using the board than really were. Every read must sit behind a
    SRC_WS check that opens its block (a few lines up at most)."""
    src = paths.INO.read_text(encoding="utf-8")
    lines = src.splitlines()
    bad = []
    for n, line in enumerate(lines):
        if "wsClientNum" not in line or re.match(r"\s*(int|//)", line) or "wsClientNum = num" in line:
            continue
        near = " ".join(lines[max(0, n - 6):n + 1])   # the guarding if opens the block
        if "SRC_WS" not in near:
            bad.append(f"hid_fi.ino:{n + 1}: {line.strip()}")
    assert not bad, "the asking socket read without checking the command came over WebSocket:\n" + "\n".join(bad)


def test_no_tab_name_is_also_a_visible_element_id():
    """The tab lives in the URL hash (#pad, #keys...), and once the page settles the
    browser scrolls to the element whose id matches it. The trackpad was id="pad": every
    load scrolled the page under the network banner (D-10) and hid it. A hash target
    must be a hidden stand-in, like <i id="watch" hidden>, or not an id at all."""
    html = paths.WEB_UI.read_text(encoding="utf-8")
    views = set(re.findall(r"\{id:'([a-z]+)',", html)) | {"watch", "wall"}
    assert "pad" in views, "the tab list moved; this check must read it again"
    bad = [m.group(0) for m in re.finditer(r"<(\w+)[^>]*\bid=\"([a-z]+)\"[^>]*>", html)
           if m.group(2) in views and " hidden" not in m.group(0)]
    assert not bad, "an element the browser will scroll to when that tab opens:\n" + "\n".join(bad)


def test_no_style_rule_makes_the_browser_look_at_every_element():
    """`.talklog>*+*` - one short rule for one card - cost every tab switch 6 ms of 34 on a slow phone (2026-12-23): a
    sibling rule that ends in * is tried on every element of the page. Name the elements instead."""
    import re

    from support import dashboard
    css = re.sub(r"/\*.*?\*/", "", "".join(re.findall(r"<style.*?>(.*?)</style>", dashboard.extract_html(), re.S)), flags=re.S)
    bad = [sel.strip() for rule in re.findall(r"([^{}]+)\{", css) for sel in rule.split(",")
           if re.search(r"[+~]\s*\*\s*$", sel)]
    assert not bad, bad


def test_the_windows_vm_asks_for_memory_before_it_starts():
    """It was started with 7 GB in swap, right after the check had said no (2026-12-23): the script asks by itself."""
    sh = (paths.REPO / "companion/tests/windows/vm.sh").read_text(encoding="utf-8")
    room = sh[sh.index("memory_room() {"):sh.index("\nqemu() {")]
    assert "headroom.py" in room and "die" in room
    start = sh[sh.index("\nqemu() {"):]
    assert 0 < start.find("memory_room ") < start.find("-accel hvf"), "asked before QEMU starts"


def test_tests_that_run_commands_hold_none_that_could_do_harm():
    """A test of a refusal must be harmless when the refusal is broken: `mkfs /dev/nothing`, never `rm -rf ~` (2026-12-23).
    These files hand their commands to the engine that runs them; lists that are only judged are not among them."""
    import re
    harm = re.compile(r"rm\s+-\w*[rR]\w*\s+[\"']?(~|/|\$HOME)([\s\"'/*]|$)|Remove-Item\s+(~|C:\\|\$HOME|\$env:USERPROFILE)\S*\s+-Recurse|/dev/disk\d|/dev/sd[a-z]", re.I)
    for f in ("companion/crates/hidfi-stream/tests/talk.rs", "companion/tests/ask_e2e.py", "companion/tests/windows/recipe_check.py",
              "tests/board/test_ai_tab_hw.py"):
        bad = [l.strip() for l in (paths.REPO / f).read_text(encoding="utf-8").splitlines() if harm.search(l)]
        assert not bad, (f, bad)
    assert harm.search('run("rm -rf ~")') and harm.search("rm -rf /") and not harm.search("rm -rf ./x")


def test_a_test_that_opens_pages_closes_them():
    """Tests that ask the real AI to open something in the person's own browser take `own_tabs` (2026-12-23: 20 left open)."""
    import re
    src = (paths.REPO / "tests/board/test_ai_tab_hw.py").read_text(encoding="utf-8")
    for name, args, body in re.findall(r"^def (test_\w+)\(([^)]*)\):\n(.*?)(?=^\S|\Z)", src, re.S | re.M):
        if re.search(r"youtube|front_video|https?://(?!\{)", body):
            assert "own_tabs" in args, f"{name} opens pages and does not take own_tabs"


def test_memory_on_a_mac_is_asked_as_activity_monitor_counts_it():
    """`ps` leaves out what is compressed: it named Claude and Chrome while Finder held five times as much (2026-12-23)."""
    import re

    from support import dashboard
    macs = re.findall(r'mac:"((?:[^"\\]|\\.)*)"', dashboard.extract_html())
    assert len(macs) > 10
    bad = [c for c in macs if re.search(r"\bps\b.*(\brss\b|\s-m\b)", c)]
    assert not bad, bad


def test_the_windows_app_carries_its_runtime_and_tests_tidy_up():
    """companion/.cargo/config.toml was once overwritten to add the runner (2026-12-24): without crt-static the app does not
    start on a clean Windows; without the runner the tests leave their folders in the owner's temporary folder."""
    import tomllib
    c = tomllib.loads((paths.REPO / "companion/.cargo/config.toml").read_text(encoding="utf-8"))["target"]
    for t in ("x86_64-pc-windows-msvc", "aarch64-pc-windows-msvc"):
        assert "target-feature=+crt-static" in c[t]["rustflags"], t
    runner = paths.REPO / "companion" / c["cfg(unix)"]["runner"]
    assert runner.stat().st_mode & 0o111 or sys.platform == "win32", runner
