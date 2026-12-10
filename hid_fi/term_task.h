// term_task.h - a terminal task for the phone: the board opens a terminal on the computer, types one command
// and brings its output and exit code back down the same USB cable (D-24, docs/TERMINAL_TASKS.md).
//
// Nothing is installed on the computer. The command is typed inside a wrapper that sends what it prints to the
// board's own USB serial port - the agent link's (D-20), which the board knows by its serial number:
//   macOS/Linux:  { printf 'HIDFI-OUT <tok>\n'; ( zshexit_functions=(); <line> ) 2>&1; printf 'HIDFI-END <tok> %d\n' $?; } | tee <port>
//   Windows:      PowerShell opens the COM port whose device is this board, writes the same three parts.
// The person sees every keystroke and every line of output in the terminal too (tee) - nothing is hidden.
//
// <tok> is 16 random hex digits made for this task alone. Lines on the link count only between
// "HIDFI-OUT <tok>" and "HIDFI-END <tok> <code>" of the task that is running: a program on the computer cannot
// put text on the phone outside a task the phone asked for, and nothing that arrives this way is ever executed -
// it is shown, and capped (TERM_MAX_LINES / TERM_MAX_BYTES). One task at a time; term_stop types Ctrl+C.
#pragma once

#define TERM_LINE_MAX    1500     // the command itself (an Ask carries its instruction, D-27)
#define TERM_MAX_LINES   400      // lines passed on to phones; more are counted, not sent
#define TERM_MAX_BYTES   16000
#define TERM_TIMEOUT_MS  (120UL * 1000UL)

struct TermTask {
    bool     active = false;
    bool     started = false;     // "HIDFI-OUT <tok>" arrived: the computer is running it
    char     tok[17] = {0};
    String   title;
    uint32_t at = 0, lastAt = 0, timeoutMs = TERM_TIMEOUT_MS;
    uint16_t lines = 0;
    uint32_t bytes = 0;
    bool     truncated = false;
};
TermTask term;

static void termEvent(const char* phase, const char* key = nullptr, const String* val = nullptr, int code = 0,
                      bool withCode = false) {
    JsonDocument d;
    d["event"] = "term"; d["phase"] = phase; d["title"] = term.title;
    if (key && val) d[key] = *val;
    if (withCode) d["code"] = code;
    if (!strcmp(phase, "done") || !strcmp(phase, "timeout") || !strcmp(phase, "stopped")) {
        d["lines"] = term.lines; d["truncated"] = term.truncated;
        d["ms"] = millis() - term.at;
    }
    broadcastJson(d);
}

static void termEnd(const char* phase, int code = 0, bool withCode = false) {
    termEvent(phase, nullptr, nullptr, code, withCode);
    term.active = false; term.started = false; term.tok[0] = 0;
}

// The wrapper the board types, for the computer's OS. The port is found by this board's USB serial number.
static String termWrapped(const char* line, HostOS os) {
    String sn = USB.serialNumber();
    String t = term.tok;
    if (os == OS_WINDOWS) {
        // The COM port whose USB device is this board (its serial number is the parent's instance id).
        return String("$hf=(Get-PnpDevice -Class Ports -PresentOnly | ?{(Get-PnpDeviceProperty -InstanceId $_.InstanceId "
                      "-KeyName DEVPKEY_Device_Parent).Data -like '*") + sn + "' } | %{ [regex]::Match($_.FriendlyName,'COM\\d+').Value } "
               "| select -First 1); $hp=New-Object IO.Ports.SerialPort $hf,115200; $hp.DtrEnable=$true; $hp.Open(); "
               "$hp.WriteLine('HIDFI-OUT " + t + "'); $global:LASTEXITCODE=0; $hok=$true; "
               "try { & { " + line + " } 2>&1 | Out-String -Stream | %{ $_; $hp.WriteLine($_) }; $hok=$? } catch { $_; $hp.WriteLine(\"$_\"); $hok=$false }; "
               "$hc=if ($LASTEXITCODE) { $LASTEXITCODE } elseif ($hok) { 0 } else { 1 }; "
               "$hp.WriteLine(\"HIDFI-END " + t + " $hc\"); $hp.Close()";
    }
    String port = os == OS_MAC ? String("/dev/cu.usbmodem") + sn + "*" : String("/dev/serial/by-id/*") + sn + "*";
    // zshexit_functions=(): macOS Terminal's zsh saves the session and rewrites the history files on every shell
    // exit - the task's subshell too, printing "Saving session..." into the output (the v4.6 e2e run). bash takes
    // the assignment as an unused array.
    return String("{ printf 'HIDFI-OUT ") + t + "\\n'; ( zshexit_functions=(); " + line + " ) 2>&1; printf 'HIDFI-END " + t +
           " %d\\n' $?; } | tee $(ls " + port + " 2>/dev/null | head -1)";
}

// A new terminal window on the computer, so the command never lands in something already running there.
static void termOpen(HostOS os) {
    if (os == OS_MAC) {
        openApp("Terminal", os);
        delay(1200);
        pressKeyCombo("GUI+N");                 // a fresh window even when Terminal was open
        delay(900);
    } else if (os == OS_WINDOWS) {
        runLine("powershell", os);
        delay(1800);
    } else {
        pressKeyCombo("CTRL+ALT+T");            // GNOME, KDE and most desktops
        delay(1500);
    }
}

void handleTermRun(const JsonDocument& inDoc) {
    if (!needHid()) return;
    const char* line = inDoc["line"] | "";
    StaticJsonDocument<320> d;
    d["reply"] = "term_run";
    HostOS os = osFromDoc(inDoc);
    if (!line[0] || strlen(line) > TERM_LINE_MAX) {
        d["status"] = "error"; d["error"] = "bad_line";
        d["message"] = "Give the command in line (up to 1500 characters)";
    } else if (strchr(line, '\n') || strchr(line, '\r')) {
        d["status"] = "error"; d["error"] = "bad_line"; d["message"] = "One line only";
    } else if (inDoc["dry"] | false) {
        // What would be typed, typed nowhere: no task, no keys (tests; showing the person the exact text).
        if (os == OS_UNKNOWN) { d["status"] = "error"; d["error"] = "os_unknown"; d["message"] = "Which computer is this? Choose it in Settings > Computer"; sendJson(d); return; }
        strcpy(term.tok, "0123456789abcdef");
        JsonDocument big;
        big["status"] = "ok"; big["reply"] = "term_run"; big["os"] = hostOsName(os); big["dry"] = true;
        big["typed"] = termWrapped(line, os);
        term.tok[0] = 0;
        sendJson(big);
        return;
    } else if (term.active) {
        d["status"] = "error"; d["error"] = "busy"; d["title"] = term.title;
        d["message"] = "A task is already running on the computer";
    } else if (!agentSerial) {
        d["status"] = "error"; d["error"] = "no_link";
        d["message"] = "Results come back over the board's USB link: switch on Settings > AI agent link (the board restarts)";
    } else if (os == OS_UNKNOWN) {
        d["status"] = "error"; d["error"] = "os_unknown";
        d["message"] = "Which computer is this? Choose it in Settings > Computer";
    } else {
        uint8_t r[8]; esp_fill_random(r, sizeof(r));
        for (int i = 0; i < 8; i++) sprintf(term.tok + i * 2, "%02x", r[i]);
        term.active = true; term.started = false; term.lines = 0; term.bytes = 0; term.truncated = false;
        term.title = (const char*)(inDoc["title"] | "");
        if (!term.title.length()) term.title = String(line).substring(0, 60);
        uint32_t to = inDoc["timeout_s"] | 0;
        term.timeoutMs = (to >= 5 && to <= 600) ? to * 1000UL : TERM_TIMEOUT_MS;
        term.at = term.lastAt = millis();
        d["status"] = "ok"; d["os"] = hostOsName(os); d["title"] = term.title;
        sendJson(d);                            // the phone hears "started" before the keys go
        termEvent("typing");
        if (!(inDoc["here"] | false)) termOpen(os);   // here: type into the terminal already in front
        typeString(termWrapped(line, os).c_str());
        delay(120);
        pressKeyCombo("ENTER");
        term.lastAt = millis();
        termEvent("typed");
        return;
    }
    sendJson(d);
}

void handleTermStop() {
    StaticJsonDocument<160> d;
    d["reply"] = "term_stop";
    if (!term.active) { d["status"] = "ok"; d["stopped"] = false; sendJson(d); return; }
    if (hidReady) { pressKeyCombo("CTRL+C"); Keyboard.releaseAll(); }
    d["status"] = "ok"; d["stopped"] = true;
    sendJson(d);
    termEnd("stopped");
}

// From the agent link's reader: a line that belongs to the running task. True when it was one (it is then
// never read as an agent command).
static bool termLine(const String& line) {
    if (!term.active) return false;
    if (line.startsWith("HIDFI-OUT ")) {
        if (line.substring(10) != term.tok) return false;
        term.started = true; term.lastAt = millis();
        termEvent("running");
        return true;
    }
    if (line.startsWith("HIDFI-END ")) {
        int sp = line.indexOf(' ', 10);
        if (sp < 0 || line.substring(10, sp) != term.tok) return false;
        termEnd("done", line.substring(sp + 1).toInt(), true);
        return true;
    }
    if (!term.started) return false;            // nothing counts before this task's own start line
    term.lastAt = millis();
    term.bytes += line.length() + 1;
    if (term.lines >= TERM_MAX_LINES || term.bytes > TERM_MAX_BYTES) { term.truncated = true; return true; }
    term.lines++;
    termEvent("out", "line", &line);
    return true;
}

// From loop(): a task that never reports back ends with a reason the phone can show.
static void termTick() {
    if (!term.active || millis() - term.at < term.timeoutMs) return;
    termEnd(term.started ? "timeout" : "no_result");
}

void termStatus(JsonDocument& doc) {
    if (!term.active) return;
    JsonObject t = doc["term"].to<JsonObject>();
    t["title"] = term.title; t["phase"] = term.started ? "running" : "typed";
    t["s"] = (millis() - term.at) / 1000;
}
