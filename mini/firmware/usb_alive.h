// The Arduino core's USB serial driver (3.3.12) can miss the one interrupt it waits for (HWCDC.cpp: "is there room?" no -> the
// Mac takes the bytes just now -> the interrupt is cleared), then the chip never says anything again although it runs on. Seen
// three times in the night of 2026-12-27/28, twice looked at with the debugger: room for data, interrupt switched on, none
// pending. One flush brought everything back. So: look every 20 ms, twice the same picture -> flush. usbKicks counts them.
#pragma once
#include <esp_timer.h>
#include <hal/usb_serial_jtag_ll.h>
#include <soc/usb_serial_jtag_reg.h>
static volatile uint32_t usbKicks = 0;
static void usbLook(void*) {
    static bool before = false;
    const bool stuck = usb_serial_jtag_ll_txfifo_writable() &&
                       (REG_READ(USB_SERIAL_JTAG_INT_ENA_REG) & USB_SERIAL_JTAG_INTR_SERIAL_IN_EMPTY) &&
                       !(REG_READ(USB_SERIAL_JTAG_INT_RAW_REG) & USB_SERIAL_JTAG_INTR_SERIAL_IN_EMPTY);
    if (stuck && before) {
        usb_serial_jtag_ll_txfifo_flush();
        usbKicks = usbKicks + 1;
        before = false;
    } else
        before = stuck;
}
static void usbAlive() {
    static esp_timer_handle_t t = nullptr;
    const esp_timer_create_args_t a = {
        .callback = usbLook, .arg = nullptr, .dispatch_method = ESP_TIMER_TASK, .name = "usb", .skip_unhandled_events = true};
    if (!t && esp_timer_create(&a, &t) == ESP_OK) esp_timer_start_periodic(t, 20000);
}
