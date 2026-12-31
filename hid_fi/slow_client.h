#pragma once
// Nobody waits for a phone that has gone (D-69). The keyboard and the mouse live in loop(), and so do the pages: up to v5.1 and until this file,
// a phone that asked for the page and left the WiFi held loop() for 10 s, half a request for 5 s, and nobody had to know the PIN for it.
#include <WebServer.h>
#include <WebSocketsServer.h>
#include "slow_client_net.h"

// A page on its way out, a bite whenever the phone takes one. The web server lets go of the connection, and here it goes on.
struct PageOut {
    static constexpr int MOST = 4;               // a browser opens the page once; four phones at the same moment
    static constexpr uint32_t GONE_MS = 15000;   // took nothing for so long: it is not coming back
    struct One {
        NetworkClient c;
        char head[256];
        size_t headAt = 0, headLen = 0;
        const char* p = nullptr;
        size_t left = 0;
        uint32_t moved = 0;
        bool on = false;
    } one[MOST];
    void begin(const NetworkClient& c, const char* type, const char* mark, const char* body, size_t n) {
        One* at = &one[0];
        for (auto& o : one) {
            if (!o.on) {
                at = &o;
                break;
            }
            if ((int32_t)(o.moved - at->moved) < 0) at = &o;      // all taken: the one that has been still for longest makes way
        }
        end(*at);
        at->c = c;
        at->headLen = snprintf(at->head, sizeof at->head, "HTTP/1.1 200 OK\r\nContent-Type: %s\r\nContent-Encoding: gzip\r\nETag: %s\r\nCache-Control: no-cache\r\nContent-Length: %u\r\nConnection: close\r\n\r\n", type, mark, (unsigned)n);
        at->headAt = 0;
        at->p = body;
        at->left = n;
        at->moved = millis();
        at->on = true;
        tick();
    }
    void tick() {
        for (auto& o : one)
            if (o.on && !go(o)) end(o);
    }

private:
    static void end(One& o) {
        if (o.on) o.c.stop();
        o.c = NetworkClient();
        o.on = false;
    }
    static bool go(One& o) {
        for (int k = 0; k < 4; k++) {
            const bool h = o.headAt < o.headLen;
            const char* from = h ? o.head + o.headAt : o.p;
            const size_t n = h ? o.headLen - o.headAt : min(o.left, (size_t)5744);
            if (!n) return false;                                 // all of it is out: closing sends what is still on its way
            const int g = slow_put(o.c.fd(), from, n);
            if (g < 0) return false;
            if (!g) return millis() - o.moved < GONE_MS;
            o.moved = millis();
            if (h) {
                o.headAt += g;
            } else {
                o.p += g;
                o.left -= g;
            }
        }
        return true;
    }
};

// The web server reads a request only when it is there: its own reading waits up to 5 s for the rest of a line or a body.
class PatientServer : public WebServer {
public:
    using WebServer::WebServer;
    void handleClient() override {
        if (_currentStatus == HC_NONE) {
            _currentClient = _server.accept();
            if (!_currentClient) {
                if (_nullDelay) delay(1);
                return;
            }
            _currentStatus = HC_WAIT_READ;
            _statusChange = millis();
        }
        if (_currentStatus == HC_WAIT_READ && _currentClient.connected() && _currentClient.available() && !whole(_currentClient.fd(), _currentClient.available())) {
            if (millis() - _statusChange > 5000) {
                _currentClient.stop();
                _currentClient = NetworkClient();
                _currentStatus = HC_NONE;
            }
            return;
        }
        WebServer::handleClient();
    }

private:
    // Is there an end of the headers, and the body they announce? A look, nothing is taken. The look sees the first packet only: with more behind it, or
    // more than fits into the window, the server reads as it always did.
    static bool whole(int fd, int there) {
        static char b[1537];
        const int n = slow_look(fd, b, sizeof b - 1);
        if (n <= 0 || there > n || n >= (int)sizeof b - 1) return true;
        b[n] = 0;
        const char* e = strstr(b, "\r\n\r\n");
        if (!e) return false;
        const char* l = strcasestr(b, "\r\nContent-Length:");
        const long body = l && l < e ? atol(l + 17) : 0;
        return body <= 0 || body > 4000 || there >= (e - b) + 4 + body;
    }
};

// The live lines. A message to a page that takes nothing would wait for up to 10 s; a page that has been dropped opens its line again by itself.
class PatientSockets : public WebSocketsServer {
public:
    using WebSocketsServer::WebSocketsServer;
    // Before every message. 2.5 s: one lost packet is sent again within that time.
    bool takes(uint8_t n) { return n < WEBSOCKETS_SERVER_CLIENT_MAX && clientIsConnected(n) && (room(n, 2500) || (_clients[n].tcp->stop(), false)); }
    // From loop(): the library's own signs of life (enableHeartbeat) must not meet a line that is stuck either.
    void tick() {
        if (millis() - lookedAt < 500) return;
        lookedAt = millis();
        for (int n = 0; n < WEBSOCKETS_SERVER_CLIENT_MAX; n++) {
            if (!clientIsConnected(n) || room(n, 0))
                stuck[n] = 0;
            else if (++stuck[n] > 8)
                _clients[n].tcp->stop();
        }
    }

private:
    uint32_t lookedAt = 0;
    uint8_t stuck[WEBSOCKETS_SERVER_CLIENT_MAX] = {};
    bool room(uint8_t n, uint32_t ms) {
        const int fd = _clients[n].tcp ? _clients[n].tcp->fd() : -1;
        return fd < 0 || slow_room(fd, ms);                       // no line any more: the library notices that itself
    }
};
