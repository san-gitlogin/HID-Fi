// Which saved network to join - the board's own choice, with no WiFi calls in it, so
// tests/unit/test_net_logic.py compiles this same header on the host and asks it.
#pragma once
#include <string.h>

struct NetSaved {          // one saved network, as the supervisor sees it now
    const char* ssid;
    bool usable;           // not refused, not resting after a failure, not staged absent
};

struct NetSeen {           // one scan result: a network on two access points is seen twice
    const char* ssid;
    int rssi;
};

// The saved network to join: the strongest in range among the usable ones (a network
// seen on several access points counts its strongest). A tie goes to the one saved
// first - the most recently used. -1: none of them in range. Names match exactly.
inline int netPickBest(const NetSaved* saved, int nSaved, const NetSeen* seen, int nSeen,
                       int* rssiOut = nullptr) {
    int best = -1, bestRssi = -1000;
    for (int i = 0; i < nSaved; i++) {
        if (!saved[i].usable || !saved[i].ssid) continue;
        for (int k = 0; k < nSeen; k++) {
            if (seen[k].ssid && strcmp(seen[k].ssid, saved[i].ssid) == 0 && seen[k].rssi > bestRssi) {
                best = i;
                bestRssi = seen[k].rssi;
            }
        }
    }
    if (rssiOut) *rssiOut = bestRssi;
    return best;
}

// ---- the network your devices use (docs/DECISIONS.md D-02) ----------------------------
// Strength alone chose a network nobody could reach (a stronger router on another
// subnet). What the board remembers about each saved network decides first; strength
// decides between the access points of one network, and on a board nobody has used.
#include <stdint.h>

// dBm: a preferred network this strong or better wins. Where a link really stops
// being usable, not where it is merely weaker: at -75, an extender measured at -80
// (working normally) counted as too weak and the board fell back to a stronger
// router nobody could reach (09F7C8, 2026-11-07).
#define NET_WORKABLE   (-85)
#define NET_ROAM_BELOW (-70)        // dBm: roam only off an access point weaker than this (D-10)
#define NET_ROAM_GAIN  10           // dB: to one of the same network this much stronger
#define NET_LOOK_MS    300000UL     // on a network nobody uses: wait this long for an owner device

struct NetKnown {          // one saved network and what the board remembers about it
    const char* ssid;
    bool usable;           // as NetSaved
    uint32_t net;          // the subnet it was on when joined (address & mask); 0 never joined
    uint32_t used;         // when an owner device last reached the board over it - a counter,
                           // higher is more recent; 0 never
    bool anchor;           // the paired computer last reached it over this one
    bool tried;            // joined since start, and no owner device came within NET_LOOK_MS
    bool refused;          // has worked, but its router refused the saved password since start
                           // (it changed?) - never a reason to move, tried only when nothing else is
    uint32_t gw = 0;       // its router: an id of the gateway's MAC, learned after joining (D-16);
                           // 0 not learned yet
};

enum NetWhy { NET_NONE = 0, NET_PREFERRED = 1, NET_STRONGEST = 2, NET_COMING_HOME = 3, NET_LOOKING = 4, NET_ROAMING = 5 };

// The network that defines "where the board is used": the paired computer's, else the
// one used most recently. -1: nobody has used it over any saved network yet.
inline int netPreferred(const NetKnown* k, int n) {
    int p = -1;
    for (int i = 0; i < n; i++) {
        if (!k[i].used && !k[i].anchor) continue;
        if (p < 0 || (k[i].anchor && !k[p].anchor) || (k[i].anchor == k[p].anchor && k[i].used > k[p].used)) p = i;
    }
    return p;
}

// One network: the same saved network, or two on the same subnet behind the same router
// (a router and its extender share both). Two homes on one default subnet - the owner's
// hometown extender and his Bangalore router are both 192.168.0.x - are two networks: their
// routers differ (D-16). A router not learned yet (saved before D-16, or just joined) does
// not split a subnet: the same as before. A network never joined is only itself.
inline bool netSameNet(const NetKnown* k, int a, int b) {
    if (a == b) return true;
    if (!k[a].net || k[a].net != k[b].net) return false;
    return !k[a].gw || !k[b].gw || k[a].gw == k[b].gw;
}

// The router id saved for a network, from its gateway's MAC: never 0 (0 is "not learned").
inline uint32_t netGwId(const uint8_t mac[6]) {
    uint32_t h = 2166136261u;                       // FNV-1a
    for (int i = 0; i < 6; i++) { h ^= mac[i]; h *= 16777619u; }
    return h ? h : 1;
}

inline int netStrongestSeen(const NetKnown& k, const NetSeen* seen, int nSeen) {
    int best = -1000;
    for (int s = 0; s < nSeen; s++)
        if (k.ssid && seen[s].ssid && strcmp(seen[s].ssid, k.ssid) == 0 && seen[s].rssi > best) best = seen[s].rssi;
    return best;
}

// The strongest usable member of p's network that is in range: -1 if none.
inline int netBestOfNet(const NetKnown* k, int n, int p, const NetSeen* seen, int nSeen, int* rssiOut) {
    int best = -1, bestRssi = -1000;
    for (int i = 0; i < n; i++) {
        if (!k[i].usable || k[i].refused || !netSameNet(k, i, p)) continue;
        int r = netStrongestSeen(k[i], seen, nSeen);
        if (r > bestRssi) { best = i; bestRssi = r; }
    }
    if (best >= 0 && bestRssi <= -1000) best = -1;
    if (rssiOut) *rssiOut = bestRssi;
    return best;
}

// Off a network: which saved network to join. The preferred network while it is
// workable; otherwise D-01's strongest, leaving out the ones already tried in vain
// since start (and taking them only if nothing else is in range).
inline int netChoose(const NetKnown* k, int n, const NetSeen* seen, int nSeen, int* why = nullptr) {
    if (why) *why = NET_NONE;
    int p = netPreferred(k, n);
    if (p >= 0) {
        int r = -1000, i = netBestOfNet(k, n, p, seen, nSeen, &r);
        if (i >= 0 && r >= NET_WORKABLE) { if (why) *why = NET_PREFERRED; return i; }
    }
    // A network refusing its saved password, or tried in vain, comes after the rest.
    NetSaved s[16];
    int m = n < 16 ? n : 16;
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < m; i++) s[i] = {k[i].ssid, k[i].usable && (pass == 1 || (!k[i].tried && !k[i].refused))};
        int i = netPickBest(s, m, seen, nSeen);
        if (i >= 0) { if (why) *why = NET_STRONGEST; return i; }
    }
    return -1;
}

// D-66: a network that is in the air and does not let the board in (an extender that hangs) rests, and another one gets its turn.
// fails: joins in a row that came to nothing, whatever the reason; rests: how often it had to rest since it last worked;
// otherNear: another saved network is in range and workable. -> so long, or 0: try it again. Longer each time, or the board would
// leave a network that works every five minutes for one that does not.
constexpr uint32_t NET_REST_MS = 300000, NET_REST_MOST_MS = 3600000;
inline uint32_t netRest(int fails, int rests, bool otherNear) {
    if (fails < 3 || !otherNear) return 0;
    uint32_t t = NET_REST_MS;
    for (int i = 0; i < rests && t < NET_REST_MOST_MS; i++) t *= 2;
    return t < NET_REST_MOST_MS ? t : NET_REST_MOST_MS;
}
// Is there a saved network to go to instead of `cur`?
inline bool netOtherNear(const NetKnown* k, int n, int cur, const NetSeen* seen, int nSeen) {
    for (int i = 0; i < n; i++) {
        if (i == cur || !k[i].usable) continue;
        for (int j = 0; j < nSeen; j++)
            if (!strcmp(k[i].ssid, seen[j].ssid) && seen[j].rssi >= NET_WORKABLE) return true;
    }
    return false;
}

// On network cur: move, and where? -1 stays. Never away from an owner device using it
// now. Coming home: the preferred network is workable and cur is not part of it.
// Looking: nobody has ever used cur, nobody came for NET_LOOK_MS, and another saved
// network not yet tried is in range (the caller marks cur tried).
inline int netMoveFrom(const NetKnown* k, int n, int cur, const NetSeen* seen, int nSeen,
                       uint32_t msHere, bool ownerHereNow, int* why = nullptr) {
    if (why) *why = NET_NONE;
    if (cur < 0 || cur >= n || ownerHereNow) return -1;
    int p = netPreferred(k, n);
    if (p >= 0 && !netSameNet(k, cur, p)) {
        int r = -1000, i = netBestOfNet(k, n, p, seen, nSeen, &r);
        if (i >= 0 && r >= NET_WORKABLE) { if (why) *why = NET_COMING_HOME; return i; }
    }
    // D-15: the preferred network is not here (a hotspot switched off, the office seen from
    // home): until it is, home is the network used most recently that is in range - not
    // whichever one the board landed on, which the owner's computer may not even reach
    // (an extender with its own subnet, the louder of two 2 dB apart at the owner's home).
    // Only toward one used more recently than the network it is on.
    if (p >= 0) {
        uint32_t curLast = 0;
        for (int i = 0; i < n; i++) if (netSameNet(k, i, cur) && k[i].used > curLast) curLast = k[i].used;
        int h = -1, hAt = -1;
        for (int i = 0; i < n; i++) {
            if (!k[i].used || k[i].used <= curLast || netSameNet(k, i, p) || netSameNet(k, i, cur)) continue;
            if (h >= 0 && k[i].used <= k[h].used) continue;
            int r = -1000, at = netBestOfNet(k, n, i, seen, nSeen, &r);
            if (at >= 0 && r >= NET_WORKABLE) { h = i; hAt = at; }
        }
        if (hAt >= 0) { if (why) *why = NET_COMING_HOME; return hAt; }
    }
    bool curUsed = false;
    for (int i = 0; i < n; i++) if ((k[i].used || k[i].anchor) && netSameNet(k, i, cur)) curUsed = true;
    if (curUsed || msHere < NET_LOOK_MS) return -1;
    int best = -1, bestRssi = -1000;
    for (int i = 0; i < n; i++) {
        if (!k[i].usable || k[i].tried || k[i].refused || netSameNet(k, i, cur)) continue;
        int r = netStrongestSeen(k[i], seen, nSeen);
        if (r > bestRssi) { best = i; bestRssi = r; }
    }
    if (best >= 0 && bestRssi > -1000) { if (why) *why = NET_LOOKING; return best; }
    return -1;
}

// While online on cur: is there anything to decide, worth a scan? Off the preferred
// network (it may be back), or on one nobody uses after NET_LOOK_MS with another
// saved network left to try. Nothing to decide, no scan: each one briefly disturbs
// the board's own WiFi, so a board nobody uses that has tried everything stops.
inline bool netNeedsLook(const NetKnown* k, int n, int cur, uint32_t msHere, int curRssi = 0) {
    if (cur < 0 || cur >= n) return false;
    if (curRssi && curRssi < NET_ROAM_BELOW) return true;      // a stronger access point may be near
    int p = netPreferred(k, n);
    if (p >= 0 && !netSameNet(k, cur, p))
        for (int i = 0; i < n; i++) if (k[i].usable && !k[i].refused && netSameNet(k, i, p)) return true;
    // D-15: off the preferred network, a network used more recently than this one may be
    // in range (netMoveFrom). On the most recent one already, nothing to decide.
    if (p >= 0 && !netSameNet(k, cur, p)) {
        uint32_t curLast = 0;
        for (int i = 0; i < n; i++) if (netSameNet(k, i, cur) && k[i].used > curLast) curLast = k[i].used;
        for (int i = 0; i < n; i++)
            if (k[i].usable && !k[i].refused && k[i].used > curLast && !netSameNet(k, i, p) && !netSameNet(k, i, cur)) return true;
    }
    for (int i = 0; i < n; i++) if ((k[i].used || k[i].anchor) && netSameNet(k, i, cur)) return false;
    if (msHere < NET_LOOK_MS) return false;
    for (int i = 0; i < n; i++) if (k[i].usable && !k[i].tried && !k[i].refused && !netSameNet(k, i, cur)) return true;
    return false;
}

// Coming from a version before D-02 (no network has been marked used yet): the
// network the board was last on is where it is used - the old firmware kept that
// one first. Without this, a board updated over the air in a home with several
// routers joined the strongest after the restart, and was out of reach until it
// went looking 5 minutes later (DA1A2C, 2026-11-07). -1: nothing to seed.
inline int netSeedFrom(const NetKnown* k, int n) {
    if (n <= 0) return -1;
    for (int i = 0; i < n; i++) if (k[i].used || k[i].anchor) return -1;
    return k[0].usable ? 0 : -1;
}

// ---- roaming within one network (docs/DECISIONS.md D-10) -----------------------------
// Strength decides between the access points of one network only - never between the
// owner's network and another. While connected the board moves to a stronger access
// point of the same network when the one it is on has turned weak, by a margin that
// cannot ping-pong, and never while an owner device is using it.

// The network cur belongs to (same name, or same subnet) has a much stronger access point
// in range: the index to rejoin (cur itself when the stronger one has the same name; the
// join then takes the strongest, WIFI_CONNECT_AP_BY_SIGNAL). -1: stay.
inline int netShouldRoam(const NetKnown* k, int n, int cur, const NetSeen* seen, int nSeen,
                         int curRssi, bool ownerHereNow) {
    if (cur < 0 || cur >= n || ownerHereNow || curRssi >= NET_ROAM_BELOW) return -1;
    int best = -1, bestRssi = -1000;
    for (int i = 0; i < n; i++) {
        if (!k[i].usable || k[i].refused || !netSameNet(k, i, cur)) continue;
        int r = netStrongestSeen(k[i], seen, nSeen);
        if (r > bestRssi) { best = i; bestRssi = r; }
    }
    return (best >= 0 && bestRssi >= curRssi + NET_ROAM_GAIN) ? best : -1;
}

// Which saved network an address belongs to: the one whose recorded subnet contains it,
// tested with that network's own mask as the router gave it (DECISIONS.md D-14). A network saved before masks were recorded (mask 0), or never joined, matches
// nothing: no mask is ever guessed - 192.168.1.11 is not on 192.168.0.0 just because a
// /23 would say so. Several matches (a router and its extender share a subnet): the
// current one wins, then the first in the list. -1: none.
inline int netForAddress(const uint32_t* nets, const uint32_t* masks, int count, uint32_t ip, int current) {
    int found = -1;
    for (int i = 0; i < count; i++) {
        if (!nets[i] || !masks[i] || (ip & masks[i]) != nets[i]) continue;
        if (i == current) return i;
        if (found < 0) found = i;
    }
    return found;
}

// D-33: which saved network the paired computer is on, to name it ("This computer is on X") and to
// move the board there ("bring"). A subnet repeats from home to home - the owner's hometown
// ARVISANTU and his Bangalore ACT are both 192.168.0.x, and at home the board named the Mac's
// network "ACT" and offered to move there (2026-12-13) - so a subnet never names a network alone:
// the computer's own router (`rt`, netGwId of its gateway's MAC, sent by the Companion) must be the
// router saved with that network. Without a router on either side only one answer is sure: the
// computer right on the board's own network (onLink) is on the board's current one. Anything
// else is -1 - said as "another network", never a guessed name, and never a place to move to.
inline int netForComputer(const uint32_t* nets, const uint32_t* masks, const uint32_t* routers, int count,
                          uint32_t ip, uint32_t rt, int current, bool onLink) {
    if (onLink && current >= 0 && current < count) return current;
    if (!rt) return -1;
    int found = -1;
    for (int i = 0; i < count; i++) {
        if (!nets[i] || !masks[i] || (ip & masks[i]) != nets[i] || routers[i] != rt) continue;
        if (i == current) return i;
        if (found < 0) found = i;
    }
    return found;
}

// D-35: a Wake-on-LAN "magic packet": six 0xFF bytes, then the computer's MAC sixteen times
// (102 bytes). Sent as a UDP broadcast on the board's own network; a computer asleep whose
// network card (Ethernet, or WiFi with Wake on WLAN) watches for it wakes up.
inline void netWolPacket(const uint8_t mac[6], uint8_t out[102]) {
    for (int i = 0; i < 6; i++) out[i] = 0xFF;
    for (int r = 0; r < 16; r++)
        for (int i = 0; i < 6; i++) out[6 + r * 6 + i] = mac[i];
}
