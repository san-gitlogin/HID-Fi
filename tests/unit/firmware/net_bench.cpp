// Host bench for hid_fi/net_logic.h - which saved network the board joins. One request
// per line on stdin, one answer each (tests/unit/test_net_logic.py). Names are hex, so
// spaces and any byte travel as they are; "-" is an empty list.
//
//   pick <saved: hexname:usable,...> <seen: hexname:rssi,...>  -> index rssi
//   choose <known> <seen>                                     -> index why
//   move <known> <seen> <cur> <msHere> <ownerHereNow 0|1>      -> index why
//   look <known> <cur> <msHere>                                -> 1|0 0
//   seed <known>                                                -> index 0
//   roam <known> <seen> <cur> <curRssi> <ownerHereNow 0|1>      -> index 0
//   look <known> <cur> <msHere> [curRssi]                      -> 1|0 0
//   near <known> <seen> <cur>                                -> 1|0 0      another saved network to go to (D-66)
//   rest <fails> <rests> <otherNear 0|1>                      -> ms          (D-66)
//   netfor <ip> <current> <net/mask,...|->                      -> index (-1 none)   (D-14; dotted quads)
// known: hexname:usable:net:used:anchor:tried[:refused[:gw]],...  (D-02, D-08, D-16 in docs/DECISIONS.md)
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#ifndef NET_LOGIC
#define NET_LOGIC "../../../hid_fi/net_logic.h"
#endif
#include NET_LOGIC

static std::string unhex(const std::string& h) {
    std::string out;
    for (size_t i = 0; i + 1 < h.size(); i += 2) out += (char)std::strtol(h.substr(i, 2).c_str(), nullptr, 16);
    return out;
}

static std::vector<std::pair<std::string, int>> parse(const std::string& spec) {
    std::vector<std::pair<std::string, int>> v;
    if (spec == "-") return v;
    std::stringstream ss(spec);
    std::string item;
    while (std::getline(ss, item, ',')) {
        size_t c = item.rfind(':');
        v.push_back({unhex(item.substr(0, c)), std::atoi(item.substr(c + 1).c_str())});
    }
    return v;
}

struct Known { std::string ssid; NetKnown k; };

static std::vector<Known> parseKnown(const std::string& spec) {
    std::vector<Known> v;
    if (spec == "-") return v;
    std::stringstream ss(spec);
    std::string item;
    while (std::getline(ss, item, ',')) {
        std::vector<std::string> f;
        std::stringstream fs(item);
        std::string x;
        while (std::getline(fs, x, ':')) f.push_back(x);
        Known kn;
        kn.ssid = unhex(f[0]);
        kn.k = {nullptr, f[1] != "0", (uint32_t)std::strtoul(f[2].c_str(), nullptr, 10),
                (uint32_t)std::strtoul(f[3].c_str(), nullptr, 10), f[4] != "0", f[5] != "0",
                f.size() > 6 && f[6] != "0",
                f.size() > 7 ? (uint32_t)std::strtoul(f[7].c_str(), nullptr, 10) : 0u};
        v.push_back(kn);
    }
    return v;
}

static uint32_t dotted(const std::string& d) {          // byte order irrelevant: every value built the same way
    unsigned p[4] = {0, 0, 0, 0};
    std::sscanf(d.c_str(), "%u.%u.%u.%u", &p[0], &p[1], &p[2], &p[3]);
    return p[0] | (p[1] << 8) | (p[2] << 16) | (p[3] << 24);
}

int main() {
    std::string line;
    while (std::getline(std::cin, line)) {
        std::stringstream in(line);
        std::string op, a, b;
        in >> op >> a >> b;
        if (op == "netfor") {
            std::string spec;
            in >> spec;
            std::vector<uint32_t> nets, masks;
            if (spec != "-") {
                std::stringstream ss(spec);
                std::string item;
                while (std::getline(ss, item, ',')) {
                    size_t sl = item.find('/');
                    nets.push_back(dotted(item.substr(0, sl)));
                    masks.push_back(dotted(item.substr(sl + 1)));
                }
            }
            std::cout << netForAddress(nets.data(), masks.data(), (int)nets.size(), dotted(a), std::atoi(b.c_str())) << "\n";
            std::cout.flush();
            continue;
        }
        if (op == "rest") {
            int other = 0;
            in >> other;
            std::cout << netRest(std::atoi(a.c_str()), std::atoi(b.c_str()), other != 0) << "\n";
            continue;
        }
        if (op == "wol") {       // wol <12 hex MAC> -> the 102-byte packet as hex
            uint8_t mac[6], pkt[102];
            for (int i = 0; i < 6; i++) mac[i] = (uint8_t)std::stoul(a.substr(i * 2, 2), nullptr, 16);
            netWolPacket(mac, pkt);
            for (uint8_t x : pkt) { char h[3]; snprintf(h, sizeof h, "%02x", x); std::cout << h; }
            std::cout << "\n";
            std::cout.flush();
            continue;
        }
        if (op == "netcomp") {   // netcomp <ip> <current> <net/mask/router,...|-> <rt> <onLink>
            std::string spec, rt, on;
            in >> spec >> rt >> on;
            std::vector<uint32_t> nets, masks, routers;
            if (spec != "-") {
                std::stringstream ss(spec);
                std::string item;
                while (std::getline(ss, item, ',')) {
                    size_t s1 = item.find('/'), s2 = item.find('/', s1 + 1);
                    nets.push_back(dotted(item.substr(0, s1)));
                    masks.push_back(dotted(item.substr(s1 + 1, s2 - s1 - 1)));
                    routers.push_back((uint32_t)std::stoul(item.substr(s2 + 1)));
                }
            }
            std::cout << netForComputer(nets.data(), masks.data(), routers.data(), (int)nets.size(), dotted(a),
                                        (uint32_t)std::stoul(rt), std::atoi(b.c_str()), on == "1") << "\n";
            std::cout.flush();
            continue;
        }
        if (op == "roam") {
            auto kv = parseKnown(a);
            auto sn = parse(b);
            std::vector<NetKnown> known;
            for (auto& x : kv) known.push_back(x.k);
            for (size_t i = 0; i < kv.size(); i++) known[i].ssid = kv[i].ssid.c_str();
            std::vector<NetSeen> seen;
            for (auto& p : sn) seen.push_back({p.first.c_str(), p.second});
            long cur = 0, rssi = 0, owner = 0;
            in >> cur >> rssi >> owner;
            std::cout << netShouldRoam(known.data(), (int)known.size(), (int)cur, seen.data(), (int)seen.size(), (int)rssi, owner != 0) << " 0\n";
            continue;
        }
        if (op == "seed") {
            auto kv = parseKnown(a);
            std::vector<NetKnown> known;
            for (auto& x : kv) known.push_back(x.k);
            for (size_t i = 0; i < kv.size(); i++) known[i].ssid = kv[i].ssid.c_str();
            std::cout << netSeedFrom(known.data(), (int)known.size()) << " 0\n";
            continue;
        }
        if (op == "look") {
            auto kv = parseKnown(a);
            std::vector<NetKnown> known;
            for (auto& x : kv) known.push_back(x.k);
            for (size_t i = 0; i < kv.size(); i++) known[i].ssid = kv[i].ssid.c_str();
            long ms = 0, rssi = 0;
            in >> ms >> rssi;
            std::cout << (netNeedsLook(known.data(), (int)known.size(), std::atoi(b.c_str()), (uint32_t)ms, (int)rssi) ? 1 : 0) << " 0\n";
            continue;
        }
        if (op == "choose" || op == "move" || op == "near") {
            auto kv = parseKnown(a);
            auto sn = parse(b);
            std::vector<NetKnown> known;
            for (auto& x : kv) { known.push_back(x.k); }
            for (size_t i = 0; i < kv.size(); i++) known[i].ssid = kv[i].ssid.c_str();
            std::vector<NetSeen> seen;
            for (auto& p : sn) seen.push_back({p.first.c_str(), p.second});
            int why = 0, i;
            if (op == "near") {
                long cur = 0;
                in >> cur;
                i = netOtherNear(known.data(), (int)known.size(), (int)cur, seen.data(), (int)seen.size());
            } else if (op == "choose") {
                i = netChoose(known.data(), (int)known.size(), seen.data(), (int)seen.size(), &why);
            } else {
                long cur = 0, ms = 0, owner = 0;
                in >> cur >> ms >> owner;
                i = netMoveFrom(known.data(), (int)known.size(), (int)cur, seen.data(), (int)seen.size(),
                                (uint32_t)ms, owner != 0, &why);
            }
            std::cout << i << " " << why << "\n";
            continue;
        }
        if (op != "pick") { std::cout << "?\n"; continue; }
        auto sv = parse(a), sn = parse(b);
        std::vector<NetSaved> saved;
        std::vector<NetSeen> seen;
        for (auto& p : sv) saved.push_back({p.first.c_str(), p.second != 0});
        for (auto& p : sn) seen.push_back({p.first.c_str(), p.second});
        int rssi = 0;
        int i = netPickBest(saved.data(), (int)saved.size(), seen.data(), (int)seen.size(), &rssi);
        std::cout << i << " " << (i < 0 ? 0 : rssi) << "\n";
    }
}
