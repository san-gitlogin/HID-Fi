// pointer.cpp - DualPointer (see pointer.h). In its own file: the Arduino builder scans the
// .ino (and what it includes) for function prototypes, and inline bodies in a header moved
// its insertion point to the top of the sketch, before the types it needed.
#include "pointer.h"

static const uint8_t DUAL_POINTER_DESC[] = {
    TUD_HID_REPORT_DESC_MOUSE(HID_REPORT_ID(HID_REPORT_ID_MOUSE)),
    TUD_HID_REPORT_DESC_ABSMOUSE(HID_REPORT_ID(REPORT_ID_ABS_POINTER)),
};

DualPointer::DualPointer() : hid() {
    static bool added = false;            // one device per firmware, like the core's mice
    if (!added) { added = true; hid.addDevice(this, sizeof(DUAL_POINTER_DESC)); }
}

void DualPointer::begin() { hid.begin(); }

uint16_t DualPointer::_onGetDescriptor(uint8_t* dst) {
    memcpy(dst, DUAL_POINTER_DESC, sizeof(DUAL_POINTER_DESC));
    return sizeof(DUAL_POINTER_DESC);
}

bool DualPointer::moveRel(int8_t dx, int8_t dy, int8_t wheel, int8_t pan) {
    handOver(REL);
    hid_mouse_report_t r = { btn, dx, dy, wheel, pan };
    return hid.SendReport(HID_REPORT_ID_MOUSE, &r, sizeof(r));
}

bool DualPointer::moveAbs(int16_t x, int16_t y, int8_t wheel, int8_t pan) {
    handOver(ABS);
    ax = x; ay = y;
    hid_abs_mouse_report_t r = { btn, x, y, wheel, pan };
    return hid.SendReport(REPORT_ID_ABS_POINTER, &r, sizeof(r));
}

void DualPointer::buttons(uint8_t b) {
    if (b == btn) return;
    btn = b;
    if (last == ABS) moveAbs(ax, ay); else moveRel(0, 0);
}

// The other pointer is about to report while a button is held: the old one says "up" first.
void DualPointer::handOver(Which to) {
    if (last != NONE && last != to && btn) {
        if (last == ABS) { hid_abs_mouse_report_t r = { 0, ax, ay, 0, 0 }; hid.SendReport(REPORT_ID_ABS_POINTER, &r, sizeof(r)); }
        else             { hid_mouse_report_t r = { 0, 0, 0, 0, 0 };       hid.SendReport(HID_REPORT_ID_MOUSE, &r, sizeof(r)); }
    }
    last = to;
}
