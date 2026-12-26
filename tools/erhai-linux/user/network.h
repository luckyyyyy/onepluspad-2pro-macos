// SPDX-License-Identifier: BSD-2-Clause-Patent
// Userspace IPv4 NAT with libslirp. Called only while holding the device lock.
#include <arpa/inet.h>
#include <poll.h>
#include <libslirp.h>
static Slirp *net;
static unsigned netTX, netRX, drops;
static struct pollfd fds[512];
static int nfds;
static U nextPoll;
static slirp_ssize_t netReceive(const void *frame, size_t len, void *ctx) {
    (void)ctx;
    if (len > sizeof(rx) - 12 || rxlen) {
        drops++;
        return len;
    }
    memset(rx, 0, 12);
    memcpy(rx + 12, frame, len);
    rxlen = len + 12;
    process(&devices[2], 0);
    netRX++;
    return len;
}
static int64_t ticks(void *ctx) {
    (void)ctx;
    return now();
}
static void sockChange(slirp_os_socket s, void *ctx) {
    (void)s;
    (void)ctx;
}
static void netWake(void *ctx) {
    (void)ctx;
    nextPoll = 0;
}
static void netError(const char *msg, void *ctx) {
    (void)ctx;
    fprintf(stderr, "slirp: %s\n", msg);
}
static int netAdd(slirp_os_socket fd, int ev, void *ctx) {
    (void)ctx;
    if (nfds == 512)
        return -1;
    int i = nfds++;
    short e = 0;
    if (ev & SLIRP_POLL_IN)
        e |= POLLIN;
    if (ev & SLIRP_POLL_OUT)
        e |= POLLOUT;
    if (ev & SLIRP_POLL_PRI)
        e |= POLLPRI;
    fds[i] = (struct pollfd){fd, e, 0};
    return i;
}
static int netGet(int idx, void *ctx) {
    (void)ctx;
    if (idx < 0 || idx >= nfds)
        return 0;
    int ev = fds[idx].revents, r = 0;
    if (ev & POLLIN)
        r |= SLIRP_POLL_IN;
    if (ev & POLLOUT)
        r |= SLIRP_POLL_OUT;
    if (ev & POLLPRI)
        r |= SLIRP_POLL_PRI;
    if (ev & POLLERR)
        r |= SLIRP_POLL_ERR;
    if (ev & POLLHUP)
        r |= SLIRP_POLL_HUP;
    return r;
}
static void pump(void) {
    if (!net)
        return;
    U n = now();
    if (n < nextPoll)
        return;
    nextPoll = n + 250000;
    nfds = 0;
    uint32_t timeout = 0;
    slirp_pollfds_fill_socket(net, &timeout, netAdd, NULL);
    int rc = poll(fds, nfds, 0);
    slirp_pollfds_poll(net, rc < 0, netGet, NULL);
}
static int netStart(void) {
    static const SlirpCb cb = {.send_packet = netReceive,
                               .guest_error = netError,
                               .clock_get_ns = ticks,
                               .register_poll_socket = sockChange,
                               .unregister_poll_socket = sockChange,
                               .notify = netWake};
    SlirpConfig cfg = {.version = 6, .in_enabled = true, .disable_host_loopback = true};
    inet_pton(AF_INET, "192.0.2.0", &cfg.vnetwork);
    inet_pton(AF_INET, "255.255.255.0", &cfg.vnetmask);
    inet_pton(AF_INET, "192.0.2.1", &cfg.vhost);
    inet_pton(AF_INET, "192.0.2.3", &cfg.vnameserver);
    inet_pton(AF_INET, "192.0.2.15", &cfg.vdhcp_start);
    net = slirp_new(&cfg, &cb, NULL);
    return net ? 0 : -1;
}
static void transmit(Buffer *b, int n) {
    uint8_t buf[2048];
    unsigned len = 0;
    for (int i = 0; i < n; i++) {
        if (b[i].write || b[i].len > sizeof(buf) - len) {
            drops++;
            return;
        }
        memcpy(buf + len, b[i].p, b[i].len);
        len += b[i].len;
    }
    if (len < 26 || !net)
        return;
    netTX++;
    slirp_input(net, buf + 12, len - 12);
}
