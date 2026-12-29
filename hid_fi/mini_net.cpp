#include "mini_net.h"
#include <errno.h>
#include <fcntl.h>
#include <lwip/sockets.h>

static int answer(int g) { return g > 0 ? g : g < 0 && (errno == EAGAIN || errno == EWOULDBLOCK) ? 0 : -1; }

int mininet_door(uint16_t port) {
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    const int on = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    fcntl(fd, F_SETFL, O_NONBLOCK);
    sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(fd, (sockaddr*)&a, sizeof a) || listen(fd, 2)) {
        close(fd);
        return -1;
    }
    return fd;
}
int mininet_visitor(int door) {
    const int fd = accept(door, nullptr, nullptr);
    if (fd < 0) return -1;
    const int on = 1;
    fcntl(fd, F_SETFL, O_NONBLOCK);
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
    return fd;
}
int mininet_get(int fd, uint8_t* b, size_t n) { return answer(recv(fd, b, n, 0)); }
int mininet_put(int fd, const uint8_t* b, size_t n) { return answer(send(fd, b, n, 0)); }
void mininet_close(int fd) { close(fd); }
#ifdef HM_BENCH_KEY
#include <esp_log.h>
#include <esp_private/wifi.h>
#include <esp_wifi.h>
#include <lwip/stats.h>
// The test build only: what the WiFi driver itself counts, onto the COM cable (E51: a network that carries nothing, though
// joined).
void mininet_dump() {
    esp_log_level_set("*", ESP_LOG_INFO);
    esp_log_level_set("wifi", ESP_LOG_INFO);
    wifi_ps_type_t ps;
    esp_wifi_get_ps(&ps);
    uint8_t pri;
    wifi_second_chan_t sec;
    esp_wifi_get_channel(&pri, &sec);
    wifi_ap_record_t ap = {};
    const esp_err_t joined = esp_wifi_sta_get_ap_info(&ap);
    bool pro = false;
    esp_wifi_get_promiscuous(&pro);
    printf("[DUMP] ps %d channel %u/%d joined %d primary %u rssi %d phy b%d g%d n%d ax%d promiscuous %d\n", ps, pri, sec, joined,
           ap.primary, ap.rssi, ap.phy_11b, ap.phy_11g, ap.phy_11n, ap.phy_11ax, pro);
    esp_wifi_internal_set_log_level(WIFI_LOG_DEBUG);
    esp_wifi_statis_dump(0xFFFFFFFF);
    vTaskDelay(pdMS_TO_TICKS(300));
    esp_wifi_internal_set_log_level(WIFI_LOG_ERROR);
}
#else
void mininet_dump() {}
#endif
