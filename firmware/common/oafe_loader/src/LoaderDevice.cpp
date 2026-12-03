#include "LoaderDevice.hpp"

#include "OafeSig.hpp"

namespace oafe::ldr
{
namespace
{
constexpr size_t kPiece = 64;  // flash read piece for CRC passes (stack-friendly on the loader)

uint32_t roundUp(uint32_t v, uint32_t unit)
{
    return (v + unit - 1) / unit * unit;
}

// The image CRC (ImageCrc) of len bytes from addr.
uint32_t flashCrc(const Flash &f, uint32_t addr, uint32_t len)
{
    uint8_t buf[kPiece];
    ImageCrc img;
    for (uint32_t done = 0; done < len;)
    {
        const uint32_t n = len - done < kPiece ? len - done : static_cast<uint32_t>(kPiece);
        f.read(addr + done, buf, n);
        img.add(buf, n);
        done += n;
    }
    return img.value();
}
}  // namespace

AppState checkApp(const Flash &f, const Layout &l, Header *out)
{
    uint8_t hb[kHeaderSize], v[8];
    Header h;
    f.read(l.appBase + kHeaderOffset, hb, sizeof hb);
    if (!parseHeader(hb, h) || checkHeader(h, Target{l.boardId, l.appBase, l.appMax()}) != Check::Ok)
        return AppState::Invalid;
    f.read(l.appBase, v, sizeof v);
    if (!vectorsOk(v, l.appBase, h.length, l.boardId))
        return AppState::Invalid;
    if (out)
        *out = h;
    if (h.commit == kCommitted)
        return AppState::Committed;
    if (h.commit == kPending)
        return AppState::Pending;
    if (h.commit != kErasedWord)
        return AppState::Invalid;
    return flashCrc(f, l.appBase, h.length) == h.crc ? AppState::Verified : AppState::Invalid;
}

bool commitApp(Flash &f, const Layout &l)
{
    const AppState s = checkApp(f, l);
    if (s != AppState::Verified)
        return s == AppState::Committed;
    const uint8_t zero[4] = {0, 0, 0, 0};
    return f.program(l.appBase + kCommitAt, zero, 4) && checkApp(f, l) == AppState::Committed;
}

Device::Device(Flash &f, const Layout &l, const char *version, Reason why) : f_(f), l_(l), version_(version), why_(why) {}

size_t Device::feed(uint8_t b, uint8_t *out, size_t cap)
{
    if (!dec_.feed(b) || (dec_.cmd() & kReplyBit))
        return 0;
    uint8_t payload[kHelloLen];
    size_t extra = 0;
    payload[0]   = static_cast<uint8_t>(handle(dec_.cmd(), dec_.payload(), dec_.length(), payload + 1, extra));
    return encodeFrame(static_cast<uint8_t>(dec_.cmd() | kReplyBit), dec_.seq(), payload, 1 + extra, out, cap);
}

Status Device::handle(uint8_t cmd, const uint8_t *p, size_t n, uint8_t *extra, size_t &extraLen)
{
    switch (cmd)
    {
        case kHello:
        {
            if (n != sizeof kHelloMagic)
                return Status::BadLength;
            for (size_t i = 0; i < n; ++i)
                if (p[i] != kHelloMagic[i])
                    return Status::BadLength;
            talked_ = true;
            Hello h{};
            h.proto     = kProtoVersion;
            h.boardId   = l_.boardId;
            h.flashSize = l_.flashSize;
            h.appBase   = l_.appBase;
            h.appMax    = l_.appMax();
            h.pageSize  = static_cast<uint16_t>(l_.pageSize);
            h.maxChunk  = static_cast<uint16_t>(kMaxChunk);
            h.appValid  = checkApp(f_, l_) == AppState::Committed ? 1 : 0;
            h.reason    = static_cast<uint8_t>(why_);
            for (size_t i = 0; i < 12 && version_[i]; ++i)
                h.version[i] = version_[i];
            uint8_t buf[kHelloLen];
            encodeHello(h, buf);
            for (size_t i = 1; i < kHelloLen; ++i)
                extra[i - 1] = buf[i];
            extraLen = kHelloLen - 1;
            return Status::Ok;
        }
        case kStart:
            return start(p, n);
        case kWrite:
            return write(p, n);
        case kVerify:
            return verify(n);
        case kCommit:
            return commit(p, n);
        case kBoot:
        {
            if (n)
                return Status::BadLength;
            if (checkApp(f_, l_) != AppState::Committed)  // never an uncommitted (unsigned) image
                return Status::NoApp;
            boot_ = true;
            return Status::Ok;
        }
        default:
            return Status::UnknownCmd;
    }
}

Status Device::start(const uint8_t *p, size_t n)
{
    if (n != kHeaderSize)
        return Status::BadLength;
    Header h;
    if (!parseHeader(p, h))
        return Status::BadHeader;
    switch (checkHeader(h, Target{l_.boardId, l_.appBase, l_.appMax()}))
    {
        case Check::Ok:
            break;
        case Check::WrongBoard:
            return Status::WrongBoard;
        case Check::TooBig:
            return Status::TooBig;
        default:
            return Status::BadHeader;
    }
    // From here the old app is gone: its first page holds the vectors, the header and the commit marker.
    st_ = St::Started;
    for (size_t i = 0; i < kHeaderSize; ++i)
        hdr_[i] = p[i];
    length_ = h.length;
    // Every page of the new image's range, the first (vectors, header, marker) first: a cut from here on leaves no app,
    // and VERIFY / COMMIT see only bytes this session wrote.
    const uint32_t end = l_.appBase + roundUp(length_, l_.pageSize);
    for (uint32_t a = l_.appBase; a < end; a += l_.pageSize)
        if (!f_.erasePage(a))
            return Status::FlashError;
    // Pending: whatever this session writes is never committed without a valid signature, not even by the boot check.
    const uint8_t pending[2] = {0, 0};
    return f_.program(l_.appBase + kCommitAt, pending, 2) ? Status::Ok : Status::FlashError;
}

Status Device::write(const uint8_t *p, size_t n)
{
    if (st_ != St::Started)
        return Status::State;
    if (n < 8 || n - 4 > kMaxChunk)
        return Status::BadLength;
    const uint32_t addr = rd32(p);
    const uint8_t *data = p + 4;
    const uint32_t len  = static_cast<uint32_t>(n - 4);
    if (addr < l_.appBase || addr - l_.appBase >= length_ || len > length_ - (addr - l_.appBase))
        return Status::BadAddress;
    if ((addr & 3u) || (len & 3u))
        return Status::BadAlign;
    uint8_t cur[kMaxChunk];
    f_.read(addr, cur, len);
    // The commit marker is the loader's: never programmed from the image (an image with it preset still commits).
    auto skip = [&](uint32_t i) { return addr - l_.appBase + i == kCommitAt; };
    for (uint32_t i = 0; i < len; i += 4)
        if (!skip(i) && rd32(cur + i) != rd32(data + i) && rd32(cur + i) != kErasedWord)
            return Status::NotErased;  // checked before anything is programmed
    for (uint32_t i = 0; i < len; i += 4)
    {
        if (skip(i) || rd32(cur + i) == rd32(data + i))
            continue;
        uint8_t back[4];
        if (!f_.program(addr + i, data + i, 4))
            return Status::FlashError;
        f_.read(addr + i, back, 4);
        if (rd32(back) != rd32(data + i))
            return Status::FlashError;
    }
    return Status::Ok;
}

Status Device::verify(size_t n)
{
    if (st_ == St::Idle)
        return Status::State;
    if (n)
        return Status::BadLength;
    return flashCrc(f_, l_.appBase, length_) == rd32(hdr_ + kOffCrc) ? Status::Ok : Status::BadCrc;
}

Status Device::commit(const uint8_t *sig, size_t n)
{
    if (st_ == St::Idle)
        return Status::State;
    if (n != sig::kSigLen)
        return Status::BadLength;
    if (st_ == St::Committed)
        return Status::Ok;  // a retry after a lost reply
    uint8_t hb[kHeaderSize];
    f_.read(l_.appBase + kHeaderOffset, hb, sizeof hb);
    for (size_t i = 0; i < kHeaderSize; ++i)
        if (hb[i] != hdr_[i] && (i < kOffCommit || i >= kOffCommit + 4))
            return Status::BadHeader;
    Header h;
    if (checkApp(f_, l_, &h) != AppState::Pending)
        return Status::BadHeader;
    if (flashCrc(f_, l_.appBase, length_) != h.crc)
        return Status::BadCrc;
    // The signature covers the file as released: the commit marker as built (0xFF), whatever flash holds there now.
    sig::Sha512 sha;
    uint8_t buf[kPiece];
    for (uint32_t done = 0; done < length_;)
    {
        const uint32_t k = length_ - done < kPiece ? length_ - done : static_cast<uint32_t>(kPiece);
        f_.read(l_.appBase + done, buf, k);
        for (uint32_t i = 0; i < k; ++i)
            if (done + i >= kCommitAt && done + i < kCommitAt + 4)
                buf[i] = 0xFF;
        sha.add(buf, k);
        done += k;
    }
    uint8_t digest[sig::kDigestLen], msg[sig::kDigestLen];
    sha.finish(digest);
    sig::signedMessage(sig::kRobinDomain, h.version, digest, msg);
    if (!sig::verifyDigest(msg, sig, l_.pubKey))
        return Status::BadSig;
    const uint8_t zero[2] = {0, 0};  // the high halfword: pending -> committed
    if (!f_.program(l_.appBase + kCommitAt + 2, zero, 2) || checkApp(f_, l_) != AppState::Committed)
        return Status::FlashError;
    st_ = St::Committed;
    return Status::Ok;
}
}  // namespace oafe::ldr
