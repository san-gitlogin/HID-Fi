// The few socket calls mini.h needs, in a file of their own (mini_net.cpp). lwIP's header turns ordinary words into other
// ones: with it in the sketch, INADDR_NONE was 255.255.255.255 instead of Arduino's "no address", and the board gave
// itself that address (2026-12-28). hid_fi.ino refuses to compile when that word is not Arduino's.
#pragma once
#include <stddef.h>
#include <stdint.h>
int mininet_door(uint16_t port);                         // -1: not now
int mininet_visitor(int door);                           // -1: nobody
int mininet_get(int fd, uint8_t* b, size_t n);           // > 0 so many; 0 nothing at the moment; -1 gone
int mininet_put(int fd, const uint8_t* b, size_t n);     // the same
void mininet_close(int fd);
void mininet_dump();                                     // the test build only: the WiFi driver's own numbers, onto the cable
