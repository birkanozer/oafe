#include "core/Cert.hpp"

#include <cstring>

namespace iris::cert
{
void Pair::wipe()
{
    volatile uint8_t *k = key;
    volatile uint8_t *c = cert;
    for (size_t i = 0; i < kKeyMax; ++i)
        k[i] = 0;
    for (size_t i = 0; i < kCertMax; ++i)
        c[i] = 0;
    keyLen = certLen = 0;
}

size_t dnsName(const char *host, char *out, size_t cap)
{
    static const char kSuffix[] = ".local";
    const size_t n              = host ? std::strlen(host) : 0;
    if (!n || n + sizeof(kSuffix) > cap)
        return 0;
    std::memcpy(out, host, n);
    std::memcpy(out + n, kSuffix, sizeof(kSuffix));
    return n + sizeof(kSuffix) - 1;
}

void fixSerial(uint8_t s[kSerialLen])
{
    s[0] = uint8_t((s[0] & 0x3F) | 0x40);
}

bool derComplete(const uint8_t *d, size_t n)
{
    if (n < 2 || d[0] != 0x30)
        return false;
    if (d[1] < 0x80)
        return n == 2u + d[1];
    if (d[1] == 0x81)
        return n >= 3 && n == 3u + d[2];
    if (d[1] == 0x82)
        return n >= 4 && n == 4u + ((size_t(d[2]) << 8) | d[3]);
    return false;
}

const char *entryName(Entry e)
{
    switch (e)
    {
        case Entry::Ok: return "ok";
        case Entry::Missing: return "missing";
        case Entry::Version: return "version";
        case Entry::Size: return "size";
        case Entry::Half: return "half";
        case Entry::Der: return "der";
    }
    return "?";
}

size_t pack(const Pair &p, uint8_t *out, size_t cap)
{
    if (!p.keyLen || !p.certLen || p.keyLen > kKeyMax || p.certLen > kCertMax || cap < kHeader + p.keyLen + p.certLen)
        return 0;
    out[0] = kVersion;
    out[1] = uint8_t(p.keyLen);
    out[2] = uint8_t(p.certLen >> 8);
    out[3] = uint8_t(p.certLen);
    std::memcpy(out + kHeader, p.key, p.keyLen);
    std::memcpy(out + kHeader + p.keyLen, p.cert, p.certLen);
    return kHeader + p.keyLen + p.certLen;
}

Entry unpack(const uint8_t *blob, size_t n, Pair &out)
{
    out.wipe();
    if (!blob || n == 0)
        return Entry::Missing;
    if (blob[0] != kVersion)
        return Entry::Version;
    if (n < kHeader)
        return Entry::Size;
    const size_t kn = blob[1], cn = (size_t(blob[2]) << 8) | blob[3];
    if (kn > kKeyMax || cn > kCertMax || n != kHeader + kn + cn)
        return Entry::Size;
    if (!kn || !cn)
        return Entry::Half;
    const uint8_t *k = blob + kHeader, *c = k + kn;
    if (!derComplete(k, kn) || !derComplete(c, cn))
        return Entry::Der;
    std::memcpy(out.key, k, kn);
    std::memcpy(out.cert, c, cn);
    out.keyLen  = kn;
    out.certLen = cn;
    return Entry::Ok;
}
}  // namespace iris::cert
