#include "overload.h"
#include <Arduino.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>

static DRAM_ATTR Overload state;

// The system calls this from the watchdog's interrupt, after it has written who is at work onto the COM cable.
extern "C" void esp_task_wdt_isr_user_handler(void) {
    const char* n = pcTaskGetName(xTaskGetCurrentTaskHandleForCore(0));
    const bool wifi = n && ((n[0] == 'w' && n[1] == 'i' && n[2] == 'f' && n[3] == 'i') || (n[0] == 't' && n[1] == 'i' && n[2] == 'T'));  // the driver, lwIP
    if (state.look((uint32_t)(esp_timer_get_time() / 1000), wifi)) esp_system_abort("core 0 had no pause for too long");
}
void overload_begin() {
    esp_task_wdt_config_t c = {};
    c.timeout_ms = OVERLOAD_LOOK_MS;
    c.idle_core_mask = 1;  // as the Arduino core sets it up: core 0
    c.trigger_panic = false;
    esp_task_wdt_reconfigure(&c);
}
