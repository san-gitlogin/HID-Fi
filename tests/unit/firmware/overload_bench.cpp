// hid_fi/overload.h on this computer. One line in: pairs "ms:who" (who: w the WiFi, o another task), what the watchdog saw. Out: at which look
// it restarts (1 is the first), 0: never.
#include OVERLOAD
#include <cstdio>
int main() {
    Overload o;
    unsigned long t;
    char w;
    int n = 0, at = 0;
    while (scanf(" %lu:%c", &t, &w) == 2) {
        n++;
        if (!at && o.look((uint32_t)t, w == 'w')) at = n;
    }
    printf("%d\n", at);
}
