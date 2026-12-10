// pointer.h - one HID device with BOTH pointers, so switching between relative and
// absolute never reboots the board (docs/AI_CONTROL_RESEARCH.md section 5, D-19).
//
// The core's USBHIDMouseBase registers its descriptor behind a class-wide static and gives
// the relative and the absolute mouse the same report ID, so two of them cannot coexist and
// changing mode meant a restart (USB re-enumerates, the board's WiFi drops, the dashboard
// reconnects). This device carries two top-level collections with their own report IDs:
//
//   1. relative mouse, HID_REPORT_ID_MOUSE - first, because BIOS/UEFI take the first mouse
//      they find; the person's trackpad and games use it
//   2. absolute pointer, REPORT_ID_ABS_POINTER, 0..32767 - an AI, a touch-like jump, eyes
//      without a cursor read-back
//
// Each move picks its pointer. The buttons, wheel and pan belong to the relative mouse only (D-23):
// the absolute pointer is a position. With buttons in both, macOS read one collection's buttons
// and relative clicks were lost. One button state in one place also means nothing can be left
// held on a pointer nobody moves any more (non-negotiable 8: anything held must be releasable).
#pragma once
#include "USBHID.h"

#define REPORT_ID_ABS_POINTER 7   // after the core's HID_REPORT_ID_VENDOR (6)

class DualPointer : public USBHIDDevice {
public:
    enum Which : int8_t { NONE = -1, REL = 0, ABS = 1 };
    DualPointer();
    void begin();
    uint16_t _onGetDescriptor(uint8_t* dst) override;
    bool moveRel(int8_t dx, int8_t dy, int8_t wheel = 0, int8_t pan = 0);
    bool moveAbs(int16_t x, int16_t y, int8_t wheel = 0, int8_t pan = 0);
    void buttons(uint8_t b);   // goes out on the pointer used last (relative before any move)
    void press(uint8_t b)   { buttons(btn | b); }
    void release(uint8_t b) { buttons(btn & ~b); }
    uint8_t held() const    { return btn; }
    Which lastUsed() const  { return last; }

private:
    USBHID hid;
    uint8_t btn = 0;
    Which last = NONE;
    int16_t ax = 16384, ay = 16384;
};
