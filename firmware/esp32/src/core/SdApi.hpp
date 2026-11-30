#pragma once

#include <cstddef>
#include <cstdint>

// The pure half of the microSD API (hw/Sd.cpp): the GET /api/sd body, the POST /api/sd/format verdict and the camera
// capture files (DCIM/OAE_nnnn.jpg).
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
    Busy,        // 409: a format is already running, or a capture writes to the card
    NoCard,      // 503
};

// Body first (a bad request is 400 whatever the card does), then busy/capture, then the card.
SdFormatVerdict sdFormatVerdict(const char *body, size_t n, bool present, bool busy, bool captureActive);

uint32_t bytesToMB(uint64_t bytes);  // whole MiB, rounded down

// ---- Camera captures: DCIM/OAE_0001.jpg .. DCIM/OAE_9999.jpg ----
constexpr uint32_t kCaptureMaxIndex = 9999;

enum class CaptureState : uint8_t
{
    Idle,    // none since boot
    Busy,    // reserved: the frame is being grabbed or written
    Saved,   // the last one is on the card
    Failed,  // the last one is not (no frame, no memory, card gone, write error)
};
const char *captureStateName(CaptureState s);  // "idle", "busy", "saved", "failed"

enum class CaptureVerdict
{
    Start,   // 202
    Busy,    // 409: a format runs or a capture is still under way
    Full,    // 409: OAE_9999 is taken
    NoCard,  // 503: no card, or no FAT mounted on it
};

// A capture may start on a mounted card (present, no error) with no format and no other capture running, while the
// next file index is still a valid one (1..kCaptureMaxIndex; 0 = not known yet).
CaptureVerdict sdCaptureVerdict(bool present, bool mounted, bool busy, bool captureActive, uint32_t nextIndex);

// "DCIM/OAE_0007.jpg" (path on the card). False when it does not fit `cap` (with NUL).
bool captureFileName(uint32_t index, char *out, size_t cap);

// The index of a directory entry named OAE_nnnn.jpg (any case: FAT short names are upper case), 1..kCaptureMaxIndex;
// 0 for any other name.
uint32_t captureIndexOf(const char *name);

// Cluster size for formatting a card of `cardBytes`: `maxAu` (a power of 2, 512..65536), halved down to 512 while the
// card would hold fewer than 72000 clusters. Under 65526 clusters FatFs (FM_ANY) falls back to FAT16; the 72000 floor,
// with headroom for the partition offset, reserved sectors and FATs, is what keeps the result FAT32.
uint32_t sdAllocUnit(uint64_t cardBytes, uint32_t maxAu);
}  // namespace bridge
