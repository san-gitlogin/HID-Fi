"""Builds the dashboard's TASKS table (D-24, D-31) from this list, so every command is a JSON-escaped string.

    python3 tools/build_tasks.py        rewrites `const TASKS=[...]` in hid_fi/web_ui.h

Each task: its group (a tab), id, title, the argument it asks for, a danger sentence (asks twice), and one
command per OS. META gives each a one-line description in plain words and an icon from the dashboard's sprite.
The commands are checked on real systems by tests/macos/term_tasks.py, tests/docker/term_tasks.py and
companion/tests/windows/term_tasks.py; tests/support/task_library.py reads the table back.
"""
import json
import pathlib
import sys
ROOT = pathlib.Path(__file__).resolve().parent.parent
P = ROOT / "hid_fi" / "web_ui.h"
s = P.read_text(encoding="utf-8")
i = s.index("const TASKS=["); j = s.index("];", i) + 2
old = s[i:j]
# keep the verified commands exactly (read with the checkers' own reader)
sys.path.insert(0, str(ROOT / "tests"))
from support.task_library import tasks as _tasks
K = {t["id"]: {o: t[o] for o in ("mac", "windows", "linux")} for t in _tasks() if "mac" in t}
NF = "No file named like {a}"
T = [
 # ---- network
 ("Network", "ip", "My IP address", None, None, K["ip"]),
 ("Network", "pubip", "My public IP", None, None, {
   "mac": "curl -s --max-time 8 https://api.ipify.org && echo || echo 'No internet'",
   "windows": "try { Invoke-RestMethod -TimeoutSec 8 https://api.ipify.org } catch { 'No internet' }",
   "linux": "curl -s --max-time 8 https://api.ipify.org && echo || echo 'No internet'"}),
 ("Network", "ping", "Is the internet working", None, None, {
   "mac": "ping -c 3 -t 6 1.1.1.1 | tail -2 || echo 'No reply from the internet'",
   "windows": "$r=Test-Connection 1.1.1.1 -Count 3 -ErrorAction SilentlyContinue; if($r){'Average {0:N0} ms' -f ($r | Measure-Object ResponseTime -Average).Average}else{'No reply from the internet'}",
   "linux": "ping -c 3 -W 2 1.1.1.1 | tail -2 || echo 'No reply from the internet'"}),
 ("Network", "wifi", "Wi-Fi", None, None, {
   "mac": "networksetup -getairportpower en0; ipconfig getsummary en0 | awk -F' : ' '/ SSID|RSSI/{print}' | head -3",
   "windows": "$w=netsh wlan show interfaces 2>&1 | Select-String 'State|SSID|Signal|Receive rate'; if($w){$w}else{'No Wi-Fi on this computer'}; $global:LASTEXITCODE=0",
   "linux": "nmcli -t -f active,ssid,signal dev wifi 2>/dev/null | grep '^yes' || echo 'No Wi-Fi information (nmcli)'"}),
 ("Network", "dns", "DNS servers", None, None, {
   "mac": "scutil --dns | awk '/nameserver\\[/{print $3}' | sort -u",
   "windows": "Get-DnsClientServerAddress -AddressFamily IPv4 | ?{$_.ServerAddresses} | ft InterfaceAlias,ServerAddresses -AutoSize",
   "linux": "resolvectl dns 2>/dev/null || grep nameserver /etc/resolv.conf"}),
 ("Network", "ports", "Programs listening on the network", None, None, {
   "mac": "lsof -nP -iTCP -sTCP:LISTEN 2>/dev/null | awk 'NR==1||!s[$1$9]++' | head -20 | grep . || echo 'Nothing is listening'",
   "windows": "Get-NetTCPConnection -State Listen | sort LocalPort -Unique | select -First 20 LocalPort,@{n='Program';e={(Get-Process -Id $_.OwningProcess -ErrorAction SilentlyContinue).ProcessName}} | ft -AutoSize",
   "linux": "ss -ltnp 2>/dev/null | tail -n +2 | head -20 | grep . || echo 'Nothing is listening (or ss is not installed)'"}),
 ("Network", "whoport", "Who is using a port", "Port number, e.g. 8080", None, {
   "mac": "lsof -nP -i :{a} 2>/dev/null | head -10 | grep . || echo 'Nothing is using port {a}'",
   "windows": "$c=Get-NetTCPConnection -LocalPort {a} -ErrorAction SilentlyContinue; if($c){$c | %{Get-Process -Id $_.OwningProcess} | select -Unique Id,ProcessName | ft -AutoSize}else{'Nothing is using port {a}'}",
   "linux": "ss -ltnp 'sport = :{a}' 2>/dev/null | tail -n +2 | grep . || echo 'Nothing is using port {a}'"}),
 # ---- system
 ("System", "osinfo", "Which system is this", None, None, {
   "mac": "sw_vers; uname -m",
   "windows": "Get-CimInstance Win32_OperatingSystem | ft Caption,Version,OSArchitecture -AutoSize",
   "linux": "grep -E '^(NAME|VERSION)=' /etc/os-release; uname -r"}),
 ("System", "cpu", "Processor", None, None, {
   "mac": "sysctl -n machdep.cpu.brand_string; echo \"$(sysctl -n hw.ncpu) cores\"",
   "windows": "Get-CimInstance Win32_Processor | ft Name,NumberOfCores,NumberOfLogicalProcessors -AutoSize",
   "linux": "lscpu | grep -E 'Model name|^CPU\\(s\\)'"}),
 ("System", "memory", "Memory in use", None, None, {
   "mac": "top -l 1 -n 0 | grep PhysMem",
   "windows": "$o=Get-CimInstance Win32_OperatingSystem; 'Free {0:N1} GB of {1:N1} GB' -f ($o.FreePhysicalMemory/1MB),($o.TotalVisibleMemorySize/1MB)",
   "linux": "free -h"}),
 ("System", "busy", "What is slowing it down", None, None, K["busy"]),
 ("System", "memhogs", "What uses the most memory", None, None, {
   "mac": "ps -Aceo pid,pmem,comm -m | head -12",
   "windows": "Get-Process | sort WS -Descending | select -First 12 Id,ProcessName,@{n='MB';e={[math]::Round($_.WS/1MB)}} | ft -AutoSize",
   "linux": "ps -eo pid,pmem,comm --sort=-rss | head -12"}),
 ("System", "uptime", "Time since restart", None, None, K["uptime"]),
 ("System", "users", "Who is signed in", None, None, {
   "mac": "who | grep . || echo \"$(whoami) (no login sessions)\"", "windows": "query user 2>$null; if (-not $?) { whoami }",
   "linux": "who | grep . || echo \"$(whoami) (no login sessions)\""}),
 ("System", "time", "Date and time", None, None, {
   "mac": "date", "windows": "Get-Date", "linux": "date"}),
 # ---- storage
 ("Storage", "disk", "Disk space", None, None, K["disk"]),
 ("Storage", "drives", "All drives", None, None, {
   "mac": "df -h | grep -E '^/dev/'",
   "windows": "Get-CimInstance Win32_LogicalDisk | ft DeviceID,VolumeName,@{n='Size GB';e={[math]::Round($_.Size/1GB)}},@{n='Free GB';e={[math]::Round($_.FreeSpace/1GB)}} -AutoSize",
   "linux": "lsblk -o NAME,SIZE,TYPE,MOUNTPOINT"}),
 ("Storage", "downloads", "Biggest downloads", None, None, K["downloads"]),
 ("Storage", "desktop", "Biggest things on the Desktop", None, None, {
   "mac": "du -sh ~/Desktop/* 2>/dev/null | sort -rh | head -10 | grep . || echo 'The Desktop is empty'",
   "windows": "$f=gci $env:USERPROFILE\\Desktop | sort Length -Descending | select -First 10 Name,@{n='MB';e={[math]::Round($_.Length/1MB,1)}}; if($f){$f | ft -AutoSize}else{'The Desktop is empty'}",
   "linux": "du -sh ~/Desktop/* 2>/dev/null | sort -rh | head -10 | grep . || echo 'The Desktop is empty'"}),
 ("Storage", "find", "Find a file", "Part of the file name", None, K["find"]),
 ("Storage", "recent", "Newest downloads", None, None, {
   "mac": "ls -t ~/Downloads 2>/dev/null | head -10 | grep . || echo 'Downloads is empty'",
   "windows": "$f=gci $env:USERPROFILE\\Downloads | sort LastWriteTime -Descending | select -First 10 Name,LastWriteTime; if($f){$f | ft -AutoSize}else{'Downloads is empty'}",
   "linux": "ls -t ~/Downloads 2>/dev/null | head -10 | grep . || echo 'Downloads is empty'"}),
 ("Storage", "trash", "Empty the trash", None, "Everything in the trash is deleted for good.", K["trash"]),
 # ---- apps & services
 ("Apps", "quit", "Quit an app", "App name, as the computer shows it", None, dict(K["quit"], mac=
   "[ \"$(osascript -e 'application \"{a}\" is running' 2>/dev/null)\" = true ] && osascript -e 'quit app \"{a}\"' && echo 'Asked {a} to quit' || { echo 'No app named {a} is running'; exit 1; }")),
 ("Apps", "forcequit", "Force an app to close", "App name, as the computer shows it",
  "Unsaved work in that app is lost.", {
   "mac": "pkill -9 -x '{a}' && echo 'Closed {a}' || { echo 'No app named {a} is running'; exit 1; }",
   "windows": "$p=Get-Process -Name '{a}' -ErrorAction SilentlyContinue; if($p){$p | Stop-Process -Force; 'Closed {a}'}else{'No app named {a} is running'; exit 1}",
   "linux": "pkill -9 -x \"$(printf %.15s '{a}')\" && echo 'Closed {a}' || { echo 'No app named {a} is running'; exit 1; }"}),
 ("Apps", "startup", "Apps that start with the computer", None, None, {
   "mac": "osascript -e 'tell application \"System Events\" to get the name of every login item' 2>&1",
   "windows": "Get-CimInstance Win32_StartupCommand | ft Name,Location -AutoSize",
   "linux": "ls ~/.config/autostart 2>/dev/null | grep . || echo 'No apps start with the computer'"}),
 ("Apps", "services", "Services running", None, None, {
   "mac": "launchctl list | awk 'NR>1 && $1!=\"-\"{print $3}' | head -25",
   "windows": "Get-Service | ?{$_.Status -eq 'Running'} | select -First 25 Name,DisplayName | ft -AutoSize",
   "linux": "systemctl list-units --type=service --state=running --no-pager 2>/dev/null | head -25 | grep . || echo 'No service list here (no systemd)'"}),
 ("Apps", "svc", "Is a service running", "Service name", None, {
   "mac": "launchctl list | grep -i '{a}' | grep . || echo 'No service named like {a}'",
   "windows": "$s=Get-Service -Name '*{a}*' -ErrorAction SilentlyContinue; if($s){$s | ft Name,Status,StartType -AutoSize}else{'No service named like {a}'}",
   "linux": "systemctl status '{a}' --no-pager 2>&1 | head -8"}),
 # ---- screen, sound, power
 ("Screen & power", "display", "Screen and resolution", None, None, {
   "mac": "system_profiler SPDisplaysDataType 2>/dev/null | grep -E 'Resolution|Display Type|Main Display' | sed 's/^ *//'",
   "windows": "try { Add-Type -AssemblyName System.Windows.Forms; $s=[System.Windows.Forms.Screen]::AllScreens } catch { $s=$null }; if($s){$s | ft DeviceName,@{n='Size';e={'{0}x{1}' -f $_.Bounds.Width,$_.Bounds.Height}},Primary -AutoSize}else{$v=Get-CimInstance Win32_VideoController | ?{$_.CurrentHorizontalResolution}; if($v){$v | ft Name,CurrentHorizontalResolution,CurrentVerticalResolution -AutoSize}else{'No screen information here'}}",
   "linux": "xrandr --current 2>/dev/null | grep '\\*' || echo 'No display information here'"}),
 ("Screen & power", "volume", "Volume level", None, None, {
   "mac": "echo \"Volume $(osascript -e 'output volume of (get volume settings)')%\"",
   "windows": "'Windows has no command for the level - use Volume up and down below'",
   "linux": "v=$(pactl get-sink-volume @DEFAULT_SINK@ 2>/dev/null | head -1); [ -n \"$v\" ] || v=$(amixer get Master 2>/dev/null | tail -1); echo \"${v:-No sound system found (pactl, amixer)}\""}),
 ("Screen & power", "batt", "Battery", None, None, K["batt"]),
 ("Screen & power", "lock", "Lock the computer", None, None, K["lock"]),
 ("Screen & power", "sleep", "Put it to sleep", None, "The computer sleeps now.", {
   "mac": "pmset sleepnow", "windows": "rundll32.exe powrprof.dll,SetSuspendState 0,1,0", "linux": "systemctl suspend"}),
 ("Screen & power", "restart", "Restart", None, "Everything open closes; unsaved work may be lost.", {
   "mac": "osascript -e 'tell application \"System Events\" to restart'", "windows": "Restart-Computer -Force", "linux": "systemctl reboot"}),
 ("Screen & power", "shutdown", "Shut down", None, "Everything open closes; unsaved work may be lost.", {
   "mac": "osascript -e 'tell application \"System Events\" to shut down'", "windows": "Stop-Computer -Force", "linux": "systemctl poweroff"}),
 # ---- updates & clipboard
 ("Updates", "updates", "Updates", None, None, {
   "mac": "softwareupdate -l 2>&1 | tail -8",
   "windows": "Get-HotFix | sort InstalledOn -Descending | select -First 6 HotFixID,Description,InstalledOn | ft -AutoSize",
   "linux": "apt list --upgradable 2>/dev/null | head -15 || dnf -q check-update 2>/dev/null | head -15"}),
 ("Updates", "clip", "What is on the clipboard", None, None, {
   "mac": "pbpaste | head -20 | grep . || echo 'The clipboard is empty'",
   "windows": "$c=Get-Clipboard; if($c){$c | select -First 20}else{'The clipboard is empty'}",
   "linux": "(xclip -o -selection clipboard 2>/dev/null || wl-paste 2>/dev/null) | head -20 | grep . || echo 'The clipboard is empty, or no clipboard tool (xclip, wl-paste)'"}),
]

# One line each, in plain words: what the person gets. The icon is a symbol in the dashboard's sprite.
META = {
 "ip": ("This computer's address on your network", "wifi"),
 "pubip": ("Your address as the internet sees it", "wifi"),
 "ping": ("Checks that the internet answers, and how fast", "bolt"),
 "wifi": ("Network name and signal strength", "wifi"),
 "dns": ("Which servers turn names into addresses", "search"),
 "ports": ("Apps waiting for connections", "devices"),
 "whoport": ("Which app holds a port, such as 8080", "devices"),
 "osinfo": ("Name and version of the system", "info"),
 "cpu": ("Processor model and cores", "cpu"),
 "memory": ("How much memory is used, and how much is free", "layers"),
 "busy": ("The apps using the most processor right now", "cpu"),
 "memhogs": ("The apps using the most memory", "layers"),
 "uptime": ("How long since it was last started", "clock"),
 "users": ("Who is signed in right now", "devices"),
 "time": ("The computer's date, time and time zone", "clock"),
 "disk": ("Free space on the main disk", "save"),
 "drives": ("Every disk, and how full each one is", "save"),
 "downloads": ("The largest files in Downloads", "down"),
 "desktop": ("The largest things on the Desktop", "grid"),
 "find": ("Search for a file by part of its name", "search"),
 "recent": ("The latest files in Downloads", "down"),
 "trash": ("Deletes everything in the trash, for good", "trash"),
 "quit": ("Closes an app by its name", "x"),
 "forcequit": ("Closes an app that stopped answering - unsaved work is lost", "x"),
 "startup": ("Apps that open when the computer starts", "power"),
 "services": ("Background services that are running", "layers"),
 "svc": ("Checks whether one service is running", "check"),
 "display": ("Screens connected, and their resolution", "monitor"),
 "volume": ("The current sound level", "vol"),
 "batt": ("Charge level, and whether it is charging", "bolt"),
 "lock": ("Locks the screen at once", "lock"),
 "sleep": ("Puts the computer to sleep", "sundim"),
 "restart": ("Restarts the computer", "refresh"),
 "shutdown": ("Turns the computer off", "power"),
 "updates": ("Updates waiting to be installed", "refresh"),
 "clip": ("What is copied right now", "copy"),
 "vol_up": ("The board presses the key - no terminal", "vol"),
 "vol_down": ("The board presses the key - no terminal", "vol"),
 "mute": ("The board presses the key - no terminal", "volx"),
 "play": ("The board presses the key - no terminal", "play"),
 "next": ("The board presses the key - no terminal", "next"),
 "bright_up": ("The board presses the key - no terminal", "sun"),
 "bright_down": ("The board presses the key - no terminal", "sundim"),
}
KEYS = [("vol_up", "Volume up", "volume_up"), ("vol_down", "Volume down", "volume_down"), ("mute", "Mute", "mute"),
        ("play", "Play / pause", "play_pause"), ("next", "Next track", "next"),
        ("bright_up", "Brighter screen", "brightness_up"), ("bright_down", "Dimmer screen", "brightness_down")]
out = ["const TASKS=["]
for c, tid, title, arg, danger, cmds in T:
    d, ic = META[tid]
    parts = [f"id:{json.dumps(tid)}", f"c:{json.dumps(c)}", f"t:{json.dumps(title)}", f"d:{json.dumps(d)}", f"i:{json.dumps(ic)}"]
    if arg: parts.append(f"arg:{json.dumps(arg)}")
    if danger: parts.append(f"danger:{json.dumps(danger)}")
    for o in ("mac", "windows", "linux"):
        parts.append(f"\n   {o}:{json.dumps(cmds[o], ensure_ascii=False)}")
    out.append("  {" + ",".join(parts) + "},")
for tid, title, key in KEYS:                 # the board's own keys: no terminal at all
    d, ic = META[tid]
    out.append("  {" + f"id:{json.dumps(tid)},c:\"Board keys\",t:{json.dumps(title)},d:{json.dumps(d)},i:{json.dumps(ic)},key:{json.dumps(key)}" + "},")
out.append("];")
new = "\n".join(out)
s = s[:i] + new + s[j:]
P.write_text(s, encoding="utf-8")
print(len(T), "terminal tasks,", len(KEYS), "board keys")
