#pragma once

#include <cstddef>
#include <cstdint>

// The mount's load check (m20, plans/m20-mount-check/): Motus turns RA and DEC 256 full steps and back, reads the motor
// load (StallGuard counts: fewer = more load) and judges it against its own baseline (:XK, docs/lx200-extensions.md).
// The pure half of Iris's part (hw/Solve runs it): the replies, the belt tension (load together with the DEC backlash a
// guiding calibration measured), the binding spots, the night's MOUNT.txt line and the /api/mount/check body.
// Leg order everywhere: RA +, RA -, DEC +, DEC -. Axis order: RA, DEC.
namespace iris
{
constexpr int kLoadBins = 32;  // of 8 full steps, in the order the leg travels (a - leg's bin 0 is at its far end)
constexpr int kLoadHex  = kLoadBins * 2;
constexpr int kLoadNone = -32768;  // a value that was not there

// ":XKR#": the last run, or the one going.
struct LoadReply
{
    int state = 0;  // 0 none since Motus's boot, 1 RA runs, 2 DEC runs, 3 done, 4 cancelled
    int seq   = 0;  // 0..65535, +1 at each end (done or cancelled)
    char why  = '\0';  // cancelled: 's' STOP, 'm' other motion, 't' leg timeout, 'l' limit, 'f' driver; '\0' none
    int sg[4]  = {kLoadNone, kLoadNone, kLoadNone, kLoadNone};  // the legs' means, SG counts x10
    int v[2]   = {0, 0};  // 0 not measured, 1 normal, 2 high, 3 low, 4 near stall, 5 no baseline, 6 profile only (not at
                          // home), 7 no baseline for this supply
    int bal[2] = {0, 0};  // 0 not in the pose, 1 balanced, 2 / 3 heavier in the + / - direction
    int pos[2] = {kLoadNone, kLoadNone};  // from home, 0.1 deg
    int fpd[2] = {kLoadNone, kLoadNone};  // full steps per degree x10
};
// False for anything but 15 comma fields and '#' in range: "#" alone is a Motus built without the driver UART.
bool lxParseXkr(const char *p, size_t n, LoadReply &out);
// A finished run Motus takes as a baseline (its canSaveLoadBaseline): measured at home, no axis near stall. The one rule of
// Motus's that :XKR# does not show, a motor row changed since, comes back as a refused :XKB#.
bool loadSavable(const LoadReply &r);
// The run Iris started ended: by the state alone (a cancel's `why` shows while Motus still restores the driver). `seqBefore`:
// Motus's seq before the start. State 0: Motus restarted, there will be no result.
bool loadEnded(const LoadReply &r, int seqBefore);

// ":XKP<R|D><+|->#": one leg.
struct LoadLeg
{
    int n     = 0;  // reads used
    int slack = 0;  // full steps
    char bins[kLoadHex + 1] = "FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF";  // SG/2, FF = empty
};
bool lxParseXkp(const char *p, size_t n, LoadLeg &out);

enum class Tension : uint8_t { None, Ok, Tight, Loose, Lighter, Backlash, Stall, Belt };
const char *tensionName(Tension t);  // "none", "ok", "tight", ...

// The baseline's means have one owner: Motus's rows raloadf, raloadr, decloadf, decloadr (whole counts, 0 none), judged by
// there and cleared there by a Current, Steps or Invert change.
constexpr int kLoadRowId = 50;  // the first of the four, in leg order
// Motus's reply to :XCL<kLoadRowId + leg>#; false for any other row, an older firmware's "#" or a value out of range.
bool loadRowParse(const char *reply, size_t n, int leg, int &counts);

// Iris's part of it (NVS "mntbase"): the profiles and the backlash, with the rows it was saved beside. It counts only while
// the rows still are those (loadBaseHolds): not after a save on the LCD, a restore or a row Motus cleared.
constexpr uint32_t kLoadBaseMagic = 0x3142434D;  // "MCB1"
struct LoadBase
{
    uint32_t magic = 0;  // kLoadBaseMagic: there is one
    uint32_t utc   = 0;  // when saved, 0 unknown
    int32_t blMs   = kLoadNone;  // the newest calibration's DEC backlash then
    int32_t rows[4] = {};
    char prof[4][kLoadHex + 1] = {};
};
static_assert(sizeof(LoadBase) == 288, "LoadBase is stored");
bool loadBaseLoad(const void *blob, size_t n, LoadBase &out);  // false (and none) for another size, magic or a bad profile
bool loadBaseHolds(const LoadBase &base, const int rows[4]);

// The newest guiding calibration's DEC backlash.
struct Backlash
{
    int32_t ms   = kLoadNone;  // kLoadNone: never calibrated
    uint32_t utc = 0;          // 0 unknown
};

enum class LoadKind : uint8_t { Manual, Align, Lcd };
struct LoadRun
{
    uint32_t utc  = 0;  // its end; 0 no clock
    LoadKind kind = LoadKind::Lcd;
    bool ok       = false;
    char why[12]  = "";  // LoadReply::why as text, or why a run never started or was lost: "refused", "moved", "lcd", "busy",
                         // "nomount", "stopped", "lost" (loadWhy)
    LoadReply r;
    LoadLeg leg[4];
    Tension tension[2] = {Tension::None, Tension::None};
    int32_t blMs = kLoadNone;
    int temp10   = kLoadNone;  // the camera's temperature, 0.1 C
};

// The belts, from Motus's verdict and the DEC backlash against the baseline's. "Grown": >= 1.5x and >= 500 ms more; unknown
// (not grown) without a baseline that holds and its backlash, or with a calibration older than it. RA has no backlash figure.
void loadJudge(LoadRun &run, const LoadBase &base, const int rows[4], const Backlash &now);
// Motus saved `run` as the baseline, `rows` read after it. A leg the run did not measure keeps its earlier profile while
// its row is still the one that was saved with it.
void loadBaseTake(LoadBase &base, const LoadRun &run, const int rows[4], uint32_t utc, const Backlash &now);

// The binding spots of an axis, degrees from the start of the + leg: bins 3..27 of either leg (the slack and the ramp-down
// left out) whose reading is under the leg's median by 3 x its MAD and by 10 % of the mean; neighbours are one spot.
constexpr int kLoadSpots = 13;  // the most there can be
int loadSpots(const LoadLeg &fwd, const LoadLeg &back, int fpd10, float out[kLoadSpots]);

// One run as the night's MOUNT.txt line ("load: utc=... prof=<hex>,<hex>,<hex>,<hex>\n") and back (the card is untrusted:
// false for anything else). 0 when it does not fit; kLoadLine always does.
constexpr size_t kLoadLine = 640;
size_t loadLine(const LoadRun &run, char *out, size_t cap);
bool loadLineParse(const char *line, LoadRun &out);

// POST {"start":1|2|3} | {"base":true} | {"auto":true|false}, with "time" (the phone's UTC, optional) beside it.
enum class LoadPost : uint8_t { Bad, Start, Base, Auto };
LoadPost loadPostParse(const char *body, size_t n, int &mask, bool &on, char *time, size_t timeCap);
const char *loadWhy(const char *token);  // a gate's token as LoadRun::why has it: one it does not list is "refused"
// Why a run may not start now: "busy", "refused" (no fresh :XU#, parked or a fault), "moving"; nullptr = go.
const char *loadRefusal(bool busy, bool xu, int state, bool lcd);

// GET /api/mount/check (withRuns) and its push (topic mchk, without them).
constexpr int kLoadRuns = 14;
struct LoadView
{
    int motus  = -1;        // Motus has :XK: 1 yes, 0 no, -1 not known yet (null)
    bool run   = false;
    const char *axis = "";  // "ra", "dec", "" (not moving yet)
    bool autoOn = false;
    const LoadRun *last  = nullptr;
    const LoadBase *base = nullptr;  // Iris's part, nullptr: none
    int rows[4]  = {};               // Motus's baseline rows as last read; all 0: no baseline
    bool baseErr = false;            // the last save was refused
    const LoadRun *runs[kLoadRuns] = {};  // newest first
    int nRuns = 0;
};
constexpr size_t kLoadBody = 8192;
bool loadJson(const LoadView &v, bool withRuns, char *out, size_t cap);
}  // namespace iris
