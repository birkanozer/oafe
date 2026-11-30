#pragma once

#include <cstddef>
#include <cstdint>

// The pure half of the camera's imaging sessions (hw/Session): the POST /api/cam/session body, session ids and
// folders, the OV5640 RAW timing for an exposure, the GET body and the file route's path check.
namespace bridge
{
constexpr double kSessionExpMin    = 0.01;  // s
constexpr double kSessionExpMax    = 50;    // s: 65500 lines at the longest line (HTS 8191, 819 us)
constexpr int kSessionCountMax     = 999;
constexpr int kSessionGainMax      = 16;    // x16: read noise about 2.3 ADU there (bench); higher only amplifies it
constexpr size_t kSessionTargetMax = 16;    // [A-Za-z0-9-]
constexpr uint32_t kSessionSeqMax  = 9999;  // S0001..S9999 when the phone sent no time

struct SessionStart
{
    double exp;          // s, kSessionExpMin..kSessionExpMax
    int count;           // 1..kSessionCountMax
    int gain;            // x1..x16 (0 is taken as 1)
    char target[17];     // "" = none
    char time[17];       // phone UTC "YYYYMMDDTHHMMSSZ", "" = none
    bool dark;           // a dark session (cap on): its stack is the master dark for this exposure and gain
};

enum class SessionPost
{
    Start,       // `start` holds the request
    Stop,        // `stack` says whether the frames so far are stacked
    BadRequest,  // 400
};

// {"exp":0.5,"count":20,"gain":1,"target":"M42","time":"20261129T210304Z","dark":false} (gain, target, time and dark
// optional; a dark session with no target gets "DARK") or {"stop":true} / {"stop":true,"stack":false}. Anything else,
// another key mix or a value out of range: BadRequest.
SessionPost sessionPostVerdict(const char *body, size_t n, SessionStart &start, bool &stack);

// The exposure as the id writes it: "0.5", "4", "30", "0.01", "2.25" (up to 3 decimals, trailing zeros dropped).
bool sessionExpText(double exp, char *out, size_t cap);

// "20261129-210304_M42_0.5s_x20" with the phone time, else "S0007_M42_0.5s_x20" (seq 1..kSessionSeqMax); without a
// target the "_M42" part is left out. False when it does not fit `cap` or seq/time is invalid.
bool sessionId(const SessionStart &s, uint32_t seq, char *out, size_t cap);

// The seq of a directory named "S0007_..." (1..kSessionSeqMax), 0 for any other name.
uint32_t sessionSeqOf(const char *name);

// OV5640 RAW timing with the esp32-camera driver's QSXGA PLL: SYSCLK 10 MHz, so a line lasts HTS / 10 us (bench:
// 2844 -> 284.6 us, VTS 1968 -> 560.1 ms between VSYNCs). The exposure (register 0x3500-0x3502, 1/16 lines, up to
// 65535 lines) is set in whole lines, VTS (0x380E/F) 8 lines longer and at least the driver's 1968; HTS (0x380C/D) is
// stretched from 2844 (up to 8191) only when the lines would not fit.
struct SessionTiming
{
    int hts;
    int vts;
    int lines;        // exposure
    double exposure;  // s, the real one (whole lines)
    double frame;     // s, VSYNC to VSYNC
};
constexpr int kOvHtsMin   = 2844;
constexpr int kOvHtsMax   = 8191;
constexpr int kOvVtsMin   = 1968;
constexpr int kOvLinesMax = 65500;
SessionTiming sessionTiming(double exp);

int sessionGainReg(int gain);  // 0x350A/B value: 16 per x1, 16..1023

enum class SessionState : uint8_t
{
    Idle,      // none since boot
    Exposing,  // waiting for a frame
    Saving,    // writing a frame to the card
    Stacking,
    Done,
    Failed,
};
const char *sessionStateName(SessionState s);  // "idle", "exposing", "saving", "stacking", "done", "failed"

struct SessionStatus
{
    SessionState state;
    const char *id;     // "" before the first
    double exp;         // s, as requested
    int count;
    int done;           // frames on the card
    int stacked;        // frames in the stack
    const char *error;  // nullptr, or a fixed token
    const char *stack;  // "OAFE/STACK/<id>_stack.jpg" once written, else ""
    const char *fits;   // the stack FITS once written ("OAFE/STACK/<id>_stack.fits", a dark's "OAFE/DARK/..."), else ""
    float sat;          // the last frame's pixels at 250 ADU or more, percent (0 before the first)
};

// Over this share of pixels at 250 ADU or more (percent) a frame counts as overexposed ("over":true).
constexpr float kSessionOverPct = 1.0f;
// {"state":"exposing","id":"...","exp":0.5,"count":20,"done":3,"stacked":0[,"error":"..."],"stack":"","fits":"",
// "sat":0.12,"over":false}
bool sessionStatusJson(const SessionStatus &s, char *out, size_t cap);

// DATE-OBS of a frame: the phone's "YYYYMMDDTHHMMSSZ" plus `seconds`, as "2026-11-29T21:03:04" (UTC, across days,
// months and leap years). False when the time is not that form.
bool sessionTimeAfter(const char *compact, uint32_t seconds, char *out, size_t cap);

// Room on the card for a session: `count` frame files of `frameBytes` each, the stack (`stackBytes`: its FITS and preview)
// and kSessionMarginMB on top (session.txt, FAT growth, the card's own estimate). Sums in 64 bits: 999 RAW frames are
// about 9.8 GB. False when it does not fit `freeMB` (POST /api/cam/session answers 507 "space").
constexpr uint32_t kSessionMarginMB = 32;
bool sessionFitsCard(int count, uint64_t frameBytes, uint64_t stackBytes, uint32_t freeMB);

// Master darks: /OAFE/DARK/<darkName>, e.g. "5s_g1_dark.fits" (the exposure as the frames really had it, through
// sessionExpText, so a light and a dark of the same request always meet). False when it does not fit `cap`.
bool darkName(double exposure, int gain, char *out, size_t cap);

// Whether a master dark's header fits a light stack: BITPIX -32, NAXIS1/2 = w/h, IMAGETYP DARK, the same GAIN and
// EXPTIME within 0.5 % (at least 1 ms).
bool darkMatches(const char *hdr, size_t n, double exposure, int gain, int w, int h);

// GET /api/cam/file?path=...: the card files a phone may download, full size: "DCIM/<name>.jpg",
// "OAFE/STACK/<name>.jpg|.fits", "OAFE/DARK/<name>.fits", "OAFE/RAW/<dir>/<name>.fits|.txt" (names [A-Za-z0-9._-], 1..96
// chars, no "..", extension case-insensitive). Anything else: None (refused).
enum class CamFileType : uint8_t
{
    None,
    Jpeg,  // image/jpeg, shown inline
    Fits,  // application/fits, a download
    Text,  // text/plain (session.txt)
};
CamFileType camFileType(const char *path);
inline bool camFilePathOk(const char *path) { return camFileType(path) != CamFileType::None; }
}  // namespace bridge
