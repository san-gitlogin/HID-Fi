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
    if (bind(fd, (sockaddr*)&a, sizeof a) || listen(fd, 2)) { close(fd); return -1; }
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
