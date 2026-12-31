// Only for the automatic tests (MINI_BENCH): sound comes over the cable instead of from the microphone, and questions are
// answered. Never in a Mini for people.
#pragma once
#include <freertos/stream_buffer.h>
static void begin();
static void pressBench();
static int otaLeft();
static bool otaTrial();
static void otaSay();
static uint32_t otaNews = 0;
namespace bench {
static StreamBufferHandle_t usb;
static volatile uint32_t toFeed = 0, taken = 0;
static uint32_t dots = 0;
static volatile bool fromMic = false;
static void feeder(void*) {
    for (;;) {
        while (dots != taken) {
            dots++;
            Serial.write('.');
        }
        if (!toFeed) {
            vTaskDelay(1);
            continue;
        }
        static uint8_t b[256];
        const size_t room = xStreamBufferSpacesAvailable(usb);
        size_t n = min((size_t)Serial.available(), min(room, sizeof b));
        if (n > toFeed) n = toFeed;
        if (n) {
            n = Serial.read(b, n);
            xStreamBufferSend(usb, b, n, 0);
            toFeed = toFeed - n;
        } else {
            // What cable() does for a line, for sound: the driver missed that something came, the bytes sit in the chip and
            // nothing new fits in. cable() leaves the cable alone while sound is fed, so without this the Mini was deaf on it for
            // good (board run of 2026-12-30: "0 of 201 pieces"). These bytes are the next ones: nothing is lost.
            static uint32_t since = 0;
            if (Serial.available() || !usb_serial_jtag_ll_rxfifo_data_available() || room < 64 || toFeed < 64)
                since = millis();
            else if (millis() - since > 30) {
                n = usb_serial_jtag_ll_read_rxfifo(b, 64);
                xStreamBufferSend(usb, b, n, 0);
                toFeed = toFeed - n;
            }
            vTaskDelay(1);
        }
        while (dots != taken) {
            dots++;
            Serial.write('.');
        }
    }
}
static void setup() {
    usb = xStreamBufferCreate(SAMPLES * 2 * 8 + 1, 1);
    xTaskCreate(feeder, "feeder", 3072, nullptr, 4, nullptr);
}
static bool feeds() { return toFeed > 0; }

static bool sound(int16_t* p) {
    static TickType_t tk = xTaskGetTickCount();
    vTaskDelayUntil(&tk, pdMS_TO_TICKS(20));
    if (xStreamBufferBytesAvailable(usb) >= SAMPLES * 2) {
        xStreamBufferReceive(usb, p, SAMPLES * 2, 0);
        taken = taken + 1;
    } else
        memset(p, 0, SAMPLES * 2);
    return true;
}
static void order(const char* l) {
    char w[16] = {};
    float v = 0;
    sscanf(l, "%15s %f", w, &v);
    if (!strcmp(w, "say")) {
        toFeed = (uint32_t)v * SAMPLES * 2;
        return;
    }
    if (!strcmp(w, "home")) {
        Serial.print("\n{\"is\":[");
        for (int i = 0; i < home::HAVE; i++) Serial.printf("%s%ld", i ? "," : "", home::is[i]);
        Serial.printf("],\"shows\":%d}\n", home::shown.is);  // the last order for the sign, and what is left of it now
        return;
    }
    if (!strcmp(w, "gone")) {  // as if somebody had pulled the plug: its radio confirms nothing any more. "restart" ends it
        Serial.println("\n{\"gone\":1}");
        esp_wifi_stop();
        return;
    }
    if (!strcmp(w, "keen"))
        wake->set_det_threshold(net, v, 1);
    else if (!strcmp(w, "call"))
        callNow = true;
    else if (!strcmp(w, "restart")) {
        Serial.println("\n{\"restart\":1}");
        delay(50);
        ESP.restart();
    } else if (!strcmp(w, "press"))
        pressBench();
    else if (!strcmp(w, "paired"))
        begin();
    else if (strcmp(w, "stat") && strcmp(w, "src")) {
        Serial.println("\n{\"error\":\"order\"}");
        return;
    }
    while (dots != taken) {
        dots++;
        Serial.write('.');
    }
    Serial.printf(
        "\n{\"%s\":1,\"heap\":%u,\"wakes\":%lu,\"on\":%d,\"block\":%u,\"left\":%d,\"version\":\"%s\",\"trial\":%d,\"news\":%lu",
        w, (unsigned)ESP.getFreeHeap(), wakes, talk && talk->on, (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
        otaLeft(), MINI_VERSION, otaTrial(), otaNews);
    otaSay();
    Serial.println("}");
}
}  // namespace bench
