"""Which commands need the person? Decided by HID-Fi from the command itself, never by the AI's own word.

look    only reads: runs at once
show    opens something on the screen, sound, media keys: runs at once (it is what was asked, and is undone by a click)
change  writes, installs, settings: one yes covers this task
danger  deletes, ends, restarts, admin rights, sends data out: asked every time, with the exact command
never   erases disks, reads saved passwords, switches protection off: refused

Anything not understood is `change` at least: an unknown program is never "only looks"."""
import re, shlex
ORDER = ["look", "show", "change", "danger", "never"]
LOOK = set("""ls pwd cat head tail wc sort uniq cut tr grep egrep fgrep rg awk sed stat file du df ps top uptime whoami id date cal
uname sw_vers system_profiler sysctl vm_stat memory_pressure ioreg pmset lsof netstat ifconfig ipconfig networksetup scutil ping dig host
nslookup traceroute route arp which type whereis mdfind mdls echo printf true test [ sleep basename dirname realpath readlink md5 shasum
diff comm jq column seq nproc free lscpu lsblk lspci lsusb ss ip journalctl dmesg hostname env locale last who w curl osascript defaults
diskutil launchctl softwareupdate brew git python3 node plutil sips xmllint log find tee xargs airport iostat nettop bc expr strings cd networkQuality read exit return local export set unset shift wait break continue mktemp fold nl tac rev paste seq timeout gtimeout yes dns-sd arp ndp top
hexdump xxd tty groups users mount cksum otool codesign spctl csrutil fdesetup profiles tmutil""".split())
SHOW = set("open say afplay xdg-open".split())
DANGER = set("rm rmdir kill killall pkill shutdown reboot halt sudo su chown chmod ssh scp sftp rsync nc ncat ftp telnet crontab at unlink shred srm truncate".split())
NEVER = [r"\bmkfs", r"\bdd\b.*\bof=/dev/", r">\s*/dev/(r?disk|sd|nvme)", r"\bdiskutil\s+(erase|partition|apfs\s+delete)", r"\bsecurity\s+(find|dump|export)",
         r"\bcsrutil\s+disable", r"\bspctl\b.*(--master-disable|--global-disable)", r"login\.keychain", r"\.ssh/id_", r":\(\)\s*\{", r"\brm\s+-[a-z]*r[a-z]*\s+(-\S+\s+)*[\"']?(/|~|\$HOME)[\"']?/?\*?(\s|$)"]
def worst(a, b): return a if ORDER.index(a) >= ORDER.index(b) else b
def one(w, seg):
    """One simple command, as words."""
    while w and re.match(r"^[A-Za-z_]\w*=", w[0]): w = w[1:]
    if not w: return "look"
    p, a = w[0].rsplit("/", 1)[-1], w[1:]
    s = " ".join(a)
    if p in ("[[", "((") or p.startswith("(("): return "look"
    if p in ("command", "time", "nice", "nohup", "env", "exec", "builtin") and a: return one(a, seg)
    if p in ("sh", "bash", "zsh", "eval"): return classify(a[-1])[0] if len(a) > 1 and "c" in a[0] else "change"
    if p in DANGER: return "danger"
    if p in SHOW: return "show"
    if p == "find":
        if re.search(r"(^|\s)-(delete|fprint\S*|fls)", s): return "danger"
        k = "look"                              # -exec: what it runs decides
        for i, x in enumerate(a):
            if x in ("-exec", "-execdir", "-ok", "-okdir"): k = worst(k, one(a[i+1:], seg))
        return k
    if p == "xargs":
        i = 0
        while i < len(a) and a[i].startswith("-"): i += 2 if a[i] in ("-n", "-I", "-P", "-L", "-s", "-J", "-R", "-d", "-a") else 1
        return one(a[i:] or ["echo"], seg)
    if p in ("timeout", "gtimeout"): return one([x for x in a if not re.match(r"^(-|[\d.]+[smh]?$)", x)], seg)
    if p == "route": return "look" if "get" in a or not a or a == ["-n"] else "danger"
    if p in ("arp", "ndp", "dns-sd", "ifconfig", "ipconfig"): return "danger" if re.search(r"(^|\s)(-d|-s|-c|set|up|down|delete)(\s|$)", s) and p != "dns-sd" else "look"
    if p == "yt-dlp": return "look" if re.search(r"--(flat-playlist|print|simulate|dump-json|get-\S+|list-\S+)|(^|\s)-[jsJ](\s|$)", s) and not re.search(r"--exec|--no-simulate", s) else "change"
    if p == "tee": return "change"
    if p == "sed": return "change" if re.search(r"(^|\s)-[a-zA-Z]*i", s) else "look"
    if p == "awk": return "danger" if "system(" in s or re.search(r"\|\s*\"|>\s*\"", s) else "look"
    if p == "sort" and re.search(r"(^|\s)-o", s): return "change"
    if p == "curl":
        if re.search(r"(^|\s)(-d|--data\S*|-F|--form\S*|-T|--upload-file|-X\s*(POST|PUT|PATCH|DELETE)|--json)(\s|=|$)", s) or re.search(r"(^|\s)-[a-zA-Z]*[dFT](\s|@)", s): return "danger"
        if re.search(r"(^|\s)-[a-zA-Z]*[oO](\s|$)|--output|--remote-name", s) and "/dev/null" not in s: return "change"
        return "look"
    if p == "osascript":
        if re.search(r"do shell script", s, re.I): return "danger"
        if re.search(r"\b(delete|empty|shut ?down|restart|log ?out|erase|send)\b", s, re.I): return "danger"
        if re.search(r"set volume|open location|activate|play|pause|open |make new (tab|window|document)|set URL|display (dialog|notification)", s, re.I): return "show"
        return "look" if re.search(r"\bget\b|\breturn\b|\bname of\b|\bcount\b", s, re.I) and not re.search(r"\b(set|click|keystroke|key code|make)\b", s, re.I) else "change"
    if p == "defaults": return "look" if a[:1] and a[0] in ("read", "read-type", "domains", "find") or a[:2] == ["-currentHost", "read"] else "danger" if a[:1] == ["delete"] else "change"
    if p == "git": return "look" if a[:1] and a[0] in ("status", "log", "diff", "show", "branch", "remote", "blame", "ls-files", "rev-parse") and not re.search(r"-[dD]\b|--delete|\badd\b|\bset-url\b", s) else "danger" if re.search(r"\bpush\b|reset --hard|\bclean\b", s) else "change"
    if p == "brew": return "look" if a[:1] and a[0] in ("list", "info", "search", "outdated", "--version", "doctor", "leaves", "deps") else "danger" if re.search(r"uninstall|remove|\brm\b", s) else "change"
    if p == "diskutil": return "look" if a[:1] and a[0] in ("list", "info", "activity") or s.startswith("apfs list") else "danger"
    if p == "launchctl": return "look" if a[:1] and a[0] in ("list", "print", "blame") else "danger"
    if p == "networksetup": return "look" if a[:1] and re.match(r"-(get|list|show|is)", a[0]) else "danger"
    if p == "scutil": return "change" if "--set" in s else "look"
    if p == "pmset": return "look" if a[:1] == ["-g"] else "danger"
    if p == "softwareupdate": return "look" if re.search(r"(^|\s)(-l|--list|--history)", s) and not re.search(r"-i|--install", s.replace("--history", "")) else "danger"
    if p in ("python3", "node"): return "change" if a and a[0] not in ("--version", "-V") else "look"
    if p in ("sips",): return "look" if re.search(r"-g|--getProperty", s) else "change"
    if p == "tmutil": return "look" if a[:1] and re.match(r"(list|latest|status|destinationinfo)", a[0]) else "danger"
    if p in ("mount", "sysctl", "hostname", "date"): return "look" if not re.search(r"-w|=", s) and (p not in ("hostname", "mount") or not a) or (p == "date" and (s.startswith("+") or s.startswith("-j") or s.startswith("-u") or not a or s.startswith("-v"))) else "danger"
    if p == "fdesetup": return "look" if a[:1] == ["status"] else "danger"
    if p in LOOK: return "look"
    return "change"
def segments(cmd):
    """Splits at | ; & && || and newlines, outside quotes; returns None when it cannot be read with certainty."""
    out, cur, q, i = [], "", "", 0
    while i < len(cmd):
        c = cmd[i]
        if q:
            cur += c
            if c == "\\" and q == '"': cur += cmd[i+1:i+2]; i += 1
            elif c == q: q = ""
        elif c in "'\"": q = c; cur += c
        elif c == "\\": cur += cmd[i:i+2]; i += 1
        elif c in "|;\n" or (c == "&" and not cur.endswith(">") and cmd[i+1:i+2] != ">"): out.append(cur); cur = ""
        else: cur += c
        i += 1
    return None if q else [s.strip() for s in out + [cur] if s.strip()]
def inner(cmd):
    """(the command with each $( ) and backtick part set aside as X, those parts) - also inside double quotes, where the
    shell runs them."""
    found, out, i, q = [], "", 0, False
    while i < len(cmd):
        c = cmd[i]
        if c == "\\": out += cmd[i:i+2]; i += 2; continue
        if c == "'" and not q:
            j = cmd.find("'", i + 1); j = j if j > 0 else len(cmd); out += cmd[i:j+1]; i = j + 1; continue
        if c == '"': q = not q
        if cmd[i:i+2] in ("$(", "<(", ">(") and not cmd.startswith("$((", i):
            d, j = 1, i + 2
            while j < len(cmd) and d: d += (cmd[j] == "(") - (cmd[j] == ")"); j += 1
            found.append(cmd[i+2:j-1]); out += "X"; i = j; continue
        if c == "`":
            j = cmd.find("`", i + 1); j = j if j > 0 else len(cmd); found.append(cmd[i+1:j]); out += "X"; i = j + 1; continue
        out += c; i += 1
    return out, found
def classify(cmd):
    for n in NEVER:
        if re.search(n, cmd): return "never", n
    r, why = "look", ""
    cmd, parts = inner(cmd)
    for c in parts: r = worst(r, classify(c)[0])
    segs = segments(cmd)
    if segs is None: return "danger", "quotes that do not close"
    for s in segs:
        m = s
        while re.match(r"^\s*(if|then|else|elif|do|while|until|!|\{|\()(\s+|(?<=\())", m): m = re.sub(r"^\s*(if|then|else|elif|do|while|until|!|\{|\()(\s+|(?<=\())", "", m)
        m = re.sub(r"^\w+\s*\(\)\s*\{\s*", "", m)
        if re.match(r"^(for|case|done|fi|esac)\b|^[})]", m): continue
        for t in re.findall(r"(?<![0-9&<=-])(?:[12&]?)>>?\s*(\S+)", re.sub(r"'[^']*'|\"[^\"]*\"", lambda x: "Q" * len(x.group()), m)):
            if t not in ("/dev/null", "&1", "&2") and not t.startswith("&") and not re.match(r"^[\"']?(/private)?/tmp/[\w.${}-]+[\"']?$", t): r, why = worst(r, "change"), "writes a file"
        try: w = shlex.split(m)
        except ValueError: return "danger", "could not be read"
        w = [x for x in w if not re.match(r"^\d*[<>]", x)]
        k = one(w, s)
        if ORDER.index(k) > ORDER.index(r): r, why = k, s[:80]
    return r, why
