#include "mini_speech.h"
#include <stdio.h>
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_task_wdt.h>
extern "C" {
#include <esp_mn_iface.h>
#include <esp_mn_models.h>
#include <esp_mn_speech_commands.h>
#include <model_path.h>
char* flite_g2p(const char* text, int map_phoneme);
}
// A library without its source, a megabyte of it: if it ever crashes, the board must not do so again and again. This word
// survives a restart; it is set as long as the library is at work.
RTC_NOINIT_ATTR static uint32_t inside;
constexpr uint32_t INSIDE = 0x48464D31;
struct Inside {
    Inside() { inside = INSIDE; }
    ~Inside() { inside = 0; }
};
// While the library builds things up, what it asks for goes into the large memory, not into the small fast one that WiFi and TLS
// live in.
struct Outside {
    Outside() { heap_caps_malloc_extmem_enable(64); }
    ~Outside() { heap_caps_malloc_extmem_enable(CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL); }
};
// Loading the model and learning the sentences are single calls that never pause, and take the longer the more sentences there
// are: 26 of them 1 s, 35 of them 2 s, with 42 the watchdog took the board down after its 5 s (2026-12-29). The ear has the
// lowest priority, so everything else goes on meanwhile, only the idle task gets no turn. The watchdog stays, with more patience.
struct Patience {
    static void set(uint32_t ms) {
        esp_task_wdt_config_t c = {};
        c.timeout_ms = ms;
        c.idle_core_mask = 1;  // as the Arduino core sets it up: core 0
        c.trigger_panic = true;
        esp_task_wdt_reconfigure(&c);
    }
    Patience() { set(60000); }
    ~Patience() { set(CONFIG_ESP_TASK_WDT_TIMEOUT_S * 1000); }
};
bool speech_crashed() {
    const esp_reset_reason_t r = esp_reset_reason();
    return inside == INSIDE && (r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT);
}
static const esp_mn_iface_t* mn = nullptr;
static model_iface_data_t* net = nullptr;
static bool listed = false;
volatile int speech_trouble[4], speech_step;
static int nowhere(void*, const char*, int n) { return n; }
void speech_quiet(bool quiet) {
    static FILE *f = nullptr, *out = nullptr, *err = nullptr;
    if (!quiet) {
        if (out) {
            stdout = out;
            stderr = err;
            out = nullptr;
        }
        return;
    }
    if (!out) {
        out = stdout;
        err = stderr;
    }
    if (!f) f = funopen(nullptr, nullptr, nowhere, nullptr, nullptr);
    if (f) stdout = stderr = f;  // a task's own, in this system; everybody else prints as before
}
volatile float speech_threshold = 0;

bool speech_begin(const char* partition) {
    if (net) return true;
    Inside in;
    Patience p;
    Outside out;
    srmodel_list_t* all = esp_srmodel_init(partition);
    speech_step = !all ? 1 : 100 + all->num;
    char* name = all ? esp_srmodel_filter(all, ESP_MN_PREFIX, ESP_MN_ENGLISH) : nullptr;
    if (!name) return false;
    speech_step = 2;
    mn = esp_mn_handle_from_name(name);
    if (!mn) return false;
    speech_step = 3;
    net = mn->create(name, 5760);
    if (net) speech_step = 4;
    return net != nullptr;
}
int speech_list(const char* const* s, int n) {
    if (!net) return 0;
    Inside in;
    Patience w;
    Outside out;
#ifdef HM_BENCH_KEY
    if (speech_threshold == -7) *(volatile int*)4 = 1;  // the test build only: as if the library had crashed
#endif
    if (!listed) {
        esp_mn_commands_alloc(mn, net);
        listed = true;
    } else
        esp_mn_commands_clear();
    int good = 0, mute = 0, no = 0;
    const uint32_t t = millis();
    for (int i = 0; i < n; i++) {
        char* p = flite_g2p(s[i], 1);  // how it sounds
        if (!p) {
            mute++;
            continue;
        }
        if (esp_mn_commands_phoneme_add(i + 1, s[i], p) == ESP_OK)
            good++;
        else
            no++;  // 0 is no number for a command
        free(p);
        vTaskDelay(1);
    }
    esp_mn_error_t* e = esp_mn_commands_update();
    speech_trouble[0] = mute;
    speech_trouble[1] = no;
    speech_trouble[2] = e ? e->num : 0;
    speech_trouble[3] = millis() - t;
    return good - (e ? e->num : 0);
}
int speech_chunk() { return net ? mn->get_samp_chunksize(net) : 0; }
void speech_clean() {
    if (!net) return;
    if (speech_threshold > 0) mn->set_det_threshold(net, speech_threshold);
    mn->clean(net);
}
int speech_hear(const int16_t* pcm, float* sure) {
    Inside in;
    const esp_mn_state_t s = mn->detect(net, (int16_t*)pcm);
    if (s == ESP_MN_STATE_TIMEOUT) return -2;
    if (s != ESP_MN_STATE_DETECTED) return -1;
    esp_mn_results_t* r = mn->get_results(net);
    if (!r || r->num < 1) return -2;
    *sure = r->prob[0];
    return r->command_id[0] - 1;
}
bool speech_sounds(const char* s, char* out, size_t n) {
    char* p = flite_g2p(s, 1);
    if (!p) return false;
    strlcpy(out, p, n);
    free(p);
    return true;
}
