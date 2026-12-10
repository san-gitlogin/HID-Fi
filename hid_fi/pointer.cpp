// pointer.cpp - DualPointer (see pointer.h). In its own file: the Arduino builder scans the
// .ino (and what it includes) for function prototypes, and inline bodies in a header moved
// its insertion point to the top of the sketch, before the types it needed.
#include "pointer.h"

// D-23: the absolute pointer carries a position only. With buttons in both collections macOS took the
// button state from one of them alone: a press on the relative mouse never reached it while its moves did
// (measured on 4C39EC, macOS 15, 2026-12-10 - the v4.6 release run; the dashboard's trackpad clicks are
// relative). So the buttons, the wheel and the pan live on the relative mouse only, and every press goes
// out there whichever pointer moved last: one button state in one place, nothing to hand over.
#define TUD_HID_REPORT_DESC_ABSPOSITION(...) \
  HID_USAGE_PAGE ( HID_USAGE_PAGE_DESKTOP      )                   ,\
  HID_USAGE      ( HID_USAGE_DESKTOP_MOUSE     )                   ,\
  HID_COLLECTION ( HID_COLLECTION_APPLICATION  )                   ,\
    __VA_ARGS__ \
    HID_USAGE      ( HID_USAGE_DESKTOP_POINTER )                   ,\
    HID_COLLECTION ( HID_COLLECTION_PHYSICAL   )                   ,\
      HID_USAGE_PAGE  ( HID_USAGE_PAGE_DESKTOP )                   ,\
        HID_USAGE       ( HID_USAGE_DESKTOP_X                    ) ,\
        HID_USAGE       ( HID_USAGE_DESKTOP_Y                    ) ,\
        HID_LOGICAL_MIN  ( 0x00                                ) ,\
        HID_LOGICAL_MAX_N( 0x7FFF, 2                           ) ,\
        HID_REPORT_SIZE  ( 16                                  ) ,\
        HID_REPORT_COUNT ( 2                                   ) ,\
        HID_INPUT       ( HID_DATA | HID_VARIABLE | HID_ABSOLUTE ) ,\
    HID_COLLECTION_END                                            , \
  HID_COLLECTION_END \

typedef struct TU_ATTR_PACKED { int16_t x; int16_t y; } abs_position_report_t;

static const uint8_t DUAL_POINTER_DESC[] = {
    TUD_HID_REPORT_DESC_MOUSE(HID_REPORT_ID(HID_REPORT_ID_MOUSE)),
    TUD_HID_REPORT_DESC_ABSPOSITION(HID_REPORT_ID(REPORT_ID_ABS_POINTER)),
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
    last = REL;
    hid_mouse_report_t r = { btn, dx, dy, wheel, pan };
    return hid.SendReport(HID_REPORT_ID_MOUSE, &r, sizeof(r));
}

bool DualPointer::moveAbs(int16_t x, int16_t y, int8_t wheel, int8_t pan) {
    last = ABS;
    ax = x; ay = y;
    abs_position_report_t r = { x, y };
    bool ok = hid.SendReport(REPORT_ID_ABS_POINTER, &r, sizeof(r));
    if (wheel || pan) {                   // the wheel is the relative mouse's (D-23)
        hid_mouse_report_t w = { btn, 0, 0, wheel, pan };
        ok = hid.SendReport(HID_REPORT_ID_MOUSE, &w, sizeof(w)) && ok;
    }
    return ok;
}

// Every button change goes out on the relative mouse with no motion, whichever pointer moved last (D-23).
void DualPointer::buttons(uint8_t b) {
    if (b == btn) return;
    btn = b;
    hid_mouse_report_t r = { btn, 0, 0, 0, 0 };
    hid.SendReport(HID_REPORT_ID_MOUSE, &r, sizeof(r));
}
