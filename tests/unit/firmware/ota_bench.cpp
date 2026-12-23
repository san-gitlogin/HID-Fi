// Host bench for hid_fi/ota_logic.h - the update decisions the board makes.
// Reads one request per line on stdin, answers one line each (see
// tests/unit/test_ota_logic.py). "-" stands for an empty or missing string.
//
//   version <text>                                 -> ok major minor patch
//   compare <a> <b>                                -> -1 | 0 | 1 | x (not comparable)
//   selftest <uptime_ms> <hid> <need_net> <net_up> <forced>  -> verdict why
//   outcome <step> <to> <slot> <running> <running_slot> <pending> <aborted_other> -> outcome
//   restart <pending>                               -> 0 | 1
//   caninstall <version> <min_from> <chip> <size> <downgrade_ok> <running> <slot>  -> refusal ("ok" when allowed)
//   cancel <step 0-5>                               -> nothing | stop | switch_back | refused
//   resume <written> <total> <range_ok> <attempts>  -> offset (-1 give up)
//   delay <attempt>                                 -> ms
//   shouldcheck <enabled> <online> <online_for_ms> <checked_before> <since_last_ms> <busy> -> 0 | 1
//   mayapply <asked> <auto_security> <security> <keys_held> <pending>  -> 0 | 1
//   failstage <https> <http_code> <name_ok> <tls_error> <tcp_opens> -> stage asknameagain(0|1)
//   urlhost <url>                                   -> host port ("-" and 0 when none)
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>

#ifndef OTA_LOGIC
#define OTA_LOGIC "../../../hid_fi/ota_logic.h"
#endif
#include OTA_LOGIC   // the firmware's file, or a mutant of it (tests/unit/test_ota_logic.py)

static const char* arg(const std::string& s) { return s == "-" ? "" : s.c_str(); }

int main() {
    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::string op;
        in >> op;
        if (op == "version") {
            std::string s; in >> s;
            OtaVersion v = otaParseVersion(arg(s));
            std::printf("%d %d %d %d\n", v.ok, v.major, v.minor, v.patch);
        } else if (op == "compare") {
            std::string a, b; in >> a >> b;
            OtaVersion x = otaParseVersion(arg(a)), y = otaParseVersion(arg(b));
            if (!x.ok || !y.ok) std::printf("x\n");
            else std::printf("%d\n", otaCompare(x, y));
        } else if (op == "selftest") {
            unsigned long up; int hid, need, net, forced;
            in >> up >> hid >> need >> net >> forced;
            OtaSelfTestIn t = {(uint32_t)up, hid != 0, need != 0, net != 0, forced != 0};
            OtaSelfTestOut o = otaSelfTest(t);
            std::printf("%s %s\n", o.verdict == OTA_PASS ? "pass" : o.verdict == OTA_FAIL ? "fail" : "wait",
                        o.why && *o.why ? o.why : "-");
        } else if (op == "outcome") {
            std::string step, to, slot, running, rslot; int pending, aborted;
            in >> step >> to >> slot >> running >> rslot >> pending >> aborted;
            OtaRecord r = {arg(step), arg(to), arg(slot)};
            OtaOutcome o = otaOutcome(r, arg(running), arg(rslot), pending != 0, aborted != 0);
            const char* n[] = {"none", "verifying", "updated", "rolled_back"};
            std::printf("%s\n", n[o]);
        } else if (op == "restart") {
            int p; in >> p;
            std::printf("%d\n", otaRestartAllowed(p != 0) ? 1 : 0);
        } else if (op == "recovery") {
            int p, st; in >> p >> st;
            const char* r = otaRecoveryRefusal(p != 0, (OtaStep)st);
            std::printf("%s\n", r ? r : "ok");
        } else if (op == "keep") {
            int code; in >> code;
            std::printf("%s\n", otaKeepWhatCame(code) ? "goes on" : "from 0");
        } else if (op == "attempts") {
            int att, over; unsigned long before, written; in >> att >> before >> written >> over;
            std::printf("%d\n", otaAttemptsAfter(att, (uint32_t)before, (uint32_t)written, over != 0));
        } else if (op == "cut") {
            std::string dl, by, running; in >> dl >> by >> running;
            std::printf("%s\n", otaWasCut(arg(dl), arg(by), arg(running)) ? "cut" : "whole");
        } else if (op == "caninstall") {
            std::string v, m, chip, running; unsigned long size, slot; int down;
            in >> v >> m >> chip >> size >> down >> running >> slot;
            OtaOffer o = {arg(v), arg(m), arg(chip), (uint32_t)size, down != 0};
            OtaRefusal r = otaCanInstall(o, arg(running), (uint32_t)slot);
            std::printf("%s\n", r == OTA_INSTALL_OK ? "ok" : otaRefusalStr(r));
        } else if (op == "cancel") {
            int s; in >> s;
            const char* n[] = {"nothing", "stop", "switch_back", "refused"};
            std::printf("%s\n", n[otaCancelAction((OtaStep)s)]);
        } else if (op == "resume") {
            unsigned long w, total; int range, att; in >> w >> total >> range >> att;
            std::printf("%ld\n", otaResumeFrom((uint32_t)w, (uint32_t)total, range != 0, att));
        } else if (op == "delay") {
            int a; in >> a; std::printf("%lu\n", (unsigned long)otaRetryDelayMs(a));
        } else if (op == "shouldcheck") {
            int en, on, before, busy; unsigned long onfor, since;
            in >> en >> on >> onfor >> before >> since >> busy;
            std::printf("%d\n", otaShouldCheck(en, on, (uint32_t)onfor, before, (uint32_t)since, busy) ? 1 : 0);
        } else if (op == "mayapply") {
            int asked, autos, sec, held, pend; in >> asked >> autos >> sec >> held >> pend;
            std::printf("%d\n", otaMayApply(asked, autos, sec, held, pend) ? 1 : 0);
        } else if (op == "failstage") {
            int https, code, named, err, tcp; in >> https >> code >> named >> err >> tcp;
            OtaFailStage st = otaFailStage(https, code, named, err, tcp);
            std::printf("%s %d\n", otaFailStageStr(st), otaAskNameAgain(st) ? 1 : 0);
        } else if (op == "urlhost") {
            std::string u; in >> u; char h[64]; int port;
            otaUrlHost(arg(u), h, sizeof h, &port);
            std::printf("%s %d\n", h[0] ? h : "-", port);
        } else if (op == "queryonly") {
            std::string c; in >> c; std::printf("%d\n", otaQueryOnly(c.c_str()) ? 1 : 0);
        } else {
            std::printf("? %s\n", op.c_str());
        }
    }
    return 0;
}
