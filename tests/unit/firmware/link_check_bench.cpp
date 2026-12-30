// Host bench for hid_fi/link_check.h - the router check (D-29). One request per line on
// stdin, one answer each (tests/unit/test_link_check.py).
//
//   join <now_ms> [router]        -> ok       (router: known to answer when the memory says so)
//   answered <router>             -> 1 save | 0 nothing changed
//   restarted                     -> ok       (one more useless restart, memory kept, state new)
//   tick <now_ms> <online 0|1>    -> NONE|PROBE
//   res <answered 0|1> <now_ms> [packets ms] -> NONE|HEAL|RESTART   (what came in while the ping was out)
//   st                            -> armed inFlight misses nextAt heals suspect after
#include <iostream>
#include <sstream>
#include <string>
#ifndef LINK_CHECK_H
#define LINK_CHECK_H "../../../hid_fi/link_check.h"
#endif
#include LINK_CHECK_H

static const char* act(linkchk::Act a) { return a == linkchk::PROBE ? "PROBE" : a == linkchk::HEAL ? "HEAL" : a == linkchk::RESTART ? "RESTART" : "NONE"; }

int main() {
    linkchk::State s;
    linkchk::Memory m;
    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::string op;
        in >> op;
        if (op == "join") {
            unsigned long t, r = 0; in >> t; in >> r;
            linkchk::joined(s, (uint32_t)t, linkchk::answers(m, (uint32_t)r));
            std::cout << "ok\n";
        } else if (op == "answered") {
            unsigned long r; in >> r;
            std::cout << linkchk::remember(m, (uint32_t)r) << "\n";
        } else if (op == "restarted") {
            m.restarts++;
            s = linkchk::State();
            std::cout << "ok\n";
        } else if (op == "tick") {
            unsigned long t; int on; in >> t >> on;
            std::cout << act(linkchk::tick(s, (uint32_t)t, on != 0)) << "\n";
        } else if (op == "res") {
            int ok; unsigned long t, n = 0, ms = 0; in >> ok >> t; in >> n >> ms;
            std::cout << act(linkchk::result(s, ok != 0, (uint32_t)t, linkchk::busy((uint32_t)n, (uint32_t)ms))) << "\n";
        } else if (op == "st") {
            std::cout << s.armed << " " << s.inFlight << " " << (int)s.misses << " " << s.nextAt << " " << s.heals << " " << s.suspect << " " << (int)s.after << "\n";
        } else {
            std::cout << "?\n";
        }
    }
}
