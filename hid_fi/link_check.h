// D-29: is the home network really carrying packets? Pure logic, no Arduino: the board
// asks its router for a ping and this decides what the answer means
// (tests/unit/test_link_check.py compiles it on the computer).
//
// Why: on 2026-12-11 a board stayed "online" at -47 dBm for 20 minutes while not one
// packet went in or out - the WiFi driver had wedged after a run of dropped connections
// (our own update check had damaged the heap, found 2026-12-26: docs/TESTING.md
// wifi_tx_panic). The driver never said so, so nothing rejoined, and the phone could
// not reach the board until it was unplugged.
//
// The rule:
//   - once a minute, while joined, one ping to the router;
//   - the check is ARMED only after the router has answered once since the join - a
//     router that ignores ping can never cause a rejoin;
//   - a router known to answer (it did after an earlier join) arms the check at once (D-59):
//     a driver that got stuck before the first answer was never noticed. FORGET restarts in
//     a row that did not bring an answer, and the router is no longer known to answer;
//   - armed, a missed answer is asked again 5 s later; MISSES in a row (about 15 s)
//     and the board leaves the network and joins it again;
//   - a join starts over unarmed;
//   - if a rejoin did not help - three pings after it go unanswered, or the board is
//     still not back on the network a minute later (2026-12-11: "Could not associate"
//     over and over) - the board restarts - the driver itself is stuck, and a 3 s
//     restart beats a board nobody can reach until it is unplugged. The sketch only
//     restarts while no phone is connected; otherwise it asks again later;
//   - no answer while plenty comes in from the network (D-73): the radio works, the air is
//     full. That is no miss: neither a rejoin nor a restart makes it emptier.
#pragma once
#include <stdint.h>

namespace linkchk {

constexpr uint32_t FIRST_MS = 10000;    // after a join: DHCP, the router learning us
constexpr uint32_t EVERY_MS = 60000;
constexpr uint32_t RETRY_MS = 5000;
constexpr uint8_t  MISSES   = 3;
constexpr uint32_t BACK_MS  = 60000;    // after a rejoin, the board must be back within this
constexpr uint32_t PLENTY   = 100;      // packets a second from the network: some 1 Mbit/s. A driver that is stuck passes none on
constexpr uint8_t  FORGET   = 3;        // useless restarts before a router stops counting as one that answers

enum Act : uint8_t { NONE = 0, PROBE = 1, HEAL = 2, RESTART = 3 };

struct State {
    bool armed = false;      // the router has answered since this join
    bool inFlight = false;   // a ping is out
    uint8_t misses = 0;      // armed misses in a row
    uint32_t nextAt = 0;
    uint32_t heals = 0;      // rejoins this check caused, since the board started
    bool suspect = false;    // a rejoin happened and the router has not answered since
    uint8_t after = 0;       // pings unanswered since that rejoin
    uint32_t healAt = 0;     // when that rejoin began
    uint32_t every = EVERY_MS, retry = RETRY_MS, first = FIRST_MS, back = BACK_MS;   // a test may shorten them
};

inline bool due(uint32_t now, uint32_t at) { return (int32_t)(now - at) >= 0; }

// Kept over a restart: the router that last answered a ping (its id, D-16; 0 none), and the
// restarts of this check since.
struct Memory { uint32_t router = 0; uint8_t restarts = 0; };

inline bool answers(const Memory& m, uint32_t router) { return router && m.router == router && m.restarts < FORGET; }

// The router answered. True when the memory changed and has to be saved.
inline bool remember(Memory& m, uint32_t router) {
    if (!router || (m.router == router && !m.restarts)) return false;
    m.router = router;
    m.restarts = 0;
    return true;
}

// A join (or a rejoin) starts over, first ask a little later: armed only for a router known to
// answer, and never after a rejoin of its own - three more misses there mean a restart.
inline void joined(State& s, uint32_t now, bool known = false) {
    s.armed = known && !s.suspect;
    s.misses = 0;
    s.inFlight = false;
    s.nextAt = now + s.first;
}

// From loop(): PROBE when a ping should go out now. Never while one is out or offline.
// RESTART when a rejoin this check caused has not brought the board back in time.
inline Act tick(State& s, uint32_t now, bool online) {
    if (!online) {
        if (s.suspect && !s.inFlight && due(now, s.healAt + s.back)) {
            s.suspect = false;
            s.after = 0;
            return RESTART;
        }
        return NONE;
    }
    if (s.inFlight || !due(now, s.nextAt)) return NONE;
    s.inFlight = true;
    return PROBE;
}

// So many packets came in during so many ms: is that a busy network?
inline bool busy(uint32_t packets, uint32_t ms) { return ms && (uint64_t)packets * 1000 / ms >= PLENTY; }

// The ping's outcome, and what came in from the network while it was out. HEAL: leave the network and join again.
inline Act result(State& s, bool answered, uint32_t now, bool full = false) {
    s.inFlight = false;
    if (answered) {
        s.armed = true;
        s.misses = 0;
        s.suspect = false;
        s.after = 0;
        s.nextAt = now + s.every;
        return NONE;
    }
    if (full) {
        s.nextAt = now + s.retry;
        return NONE;
    }
    if (!s.armed) {                     // never answered since the join: maybe it ignores ping
        if (s.suspect && ++s.after >= MISSES) {      // ... but it did before the rejoin
            s.after = 0;
            s.nextAt = now + s.every;
            return RESTART;
        }
        s.nextAt = now + (s.suspect ? s.retry : s.every);
        return NONE;
    }
    if (++s.misses >= MISSES) {
        s.heals++;
        s.armed = false;
        s.misses = 0;
        s.suspect = true;
        s.after = 0;
        s.healAt = now;
        s.nextAt = now + s.every;       // joined() sets it again when the rejoin lands
        return HEAL;
    }
    s.nextAt = now + s.retry;
    return NONE;
}

}  // namespace linkchk
