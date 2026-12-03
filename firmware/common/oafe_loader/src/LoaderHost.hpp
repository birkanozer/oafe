#pragma once

#include <cstddef>
#include <cstdint>

#include "LoaderProto.hpp"

// The bridge's side of the loader protocol (docs/loader-protocol.md): one whole update of a checked image, frame by
// frame, with timeouts and retries. Pure: the bridge feeds received bytes and the clock and gives it a sender.
//
// Order: HELLO (repeated every helloEveryMs until the loader answers: after :XNB#, or while the user power-cycles the
// controller), START (checks the header and erases the image's range: the old app is gone from here), WRITE from the
// second page to the end and the first page (vectors + header) last, VERIFY (the loader checks the header CRC), COMMIT,
// BOOT. A BOOT that gets no reply after the retries still ends Done (the image was committed; the loader starts it).
namespace oafe::ldr
{
struct HostPort
{
    virtual void send(const uint8_t *p, size_t n) = 0;
};

class Host
{
  public:
    enum class Phase : uint8_t { Idle, Sync, Start, Write, Verify, Commit, Boot, Done, Failed };
    struct Options
    {
        uint32_t syncTimeoutMs = 120000;  // no loader answer by then: "nosync"
        uint32_t helloEveryMs  = 100;
        uint8_t retries        = 6;       // resends of one command before "noreply"
        uint32_t baud          = 115200;  // for the reply timeouts (a frame's own transfer time counts)
    };

    explicit Host(HostPort &port) : port_(port) {}
    // img and sig (its 64-byte release signature) stay valid until finished(); the caller has checked the image
    // (oafe::checkImage) for `board` and the signature.
    void begin(const uint8_t *img, size_t n, const uint8_t *sig, uint16_t board, uint32_t now, const Options &o);
    void begin(const uint8_t *img, size_t n, const uint8_t *sig, uint16_t board, uint32_t now)
    {
        begin(img, n, sig, board, now, Options{});
    }
    void feed(const uint8_t *p, size_t n, uint32_t now);
    void tick(uint32_t now);

    Phase phase() const { return phase_; }
    bool finished() const { return phase_ == Phase::Done || phase_ == Phase::Failed; }
    // Failed: "nosync", "noreply", "board", "toobig", "base" (linked for another app base), or the loader's
    // statusName() of a refusal.
    const char *error() const { return error_; }
    uint8_t percent() const;  // of the image written
    const Hello &hello() const { return hello_; }
    static const char *phaseName(Phase p);

  private:
    void request(uint8_t cmd, const uint8_t *payload, size_t n, uint32_t now, uint32_t workMs = 0);
    void resend(uint32_t now);
    void fail(const char *why);
    void onReply(const uint8_t *p, size_t n, uint32_t now);
    void next(uint32_t now);  // the next request of the current phase, or the next phase
    bool nextWrite(uint32_t now);

    HostPort &port_;
    Options o_{};
    const uint8_t *img_ = nullptr;
    const uint8_t *sig_ = nullptr;
    uint32_t n_         = 0;
    uint16_t board_     = 0;
    Phase phase_        = Phase::Idle;
    const char *error_  = nullptr;
    Hello hello_{};
    uint32_t chunk_     = 0;
    uint32_t cursor_    = 0;  // Write: next offset in the current pass
    bool firstPass_     = true;  // Write: pages 2..n first, then the first page
    uint32_t written_   = 0;
    FrameDecoder dec_;
    uint8_t frame_[kMaxFrame];
    size_t frameLen_  = 0;
    uint8_t cmd_      = 0;
    uint8_t seq_      = 0;
    uint8_t tries_    = 0;
    uint32_t sentMs_  = 0;
    uint32_t waitMs_  = 0;
    uint32_t syncMs_  = 0;
};
}  // namespace oafe::ldr
