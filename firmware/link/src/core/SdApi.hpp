#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Nights.hpp"

// The pure half of the microSD API (hw/Sd.cpp): the GET /api/sd body, the POST /api/sd/format verdict and the camera
// capture files (OAFE/NIGHTS/<night>/SHOTS).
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

// ---- Camera captures ("Save image"): OAFE/NIGHTS/<night>/SHOTS/<head>_<TARGET|SHOT>.jpg + shots.txt ----
constexpr size_t kShotPathMax = 72;  // "OAFE/NIGHTS/2026-12-05/SHOTS/20261205213012_<16>-99.fits" is 68 characters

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
    Full,    // 409: no clock and S9999 is taken
    NoCard,  // 503: no card, or no FAT mounted on it
};

// A capture may start on a mounted card (present, no error) with no format and no other capture running. nextSeq: the
// next S nnnn of the card (0 = not known yet: no FAT mounted); it names the shot only when there is no clock (`dated`
// false), so then it must still be one (1..9999).
CaptureVerdict sdCaptureVerdict(bool present, bool mounted, bool busy, bool captureActive, uint32_t nextSeq, bool dated);

// POST /api/cam/capture's body: {} or {"time":"YYYYMMDDTHHMMSSZ"[,"target":"M42"]} (time: the phone's UTC, nights
// phoneUtc; it names the shot, else the Link's SNTP clock, else NODATE; target: as a session's, nights targetOk, up to
// kTargetMax; it names the shot, "" or absent: SHOT). `time` and `target` get them ("" when absent). False: 400.
bool captureBody(const char *body, size_t n, char *time, size_t cap, char *target, size_t tcap);

// "OAFE/NIGHTS/<night>/SHOTS/<head>_<TARGET or SHOT>.<ext>" (card path; "jpg" a Live capture, "fits" the Frame loop's
// Save image). False when it does not fit `cap`.
bool capturePath(const nights::Stamp &st, const char *target, char *out, size_t cap, const char *ext = "jpg");

// A name already on the card, taken: "<base>-<n>.<ext>" for a file ("<name>-<n>" with no extension), "<name>-<n>" for a
// folder (a run folder's exposure has a dot). Captures never overwrite.
bool clashName(const char *name, int n, bool file, char *out, size_t cap);

// One shots.txt line: "time=<UTC or none> file=<name> exposure=<..> gain=<..> target=<..>\n".
bool shotLine(const char *utc, const char *file, const char *exposure, const char *gain, const char *target, char *out,
              size_t cap);

// Cluster size for formatting a card of `cardBytes`: `maxAu` (a power of 2, 512..65536), halved down to 512 while the
// card would hold fewer than 72000 clusters. Under 65526 clusters FatFs (FM_ANY) falls back to FAT16; the 72000 floor,
// with headroom for the partition offset, reserved sectors and FATs, is what keeps the result FAT32.
uint32_t sdAllocUnit(uint64_t cardBytes, uint32_t maxAu);
}  // namespace bridge
