#if defined(OAFE_SELFTEST) || defined(OAFE_SESSIONTEST)

#include "selftest/StNet.hpp"

#include <esp_heap_caps.h>
#include <lwip/sockets.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <strings.h>

namespace bridge::selftest
{
namespace
{
constexpr size_t kBodyCap = 256 * 1024;
uint8_t *bodyBuf          = nullptr;
char hostBuf[24]          = "192.168.4.1";
char originBuf[40]        = "http://192.168.4.1";
const char *phoneId       = nullptr;  // X-OAFE-Id on every request (setPhoneId)

// One CRLF-terminated line into out (without CRLF).
bool readLine(int fd, char *out, size_t cap)
{
    size_t n = 0;
    for (;;)
    {
        char c;
        if (recv(fd, &c, 1, 0) != 1)
            return false;
        if (c == '\n')
        {
            if (n && out[n - 1] == '\r')
                --n;
            out[n] = '\0';
            return true;
        }
        if (n + 1 < cap)
            out[n++] = c;
    }
}
}  // namespace

size_t readN(int fd, uint8_t *p, size_t n)
{
    size_t got = 0;
    while (got < n)
    {
        const int r = recv(fd, p + got, n - got, 0);
        if (r <= 0)
            break;
        got += static_cast<size_t>(r);
    }
    return got;
}

void setPhoneId(const char *id)
{
    phoneId = id;
}

void setHost(const char *dottedIp)
{
    std::snprintf(hostBuf, sizeof(hostBuf), "%s", dottedIp);
    std::snprintf(originBuf, sizeof(originBuf), "http://%s", dottedIp);
}
const char *host() { return hostBuf; }
const char *origin() { return originBuf; }

int dial(uint16_t port, uint32_t timeoutMs)
{
    const int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd < 0)
        return -1;
    timeval tv{};
    tv.tv_sec  = timeoutMs / 1000;
    tv.tv_usec = (timeoutMs % 1000) * 1000;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    sockaddr_in a{};
    a.sin_family      = AF_INET;
    a.sin_port        = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(fd, reinterpret_cast<sockaddr *>(&a), sizeof(a)) != 0)
    {
        ::close(fd);
        return -1;
    }
    return fd;
}

bool sendBytes(int fd, const void *p, size_t n)
{
    const char *c = static_cast<const char *>(p);
    while (n)
    {
        const int r = send(fd, c, n, 0);
        if (r <= 0)
            return false;
        c += r;
        n -= static_cast<size_t>(r);
    }
    return true;
}

bool sendStr(int fd, const char *s)
{
    return sendBytes(fd, s, std::strlen(s));
}

bool readHead(int fd, char *head, size_t cap)
{
    size_t n = 0;
    while (n + 1 < cap)
    {
        char c;
        if (recv(fd, &c, 1, 0) != 1)
            break;
        head[n++] = c;
        if (n >= 4 && std::memcmp(head + n - 4, "\r\n\r\n", 4) == 0)
        {
            head[n] = '\0';
            return true;
        }
    }
    head[n] = '\0';
    return false;
}

bool header(const Resp &r, const char *name, char *out, size_t cap)
{
    out[0]          = '\0';
    const size_t nl = std::strlen(name);
    const char *p   = std::strstr(r.head, "\r\n");
    while (p && p[2] != '\r' && p[2] != '\0')
    {
        p += 2;
        if (strncasecmp(p, name, nl) == 0 && p[nl] == ':')
        {
            const char *v = p + nl + 1;
            while (*v == ' ')
                ++v;
            const char *e = std::strstr(v, "\r\n");
            const size_t n = e ? static_cast<size_t>(e - v) : std::strlen(v);
            std::snprintf(out, cap, "%.*s", static_cast<int>(n), v);
            return true;
        }
        p = std::strstr(p, "\r\n");
    }
    return false;
}

bool request(const char *method, const char *path, Resp &r, const char *body, const char *originHdr, const char *hostHdr,
             size_t declaredLen, uint16_t port, const char *ifNoneMatch)
{
    r = Resp{};
    if (!bodyBuf)
        bodyBuf = static_cast<uint8_t *>(heap_caps_malloc(kBodyCap, MALLOC_CAP_SPIRAM));
    if (!bodyBuf)
        return false;
    r.body       = bodyBuf;
    const int fd = dial(port);
    if (fd < 0)
        return false;
    const size_t blen = body ? std::strlen(body) : 0;
    char req[640];
    int n = std::snprintf(req, sizeof(req), "%s %s HTTP/1.1\r\n", method, path);
    const char *h = hostHdr ? hostHdr : hostBuf;
    if (*h)
        n += std::snprintf(req + n, sizeof(req) - n, "Host: %s\r\n", h);
    if (originHdr)
        n += std::snprintf(req + n, sizeof(req) - n, "Origin: %s\r\n", originHdr);
    if (ifNoneMatch)
        n += std::snprintf(req + n, sizeof(req) - n, "If-None-Match: %s\r\n", ifNoneMatch);
    if (phoneId)
        n += std::snprintf(req + n, sizeof(req) - n, "X-OAFE-Id: %s\r\n", phoneId);
    if (body || declaredLen != SIZE_MAX)
        n += std::snprintf(req + n, sizeof(req) - n, "Content-Type: application/json\r\nContent-Length: %u\r\n",
                           static_cast<unsigned>(declaredLen != SIZE_MAX ? declaredLen : blen));
    n += std::snprintf(req + n, sizeof(req) - n, "Accept-Encoding: gzip\r\nConnection: close\r\n\r\n");
    bool ok = sendBytes(fd, req, static_cast<size_t>(n)) && (blen == 0 || sendBytes(fd, body, blen));
    if (ok && readHead(fd, r.head, sizeof(r.head)))
    {
        r.status = std::atoi(r.head + 9);  // "HTTP/1.1 200"
        char v[32];
        if (header(r, "Content-Length", v, sizeof(v)))
        {
            const size_t want = static_cast<size_t>(std::strtoul(v, nullptr, 10));
            const size_t take = want < kBodyCap - 1 ? want : kBodyCap - 1;
            r.bodyLen         = readN(fd, bodyBuf, take);
            r.complete        = r.bodyLen == want;
        }
        else if (header(r, "Transfer-Encoding", v, sizeof(v)) && strcasecmp(v, "chunked") == 0)
        {
            char line[32];
            for (;;)
            {
                if (!readLine(fd, line, sizeof(line)))
                    break;
                const size_t len = static_cast<size_t>(std::strtoul(line, nullptr, 16));
                if (len == 0)
                {
                    readLine(fd, line, sizeof(line));
                    r.complete = true;
                    break;
                }
                if (r.bodyLen + len >= kBodyCap)
                    break;
                if (readN(fd, bodyBuf + r.bodyLen, len) != len)
                    break;
                r.bodyLen += len;
                readLine(fd, line, sizeof(line));
            }
        }
        else  // until close
        {
            r.bodyLen  = readN(fd, bodyBuf, kBodyCap - 1);
            r.complete = true;
        }
        bodyBuf[r.bodyLen] = 0;
    }
    else
        ok = false;
    ::close(fd);
    return ok;
}
}  // namespace bridge::selftest

#endif
