"""R9 (Windows part): the end markers through real Windows PowerShell 5.1 and cmd.exe in the
Win11 VM (companion/tests/windows/vm.sh up first). Needs HIDFI_WIN_VM_HOME."""
import base64, subprocess, sys, os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "agent")); import shell
VM = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "companion", "tests", "windows", "vm.sh")
env = dict(os.environ, HIDFI_WIN_VM_HOME="/Volumes/Extreme SSD/HIDFi-Windows")
def ssh(cmd):
    return subprocess.run([VM, "ssh", cmd], capture_output=True, text=True, env=env, timeout=120).stdout
print("default shell probe:", repr(ssh("echo %COMSPEC%").strip()[:60]))
ok = bad = 0
cases = [("powershell", "Write-Output hello", "hello", 0), ("powershell", "Get-Item C:\\nope -ErrorAction SilentlyContinue; cmd /c exit 3", "", 3),
         ("powershell", "1..3", "1\n2\n3", 0), ("powershell", "Get-Item C:\\nope -ErrorAction Stop", None, 1), ("powershell", "cmd /c exit 5; Write-Output after", "after", 5), ("powershell", "Write-Output '%d @@HF'", "%d @@HF", 0),
         ("powershell", "throw 'boom'", None, 1),
         ("cmd", "echo hello", "hello ", 0), ("cmd", "cmd /c exit 7", "", 7), ("cmd", "dir C:\\nope >nul 2>&1", "", 1), ("cmd", "ver >nul", "", 0)]
for flav, c, want, code in cases:
    tok = shell.token(); line = shell.wrap(c, tok, flav)
    if flav == "powershell":
        enc = base64.b64encode(line.encode("utf-16-le")).decode()
        out = ssh(f"powershell -NoProfile -EncodedCommand {enc}")
    else:   # through a real cmd.exe: PowerShell passes a single-quoted string through untouched
        ps = "cmd.exe /d /c '" + line.replace("'", "''") + "'"
        out = ssh("powershell -NoProfile -EncodedCommand " + base64.b64encode(ps.encode("utf-16-le")).decode())
    done, got, ex = shell.parse(out, tok)
    good = done and ex == code and (want is None or got == want)
    ok += good; bad += not good
    print("OK " if good else "BAD", flav, repr(c), "->", done, repr(got[:60]), ex)
print(f"{ok} ok, {bad} bad")
