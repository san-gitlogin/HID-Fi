// HID-Fi Mini: an ESP32-C3 with a microphone, a button and a light that belongs to a home of HID-Fis. No WiFi password, no
// internet, nothing to configure: HID-Fi Companion makes it part of a home over its USB cable (link/pair.h); from then on
// everything goes over the air, sealed (link/wire.h, link/sound.h).
//   Sound leaves it only after "Hi ESP", and the light is on exactly as long. The button: short, its shortcut or whatever the
//   home says; held for two seconds, the microphone off or on again. Over the cable it understands the pairing's lines and one
//   word, "?": what it is. MINI_BENCH adds bench.h for the automatic tests; a Mini for people is never built with it.
#include <ESP_I2S.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_partition.h>
#include <esp_wifi.h>
#include <driver/gpio.h>
#include <esp_ota_ops.h>
#include <esp_timer.h>
#include <hal/usb_serial_jtag_ll.h>
#include "usb_alive.h"
#include "pair.h"
#include "roll.h"
#include "wander.h"
#include "level.h"
#include "sound.h"
#include "maker.h"
#include "wire.h"
#include "mini_things.h"
extern "C" {
#include <esp_wn_iface.h>
#include <esp_wn_models.h>
#include <model_path.h>
}
using namespace hm;
// The version: three numbers, 0 to 255. A test may build the same source as another one (MINI_AS=0.2.0 build.sh bench).
#ifndef MINI_A
#define MINI_A 1
#define MINI_B 0
#define MINI_C 2
#endif
#define MINI_TEXT_(x) #x
#define MINI_TEXT(x) MINI_TEXT_(x)
#define MINI_VERSION MINI_TEXT(MINI_A) "." MINI_TEXT(MINI_B) "." MINI_TEXT(MINI_C)
#define MINI_NUMBER (MINI_A << 16 | MINI_B << 8 | MINI_C)

constexpr int LED = 8, KEY_PIN = 9, SCK_PIN = 5, WS_PIN = 6, SD_PIN = 7, SIDE_PIN = 10;
constexpr uint32_t HELD_MS = 2000, BOUNCE_MS = 25;
constexpr float KEEN = 0.42f;  // how easily "Hi ESP" wakes it (E13 to E16); the computer looks a second time
constexpr size_t H_BODY = 24, H_WIRE = HEAD + H_BODY + TAG;
static_assert(H_WIRE == WIRE, "a hush looks like any other answer");

// ---- flash: whose it is, how often it has started, whether it may listen
struct Nvs {
    static const char* at(int k) { return k ? "paired1" : "paired0"; }
    bool put(int k, const uint8_t* b, size_t n) {
        Preferences p;
        if (!p.begin("hfmini")) return false;
        const bool ok = p.putBytes(at(k), b, n) == n;
        p.end();
        return ok;
    }
    size_t get(int k, uint8_t* b, size_t max) {
        Preferences p;
        if (!p.begin("hfmini")) return 0;
        size_t n = p.isKey(at(k)) ? p.getBytesLength(at(k)) : 0;
        n = n && n <= max ? p.getBytes(at(k), b, max) : 0;
        p.end();
        return n;
    }
    bool wipe(int k) {
        Preferences p;
        if (!p.begin("hfmini")) return false;
        if (p.isKey(at(k))) p.remove(at(k));
        const bool ok = !p.isKey(at(k));
        p.end();
        return ok;
    }
} nvs;
static Plug<Nvs> plug(nvs);
static Lines lines;

// ---- radio
struct In {
    uint8_t mac[6];
    int8_t dbm;  // how strongly it was heard
    uint16_t n;
    uint8_t b[NEWS_WIRE];
};
static_assert(NEWS_WIRE >= WIRE && NEWS_WIRE >= GO_WIRE, "everything but the pieces fits");
static_assert(S_WIRE != WIRE && S_WIRE != ASK_WIRE && S_WIRE != NEWS_WIRE && S_WIRE != GO_WIRE && S_WIRE != PIECE_WIRE,
              "what it is, is told by its length");
struct Big {
    uint16_t n;
    uint8_t b[PIECE_WIRE];
};
static QueueHandle_t bigQ = nullptr;  // pieces of a new program, only while one is coming
static QueueHandle_t inQ;
static SemaphoreHandle_t sent, lock;  // lock: the microphone's ring, shared by the ears and the radio
static volatile bool heard;
static int chan = 1;
static uint8_t chanOf[CORES] = {};
static Sender S;  // the button and what everything is; its count is also that of the sound
static Teller tells;
static uint8_t soundKey[KEY];
static bool member = false, telling = false;
static int core = 0;  // which of the home's HID-Fis it speaks to: a place in plug.p.core
static uint32_t answers = 0, coreFails = 0;
static Wander wander;     // carried to another room: which of them it reaches well
static int probing = -1;  // this one was asked how well it is heard

static void onRx(const esp_now_recv_info_t* i, const uint8_t* d, int n) {
    if (n > (int)PHEAD && n <= (int)PIECE_WIRE && d[1] == K_PIECE) {
        static Big p;  // the WiFi task alone comes here
        if (bigQ) {
            p.n = n;
            memcpy(p.b, d, n);
            xQueueSend(bigQ, &p, 0);
        }
        return;
    }
    if (n != (int)WIRE && n != (int)NEWS_WIRE && n != (int)GO_WIRE) return;
    In x;
    memcpy(x.mac, i->src_addr, 6);
    x.dbm = i->rx_ctrl ? i->rx_ctrl->rssi : 0;
    x.n = n;
    memcpy(x.b, d, n);
    xQueueSend(inQ, &x, 0);
}
static void onTx(const esp_now_send_info_t*, esp_now_send_status_t s) {
    heard = s == ESP_NOW_SEND_SUCCESS;
    xSemaphoreGive(sent);
}
static bool put(const uint8_t* mac, const uint8_t* b, size_t n) {
    if (!esp_now_is_peer_exist(mac)) {
        esp_now_peer_info_t e = {};
        memcpy(e.peer_addr, mac, 6);
        e.ifidx = WIFI_IF_STA;
        esp_now_add_peer(&e);
        esp_now_rate_config_t r = {};
        r.rate = WIFI_PHY_RATE_12M;
        r.phymode = WIFI_PHY_MODE_11G;
        esp_now_set_peer_rate_config(mac, &r);
    }
    xSemaphoreTake(sent, 0);
    heard = false;
    if (esp_now_send(mac, b, n) != ESP_OK) return false;
    xSemaphoreTake(sent, pdMS_TO_TICKS(60));
    return heard;
}
static void go(int c) {
    esp_wifi_set_channel(c, WIFI_SECOND_CHAN_NONE);
    chan = c;
}
static const uint8_t* macOf(int i) { return plug.p.core[i] + 1; }
static uint8_t idOf(int i) { return plug.p.core[i][0]; }
static int placeOf(uint8_t id) {
    for (int i = 0; i < plug.p.n; i++)
        if (idOf(i) == id) return i;
    return -1;
}
// To that HID-Fi, wherever it is now: each may be on a channel of its own, and a router moves it. A look round takes 24 to 41 ms.
static bool reach(int i, const uint8_t* b, size_t n) {
    static const uint8_t order[] = {1, 6, 11, 2, 3, 4, 5, 7, 8, 9, 10, 12, 13};
    const uint8_t id = idOf(i);
    if (chanOf[id] && chanOf[id] != chan) go(chanOf[id]);
    if (put(macOf(i), b, n)) {
        chanOf[id] = chan;
        return true;
    }
    const int was = chan;
    for (uint8_t c : order)
        if (c != was) {
            go(c);
            if (put(macOf(i), b, n)) {
                chanOf[id] = chan;
                return true;
            }
        }
    go(was);
    return false;
}

// ---- ears: above everything else, so that no piece of sound is late, whatever the radio does
static Talk* talk;
static I2SClass mic;
static bool hasMic = false, listens = true;
static const esp_wn_iface_t* wake;
static model_iface_data_t* net;
static volatile bool callNow = false;
static volatile uint32_t wakes = 0;
#ifdef MINI_BENCH
#include "bench.h"
#endif

static bool earStart() {
    static esp_partition_mmap_handle_t h;
    const void* p = nullptr;
    const esp_partition_t* f = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, nullptr);
    if (!f || esp_partition_mmap(f, 0, f->size, ESP_PARTITION_MMAP_DATA, &p, &h) != ESP_OK) return false;
    uint32_t models;
    memcpy(&models, p, 4);
    if (!models || models > 8) return false;  // an empty partition: this Mini has buttons and lights, and no ear
    srmodel_list_t* m = srmodel_load(p);
    char name[] = "wn9s_hiesp";
    if (!m || !(wake = esp_wn_handle_from_name(name)) || !(net = wake->create(name, (det_mode_t)0))) return false;
    wake->set_det_threshold(net, KEEN, 1);
    return wake->get_samp_chunksize(net) == 512;
}
static bool isCall(const int16_t* p) {
    static int16_t w[512 + SAMPLES];
    static int have = 0;
    memcpy(w + have, p, SAMPLES * 2);
    have += SAMPLES;
    if (have < 512) return false;
    const int hit = wake->detect(net, w);
    have -= 512;
    memmove(w, w + 512, have * 2);
    return hit > 0;
}
static bool micRead(int16_t* p) {
    static int32_t r[SAMPLES];
    static float dc = 0, x[SAMPLES];
    static Level level;
    if (mic.readBytes((char*)r, sizeof r) != sizeof r) {
        vTaskDelay(1);
        return false;
    }
    for (int i = 0; i < SAMPLES; i++) {
        const float v = r[i] * (1.0f / 2048);
        dc += (v - dc) * 0.001f;
        x[i] = v - dc;
    }
    level.piece(x, p, SAMPLES);
    return true;
}
// Nothing soldered, or a wire that is off: every sample is the same. Then this Mini does not say that it has a microphone.
// L/R says which half of the time the microphone speaks in. Where that wire goes to pin 10 instead of G, the pin is its ground; left
// open, the microphone changed sides all the time, and 72 of 100 samples were nothing (D-79). The same with an L/R that is off.
static bool micThere() {
    pinMode(SIDE_PIN, OUTPUT);
    digitalWrite(SIDE_PIN, LOW);
    mic.setPins(SCK_PIN, WS_PIN, -1, SD_PIN);
    if (!mic.begin(I2S_MODE_STD, 16000, I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO, I2S_STD_SLOT_LEFT)) return false;
    gpio_pulldown_en((gpio_num_t)SD_PIN);  // a wire in the air picks up noise, and would pass for a microphone
    static int32_t r[SAMPLES];
    int32_t lo = INT32_MAX, hi = INT32_MIN;
    int all = 0, nothing = 0;
    for (int k = 0; k < 25; k++)
        if (mic.readBytes((char*)r, sizeof r) == sizeof r && k > 5)
            for (int32_t v : r) {
                lo = min(lo, v);
                hi = max(hi, v);
                all++;
                nothing += !v;
            }
    return hi > lo && nothing * 10 < all;
}
static void ears(void*) {
    static int16_t p[SAMPLES];
    for (;;) {
#ifdef MINI_BENCH
        if (!bench::sound(p)) continue;
#else
        if (!micRead(p)) continue;
#endif
        xSemaphoreTake(lock, portMAX_DELAY);
        talk->heard(p);
        xSemaphoreGive(lock);
        const bool hit = isCall(p);
        if (!hit && !callNow) continue;
        callNow = false;
        xSemaphoreTake(lock, portMAX_DELAY);
        if (member) talk->called(millis(), S.sure(idOf(core), millis()), S.num + 1);
        xSemaphoreGive(lock);
        wakes = wakes + 1;
    }
}
static bool talking() {
    if (!talk) return false;
    xSemaphoreTake(lock, portMAX_DELAY);
    const bool on = talk->on;
    xSemaphoreGive(lock);
    return on;
}

// Muted stays muted without power: written down first.
static void micSet(bool on) {
    Preferences p;
    if (p.begin("hfmini")) {
        p.putBool("mic", on);
        p.end();
    }
    listens = on;
    home::is[home::MIC_NO] = on;
    if (talk) {
        xSemaphoreTake(lock, portMAX_DELAY);
        talk->mute(!on);
        xSemaphoreGive(lock);
    }
}

// ---- the home
// After every start, and at once when the cable gave it a home or took it away.
static void begin() {
    member = telling = false;
    plug.changed = false;
    plug.load();
    core = 0;
    wander = Wander();  // the places in the list are others now
    probing = -1;
    coreFails = 0;
    Preferences p;
    if (!p.begin("hfmini")) return;
    const uint32_t starts = p.getUInt("starts", 0) + 1;
    const bool ok = p.putUInt("starts", starts) == 4;  // before the first word, and never back: two starts must not count alike
    p.end();
    if (!ok || !plug.has || !plug.p.n || plug.p.node >= 48) return;  // cannot count, or belongs nowhere: it stays silent
    xSemaphoreTake(lock, portMAX_DELAY);
    keyFor(plug.p.key, K_SOUND, 0, 0, soundKey);
    S = Sender();
    S.id = plug.p.node;
    S.start = starts;
    S.key = 1;
    xSemaphoreGive(lock);
    home::start(atNode(S.id), (uint64_t)esp_random() << 32 | esp_random(), millis());
    tells.start(S.id, millis());
    tells.state = MINI_NUMBER;
    member = true;
}
// ---- a new program over the air (link/update.h). What it writes goes into the place that is not running; it is only started
// when all of it is there and signed by the maker, and only kept when it has spoken with a HID-Fi.
extern "C" bool verifyRollbackLater() { return true; }  // not Arduino decides that a new program is good
namespace ota {
struct Disk {
    const esp_partition_t* to = nullptr;
    uint32_t room() { return to ? to->size : 0; }
    bool write(int k, const uint8_t* b, uint32_t n) {
        return esp_partition_erase_range(to, k * SECTOR, SECTOR) == ESP_OK &&
               esp_partition_write(to, k * SECTOR, b, (n + 15) & ~15u) == ESP_OK;
    }
    bool read(int k, uint8_t* b, uint32_t n) { return esp_partition_read(to, k * SECTOR, b, n) == ESP_OK; }
    bool note(Note n) {
        Preferences p;
        if (!p.begin("hfmini")) return false;
        const uint64_t v = (uint64_t)n.version << 8 | n.tries;
        const bool ok = p.putULong64("tried", v) == 8 && p.getULong64("tried", 0) == v;
        p.end();
        return ok;
    }
    Note noted() {
        Note n;
        Preferences p;
        if (p.begin("hfmini", true)) {
            const uint64_t v = p.getULong64("tried", 0);
            p.end();
            n.version = v >> 8;
            n.tries = v;
        }
        return n;
    }
    esp_err_t err = ESP_OK;  // why it was not started
    int goes = 0;
    bool boot() {
        goes++;
        err = esp_ota_set_boot_partition(to);
        return err == ESP_OK;
    }  // looks through the whole image once more itself
};
static Disk disk;
static Updater<Disk>* up = nullptr;  // 40 KB: only while there is something new, or somebody asks how it stands
static uint32_t lastNews = 0, askNum = 0;
static bool trial = false;
static bool onTrial() {
    esp_ota_img_states_t st = ESP_OTA_IMG_UNDEFINED;
    esp_ota_get_state_partition(esp_ota_get_running_partition(), &st);
    return st == ESP_OTA_IMG_PENDING_VERIFY;
}
static void tooLong(void*) {
    if (onTrial()) esp_ota_mark_app_invalid_rollback_and_reboot();
}
static void begin() {
    disk.to = esp_ota_get_next_update_partition(nullptr);
    if (!(trial = onTrial())) return;
    static esp_timer_handle_t guard;
    esp_timer_create_args_t g = {};
    g.callback = tooLong;
    g.name = "guard";
    if (esp_timer_create(&g, &guard) == ESP_OK) esp_timer_start_once(guard, TRIAL_MS * 1000ull);
}
static void spoken() {
    if (trial) {
        trial = false;
        esp_ota_mark_app_valid_cancel_rollback();
    }
}
static bool wants(const uint8_t* sheet) {
    Sheet s;
    return s.get(sheet) && s.chip == MINI_CHIP && s.line == MINI_LINE;
}
static void news(const In& x) {
    if (x.n != NEWS_WIRE || !wants(x.b + PHEAD) || trial) return;
#ifdef MINI_BENCH
    otaNews++;
#endif
    if (!up) {
        if (heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) < sizeof(Updater<Disk>) + 2048) return;
        void* m = malloc(sizeof(Updater<Disk>));
        if (!m) return;
        bigQ = xQueueCreate(5, sizeof(Big));
        if (!bigQ) {
            free(m);
            return;
        }
        up = new (m) Updater<Disk>();
        up->chip = MINI_CHIP;
        up->line = MINI_LINE;
        up->version = MINI_NUMBER;
        up->note = disk.noted();
        up->proven = fromMaker;
        up->begin(&disk, millis() - STAND_MS - 1);
    }
    lastNews = millis();
    up->offer(x.b + PHEAD, x.b + PHEAD + SHEET, millis());
}
static void goes(const In& x) {
    Open o;
    uint8_t v[4], k[KEY];
    if (!up || x.n != GO_WIRE || !o.get(x.b, x.n) || o.kind != K_GO || o.len != 4 || o.node != S.id || o.core >= CORES ||
        !o.start || o.start != S.session[o.core])
        return;
    if (!keyFor(plug.p.key, K_GO, o.core, o.start, k) || !unseal(k, x.b, x.n, o, v) || talking()) return;
    if (up->go(Open::r32(v))) {
        Serial.println("\n{\"restarting\":1}");
        Serial.flush();
        delay(30);
        ESP.restart();
    }
}
static void tick() {
    if (!up) return;
    static Big p;
    while (xQueueReceive(bigQ, &p, 0) == pdTRUE)
        if (!talking() && Open::r16(p.b + 6) == p.n - PHEAD)
            up->piece(Open::r32(p.b + 8), Open::r16(p.b + 4), p.b[2], p.b + PHEAD, p.n - PHEAD,
                      millis());  // whoever speaks to it goes first
    const uint32_t now =
        millis();  // only now: a time from before the pieces would lie before the last of them, and "since then" would be 49 days
    Report r;
    if (S.r != WAITING && !talking() && up->speak(now, esp_random(), r)) {
        uint8_t b[ASKLEN], w[ASK_WIRE], k[KEY];
        askOut(r, b);
        Open o;
        o.kind = K_ASK;
        o.node = S.id;
        o.len = ASKLEN;
        o.start = S.start;
        o.num = ++askNum;
        if (keyFor(plug.p.key, K_ASK, 0, 0, k) && seal(k, o, b, w)) put(macOf(core), w, sizeof w);
    }
    if (up->phase == U_IDLE && now - lastNews > 20000) {
        QueueHandle_t q = bigQ;
        bigQ = nullptr;
        vTaskDelay(2);
        vQueueDelete(q);
        up->~Updater();
        free(up);
        up = nullptr;
    }
}
static int left() { return up ? up->phase == U_LOADING ? up->tableOk ? up->left : 999 : 0 : -1; }
}  // namespace ota
#ifdef MINI_BENCH
static int otaLeft() { return ota::left(); }
static bool otaTrial() { return ota::trial; }
static void otaSay() {
    Serial.printf(",\"phase\":%d,\"tries\":%d,\"goes\":%d,\"err\":%d", ota::up ? ota::up->phase : -1,
                  ota::up ? ota::up->note.tries : -1, ota::disk.goes, (int)ota::disk.err);
}
#endif

static uint32_t sorryAt = 0;
static void taken(const In& x) {
    if (x.b[1] == K_NEWS) {
        ota::news(x);
        return;
    }
    if (x.b[1] == K_GO) {
        ota::goes(x);
        return;
    }
    if (x.n != WIRE) return;
    Open o;
    Frame f;
    if (!o.get(x.b, x.n)) return;
    if (o.kind == K_HUSH) {  // enough of this call; or nobody can help
        uint8_t k[KEY], b[H_BODY];
        if (!talk || o.len != H_BODY || o.node != S.id || o.start != (uint32_t)S.session[o.core & 15] ||
            !keyFor(plug.p.key, K_HUSH, o.core, S.session[o.core & 15], k) || !unseal(k, x.b, x.n, o, b) ||
            Open::r32(b) != S.start)
            return;
        if (Open::r32(b + 12) == 1) sorryAt = stamp(millis());
        xSemaphoreTake(lock, portMAX_DELAY);
        talk->hush(Open::r32(b + 4), Open::r32(b + 8), millis(), S.num + 1);
        xSemaphoreGive(lock);
        return;
    }
    if (!fromWire(plug.p.key, x.b, x.n, f)) return;
    if (o.kind == K_CMD || o.kind == K_HELLO) {  // an order to one of its things
        Frame a;
        uint8_t w[WIRE];
        if (home::take(f, millis(), a) && toWire(plug.p.key, a, ++answers, w)) put(x.mac, w, WIRE);
        return;
    }
    if (f.node != S.id || f.start != S.start) return;
    if (x.dbm && placeOf(f.core) >= 0) wander.answered(placeOf(f.core), x.dbm, millis());
    if (S.r == WAITING && (f.num == S.out.num || f.num == S.asked)) {
        f.tag = sign(S.key, f);
        S.take(f, millis());
        return;
    }
    if (f.type == HERE && talk) {  // how far the sound has come
        xSemaphoreTake(lock, portMAX_DELAY);
        if (talk->on && f.num >= talk->firstNum) {
            S.session[f.core] = f.session;
            S.time[f.core] = f.when;
            S.timeAt[f.core] = millis();
            talk->here(f.session, f.num, S.num + 1, f.body);
        }
        xSemaphoreGive(lock);
    }
}
static int presses = 0;  // of the button, not yet said
static uint32_t pressTold = 0, pressed = 0;
#ifdef MINI_BENCH
static void pressBench() { presses++; }
#endif
static void nextCore() {
    if (plug.p.n > 1) core = (core + 1) % plug.p.n;
}
static void say(uint32_t now) {
    if (S.r != WAITING && S.r != NONE && probing >= 0) {
        if (S.r != hm::OK) wander.silent(probing, now);
        probing = -1;
        S.r = NONE;
    }
    if (S.r == hm::OK && !telling && S.told >= ASK_CORE)
        S.pass(S.told - ASK_CORE, now);  // another HID-Fi's shortcut: the same press, to that one
    if (S.r != WAITING && S.r != NONE) {
        const bool ok = S.r == hm::OK;
        if (telling) {
            telling = false;
            if (ok) ota::spoken();
            tells.result(ok, S.session[S.out.core], now);
            if (!ok) wander.silent(core, now);
            if (!ok && ++coreFails >= 2) {
                coreFails = 0;
                nextCore();
            } else if (ok)
                coreFails = 0;
        } else {
            pressed++;
            pressTold = ok ? S.told : 100 + S.r;
        }
        S.r = NONE;
    }
    if (presses && (S.r != WAITING || telling || probing >= 0)) {  // the button does not wait for "I am here"
        probing = -1;
        if (telling) {
            telling = false;
            tells.busy = false;
        }
        uint32_t body;
        order(home::BUTTON_NO, 1, HAND, body);
        presses--;
        S.press(idOf(core), body, now);
    }
    uint32_t b;
    if (S.r != WAITING && !talking() && tells.say(now, b)) {
        S.press(idOf(core), b, now, true);
        telling = true;
    }
    if (S.r != WAITING && !presses) {
        const int to = wander.go(core, plug.p.n, talking(), now);
        if (to != core) {
            core = to;
            coreFails = 0;
            tells.next = now;  // the new one hears at once how everything is
        } else if (const int k = talking() ? -1 : wander.ask(core, plug.p.n, now); k >= 0) {
            uint32_t body;
            if (order(ALIVE, (int32_t)tells.state, 0, body)) {
                S.press(idOf(k), body, now, true);
                probing = k;
            }
        }
    }
    Frame f;
    uint8_t w[WIRE];
    if (S.r != WAITING || !S.send(now, f) || !toWire(plug.p.key, f, 0, w)) return;
    const int to = placeOf(f.core);
    if (to >= 0 && reach(to, w, WIRE)) return;
    if (telling || probing >= 0) return;
    for (int k = 1; k < plug.p.n; k++)
        if (S.away(idOf((to + k) % plug.p.n), now)) return;  // off, on every channel: another one knows whose shortcut it is
}
static void sound() {
    static uint8_t code[PACKED], body[S_BODY], raw[S_WIRE];
    static bool was = false;
    static int misses = 0;
    if (!talk) return;
    Piece p;
    xSemaphoreTake(lock, portMAX_DELAY);
    const uint32_t now = millis();  // under the lock: the ears may just have begun a call
    const bool some = talk->piece(now, p);
    if (some) {
        memcpy(code, p.code, sizeof code);
        p.code = code;
    }
    const bool on = talk->on;
    if (was && !on && talk->end == Talk::NOBODY) sorryAt = stamp(now);
    xSemaphoreGive(lock);
    if (on && !was) misses = 0;
    was = on;
    if (!some) return;
    Open o;
    o.kind = K_SOUND;
    o.core = idOf(core);
    o.node = S.id;
    o.len = S_BODY;
    o.start = S.start;
    o.num = ++S.num;
    p.when = S.when(idOf(core), now);
    hm::put(p, body);
    if (!seal(soundKey, o, body, raw)) return;
    bool ok = put(macOf(core), raw, S_WIRE);
    if (!ok && ++misses >= 4) {
        misses = 0;
        ok = reach(core, raw, S_WIRE);
    }
    if (ok) misses = 0;
    xSemaphoreTake(lock, portMAX_DELAY);
    talk->sent(o.num, ok, millis());
    xSemaphoreGive(lock);
}

// ---- light and button
static int light(uint32_t now) {
    static uint32_t since = 0;
    static bool was = false;
    const bool on = talking();
    if (on && !was) since = now;
    was = on;
    if (on)
        if (const int s = home::shown.light(now, true); s >= 0) return s;  // it listens for a yes
    if (on) return (now - since) % 1000 < 150 ? 0 : 100;                   // sound leaves it: on, with a short wink every second
    const int s = home::shown.light(now, false);
    if (s >= 0) return s;
    if (sorryAt && now - sorryAt < 1500) return (now - sorryAt) / 250 & 1 ? 0 : 100;
    sorryAt = 0;
    return home::is[0];
}
static void button(uint32_t now) {
    static bool down = false, held = false;
    static uint32_t at = 0;
    const bool is = digitalRead(KEY_PIN) == LOW;
    if (is != down && now - at >= BOUNCE_MS) {
        down = is;
        at = now;
        if (down)
            held = false;
        else if (!held && presses < 4)
            presses++;
    }
    if (down && !held && now - at >= HELD_MS) {
        held = true;
        if (hasMic) {
            micSet(!listens);
            home::shown.set(listens ? DONE_IT : NOT_DONE, now);
        }
    }
}

void setup() {
    ota::begin();  // before everything else: a new program that hangs or crashes is thrown out by itself
#ifdef MINI_BAD    // for the tests: a new version that must not stay. 1 crashes at once, 2 hangs, 3 runs and never speaks
    if (MINI_BAD == 1) abort();
    if (MINI_BAD == 2)
        for (;;) {
        }
#endif
    WiFi.persistent(false);
#ifdef MINI_BENCH
    Serial.setRxBufferSize(
        16384);  // the tests send seven pieces of sound ahead, 4480 bytes; what does not fit is lost without a word
#else
    Serial.setRxBufferSize(2048);  // a line of the pairing has 408 characters
#endif
    Serial.setTxBufferSize(4096);
    Serial.begin(115200);
    usbAlive();
    pinMode(KEY_PIN, INPUT_PULLUP);
    ledcAttach(LED, 5000, 8);
    ledcWrite(LED, 255);
    inQ = xQueueCreate(12, sizeof(In));
    sent = xSemaphoreCreateBinary();
    lock = xSemaphoreCreateMutex();
    {
        Preferences p;
        if (p.begin("hfmini", true)) {
            listens = p.getBool("mic", true);
            p.end();
        }
    }
#ifdef MINI_BENCH
    bench::setup();
    hasMic = earStart();
#else
    hasMic = earStart() && micThere();
#endif
    if (hasMic)
        if (void* k = malloc(sizeof(Talk))) {
            talk = new (k) Talk();
            talk->mute(!listens);
        }
    hasMic = talk != nullptr;
    home::count = home::describe(hasMic, listens);
    home::micSet = micSet;
    plug.things = home::things;
    plug.nThings = home::count;
    WiFi.mode(WIFI_STA);
    esp_wifi_set_ps(WIFI_PS_NONE);
    esp_wifi_set_max_tx_power(34);
    esp_now_init();
    esp_now_register_recv_cb(onRx);
    esp_now_register_send_cb(onTx);
    delay(200);
    WiFi.macAddress(plug.mac);
    begin();
    if (hasMic) xTaskCreate(ears, "ears", 6144, nullptr, 5, nullptr);
}
static void hello() {
    Serial.printf("\n{\"hidfi_mini\":\"" MINI_VERSION "\",\"mac\":\"%s\",\"home\":%s,\"microphone\":%s,\"listens\":%s,\"heap\":%u"
#ifdef MINI_BENCH
                  ",\"bench\":true"
#endif
                  "}\n",
                  WiFi.macAddress().c_str(), member ? "true" : "false", hasMic ? "true" : "false", listens ? "true" : "false",
                  (unsigned)ESP.getFreeHeap());
}
static void cable() {
    static char line[120];
    static size_t at = 0;
    // The driver can miss that something came (as it does when something goes, usb_alive.h): the bytes sit in the chip, nobody is
    // told, nothing new fits in, and the Mini would be deaf on its cable until it is unplugged. What sat there is lost; whoever
    // asked asks again.
    static uint32_t since = 0;
#ifdef MINI_BENCH
    if (bench::feeds()) since = millis();  // the sound is taken elsewhere
#endif
    if (Serial.available() || !usb_serial_jtag_ll_rxfifo_data_available())
        since = millis();
    else if (millis() - since > 30) {
        uint8_t z[64];
        while (usb_serial_jtag_ll_rxfifo_data_available()) usb_serial_jtag_ll_read_rxfifo(z, sizeof z);
        at = 0;
        memset(&lines, 0, sizeof lines);
    }
    while (Serial.available()) {
#ifdef MINI_BENCH
        if (bench::feeds()) return;
#endif
        const char c = Serial.read();
        const int n = lines.take(c);
        if (n) {
            uint8_t o[P_MAX];
            char l[P_LINE + 1];
            const size_t k = plug.take(lines.b, n, o);
            Serial.write((const uint8_t*)l, toLine(o, k, l));
            memset(&lines, 0, sizeof lines);
            if (plug.changed) begin();
        }
        if (c != '\n') {
            if (c != '\r' && at < sizeof line - 1) line[at++] = c;
            continue;
        }
        line[at] = 0;
        at = 0;
        if (!strcmp(line, "?")) hello();
#ifdef MINI_BENCH
        else if (line[0] && strncmp(line, "HFM ", 4))
            bench::order(line);
#endif
    }
}
// Time is asked for where it is compared, never handed on from the beginning of loop(): what came in meanwhile lies after it, and
// "since then" would be 49 days (four times found, 2026-12-28 and 29; tools/late.py looks for it).
void loop() {
    cable();
    button(millis());
#if defined(MINI_BAD) && MINI_BAD == 3
    member = false;
#endif
    if (member) {
        In x;
        while (xQueueReceive(inQ, &x, 0) == pdTRUE) taken(x);
        for (int i = 0; i < home::count; i++) {
            const Thing& t = home::things[i];
            if (t.does & READ) tells.is(t.no, home::is[t.no], millis());
        }
        say(millis());
        sound();
        ota::tick();
    }
    static int lit = -1;
    if (const int l = light(millis()); l != lit) {
        lit = l;
        ledcWrite(LED, 255 - l * 255 / 100);
    }
    vTaskDelay(1);
}
