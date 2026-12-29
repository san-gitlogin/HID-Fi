// The three calls to the network of slow_client.h. In a file of their own because <lwip/sockets.h> redefines names that the sketch uses (mini_net.h).
#include "slow_client_net.h"
#include <errno.h>
#include <lwip/sockets.h>

int slow_put(int fd, const char* b, size_t n) {
    const int g = send(fd, b, n, MSG_DONTWAIT);
    return g > 0 ? g : g < 0 && (errno == EAGAIN || errno == EWOULDBLOCK) ? 0 : -1;
}
int slow_look(int fd, char* b, size_t n) { return recv(fd, b, n, MSG_PEEK | MSG_DONTWAIT); }
bool slow_room(int fd, uint32_t ms) {
    fd_set w;
    FD_ZERO(&w);
    FD_SET(fd, &w);
    timeval t = {(time_t)(ms / 1000), (suseconds_t)(ms % 1000 * 1000)};
    return select(fd + 1, nullptr, &w, nullptr, &t) > 0;
}
