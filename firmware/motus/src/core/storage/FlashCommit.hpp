#pragma once

#include <cstdint>

namespace core
{

// When a flash-emulated EEPROM (STM32duino, a board without an answering AT24C32) may write its RAM copy to flash.
// A flush erases and reprograms the whole emulation page or sector: code fetch from that flash bank stalls meanwhile,
// so the stepper interrupt stops (tens of ms on an F103 2 KB page, about 1-2 s on an F407 128 KB sector). So writes only
// mark the copy dirty, and the flush runs once the mount is idle (no axis moving, no tracking, no guide pulse) and no
// write came for kSettleMs, so one settings save (many bytes, several store calls) costs one erase.
class FlashCommit
{
  public:
    static constexpr uint32_t kSettleMs = 250;

    // A byte of the RAM copy changed at now (ms).
    void noteWrite(uint32_t now)
    {
        _dirty     = true;
        _lastWrite = now;
    }

    // True when the flush should run now: something is pending, the mount is idle and the writes have settled.
    bool due(uint32_t now, bool mountIdle) const
    {
        return _dirty && mountIdle && static_cast<uint32_t>(now - _lastWrite) >= kSettleMs;
    }

    void flushed()
    {
        _dirty = false;
    }

    bool pending() const
    {
        return _dirty;
    }

  private:
    bool _dirty         = false;
    uint32_t _lastWrite = 0;
};

}  // namespace core
