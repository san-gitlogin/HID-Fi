#pragma once
#include <stdint.h>
// A busy core 0 is no reason to restart (D-67). The system's watchdog restarted the board when core 0's idle task got no turn for 5 s,
// and three things did that although nothing hung: an update check beside busy WiFi, the speech library learning many sentences, and
// more traffic from the network than the WiFi driver can take. The keyboard and the mouse live on core 1 and never noticed anything.
void overload_begin();  // from setup(): the watchdog looks every 5 s as before, and Overload decides
// The decision, plain so that it can be tested: how many looks in a row found no pause, and is it the WiFi that is at work? -> restart
constexpr int OVERLOAD_LOOKS = 12, OVERLOAD_WIFI_LOOKS = 60;       // 1 minute, 5 minutes
constexpr uint32_t OVERLOAD_LOOK_MS = 5000;
struct Overload {
    uint32_t last = 0;
    int row = 0, wifi = 0;
    bool look(uint32_t now, bool byWifi) {
        if (!row || now - last > OVERLOAD_LOOK_MS + OVERLOAD_LOOK_MS / 2) row = wifi = 0;  // there was a pause in between
        last = now;
        row++;
        wifi += byWifi;
        return row >= (wifi * 2 >= row ? OVERLOAD_WIFI_LOOKS : OVERLOAD_LOOKS);
    }
};
