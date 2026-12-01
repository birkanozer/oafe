#include "LoaderProto.hpp"

#include "OafeImage.hpp"

namespace oafe::ldr
{
const char *statusName(Status s)
{
    switch (s)
    {
        case Status::Ok:
            return "ok";
        case Status::UnknownCmd:
            return "unknowncmd";
        case Status::BadLength:
            return "badlength";
        case Status::State:
            return "state";
        case Status::BadHeader:
            return "badheader";
        case Status::WrongBoard:
            return "board";
        case Status::TooBig:
            return "toobig";
        case Status::BadAddress:
            return "address";
        case Status::BadAlign:
            return "align";
        case Status::NotErased:
            return "noterased";
        case Status::FlashError:
            return "flash";
        case Status::BadCrc:
            return "crc";
        case Status::NoApp:
            return "noapp";
        case Status::BadSig:
            return "signature";
    }
    return "?";
}

size_t encodeHello(const Hello &h, uint8_t *out)
{
    out[0] = static_cast<uint8_t>(Status::Ok);
    out[1] = h.proto;
    wr16(out + 2, h.boardId);
    wr32(out + 4, h.flashSize);
    wr32(out + 8, h.appBase);
    wr32(out + 12, h.appMax);
    wr16(out + 16, h.pageSize);
    wr16(out + 18, h.maxChunk);
    out[20] = h.appValid;
    out[21] = h.reason;
    bool end = false;
    for (size_t i = 0; i < 12; ++i)
    {
        end         = end || h.version[i] == '\0';
        out[22 + i] = end ? 0 : static_cast<uint8_t>(h.version[i]);
    }
    return kHelloLen;
}

bool decodeHello(const uint8_t *p, size_t n, Hello &h)
{
    if (n < kHelloLen || p[0] != static_cast<uint8_t>(Status::Ok))
        return false;
    h.proto     = p[1];
    h.boardId   = rd16(p + 2);
    h.flashSize = rd32(p + 4);
    h.appBase   = rd32(p + 8);
    h.appMax    = rd32(p + 12);
    h.pageSize  = rd16(p + 16);
    h.maxChunk  = rd16(p + 18);
    h.appValid  = p[20];
    h.reason    = p[21];
    for (size_t i = 0; i < 12; ++i)
        h.version[i] = (p[22 + i] >= 0x20 && p[22 + i] < 0x7F) ? static_cast<char>(p[22 + i]) : '\0';
    h.version[12] = '\0';
    return true;
}

size_t encodeFrame(uint8_t cmd, uint8_t seq, const uint8_t *payload, size_t n, uint8_t *out, size_t cap)
{
    if (n > kMaxPayload || cap < n + kOverhead)
        return 0;
    out[0] = kSof0;
    out[1] = kSof1;
    out[2] = cmd;
    out[3] = seq;
    wr16(out + 4, static_cast<uint16_t>(n));
    for (size_t i = 0; i < n; ++i)
        out[6 + i] = payload[i];
    wr32(out + 6 + n, crc32(out + 2, 4 + n));
    return n + kOverhead;
}

bool FrameDecoder::feed(uint8_t b)
{
    switch (state_)
    {
        case 0:
            state_ = b == kSof0 ? 1 : 0;
            return false;
        case 1:
            state_ = b == kSof1 ? 2 : b == kSof0 ? 1 : 0;
            got_   = 0;
            return false;
        case 2:
            buf_[got_++] = b;
            if (got_ == 4)
            {
                len_   = rd16(buf_ + 2);
                state_ = len_ > kMaxPayload ? 0 : 3;
            }
            return false;
        default:
            buf_[got_++] = b;
            if (got_ < 4 + len_ + 4)
                return false;
            state_ = 0;
            return crc32(buf_, 4 + len_) == rd32(buf_ + 4 + len_);
    }
}
}  // namespace oafe::ldr
