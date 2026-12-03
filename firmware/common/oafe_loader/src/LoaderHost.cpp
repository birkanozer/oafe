#include "LoaderHost.hpp"

#include "OafeImage.hpp"

namespace oafe::ldr
{
namespace
{
constexpr uint32_t kReplyBaseMs = 500;  // flash work behind a reply: a page erase (<= 40 ms), 1 KB program, a CRC pass
}  // namespace

const char *Host::phaseName(Phase p)
{
    static const char *const kNames[] = {"idle", "sync", "start", "write", "verify", "commit", "boot", "done", "failed"};
    return kNames[static_cast<uint8_t>(p)];
}

void Host::begin(const uint8_t *img, size_t n, const uint8_t *sig, uint16_t board, uint32_t now, const Options &o)
{
    o_        = o;
    img_      = img;
    sig_      = sig;
    n_        = static_cast<uint32_t>(n);
    board_    = board;
    error_    = nullptr;
    written_  = 0;
    hello_    = Hello{};
    dec_.reset();
    phase_    = Phase::Sync;
    syncMs_   = now;
    request(kHello, kHelloMagic, sizeof kHelloMagic, now);
}

uint8_t Host::percent() const
{
    return n_ ? static_cast<uint8_t>(static_cast<uint64_t>(written_) * 100 / n_) : 0;
}

void Host::request(uint8_t cmd, const uint8_t *payload, size_t n, uint32_t now, uint32_t workMs)
{
    cmd_      = cmd;
    seq_      = static_cast<uint8_t>(seq_ + 1);
    tries_    = 0;
    frameLen_ = encodeFrame(cmd, seq_, payload, n, frame_, sizeof frame_);
    waitMs_   = kReplyBaseMs + workMs + static_cast<uint32_t>(frameLen_ * 10000u / (o_.baud ? o_.baud : 115200));
    resend(now);
}

void Host::resend(uint32_t now)
{
    sentMs_ = now;
    port_.send(frame_, frameLen_);
}

void Host::fail(const char *why)
{
    phase_ = Phase::Failed;
    error_ = why;
}

void Host::feed(const uint8_t *p, size_t n, uint32_t now)
{
    for (size_t i = 0; i < n && !finished(); ++i)
        if (dec_.feed(p[i]) && dec_.cmd() == (cmd_ | kReplyBit) && dec_.seq() == seq_ && dec_.length() >= 1)
            onReply(dec_.payload(), dec_.length(), now);
}

void Host::tick(uint32_t now)
{
    if (phase_ == Phase::Idle || finished())
        return;
    if (phase_ == Phase::Sync)
    {
        if (now - syncMs_ >= o_.syncTimeoutMs)
            return fail("nosync");
        if (now - sentMs_ >= o_.helloEveryMs)
            resend(now);  // the same seq: a late answer to an earlier copy still counts
        return;
    }
    if (now - sentMs_ < waitMs_)
        return;
    if (++tries_ > o_.retries)
    {
        if (phase_ == Phase::Boot)
        {
            // COMMIT was acknowledged: the image is in and signed. A lost BOOT (or its reply) changes nothing, the loader
            // starts a committed app by itself after 30 s without a frame; the caller's :XNV# wait tells. Another HELLO
            // round would only find the new app and call a good install "nosync".
            phase_ = Phase::Done;
            return;
        }
        return fail("noreply");
    }
    resend(now);
}

void Host::onReply(const uint8_t *p, size_t n, uint32_t now)
{
    const Status st = static_cast<Status>(p[0]);
    if (st != Status::Ok)
        return fail(statusName(st));
    switch (phase_)
    {
        case Phase::Sync:
            if (!decodeHello(p, n, hello_))
                return fail("badlength");
            if (hello_.boardId != board_)
                return fail("board");
            if (n_ > hello_.appMax)
                return fail("toobig");
            if (!vectorsOk(img_, hello_.appBase, n_, board_) || !hello_.pageSize || hello_.pageSize % 4 || hello_.maxChunk < 4)
                return fail("base");
            chunk_ = hello_.maxChunk < kMaxChunk ? hello_.maxChunk & ~3u : static_cast<uint32_t>(kMaxChunk);
            phase_ = Phase::Start;
            // START erases every page of the image: up to 40 ms each on the F1 (PM0075 tERASE)
            return request(kStart, img_ + kHeaderOffset, kHeaderSize, now, (n_ / hello_.pageSize + 1) * 40u);
        case Phase::Start:
            phase_     = Phase::Write;
            firstPass_ = true;
            cursor_    = hello_.pageSize;
            return next(now);
        case Phase::Write:
        {
            const uint32_t sent = static_cast<uint32_t>(frameLen_ - kOverhead - 4);
            written_ += sent;
            cursor_ += sent;
            return next(now);
        }
        case Phase::Verify:
            phase_ = Phase::Commit;  // a mismatch comes back as BadCrc ("crc")
            // COMMIT hashes the image and checks the Ed25519 signature: a few seconds on a 72 MHz Cortex-M3
            return request(kCommit, sig_, 64, now, 10000);
        case Phase::Commit:
            phase_ = Phase::Boot;
            return request(kBoot, nullptr, 0, now);
        case Phase::Boot:
            phase_ = Phase::Done;
            return;
        default:
            return;
    }
}

void Host::next(uint32_t now)
{
    if (phase_ == Phase::Write)
    {
        if (nextWrite(now))
            return;
        phase_ = Phase::Verify;
        request(kVerify, nullptr, 0, now);
    }
}

bool Host::nextWrite(uint32_t now)
{
    const uint32_t page = hello_.pageSize;
    uint32_t end        = firstPass_ ? n_ : (n_ < page ? n_ : page);
    if (cursor_ >= end && firstPass_)
    {
        firstPass_ = false;  // the first page (vectors, header) goes last: a cut before here leaves no bootable app
        cursor_    = 0;
        end        = n_ < page ? n_ : page;
    }
    if (cursor_ >= end)
        return false;
    // A piece never crosses a page boundary (the second pass ends at one).
    uint32_t len = end - cursor_ < chunk_ ? end - cursor_ : chunk_;
    uint8_t pl[4 + kMaxChunk];
    wr32(pl, hello_.appBase + cursor_);
    for (uint32_t i = 0; i < len; ++i)
        pl[4 + i] = img_[cursor_ + i];
    request(kWrite, pl, 4 + len, now);
    return true;
}
}  // namespace oafe::ldr
