#pragma once

#if defined(OAC_SELFTEST) || defined(OAC_SESSIONTEST)

#include <cstddef>
#include <cstdint>

// Self-test only (-DOAC_SELFTEST): raw loopback socket helpers, so every request sets exactly the Host, Origin and
// Content-Length a test needs (esp_http_client rewrites Host and refuses a lying Content-Length). On port 443 each
// socket carries a TLS session (the certificate is not checked: it is this Iris's own); the helpers below find it by fd.
namespace iris::selftest
{
// TCP connect to 127.0.0.1:port with send/receive timeouts of timeoutMs, and on port 443 the TLS handshake (resumed from
// the session before it when Iris agrees). -1 on failure.
int dial(uint16_t port, uint32_t timeoutMs = 5000);
void hangUp(int fd);  // closes a dial()'s socket and its TLS session
bool sendStr(int fd, const char *s);
bool sendBytes(int fd, const void *p, size_t n);
size_t readN(int fd, uint8_t *p, size_t n);  // exactly n bytes, or fewer on close/timeout
// Reads byte by byte until "\r\n\r\n" (included, nothing past it consumed) or cap-1 bytes; NUL-terminated.
bool readHead(int fd, char *head, size_t cap);

struct Resp
{
    int status = 0;
    char head[1024]{};
    uint8_t *body = nullptr;  // shared PSRAM buffer, valid until the next request
    size_t bodyLen = 0;
    bool complete  = false;  // the whole body came (Content-Length or chunked end)
};
// One HTTP/1.1 request over its own connection (closed afterwards). host == nullptr: Iris's AP IP; "" = no Host
// header. origin == nullptr: no Origin header. declaredLen: the Content-Length sent (SIZE_MAX = body's length);
// only bodyLen bytes are actually sent. ifNoneMatch: an If-None-Match header (nullptr: none).
bool request(const char *method, const char *path, Resp &r, const char *body = nullptr, const char *origin = nullptr,
             const char *host = nullptr, size_t declaredLen = SIZE_MAX, uint16_t port = 443,
             const char *ifNoneMatch = nullptr);
// Case-insensitive header value ("" when absent) copied into out.
bool header(const Resp &r, const char *name, char *out, size_t cap);

void setHost(const char *dottedIp);  // the AP (or STA) IP the Host header names
void setPhoneId(const char *id);     // every request after it sends X-OAC-Id: id (nullptr: none; the prime rule)
const char *host();
const char *origin();  // "https://<host>"
}  // namespace iris::selftest

#endif
