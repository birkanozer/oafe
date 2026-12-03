#pragma once

#include <cstdint>

namespace core
{

// The F103RC boards' flash-emulated settings page moved from 0x0807F800 (STM32duino's default from the F103xE header,
// above the 256 KB the RC is specified for) to 0x0803F800 (the top page of the 256 KB, kept out of the app,
// docs/loader-protocol.md). A board whose settings sat in the old page takes them once into the new one, when the old
// page holds a settings block and the new page was never completely written by this firmware: every flush of the new
// page (the move and each settings save) programs kSentinel into its last byte, and the F1 programs the page in
// ascending order, so a power cut during a flush leaves the sentinel erased and the move runs again at the next boot.
// A new page whose markers read as a factory reset is left alone too. The old page is never written. Bytes as
// EEPROMStore lays them out: byte 5 OAT's magic marker (0xCE/0xCF), byte 74 the LCD settings block's marker
// (core::UiSettings, 0xA1..0xA7 load); a factory reset zeroes both.
struct FlashPageMove
{
    static constexpr uint32_t kOldPage    = 0x0807F800u;
    static constexpr uint32_t kNewPage    = 0x0803F800u;
    static constexpr uint16_t kBytesUsed  = 256;   // every address EEPROMStore uses (uint8_t)
    static constexpr uint16_t kSentinelAt = 2047;  // the 2 KB page's last byte, programmed last
    static constexpr uint8_t kSentinel    = 0x5A;  // neither erased (0xFF) nor cleared (0x00)

    static bool holdsSettings(const uint8_t *page)
    {
        return (page[5] & 0xFEu) == 0xCEu || (page[74] >= 0xA1u && page[74] <= 0xA7u);
    }

    static bool cleared(const uint8_t *page)
    {
        return page[5] == 0 && page[74] == 0;
    }

    // newPage: the first kBytesUsed bytes of the new page, newSentinel: its byte kSentinelAt; oldPage: the old page's
    // first kBytesUsed bytes, nullptr when it cannot be read.
    static bool shouldMove(const uint8_t *newPage, uint8_t newSentinel, const uint8_t *oldPage)
    {
        return oldPage != nullptr && newSentinel != kSentinel && !cleared(newPage) && holdsSettings(oldPage);
    }
};

}  // namespace core
