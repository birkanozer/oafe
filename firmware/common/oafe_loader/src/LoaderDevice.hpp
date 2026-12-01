#pragma once

#include <cstddef>
#include <cstdint>

#include "LoaderProto.hpp"
#include "OafeImage.hpp"

// The loader's side (docs/loader-protocol.md): the boot decision and the command state machine, over a flash port. The
// bare-metal loader (firmware/loader/) wires it to the STM32 flash controller and the UART; the native tests to an array.
namespace oafe::ldr
{
// The device's flash, absolute addresses. program(): addr and n multiples of 2, every target halfword erased (0xFFFF);
// the device never asks otherwise.
struct Flash
{
    virtual bool erasePage(uint32_t addr)                            = 0;
    virtual bool program(uint32_t addr, const uint8_t *p, size_t n)  = 0;
    virtual void read(uint32_t addr, uint8_t *out, size_t n) const   = 0;
};

struct Layout
{
    uint32_t flashBase;  // 0x08000000
    uint32_t flashSize;  // bytes
    uint32_t appBase;    // first byte after the loader (a page boundary)
    uint32_t pageSize;   // erase unit
    uint16_t boardId;    // the firmware BOARD id this loader serves
    const uint8_t *pubKey;  // the release key (oafe::kReleasePubKey; a test key in the tests)
    uint32_t reserveTop;    // bytes at the top of flash kept out of the app area (the EEPROM emulation page)
    uint32_t appMax() const { return flashBase + flashSize - reserveTop - appBase; }
};

enum class AppState : uint8_t
{
    Committed,  // header and vectors fine, commit marker written: boot it (no CRC pass at boot)
    Verified,   // header, vectors and CRC fine, marker as built (an app written by ST-Link): commit, boot
    Pending,    // written over the UART and not committed with a valid signature yet: stay in the loader
    Invalid,    // anything else: stay in the loader
};
// Reads the header at appBase + kHeaderOffset. The CRC pass (the whole image) runs only for a marker as built.
AppState checkApp(const Flash &f, const Layout &l, Header *out = nullptr);
// Commits a Verified app (written by ST-Link; a no-op when committed). False for any other state or a flash error. A
// Pending app (written over the UART) is never committed here: only COMMIT with a valid signature does that.
bool commitApp(Flash &f, const Layout &l);

class Device
{
  public:
    Device(Flash &f, const Layout &l, const char *version, Reason why);
    // One received byte. When it ends a valid request, the reply frame is written to out (cap >= kReplyMax) and its
    // length returned; 0 otherwise.
    static constexpr size_t kReplyMax = kHelloLen + kOverhead;
    size_t feed(uint8_t b, uint8_t *out, size_t cap);
    bool talked() const { return talked_; }    // a HELLO came: the bridge is here, stay in the loader
    bool bootNow() const { return boot_; }     // BOOT was answered Ok: start the app once the reply is out
    bool started() const { return st_ != St::Idle; }  // START ran: the old app is gone

  private:
    enum class St : uint8_t { Idle, Started, Committed };
    Status handle(uint8_t cmd, const uint8_t *p, size_t n, uint8_t *extra, size_t &extraLen);
    Status start(const uint8_t *p, size_t n);
    Status write(const uint8_t *p, size_t n);
    Status verify(size_t n);
    Status commit(const uint8_t *p, size_t n);

    Flash &f_;
    Layout l_;
    const char *version_;
    Reason why_;
    FrameDecoder dec_;
    St st_       = St::Idle;
    bool talked_ = false;
    bool boot_   = false;
    uint8_t hdr_[kHeaderSize] = {};  // START's header
    uint32_t length_          = 0;   // its image length
};
}  // namespace oafe::ldr
