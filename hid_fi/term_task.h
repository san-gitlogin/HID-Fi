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
#include "mbedtls/base64.h"

#define TERM_LINE_MAX    1500     // the command itself (an Ask carries its instruction, D-27)
#define TERM_MAX_LINES   400      // lines passed on to phones; more are counted, not sent
#define TERM_MAX_BYTES   16000
#define TERM_TIMEOUT_MS  (120UL * 1000UL)
#define TERM_CHAR_MS     2            // the task's key timing: 1 ms was 25/25 exact on macOS (docs/TERMINAL_TASKS.md);
                                      // a garbled command never runs (base64 + byte count) and is retyped at CHAR_DELAY
#define TERM_CHAR_MS_MAC 1            // D-31: macOS takes 1 ms keys whole (25/25); other systems stay at 2 until measured

struct TermTask {
    bool     active = false;
    bool     started = false;     // "HIDFI-OUT <tok>" arrived: the computer is running it
    char     tok[17] = {0};
    String   title;
    uint32_t at = 0, lastAt = 0, timeoutMs = TERM_TIMEOUT_MS;
    uint16_t lines = 0;
    uint32_t bytes = 0;
    bool     truncated = false;
    bool     garbled = false;      // the computer said the command arrived changed (HIDFI-GARBLED)
    bool     retried = false;      // already retyped once at the safe pace
    bool     here = false;
    bool     fast = false;         // this attempt was typed faster than CHAR_DELAY
    bool     typing = false;       // its command is still going out (termTypedHook says "typed" at the last key)
    HostOS   os = OS_UNKNOWN;
    String   line;                 // kept for that one retry
};
TermTask term;
static bool termSlow = false;      // a computer that garbled fast typing: the safe pace for the rest of this session
#define TERM_BATCH_LINES 20
#define TERM_BATCH_MS    100
static String   termBatch[TERM_BATCH_LINES];   // lines waiting to go to phones in one event
static uint8_t  termBatched = 0;
static uint32_t termBatchAt = 0;

// Lines go out in batches: one event per line, each also echoed on the COM port, slowed the loop enough to lose
// output (2026-12-11).
static void termFlush() {
    if (!termBatched) return;
    JsonDocument d;
    d["event"] = "term"; d["phase"] = "out"; d["title"] = term.title;
    JsonArray a = d["lines"].to<JsonArray>();
    for (uint8_t i = 0; i < termBatched; i++) { a.add(termBatch[i]); termBatch[i] = ""; }
    termBatched = 0;
    broadcastJson(d);
}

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
    termFlush();
    termEvent(phase, nullptr, nullptr, code, withCode);
    term.active = false; term.started = false; term.typing = false; term.tok[0] = 0;
}

// The wrapper the board types, for the computer's OS. The port is found by this board's USB serial number.
// close: the window was opened for this task - the shell exits after it, which closes it (the output is on the
// phone already). Never in "here" mode: that terminal may be the person's own. Owner, 2026-12-11: "you have to
// clean up the terminals after you use".
// macOS Terminal keeps a window whose shell exited ("[Process completed]") unless its profile says otherwise, so
// the task closes exactly its own window, found by its tty, a second after the shell is gone (no process left in
// it, so Terminal asks nothing). Linux terminals and PowerShell close on exit.
static String termCloser(HostOS os) {
    if (os != OS_MAC) return "; exit";
    return "; T=$(tty);(sleep 1;osascript -e \"tell app \\\"Terminal\\\" to close (windows whose tty of selected tab is \\\"$T\\\")\")"
           "</dev/null>&/dev/null&disown;exit";
}

// The command goes in base64 with its checksum: base64 has no shell syntax, so a key the computer missed can
// never turn into another command - the decoded text runs only if it is exactly what it was, and otherwise
// the computer says HIDFI-GARBLED and nothing runs (the board then retypes it once, slowly). It also lets any
// text through - "echo caf\u00e9" - since only ASCII is typed. Not its length alone (until v6.0): a wrong letter keeps
// the length, one too many does in every third command, and the shell ran what came out (D-84).
static String termB64(const char* line) {
    size_t n = strlen(line), out = 0;
    String b;
    b.reserve(4 * ((n + 2) / 3) + 4);
    uint8_t buf[2100];
    if (mbedtls_base64_encode(buf, sizeof(buf), &out, (const uint8_t*)line, n) != 0) return "";
    buf[out] = 0;
    b = (const char*)buf;
    return b;
}

// What `cksum` prints for these bytes: the POSIX checksum, a space, how many. The same on macOS, Linux and busybox.
static String termSum(const char* s) {
    const size_t n = strlen(s);
    uint32_t c = 0;
    auto eat = [&c](uint8_t b) {
        c ^= (uint32_t)b << 24;
        for (int i = 0; i < 8; i++) c = c << 1 ^ (c >> 31 ? 0x04C11DB7u : 0);
    };
    for (size_t i = 0; i < n; i++) eat(s[i]);
    for (size_t k = n; k; k >>= 8) eat(k);
    return String((unsigned long)~c) + " " + String((unsigned)n);
}
// PowerShell has no checksum of its own that works on every computer: this one is a line of arithmetic there.
static String termSumWindows(const char* s) {
    uint64_t x = 0;
    for (; *s; s++) x = (x * 257 + (uint8_t)*s + 1) % 2147483647u;
    return String((unsigned long)x);
}

static String termWrapped(const char* line, HostOS os, bool close = true) {
    String sn = USB.serialNumber();
    String t = term.tok;
    String b64 = termB64(line);
    // D-31: every character here is typed, so it is written short - 22-25% less than v4.7, same checks.
    if (os == OS_WINDOWS) {
        // The COM port whose USB device is this board (its serial number is the parent's instance id).
        // try/finally: Stop (Ctrl+C) ends the command, and finally still closes the port and the window. The command
        // runs in a child PowerShell (-enc: no quoting to break): its "exit 4" ends only the child - in this session
        // it ended everything, and the result never came back - and its exit code is the task's.
        return String("try{$u=[Text.Encoding]::UTF8;$hf=(Get-PnpDevice -Class Ports -PresentOnly|?{(Get-PnpDeviceProperty -InstanceId $_.InstanceId "
                      "-KeyName DEVPKEY_Device_Parent).Data -like '*") + sn + "'}|%{[regex]::Match($_.FriendlyName,'COM\\d+').Value}"
               "|select -First 1);$hp=[IO.Ports.SerialPort]::new($hf,115200);$hp.Encoding=$u;$hp.DtrEnable=1;$hp.Open();"
               "$hp.WriteLine('HIDFI-OUT " + t + "');$global:LASTEXITCODE=0;$hok=1;"
               "try{$hb=[Convert]::FromBase64String('" + b64 + "')}catch{$hb=@()};"
               "$hx=0;$hb|%{$hx=($hx*257+$_+1)%2147483647};if($hx -ne " + termSumWindows(line) + "){$hp.WriteLine('HIDFI-GARBLED');$hok=0}else{"
               "$hs='[Console]::OutputEncoding=[Text.Encoding]::UTF8;'+$u.GetString($hb)+[char]10+'exit $LASTEXITCODE';"
               "[Console]::OutputEncoding=$u;$he=[Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($hs));"
               "& powershell.exe -nop -noni -enc $he 2>&1|%{\"$_\"}|%{$_;$hp.WriteLine($_)};"
               "$hok=$LASTEXITCODE -eq 0};"
               "$hc=if($LASTEXITCODE){$LASTEXITCODE}elseif($hok){0}else{1};"
               "$hp.WriteLine(\"HIDFI-END " + t + " $hc\")}finally{if($hp){$hp.Close()}}" + (close ? "; exit" : "");
    }
    String port = os == OS_MAC ? String("/dev/cu.usbmodem") + sn + "*" : String("/dev/serial/by-id/*") + sn + "*";
    // zshexit_functions=(): macOS Terminal's zsh saves the session and rewrites the history files on every shell
    // exit - the task's subshell too, printing "Saving session..." into the output (the v4.6 e2e run). bash takes
    // the assignment as an unused array.
    // trap s=1 INT - Stop types Ctrl+C: it ends a running command, and the rest of the line (the window closing)
    // still runs; a Stop that lands before the command starts means it never starts (the suite caught that race).
    // $(ls port): no match leaves tee writing to the terminal only (a bare glob would stop zsh outright).
    return String("s=;trap s=1 INT;c=$(echo ") + b64 + "|base64 -d);{ echo HIDFI-OUT " + t + ";"
           "if [ -n \"$s\" ];then false;elif [ \"$(printf %s \"$c\"|cksum)\" = \"" + termSum(line) + "\" ];then (zshexit_functions=();eval \"$c\") 2>&1;"
           "else echo HIDFI-GARBLED;false;fi;echo HIDFI-END " + t + " $?;}|tee $(ls " + port + ")" + (close ? termCloser(os) : String(""));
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

// Open a terminal (unless "here") and queue the wrapper for loop() to type (typer.h): typed at once, the board
// answered nobody for 10+ s - phones saw it frozen. ms: the key timing for this job only (typerTick resets it).
static void termType(uint8_t ms) {
    if (!term.here) termOpen(term.os);
    String w = termWrapped(term.line.c_str(), term.os, !term.here);
    if (typer::busy(typerQ) || !typer::add(typerQ, w.c_str(), (uint16_t)w.length(), true, TYPER_COMBO)) {
        termEnd("no_result");
        return;
    }
    typerSkipped = 0;
    typer::pace(typerQ, 0, false, esp_random());
    kbCharMs = ms < 1 ? 1 : ms > CHAR_DELAY ? CHAR_DELAY : ms;
    term.fast = kbCharMs < CHAR_DELAY;
    usbWakeHost();
    term.at = term.lastAt = millis();
    term.typing = true;                 // "typed" when the last key has gone out (termTypedHook), not when queued
}

// The typing engine finished a job: if it was this task's command, it has all reached the computer now.
void termTypedHook() {
    if (!term.active || !term.typing) return;
    term.typing = false;
    term.lastAt = millis();             // the 8 s "never started" wait counts from the last key
    if (!term.started) termEvent("typed");
}

// The fast typing did not arrive whole (the computer said so, or nothing came back): once, slowly, in a new
// window - and slowly for the rest of this session. A garbled command never ran (termWrapped).
static bool termRetrySlow() {
    if (term.retried || !term.fast) return false;   // a slow attempt that failed: nothing to gain by retrying
    term.retried = true; termSlow = true; term.started = false; term.garbled = false;
    termEvent("retrying");
    uint8_t r[8]; esp_fill_random(r, sizeof(r));
    for (int i = 0; i < 8; i++) sprintf(term.tok + i * 2, "%02x", r[i]);
    termType(CHAR_DELAY);
    return true;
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
        big["typed"] = termWrapped(line, os, !(inDoc["here"] | false));
        term.tok[0] = 0;
        sendJson(big);
        return;
    } else if (term.active) {
        d["status"] = "error"; d["error"] = "busy"; d["title"] = term.title;
        d["message"] = "A task is already running on the computer";
    } else if (typer::busy(typerQ)) {
        d["status"] = "error"; d["error"] = "busy";
        d["message"] = "The board is still typing text - wait for it, or stop it";
    } else if (!agentSerial) {
        d["status"] = "error"; d["error"] = "no_link";
        d["message"] = "Results come back over the board's USB link: switch on Settings > AI agent link (the board restarts)";
    } else if (os == OS_UNKNOWN) {
        d["status"] = "error"; d["error"] = "os_unknown";
        d["message"] = "Which computer is this? Choose it in Settings > Computer";
    } else if (!km::can(kmNow, termWrapped(line, os).c_str())) {
        kmCannotType(kmNow, false);             // a Russian layout, say: a half-typed command must never be sent (D-56)
        return;
    } else {
        uint8_t r[8]; esp_fill_random(r, sizeof(r));
        for (int i = 0; i < 8; i++) sprintf(term.tok + i * 2, "%02x", r[i]);
        term.active = true; term.started = false; term.lines = 0; term.bytes = 0; term.truncated = false;
        term.title = (const char*)(inDoc["title"] | "");
        if (!term.title.length()) term.title = String(line).substring(0, 60);
        if (term.title.length() > 80) term.title = term.title.substring(0, 80);   // it rides in every event
        uint32_t to = inDoc["timeout_s"] | 0;
        term.timeoutMs = (to >= 5 && to <= 600) ? to * 1000UL : TERM_TIMEOUT_MS;
        term.at = term.lastAt = millis();
        d["status"] = "ok"; d["os"] = hostOsName(os); d["title"] = term.title;
        sendJson(d);                            // the phone hears "started" before the keys go
        termEvent("typing");
        term.line = line; term.os = os; term.here = inDoc["here"] | false;
        term.garbled = false; term.retried = false;
        uint8_t ms = inDoc["char_ms"] | (uint8_t)(os == OS_MAC ? TERM_CHAR_MS_MAC : TERM_CHAR_MS);
        termType(termSlow ? CHAR_DELAY : ms);
        return;
    }
    sendJson(d);
}

void handleTermStop() {
    StaticJsonDocument<160> d;
    d["reply"] = "term_stop";
    if (!term.active) { d["status"] = "ok"; d["stopped"] = false; sendJson(d); return; }
    bool midTyping = typer::busy(typerQ);
    if (midTyping) typerStop();               // still typing the command: never finish typing a stopped task
    if (hidReady) { pressKeyCombo("CTRL+C"); Keyboard.releaseAll(); }
    // Stopped before it was typed whole: the half-typed line is cleared, so the window it opened would stay -
    // fuzzing left nine. Type just the closing part (its own window, by tty; exit elsewhere). Never in "here"
    // mode: that terminal may be the person's own.
    if (midTyping && !term.here && hidReady) {
        String c = termCloser(term.os).substring(2);   // without the leading "; "
        typer::add(typerQ, c.c_str(), (uint16_t)c.length(), true, TYPER_COMBO);
        typer::pace(typerQ, 0, false, esp_random());
        kbCharMs = TERM_CHAR_MS;
    }
    d["status"] = "ok"; d["stopped"] = true;
    sendJson(d);
    termEnd("stopped");
}

// From the agent link's reader: a line that belongs to the running task. True when it was one (it is then
// never read as an agent command).
static bool termLine(const String& line) {
    if (!term.active) return false;
    if (line.startsWith("HIDFI-OUT ") && line.substring(10) == term.tok) {
        term.started = true; term.lastAt = millis();
        if (term.typing) { term.typing = false; termEvent("typed"); }   // the shell ran it as the Enter key went out
        termEvent("running");
        return true;
    }
    if (line.startsWith("HIDFI-END ")) {
        int sp = line.indexOf(' ', 10);
        if (sp > 0 && line.substring(10, sp) == term.tok) {
            if (term.garbled && termRetrySlow()) return true;
            if (term.garbled) { termEnd("garbled"); return true; }
            termEnd("done", line.substring(sp + 1).toInt(), true);
            return true;
        }
    }
    // Nothing counts before this task's own start line. After it, a line that only looks like a marker (another
    // token) is output like any other - it was swallowed (2026-12-11).
    if (!term.started) return false;
    if (line == "HIDFI-GARBLED") { term.garbled = true; return true; }
    term.lastAt = millis();
    term.bytes += line.length() + 1;
    if (term.lines >= TERM_MAX_LINES || term.bytes > TERM_MAX_BYTES) { term.truncated = true; return true; }
    term.lines++;
    termBatch[termBatched++] = line;
    if (termBatched == 1) termBatchAt = millis();
    if (termBatched >= TERM_BATCH_LINES) termFlush();
    return true;
}

static bool termCapturing() { return term.active && term.started; }

// A line longer than the link's line limit: its start, marked cut.
static void termLongLine(const String& line) {
    term.truncated = true;
    termLine(line.substring(0, 480) + " ...(line cut)");
}

// From loop(): a task that never reports back ends with a reason the phone can show.
static void termTick() {
    if (termBatched && millis() - termBatchAt >= TERM_BATCH_MS) termFlush();
    if (!term.active) return;
    // Typed fast and the computer never started it within 8 s of the last key: retype it slowly, once.
    if (!term.started && !term.retried && !typer::busy(typerQ) && millis() - term.lastAt > 8000 && termRetrySlow()) return;
    if (millis() - term.at < term.timeoutMs) return;
    termEnd(term.started ? "timeout" : "no_result");
}

void termStatus(JsonDocument& doc) {
    if (!term.active) return;
    JsonObject t = doc["term"].to<JsonObject>();
    t["title"] = term.title; t["phase"] = term.started ? "running" : "typed";
    t["s"] = (millis() - term.at) / 1000;
}
