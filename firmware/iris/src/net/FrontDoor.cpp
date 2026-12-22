#include "net/FrontDoor.hpp"

#include <Arduino.h>
#include <esp_idf_version.h>
#include <freertos/FreeRTOS.h>
#include <freertos/idf_additions.h>
#include <freertos/task.h>
#include <lwip/sockets.h>

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>

#include "IrisConfig.hpp"
#include "core/FrontDoor.hpp"
#include "net/Cert.hpp"
#include "net/Log.hpp"
#include "net/NetView.hpp"
#include "net/Tls.hpp"
#include "net/TlsMem.hpp"
#include "net/Ws.hpp"

// esp_http_server has no public call that takes over a connected socket. This file alone uses its internals: the
// listener's field, the request in work (hd_req_aux.sd), the session table (for_async_req, ws_handshake_done,
// ws_close), lru_counter, httpd_sess_new / _get / _close_lru_direct, httpd_is_sess_available, and
// httpd_req_async_handler_complete's own steps (giveBack). After an ESP-IDF update read httpd_main.c
// (httpd_accept_conn, httpd_server), httpd_sess.c, httpd_req_new and httpd_req_cleanup in httpd_parse.c and the
// async calls in httpd_txrx.c again, then change the version here.
#include "esp_httpd_priv.h"
#if ESP_IDF_VERSION != ESP_IDF_VERSION_VAL(5, 5, 5)
#error "net/FrontDoor.cpp uses esp_http_server internals checked for ESP-IDF 5.5.5 only"
#endif

namespace iris::door
{
namespace
{
constexpr uint32_t kStack = 12288;  // PSRAM: handshakes run on it, never flash or NVS (the pair comes from RAM)
constexpr uint32_t kRetryMs = 1000;  // a listener that could not be opened is tried again this often

httpd_handle_t server = nullptr;
std::atomic<uint8_t> waiting{0};  // bit i: handshake place i's session is in the server's queue, not taken over yet

// ---- httpd task (work items) ----
// The server's own listener goes: nothing reaches httpd but adopt(). Its select() and FD_ISSET skip a negative fd
// (ESP-IDF's own checked FD_SET), and lru_purge_enable is off, so it never accepts again.
void closeListener(void *)
{
    httpd_data *hd = static_cast<httpd_data *>(server);
    close(hd->listen_fd);
    hd->listen_fd = -1;
}

// A full pool closes its least recently used session for a new one: never an async one (a task is sending on it), never
// a WebSocket (it carries STOP).
bool makeRoom(httpd_data *hd)
{
    if (httpd_is_sess_available(hd))
        return true;
    bool idle = false;
    for (int i = 0; i < hd->config.max_open_sockets; ++i)
        idle = idle || (!hd->hd_sd[i].for_async_req && !hd->hd_sd[i].ws_handshake_done);
    if (!idle)
        return false;
    ws::keepFresh();
    httpd_sess_close_lru_direct(hd);
    return httpd_is_sess_available(hd);
}

// A ready session becomes an httpd one, as httpd_accept_conn does it (the socket options are set at the accept here).
// arg: its handshake place and its socket.
void adopt(void *arg)
{
    const auto v   = reinterpret_cast<uintptr_t>(arg);
    const int fd   = static_cast<int>(v & 0xFFFF);
    httpd_data *hd = static_cast<httpd_data *>(server);
    if (makeRoom(hd))
        httpd_sess_new(hd, fd);  // a failure closes fd through ws::onClose
    else
        tls::close(fd);
    waiting &= static_cast<uint8_t>(~(1u << (v >> 16)));  // its place is free only now, so the sessions stay counted
}

// ---- the front door's task ----
int listenOn(uint16_t port, int backlog)
{
    const int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd < 0)
        return -1;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    sockaddr_in addr{};
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0 && listen(fd, backlog) == 0 &&
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK) == 0)
        return fd;
    close(fd);
    return -1;
}

struct Shake
{
    int fd = -1;
    HandshakeTime time;
    tls::Step step;
    bool queued = false;  // the server's from now on, only its place is still held
};
struct Plain
{
    int fd = -1;
    uint32_t t0;
    size_t len;
    char head[kHeadMax];
};

template <class T, size_t N> T *freeOf(T (&all)[N])
{
    for (T &x : all)
        if (x.fd < 0)
            return &x;
    return nullptr;
}

void keepAlive(int fd)
{
    int v = 1;
    setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &v, sizeof(v));
    v = cfg::kKeepIdleS;
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &v, sizeof(v));
    v = cfg::kKeepIntervalS;
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &v, sizeof(v));
    v = cfg::kKeepCount;
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &v, sizeof(v));
}

// One pass of a connection's handshake; place `i` is free again (fd -1) once failed or too slow, or taken over (run).
void goOn(Shake &s, unsigned i, bool ready, bool crowded)
{
    const uint8_t bit = static_cast<uint8_t>(1u << i);
    if (s.queued)
        return;
    if (s.step != tls::Step::Ready && ready)
        s.step = tls::step(s.fd);
    if (s.step == tls::Step::Ready)
    {
        // The httpd work queue is short: when it is full, again next pass. No limit: the client has done its part, and
        // an upload may hold the server for longer than a handshake may take.
        waiting |= bit;
        const uintptr_t arg = (uintptr_t{i} << 16) | static_cast<uintptr_t>(s.fd);
        s.queued            = httpd_queue_work(server, adopt, reinterpret_cast<void *>(arg)) == ESP_OK;
        if (!s.queued)
            waiting &= static_cast<uint8_t>(~bit);
        return;
    }
    if (s.step == tls::Step::Failed || s.time.over(millis(), tls::progress(s.fd), tls::heard(s.fd), crowded))
    {
        tls::close(s.fd);
        s.fd = -1;
    }
}

void answer(Plain &p, bool https)
{
    static const char kNoCert[] = "HTTP/1.1 503 Service Unavailable\r\nContent-Type: text/plain\r\nCache-Control: no-store\r\n"
                                  "Connection: close\r\n\r\nOAC Iris could not make its certificate, so the page is off. "
                                  "Restart it; if this stays, see its log on the USB console.\r\n";
    char out[kHeadMax];
    size_t n = sizeof(kNoCert) - 1;
    if (https)
    {
        const netview::View v = netview::read();
        sockaddr_in self{};
        socklen_t len = sizeof(self);
        getsockname(p.fd, reinterpret_cast<sockaddr *>(&self), &len);
        n = redirect(p.head, p.len, v.staIp, v.apIp, self.sin_addr.s_addr, out, sizeof(out));
    }
    send(p.fd, https ? out : kNoCert, n, MSG_DONTWAIT);  // a fresh socket's send buffer holds it
    shutdown(p.fd, SHUT_WR);
}

void goOn(Plain &p, bool ready, bool https)
{
    bool over = millis() - p.t0 >= cfg::kPlainMs;
    if (ready)
    {
        const int r = recv(p.fd, p.head + p.len, sizeof(p.head) - p.len, MSG_DONTWAIT);
        if (r > 0)
            p.len += static_cast<size_t>(r);
        else if (r == 0 || (errno != EAGAIN && errno != EWOULDBLOCK))
            over = true;
        if (p.len == sizeof(p.head) || headDone(p.head, p.len))
        {
            answer(p, https);
            over = true;
        }
    }
    if (over)
    {
        close(p.fd);
        p.fd = -1;
    }
}

void run(void *)
{
    // No client can come before Iris has an address, and only with the radio on is the random generator a true one: it
    // makes the key of the session tickets now.
    for (netview::View v = netview::read(); !v.staIp && !v.apIp; v = netview::read())
        vTaskDelay(pdMS_TO_TICKS(100));
    cert::Pair pair;
    const bool https = cert::take(pair) && tls::begin(pair);
    pair.wipe();
    int secure = -1, plain = -1;
    uint32_t triedMs  = 0;
    bool tried        = false;
    const auto listen = [&] {
        if ((secure >= 0 || !https) && plain >= 0)
            return;
        if (tried && millis() - triedMs < kRetryMs)
            return;
        // With CONFIG_LWIP_MAX_ACTIVE_TCP (32) the full backlogs, handshakes and sessions still leave :4030 its own.
        if (https && secure < 0)
            secure = listenOn(cfg::kHttpsPort, 4);
        if (plain < 0)
            plain = listenOn(cfg::kHttpPort, 2);
        const bool up = (secure >= 0 || !https) && plain >= 0;
        if (!tried || up)
            blog::printf("https: port %u %s, port %u %s\n", static_cast<unsigned>(cfg::kHttpsPort),
                         !https ? "off (no certificate)" : secure >= 0 ? "ok" : "FAILED, trying again",
                         static_cast<unsigned>(cfg::kHttpPort), plain >= 0 ? "ok" : "FAILED, trying again");
        tried   = true;
        triedMs = millis();
    };
    listen();
    tlsmem::log("https up");

    Shake shakes[cfg::kHandshakes];
    Plain plains[cfg::kPlainClients];
    for (;;)
    {
        vTaskDelay(1);  // a flood of connections must not starve the idle task (watchdog)
        listen();
        fd_set rd, wr;
        FD_ZERO(&rd);
        FD_ZERO(&wr);
        int top        = -1;
        bool active    = (https && secure < 0) || plain < 0;  // look again soon
        const auto add = [&](int fd, fd_set &set) {
            if (fd < 0)
                return;
            FD_SET(fd, &set);
            top = fd > top ? fd : top;
        };
        if (freeOf(plains))
            add(plain, rd);
        for (unsigned i = 0; i < cfg::kHandshakes; ++i)
            if (shakes[i].queued && !(waiting & (1u << i)))  // the server has it
            {
                shakes[i].fd     = -1;
                shakes[i].queued = false;
            }
        if (freeOf(shakes))
            add(secure, rd);  // every place taken: new clients wait in the backlog
        for (const Shake &s : shakes)
        {
            active = active || s.fd >= 0;
            if (s.fd >= 0 && s.step != tls::Step::Ready)
                add(s.fd, s.step == tls::Step::Write ? wr : rd);
        }
        for (const Plain &p : plains)
        {
            active = active || p.fd >= 0;
            add(p.fd, rd);
        }
        timeval tv{};
        tv.tv_usec = 50000;  // the limits' resolution, a full httpd work queue's and a listener's next try
        if (top < 0 || select(top + 1, &rd, &wr, nullptr, active ? &tv : nullptr) < 0)
        {
            vTaskDelay(pdMS_TO_TICKS(1000));  // no listener, or no memory: never a busy loop
            continue;
        }
        const bool crowded = !freeOf(shakes);
        for (unsigned i = 0; i < cfg::kHandshakes; ++i)
            if (Shake &s = shakes[i]; s.fd >= 0)
                goOn(s, i, FD_ISSET(s.fd, &rd) || FD_ISSET(s.fd, &wr), crowded);
        for (Plain &p : plains)
            if (p.fd >= 0)
                goOn(p, FD_ISSET(p.fd, &rd), https);
        if (secure >= 0 && FD_ISSET(secure, &rd))
            if (const int fd = accept(secure, nullptr, nullptr); fd >= 0)
            {
                keepAlive(fd);
                Shake *s = freeOf(shakes);
                if (s && tls::open(fd))
                {
                    s->fd     = fd;
                    s->time.start(millis());
                    s->step   = tls::Step::Read;
                    s->queued = false;
                }
                else
                    tls::close(fd);  // no memory
            }
        if (plain >= 0 && FD_ISSET(plain, &rd))
            if (const int fd = accept(plain, nullptr, nullptr); fd >= 0)
            {
                Plain *p = freeOf(plains);
                p->fd    = fd;  // there is one: only then the listener was looked at
                p->t0    = millis();
                p->len   = 0;
            }
    }
}
}  // namespace

int requestFd()
{
    const httpd_data *hd = static_cast<httpd_data *>(server);
    return hd && hd->hd_req_aux.sd ? hd->hd_req_aux.sd->fd : -1;
}

uint64_t requestCount() { return static_cast<httpd_data *>(server)->lru_counter; }

void endOnce(int fd)
{
    if (sock_db *s = httpd_sess_get(static_cast<httpd_data *>(server), fd))
        s->ws_close = false;
}

void giveBack(httpd_req_t *req)
{
    httpd_req_aux *aux = static_cast<httpd_req_aux *>(req->aux);
    httpd_handle_t hd  = req->handle;
    free(aux->scratch);
    free(aux->resp_hdrs);
    sock_db *sd = aux->sd;
    free(aux);
    free(req);
    sd->for_async_req = false;
    // Wakes the server so that it looks at the session again. A full queue wakes it as well: it reads one message a pass.
    httpd_queue_work(hd, [](void *) {}, nullptr);
}

bool begin(httpd_handle_t s)
{
    server = s;
    // Priority 2, below httpd (5): a handshake's maths never holds a request; core 0, away from the loop (core 1).
    return httpd_queue_work(server, closeListener, nullptr) == ESP_OK &&
           xTaskCreatePinnedToCoreWithCaps(run, "door", kStack, nullptr, tskIDLE_PRIORITY + 2, nullptr, 0,
                                           MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) == pdPASS;
}
}  // namespace iris::door
