#pragma once

#include <cstddef>
#include <cstdint>

// The OAFE loader wire protocol on the controller's bridge UART (docs/loader-protocol.md). Strict request/response:
// the bridge sends one frame and waits for its reply (or a timeout, then sends the same frame again with the same seq).
// The loader never sends anything unsolicited, and every command is idempotent, so a retry after a lost reply is safe.
//
// Frame: A5 5A | cmd | seq | len (u16 LE) | payload (len bytes) | CRC-32 (zlib, u32 LE) over cmd..payload.
// A reply carries cmd | 0x80, the request's seq, and a payload that starts with a Status byte.
namespace oafe::ldr
{
constexpr uint8_t kSof0          = 0xA5;
constexpr uint8_t kSof1          = 0x5A;
constexpr uint8_t kProtoVersion  = 1;
constexpr size_t kMaxChunk       = 1024;              // WRITE data per frame
constexpr size_t kMaxPayload     = kMaxChunk + 4;     // WRITE: address + data
constexpr size_t kOverhead       = 2 + 1 + 1 + 2 + 4;  // SOF, cmd, seq, len, CRC
constexpr size_t kMaxFrame       = kMaxPayload + kOverhead;
constexpr uint8_t kReplyBit      = 0x80;
constexpr uint8_t kHelloMagic[4] = {'O', 'A', 'F', 'E'};

enum Cmd : uint8_t
{
    kHello  = 0x01,  // payload "OAFE" -> Hello
    kStart  = 0x02,  // payload: the image's 64 header bytes. Checks them, then erases every page of the image's range
                     // (the old app is gone; nothing older than this session is left there to read back).
                     // 0x03 is unused (an ERASE command in a draft).
    kWrite  = 0x04,  // payload: address u32 + data (4..kMaxChunk bytes, multiple of 4)
    kVerify = 0x05,  // no payload: Ok when the started image in flash matches its header CRC, else BadCrc. No CRC value
                     // goes back (no read-out oracle), and START erased the range, so only this session's bytes count
    kCommit = 0x06,  // payload: the image's 64-byte release signature (tools/sign_release.py, "oafe-robin " domain).
                     // Checks the header, the image CRC and the signature over the image in flash, then commits
    kBoot   = 0x07,  // no payload: replies, then starts the app (NoApp when there is no valid one)
};

enum class Status : uint8_t
{
    Ok         = 0,
    UnknownCmd = 1,
    BadLength  = 2,   // payload size wrong for the command
    State      = 3,   // ERASE/WRITE/COMMIT before START
    BadHeader  = 4,   // START: no magic, unknown header version, bad length; COMMIT: flash header differs from START's
    WrongBoard = 5,   // START: the image is for another board
    TooBig     = 6,   // START: longer than the app area
    BadAddress = 7,   // outside the started image (the loader area, past the end, other flash)
    BadAlign   = 8,   // not on a page (ERASE) or word (WRITE) boundary
    NotErased  = 9,   // WRITE over flash that holds other data (written earlier in this session)
    FlashError = 10,  // erase or program failed or read back wrong
    BadCrc     = 11,  // VERIFY, COMMIT: the image in flash does not match its header CRC
    NoApp      = 12,  // BOOT: no committed app
    BadSig     = 13,  // COMMIT: the signature does not verify (an unsigned or foreign image: install it by ST-Link)
};
const char *statusName(Status s);

// Why the loader is running, in the HELLO reply.
enum class Reason : uint8_t
{
    Sync      = 0,  // the bridge's HELLO came within the boot window
    Requested = 1,  // the app asked (:XNB#)
    NoApp     = 2,  // no valid app in flash
};

// HELLO reply payload (after the status byte).
struct Hello
{
    uint8_t proto;
    uint16_t boardId;
    uint32_t flashSize;  // bytes of flash
    uint32_t appBase;    // absolute address of the app area
    uint32_t appMax;     // bytes in the app area
    uint16_t pageSize;   // erase unit, bytes
    uint16_t maxChunk;   // WRITE data per frame
    uint8_t appValid;    // 1: a valid app is in flash now
    uint8_t reason;      // Reason
    char version[13];    // loader version, NUL-terminated (12 characters on the wire)
};
constexpr size_t kHelloLen = 1 + 1 + 2 + 4 + 4 + 4 + 2 + 2 + 1 + 1 + 12;  // status included
size_t encodeHello(const Hello &h, uint8_t *out);                          // writes kHelloLen bytes, status Ok
bool decodeHello(const uint8_t *p, size_t n, Hello &h);                    // p = reply payload (status first)

// One frame into out; 0 when cap is too small or n > kMaxPayload.
size_t encodeFrame(uint8_t cmd, uint8_t seq, const uint8_t *payload, size_t n, uint8_t *out, size_t cap);

// Byte-wise frame reader: anything that is not a whole, CRC-correct frame (LX200 text, noise, a cut frame) is skipped,
// and it resyncs on the next A5 5A.
class FrameDecoder
{
  public:
    bool feed(uint8_t b);  // true: a frame ended with this byte; its fields stay valid until the next feed()
    void reset() { state_ = 0; }
    uint8_t cmd() const { return buf_[0]; }
    uint8_t seq() const { return buf_[1]; }
    const uint8_t *payload() const { return buf_ + 4; }
    size_t length() const { return len_; }

  private:
    uint8_t state_ = 0;  // 0 SOF0, 1 SOF1, 2 header, 3 payload + CRC
    size_t got_    = 0;
    size_t len_    = 0;
    uint8_t buf_[4 + kMaxPayload + 4];
};
}  // namespace oafe::ldr
