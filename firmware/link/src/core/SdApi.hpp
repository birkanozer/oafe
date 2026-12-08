#pragma once

#include <cstddef>
#include <cstdint>

// The pure half of the microSD API (hw/Sd.cpp): the GET /api/sd body and the POST /api/sd/format and /api/sd/layout
// verdicts.
namespace bridge
{
struct SdStatus
{
    bool present;       // a card answers (formatted or not)
    uint32_t sizeMB;    // card capacity
    uint32_t freeMB;    // free space on its FAT; 0 when it has none
    bool busy;          // a format is queued or running
    const char *error;  // nullptr, or a fixed token such as "unformatted" (no JSON escaping needed)
    const char *check;  // the last mount's folder check (core/SdCheck reportJson), nullptr = none since the card came
};

// {"present":true,"sizeMB":n,"freeMB":n,"busy":false[,"error":"..."][,"check":{...}]}. check: the folder check object;
// a card that answers but does not mount (error, no format running) gets {"state":"unreadable"} instead: it is never
// formatted on its own, the page offers the format. False when it does not fit `cap` (with NUL).
bool sdStatusJson(const SdStatus &s, char *out, size_t cap);

enum class SdFormatVerdict
{
    Start,       // 202
    BadRequest,  // 400: body is not {"confirm":"format"}
    Busy,        // 409: a format is already running, or something else writes to the card
    NoCard,      // 503
};

// Body first (a bad request is 400 whatever the card does), then busy/writing, then the card.
SdFormatVerdict sdFormatVerdict(const char *body, size_t n, bool present, bool busy, bool writing);

// POST /api/sd/layout {"confirm":"use"}: Use anyway for a card whose layout is unknown (core/SdCheck useAnyway).
enum class SdLayoutVerdict
{
    Start,       // 202
    BadRequest,  // 400 invalid
    NoCard,      // 503 nocard
    Busy,        // 409 busy: a format runs
    NotPending,  // 409 notpending: the card is the Link's already (nothing to choose)
};
SdLayoutVerdict sdLayoutVerdict(const char *body, size_t n, bool present, bool busy, bool pending);

uint32_t bytesToMB(uint64_t bytes);  // whole MiB, rounded down

// Cluster size for formatting a card of `cardBytes`: `maxAu` (a power of 2, 512..65536), halved down to 512 while the
// card would hold fewer than 72000 clusters. Under 65526 clusters FatFs (FM_ANY) falls back to FAT16; the 72000 floor,
// with headroom for the partition offset, reserved sectors and FATs, is what keeps the result FAT32.
uint32_t sdAllocUnit(uint64_t cardBytes, uint32_t maxAu);
}  // namespace bridge
