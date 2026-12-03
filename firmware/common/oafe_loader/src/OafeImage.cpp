#include "OafeImage.hpp"

namespace oafe
{
namespace
{
// Nibble table: 64 bytes instead of 1 KB (the loader is size-bound), two lookups per byte.
constexpr uint32_t kNibble[16] = {0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu, 0x76DC4190u, 0x6B6B51F4u,
                                  0x4DB26158u, 0x5005713Cu, 0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu,
                                  0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu};

inline uint32_t step(uint32_t c, uint8_t b)
{
    c ^= b;
    c = (c >> 4) ^ kNibble[c & 15u];
    return (c >> 4) ^ kNibble[c & 15u];
}

bool inField(uint32_t off)
{
    return (off >= kCrcAt && off < kCrcAt + 4) || (off >= kCommitAt && off < kCommitAt + 4);
}
}  // namespace

uint16_t rd16(const uint8_t *p)
{
    return static_cast<uint16_t>(p[0] | (p[1] << 8));
}

uint32_t rd32(const uint8_t *p)
{
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

void wr16(uint8_t *p, uint16_t v)
{
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
}

void wr32(uint8_t *p, uint32_t v)
{
    for (int i = 0; i < 4; ++i)
        p[i] = static_cast<uint8_t>(v >> (8 * i));
}

bool parseHeader(const uint8_t p[kHeaderSize], Header &h)
{
    h.magic         = rd32(p + kOffMagic);
    h.headerVersion = rd16(p + kOffHdrVer);
    h.boardId       = rd16(p + kOffBoard);
    h.flags         = rd32(p + kOffFlags);
    h.length        = rd32(p + kOffLength);
    h.crc           = rd32(p + kOffCrc);
    h.commit        = rd32(p + kOffCommit);
    h.variant       = rd16(p + kOffVariant);
    if (h.magic != kHeaderMagic || h.headerVersion != kHeaderVersion)
        return false;
    bool ended = false;
    for (size_t i = 0; i < kVersionLen; ++i)
    {
        const uint8_t c = p[kOffVersion + i];
        if (c == 0)
            ended = true;
        else if (ended || c < 0x21 || c > 0x7E)
            return false;
        h.version[i] = static_cast<char>(c);
    }
    h.version[kVersionLen] = '\0';
    return h.version[0] != '\0';
}

void buildHeader(const Header &h, uint8_t out[kHeaderSize])
{
    for (size_t i = 0; i < kHeaderSize; ++i)
        out[i] = 0;
    wr32(out + kOffMagic, h.magic);
    wr16(out + kOffHdrVer, h.headerVersion);
    wr16(out + kOffBoard, h.boardId);
    wr32(out + kOffFlags, h.flags);
    for (size_t i = 0; i < kVersionLen && h.version[i]; ++i)
        out[kOffVersion + i] = static_cast<uint8_t>(h.version[i]);
    wr32(out + kOffLength, h.length);
    wr32(out + kOffCrc, h.crc);
    wr32(out + kOffCommit, h.commit);
    wr16(out + kOffVariant, h.variant);
}

uint32_t crc32(const uint8_t *p, size_t n, uint32_t prev)
{
    uint32_t c = ~prev;
    for (size_t i = 0; i < n; ++i)
        c = step(c, p[i]);
    return ~c;
}

void ImageCrc::add(const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; ++i, ++off_)
        c_ = step(c_, inField(off_) ? 0xFFu : p[i]);
}

const char *checkName(Check c)
{
    switch (c)
    {
        case Check::Ok:
            return "ok";
        case Check::NoHeader:
            return "noheader";
        case Check::WrongBoard:
            return "board";
        case Check::TooBig:
            return "toobig";
        case Check::BadLength:
            return "length";
        case Check::BadVectors:
            return "vectors";
        case Check::BadCrc:
            return "crc";
    }
    return "?";
}

Check checkHeader(const Header &h, const Target &t)
{
    if (h.magic != kHeaderMagic || h.headerVersion != kHeaderVersion)
        return Check::NoHeader;
    if (h.boardId != t.boardId)
        return Check::WrongBoard;
    if (h.length > t.appMax)
        return Check::TooBig;
    if (h.length < kMinImage || (h.length & 3u))
        return Check::BadLength;
    return Check::Ok;
}

uint32_t ramEnd(uint16_t boardId)
{
    return boardId == 3001 ? 0x2000C000u : 0x20020000u;
}

bool vectorsOk(const uint8_t first8[8], uint32_t appBase, uint32_t length, uint16_t boardId)
{
    const uint32_t sp = rd32(first8), reset = rd32(first8 + 4);
    if (sp <= 0x20000000u || sp > ramEnd(boardId))
        return false;
    const uint32_t pc = reset & ~1u;
    return (reset & 1u) && pc >= appBase + kMinImage && pc < appBase + length;
}

Check checkImage(const uint8_t *img, size_t n, const Target &t, Header &h)
{
    if (n < kMinImage || !parseHeader(img + kHeaderOffset, h))
        return Check::NoHeader;
    const Check c = checkHeader(h, t);
    if (c != Check::Ok)
        return c;
    if (h.length != n)
        return Check::BadLength;
    if (!vectorsOk(img, t.appBase, h.length, t.boardId))
        return Check::BadVectors;
    ImageCrc crc;
    crc.add(img, n);
    return crc.value() == h.crc ? Check::Ok : Check::BadCrc;
}
}  // namespace oafe
