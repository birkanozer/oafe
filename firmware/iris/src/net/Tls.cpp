#include "net/Tls.hpp"

#include <Arduino.h>
#include <esp_http_server.h>
#include <esp_random.h>
#include <lwip/sockets.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/pk.h>
#include <mbedtls/platform.h>
#include <mbedtls/ssl.h>
#include <mbedtls/ssl_ticket.h>
#include <mbedtls/x509_crt.h>

#include <cerrno>
#include <new>

#include "IrisConfig.hpp"
#include "core/IoLimit.hpp"
#include "net/Log.hpp"

namespace iris::tls
{
namespace
{
constexpr uint32_t kNoStall     = INT32_MAX;  // only the deadline ends a wait
constexpr uint32_t kGraceMs     = 50;
constexpr uint32_t kPartGraceMs = 500;  // a handshake part does up to 0.3 s of maths before it sends
constexpr uint32_t kTicketLifeS = 86400;  // a phone comes back without the full handshake for a day (until a reboot)

struct Session
{
    mbedtls_ssl_context ssl;
    int fd;
    uint32_t sendMs;  // each stall of a send() may last this long
    IoLimit limit;    // set anew before every operation that can touch the socket
    bool heard;
    bool ended;    // the close message is out (or could not go)
    size_t retry;  // the record still waiting is a send() that timed out: its length
};
Session *byFd[CONFIG_LWIP_MAX_SOCKETS];  // a socket's session: made by the front door, gone in close()

mbedtls_ssl_config conf;
mbedtls_x509_crt crt;
mbedtls_pk_context key;
mbedtls_ssl_ticket_context tickets;

Session *of(int fd)
{
    const int i = fd - LWIP_SOCKET_OFFSET;
    return i >= 0 && i < CONFIG_LWIP_MAX_SOCKETS ? byFd[i] : nullptr;
}

// The hardware generator, a true one only while the radio is on: the front door calls begin() after that, and later a
// client is there. It has no state to lock.
int rng(void *, unsigned char *p, size_t n)
{
    esp_fill_random(p, n);
    return 0;
}

// Core 0's idle task feeds the 5 s watchdog, AES is software, and a client that never pauses gives no call a reason to
// wait, so the task sleeps a tick now and then. Every loop a client can feed, here and in the callers, reads or sends
// through one of the two functions below, so this is the one place for it.
void breathe()
{
    static thread_local uint32_t restMs = 0;
    const uint32_t every = uxTaskPriorityGet(nullptr) > tskIDLE_PRIORITY + 2 ? 250 : 10;  // httpd: seldom, a STOP waits
    if (millis() - restMs < every)
        return;
    vTaskDelay(1);
    restMs = millis();
}

bool wouldBlock() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR; }

// Waits for the socket, stalled since t0; false: time is up.
bool await(const Session &s, bool write, uint32_t t0)
{
    const uint32_t left = s.limit.waitMs(millis(), t0);
    if (left == 0)
        return false;
    fd_set set;
    FD_ZERO(&set);
    FD_SET(s.fd, &set);
    timeval tv{};
    tv.tv_sec  = left / 1000;
    tv.tv_usec = (left % 1000) * 1000;
    return select(s.fd + 1, write ? nullptr : &set, write ? &set : nullptr, nullptr, &tv) != 0;  // an error: the call shows it
}

int bioSend(void *ctx, const unsigned char *p, size_t n)
{
    const Session &s = *static_cast<Session *>(ctx);
    breathe();
    const uint32_t t0 = millis();
    if (!s.limit.open(t0))
        return MBEDTLS_ERR_SSL_WANT_WRITE;
    for (;;)
    {
        const int r = ::send(s.fd, p, n, MSG_DONTWAIT);
        if (r >= 0)
            return r;
        if (!wouldBlock())
            return MBEDTLS_ERR_NET_SEND_FAILED;
        if (!await(s, true, t0))
            return MBEDTLS_ERR_SSL_WANT_WRITE;
    }
}

int bioRecv(void *ctx, unsigned char *p, size_t n)
{
    Session &s = *static_cast<Session *>(ctx);
    breathe();
    const uint32_t t0 = millis();
    if (!s.limit.open(t0))
        return MBEDTLS_ERR_SSL_WANT_READ;
    for (;;)
    {
        const int r = ::recv(s.fd, p, n, MSG_DONTWAIT);
        s.heard     = s.heard || r > 0;
        if (r >= 0)
            return r;
        if (!wouldBlock())
            return MBEDTLS_ERR_NET_RECV_FAILED;
        if (!await(s, false, t0))
            return MBEDTLS_ERR_SSL_WANT_READ;
    }
}

bool wants(int r) { return r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE; }

// Sends what an earlier write left in the record buffer. 0: nothing waits any more, else the httpd error.
int flush(Session &s)
{
    if (s.ssl.MBEDTLS_PRIVATE(out_left) == 0)
        return 0;
    static const unsigned char none = 0;
    const int r = mbedtls_ssl_write(&s.ssl, &none, 1);  // with a record waiting it only sends that one
    return r > 0 ? 0 : wants(r) ? HTTPD_SOCK_ERR_TIMEOUT : HTTPD_SOCK_ERR_FAIL;
}

// send() within the limits set before.
int write(Session &s, const char *buf, size_t n)
{
    if (s.ended)
        return HTTPD_SOCK_ERR_FAIL;
    if (const int e = flush(s))
        return e;
    if (s.retry)  // the caller's second try with the same bytes: they are out now
    {
        const size_t done = s.retry;
        s.retry           = 0;
        return static_cast<int>(done);
    }
    const int r = mbedtls_ssl_write(&s.ssl, reinterpret_cast<const unsigned char *>(buf), n);
    if (r >= 0)
        return r;
    if (!wants(r))
        return HTTPD_SOCK_ERR_FAIL;
    const size_t max = static_cast<size_t>(mbedtls_ssl_get_max_out_record_payload(&s.ssl));
    s.retry          = n < max ? n : max;
    return HTTPD_SOCK_ERR_TIMEOUT;
}
}  // namespace

bool begin(const cert::Pair &pair)
{
    static const int kSuites[] = {MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256, 0};
    mbedtls_ssl_config_init(&conf);
    mbedtls_x509_crt_init(&crt);
    mbedtls_pk_init(&key);
    mbedtls_ssl_ticket_init(&tickets);
    const char *what = "certificate";
    int r            = mbedtls_x509_crt_parse_der(&crt, pair.cert, pair.certLen);
    if (r == 0)
    {
        what = "key";
        r    = mbedtls_pk_parse_key(&key, pair.key, pair.keyLen, nullptr, 0, rng, nullptr);
    }
    if (r == 0)
    {
        what = "config";
        r = mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_SERVER, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
    }
    if (r == 0)
    {
        mbedtls_ssl_conf_rng(&conf, rng, nullptr);
        mbedtls_ssl_conf_min_tls_version(&conf, MBEDTLS_SSL_VERSION_TLS1_2);
        mbedtls_ssl_conf_max_tls_version(&conf, MBEDTLS_SSL_VERSION_TLS1_2);
        mbedtls_ssl_conf_ciphersuites(&conf, kSuites);
        r = mbedtls_ssl_conf_own_cert(&conf, &crt, &key);
    }
    if (r == 0)
    {
        what = "tickets";
        r    = mbedtls_ssl_ticket_setup(&tickets, rng, nullptr, MBEDTLS_CIPHER_AES_256_GCM, kTicketLifeS);
    }
    if (r != 0)
    {
        blog::printf("https: %s failed: mbed -0x%x\n", what, static_cast<unsigned>(-r));
        return false;
    }
    mbedtls_ssl_conf_session_tickets_cb(&conf, mbedtls_ssl_ticket_write, mbedtls_ssl_ticket_parse, &tickets);
    return true;
}

bool open(int fd)
{
    const int i = fd - LWIP_SOCKET_OFFSET;
    if (i < 0 || i >= CONFIG_LWIP_MAX_SOCKETS || byFd[i])
        return false;
    void *m = mbedtls_calloc(1, sizeof(Session));  // net/TlsMem: PSRAM
    if (!m)
        return false;
    Session *s = new (m) Session();
    s->fd      = fd;
    s->sendMs  = cfg::kHttpStallMs;
    mbedtls_ssl_init(&s->ssl);
    if (mbedtls_ssl_setup(&s->ssl, &conf) != 0)
    {
        mbedtls_ssl_free(&s->ssl);
        mbedtls_free(m);
        return false;
    }
    mbedtls_ssl_set_bio(&s->ssl, s, bioSend, bioRecv, nullptr);
    byFd[i] = s;
    return true;
}

Step step(int fd)
{
    Session *s = of(fd);
    if (!s)
        return Step::Failed;
    while (!mbedtls_ssl_is_handshake_over(&s->ssl))
    {
        s->limit    = {static_cast<uint32_t>(millis()), 0, kPartGraceMs};
        const int r = mbedtls_ssl_handshake_step(&s->ssl);
        vTaskDelay(1);  // up to 0.2 s of maths a part: a row of handshakes must not starve the idle task (watchdog)
        if (r != 0)
            return r == MBEDTLS_ERR_SSL_WANT_READ    ? Step::Read
                   : r == MBEDTLS_ERR_SSL_WANT_WRITE ? Step::Write
                                                     : Step::Failed;
    }
    return Step::Ready;
}

bool heard(int fd)
{
    const Session *s = of(fd);
    return s && s->heard;
}

int progress(int fd)
{
    const Session *s = of(fd);
    const int state  = s ? s->ssl.MBEDTLS_PRIVATE(state) : 0;
    return state > MBEDTLS_SSL_CLIENT_HELLO ? state : 0;
}

bool has(int fd) { return of(fd) != nullptr; }

int send(int fd, const char *buf, size_t n, uint32_t totalMs)
{
    Session *s = of(fd);
    if (!s)
        return HTTPD_SOCK_ERR_FAIL;
    s->limit = {static_cast<uint32_t>(millis()) + totalMs, s->sendMs, kGraceMs};
    return write(*s, buf, n);
}

int recv(int fd, char *buf, size_t n, uint32_t totalMs)
{
    Session *s = of(fd);
    if (!s)
        return HTTPD_SOCK_ERR_FAIL;
    s->limit    = {static_cast<uint32_t>(millis()) + totalMs, cfg::kHttpStallMs, kGraceMs};
    const int r = mbedtls_ssl_read(&s->ssl, reinterpret_cast<unsigned char *>(buf), n);
    if (r >= 0)
        return r;
    return r == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || r == MBEDTLS_ERR_SSL_CONN_EOF ? 0
           : wants(r)                                                             ? HTTPD_SOCK_ERR_TIMEOUT
                                                                                  : HTTPD_SOCK_ERR_FAIL;
}

size_t pending(int fd)
{
    const Session *s = of(fd);
    return s ? mbedtls_ssl_get_bytes_avail(&s->ssl) : 0;
}

uint32_t setSendTimeout(int fd, uint32_t ms)
{
    Session *s = of(fd);
    if (!s)
        return ms;
    const uint32_t old = s->sendMs;
    s->sendMs          = ms;
    return old;
}

bool sendBy(int fd, const void *buf, size_t n, uint32_t deadline)
{
    Session *s = of(fd);
    if (!s)
        return false;
    s->limit      = {deadline, kNoStall, kGraceMs};
    const char *p = static_cast<const char *>(buf);
    while (n > 0)
    {
        const int r = write(*s, p, n);
        if (r <= 0)
            return false;
        p += r;
        n -= static_cast<size_t>(r);
    }
    return true;
}

int push(int fd, const char *buf, size_t n, uint32_t ms)
{
    Session *s = of(fd);
    if (!s)
        return HTTPD_SOCK_ERR_FAIL;
    s->limit = {static_cast<uint32_t>(millis()) + ms, kNoStall, kGraceMs};
    if (const int e = flush(*s))
        return e;
    const int r = write(*s, buf, n);
    if (r != HTTPD_SOCK_ERR_TIMEOUT)
        return r;
    s->retry = 0;  // the record is whole in the session's buffer and goes out before anything else
    return static_cast<int>(n);
}

bool gone(int fd)
{
    Session *s = of(fd);
    if (!s)
        return true;
    s->limit = {static_cast<uint32_t>(millis()), 0, kGraceMs};
    unsigned char tmp[64];
    const int r = mbedtls_ssl_read(&s->ssl, tmp, sizeof(tmp));
    return r <= 0 && !wants(r);
}

void end(int fd, bool both)
{
    Session *s = of(fd);
    if (!s)
        return;
    if (!s->ended && s->ssl.MBEDTLS_PRIVATE(out_left) == 0)  // a half-sent record cannot be closed cleanly
    {
        s->limit = {static_cast<uint32_t>(millis()), 0, kGraceMs};
        mbedtls_ssl_close_notify(&s->ssl);  // no-op before the handshake's end
    }
    s->ended = true;
    shutdown(fd, both ? SHUT_RDWR : SHUT_WR);
}

bool stalled(int fd)
{
    const Session *s = of(fd);
    return s && s->retry > 0;
}

void close(int fd)
{
    if (Session *s = of(fd))
    {
        if (!s->ended)
            end(fd, false);
        byFd[fd - LWIP_SOCKET_OFFSET] = nullptr;
        mbedtls_ssl_free(&s->ssl);
        mbedtls_free(s);
    }
    ::close(fd);
}
}  // namespace iris::tls
