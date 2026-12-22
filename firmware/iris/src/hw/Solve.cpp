#include "net/Log.hpp"
#include "hw/Solve.hpp"

#include <Arduino.h>
#include <Preferences.h>
#include <dirent.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <sys/stat.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <new>

#include "IrisConfig.hpp"
#include "core/Frame.hpp"
#include "core/Lease.hpp"
#include "core/MountCheck.hpp"
#include "core/Nights.hpp"
#include "core/ReplyShape.hpp"
#include "core/MotusFw.hpp"
#include "core/Photometry.hpp"
#include "core/Sky.hpp"
#include "core/Solve.hpp"
#include "core/Zenith.hpp"
#include "hw/Autofocus.hpp"
#include "hw/Bench.hpp"
#include "hw/Cam.hpp"
#include "hw/CamTemp.hpp"
#include "hw/Catalog.hpp"
#include "hw/Darks.hpp"
#include "hw/Frame.hpp"
#include "hw/Sd.hpp"
#include "hw/Guide.hpp"
#include "hw/Mem.hpp"
#include "hw/Optics.hpp"
#include "hw/Session.hpp"
#include "net/Http.hpp"
#include "net/NetView.hpp"
#include "net/Sntp.hpp"

namespace iris::solve
{
namespace
{
constexpr int kW = 2556, kH = 1920;  // the RAW frame (hw/Session)
constexpr uint32_t kStack = 12288;
constexpr size_t kIoBytes = kMemCatalogIo;

enum class Kind : uint8_t
{
    Solve,
    Session,
    Polar,
    PolarAgain,
    PolarAuto,
    Align,  // the automatic alignment: PolarAuto, then the true home (Go home, DEC off the pole, solve, :XHS), Go home
    Alt,
    Az,
    Sync,
    Nudge,  // the guider's polar nudge (hw/Guide): ALT/AZ between frames, nothing in the solve status but `solved`
    Centre, // Centre on target (core/Frame centreRun): solve, GoTo by the offset, until within 1'
    Step,   // a nudge of the Frame page (:XCM, core/Frame frameNudgeCmd): nothing in the solve status
    Sky,    // the sky meter's frame (m18, sky()): nothing in the solve status
    Zenith, // Measure sky (m27, runZenith): the zenith GoTo, one frame measured, SKY.txt, the return
    Check,  // the mount's load check (m20, loadCheck): Motus moves, nothing in the solve status
};
struct Job
{
    Kind kind;
    SolveRequest req;
    uint32_t postMs;  // millis() at the POST: the phone time plus the time since
    DriftNudge nudge;  // Nudge: the guider's window (core/Guide driftNudge splits it into ALT and AZ)
    uint32_t iv;       // Alt, Az, Nudge, Centre: Arbiter::interventions when queued (a client's move since refuses the move)
    // Centre: its target (else the mount's, :Gr/:Gd), who started it, its most moves, the page's last mark (a GoTo
    // centre skips "solar"/"typed"), the settle first (after a GoTo); the stars from the Frame loop when it runs
    // (fromFrame, frames exposed from freshMs on).
    bool hasTarget;
    RaDec target;
    const char *source;
    int rounds;
    FrameMark mark;
    bool settleFirst;
    bool fromFrame;
    uint32_t freshMs;
    int axis, sign;  // Step
    int mask;        // Check: 1 RA, 2 DEC, 3 both
    uint32_t stops, lcd;  // dstops and dlcd when queued: an LCD STOP or move since then drops the run's moves
    DarkPair zen;    // Zenith: the exposure (core/Zenith zenithPreset)
};

// ---- Shared state (lock) ----
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
SolveStatus st{};
bool running   = false;  // a job queued or running
bool stopReq   = false;
bool jobQueued = false;
Job job{};
TaskHandle_t task = nullptr;
// Camera hand-over.
bool expWanted = false;
Exposure expReq{};
bool expDone   = false;
uint32_t expSeq     = 0;  // the request's number
uint32_t expDoneSeq = 0;  // the number of the frame exposureDone delivered
Star expStars[kSolveMaxImg];
int expCount   = 0;
const char *expError = nullptr;
double expSat        = 0;  // the frame's clipped pixels, percent
SemaphoreHandle_t expSem = nullptr;
// "lease":true runs (core/Lease): renewed by every GET, checked by the loop (tick); leaseGone: the stop was the lease's.
RunLease lease;
bool leaseGone    = false;
uint32_t leaseRun = 0;  // the leased run's number (POST reply "run"); only a GET with ?run=<it> renews the lease
// Iris command channel (core SolveLink): Want (task) -> Sent (loop) -> Replied/Lost (loop) -> the task reads it.
// After a stop nothing but a STOP is handed out.
SolveLink link;
SemaphoreHandle_t cmdSem = nullptr;
// The mount state from Iris's one :XU# poll (main.cpp): the task asks (xuWant), the loop hands over the next
// reply (xuGot, xuText) or its loss, and gives cmdSem.
bool xuWant = false;
bool xuGot  = false;
char xuText[96];  // the longest :XU# reply is about 72 characters today; room for the fields still to come
// Motus's STOPs Iris did not write (core MotusStops, noteMotusStops every :XU# reply): now, and as of the reply
// handed to the task (xuText).
uint32_t dstops  = 0;
uint32_t xuStops = 0;
// Motus's LCD-move starts (core LcdStarts, noteLcdStarts every :XU# reply): now, and as of the reply handed to the task.
uint32_t dlcd  = 0;
uint32_t xuLcd = 0;
// Stale solves: the loop's Arbiter::interventions() now, and at the last good solve with the mount's :GR/:GD then.
uint32_t interv       = 0;
uint32_t solvedInterv = 0;
RaDec solvedMount{};
bool solvedMountOk = false;
uint32_t solvedMs  = 0;  // millis() of that mount read
// Motus's raw position (:XPR#, no model) at that read: Sync's "moved?" compares raw reads, which a model pushed or
// cleared since does not shift (the :GR/:GD ones jump by its shift). False: a Motus without :XP (the :GR/:GD compare).
RaDec solvedRaw{};
bool solvedRawOk = false;
// The pointing model (m25, core/Pointing; plans/archive/m25-pointing-model/design.md): the loop's :XU# (pointingXu) and the
// asks (pointingClear, the pm POST, a Motus reset) land here; the task (pmWork, between jobs) acts on them.
bool pmKnown       = false;  // the last :XU# carried pmEpoch (a v0.22 Motus): only then any :XP
bool pmEpochOk     = false;
uint16_t pmXuEpoch = 0;      // its geometry epoch
int pmXuState      = -1;
uint32_t pmXuMs    = 0;
bool pmEpochNew    = false;  // the epoch changed (or a Motus reset): Motus dropped its model, the points go
bool pmClearAsk    = false;  // Clear or a camera position change: the points go
bool pmClearDue    = true;   // :XPC# owed until its "1#" (Off, Clear, a position change, Iris's boot)
bool pmOff         = false;  // the user's Off, until Iris reboots
bool pmOn          = false;  // Motus applies our model (stays true until a :XPC# is confirmed)
Pointing::Fit pmFit{false, 0, "few", {}, 0, 0, 0, 0};  // the task's last fit and point count, for the status
int pmPoints = 0;
// The last good solve's frame centre for the sky test (lastFix): J2000, its millis(), Arbiter::interventions at its
// start, and a Centre round's end ("run" until that Centre ends). An Iris move (command(): any isMotion row) drops it.
bool fixHave        = false;
RaDec fixCentre{};
uint32_t fixMs      = 0;
uint32_t fixIv      = 0;
const char *fixEnd  = nullptr;
bool fixTgtOk       = false;  // Motus's target (:XU# fields 10-12) when the fix was made
RaDec fixTgt{};
CentreStatus cst{};        // the last Centre (or automatic skip): GET /api/cam/frame "centre"
bool keepAnchored = false;  // Keep centred's spot (the field its first drift solve found), cleared by keepReset()
RaDec keepAnchor{};
const char *stepErr = nullptr;  // the last nudge's refusal
// The sky meter (sky()): the stack task's ask, read by the task while the stack task waits on skySem; the result.
const SkyAsk *skyAsk = nullptr;
SkyGot skyGot{};
const char *skyErr   = nullptr;
SemaphoreHandle_t skySem = nullptr;
float *expLum = nullptr;  // a sky frame's luminance cells from the camera task (exposureDone), until skyFrame takes them
ZenithStatus zst;          // Measure sky: GET /api/sky/zenith
// The mount's load check (m20, core/MountCheck): what the loop, httpd and the task share.
bool mcRowsDue    = true;   // the baseline rows are read again (loadRows): at boot, after a run or a save, while a page looks
uint32_t mcRowsMs = 0;      // when they were
bool mcBaseErr    = false;  // the last save was refused, by Motus or as another run's (until the next run or save)
int mcHas         = -1;     // Motus has :XK: 1 yes, 0 no ("#", or silent twice), -1 not known yet
bool mcDue        = true;   // the task reads :XKR# (mcTake) when the mount rests: at boot, after a state 3, after our own run
bool mcFirst      = true;   // the next :XKR# only tells the seq (a run from before Iris's or Motus's boot is not ours to log)
bool mcMoved      = false;  // :XU# state 3 seen (a step move, a jog, a check): the end of it makes mcDue
bool mcRunning    = false;  // a check of ours runs or is queued (the job, or the one after Align)
const char *mcAxis = "";    // its axis
bool mcHome       = false;  // Motus's last run can become the baseline (core loadSavable), and the page shows it
bool mcBaseAsk    = false;  // POST {"base":true}: :XKB# at the task's next pass
int mcBaseSeq     = -1;     // the run it means (mcSeq at the POST)
int mcSeq         = 0;      // Motus's seq of the last run read
bool mcAuto       = false;  // the check after Align (NVS "mntauto")
bool mcAutoStore  = false;  // changed: the task stores it
uint32_t phoneUtc = 0;      // the last phone time a job came with, at phoneMs: the clock of a run with no SNTP
uint32_t phoneMs  = 0;
struct LoadStore  // PSRAM (begin()); mcMtx but for `live` and `line` (the task's, lent to its own SD jobs)
{
    LoadRun live;  // Motus's last run
    char line[kLoadLine];
    LoadRun parsed;
    LoadRun last;  // the last run, or why one did not start
    bool hasLast;
    LoadBase base;
    int rows[4];  // Motus's baseline rows
    LoadRun ring[kLoadRuns];
    int n, head;  // head: the newest
};
LoadStore *mc             = nullptr;
SemaphoreHandle_t mcMtx   = nullptr;
struct LoadLock
{
    bool ok;
    explicit LoadLock(TickType_t wait = portMAX_DELAY) : ok(xSemaphoreTake(mcMtx, wait) == pdTRUE) {}
    ~LoadLock()
    {
        if (ok)
            xSemaphoreGive(mcMtx);
    }
    LoadLock(const LoadLock &)            = delete;
    LoadLock &operator=(const LoadLock &) = delete;
};

// ---- Task-only state ----
uint32_t runStops  = 0;  // dstops when the job was queued
uint32_t readStops = 0;  // dstops as of the last :XU# readXu returned
uint32_t runLcd    = 0;  // dlcd when the job was queued
uint32_t readLcd   = 0;  // dlcd as of the last :XU# readXu returned
float nvsScale   = 0;  // arcsec/px of the last good solve, 0 = none
float nvsDerived = 0;  // the optics' scale when it was stored (hw/Optics), 0 = stored before the optics settings
int nvsParity    = 0;
double autoExp   = cfg::kAutoExpStart;   // Auto exposure starts from the last auto frame's values
int autoGain     = cfg::kAutoGainStart;
bool lastSolved = false;
Orient lastOrient{};  // polar: the last frame's orientation, and the axis
double axis[3] = {0, 0, 1};
bool axisKnown = false;
double siteLat = 0;
double polarTurn = 0;  // deg RA turned in the last polar run
RaDec lastNow{};
CentreMemo memo;  // Iris's last Centre GoTo: Motus's target reads its aim, not the target (written under lock)
uint32_t skyUntil = 0;  // Measure sky's photometry deadline (millis(), 0 none): its solve ends "nomatch" past it
Pointing *pts = nullptr;     // the points (PSRAM, ~3 KB; begin()); nullptr: no model at all
uint16_t ptsEpoch = 0;       // the epoch the points were read at: :XPA carries it, never a later :XU# one
bool pmDirty      = false;   // points changed since the last fit
oac_pointing::Terms pmSent{};  // what Motus took with its last "1#" to :XPA (valid while pmOn)
int pmSentSides = 0;
bool mcShown = false;  // Motus's last run (mcSeq) went to the page: false for one from before Iris's or Motus's boot
int mcKind = -1;  // the LoadKind of the run we started, -1: none (the next new one is the LCD's or a tool's)
const char *mcEnd = "lost";  // why ours ended, should Motus have no result of it
int mcLost = 0;   // :XKR# in a row with no answer

void setState(SolveState s, const char *error = nullptr)
{
    portENTER_CRITICAL(&lock);
    st.state = s;
    st.error = error;
    portEXIT_CRITICAL(&lock);
}
void setPolarStep(int step)
{
    portENTER_CRITICAL(&lock);
    st.polarStep = step;
    portEXIT_CRITICAL(&lock);
}
bool stopped()
{
    portENTER_CRITICAL(&lock);
    const bool s = stopReq;
    portEXIT_CRITICAL(&lock);
    return s;
}

// One Iris command through the loop and the arbiter; the reply (NUL-terminated) or false (no reply, stop).
bool command(const char *text, char *reply, size_t cap, uint32_t timeoutMs = cfg::kReplyCapMs + 2000)
{
    xSemaphoreTake(cmdSem, 0);
    portENTER_CRITICAL(&lock);
    const bool queued = link.want(text);  // refused after a stop (a STOP itself still goes)
    if (queued && isMotion(text, std::strlen(text)))
        fixHave = false;  // the field moves: no sky test on the last solve (lastFix)
    portEXIT_CRITICAL(&lock);
    if (!queued)
        return false;
    xSemaphoreTake(cmdSem, pdMS_TO_TICKS(timeoutMs));
    portENTER_CRITICAL(&lock);
    const bool ok = link.state() == SolveLink::State::Replied;
    if (ok)
        std::snprintf(reply, cap, "%s", link.replyText());
    link.release();  // a late reply after a timeout or stop is dropped; a command never taken is never sent
    portEXIT_CRITICAL(&lock);
    return ok;
}

// A fresh :XU# reply (NUL-terminated) from Iris's poll, or false (no reply, stop, timeout).
bool readXu(char *reply, size_t cap, uint32_t timeoutMs = cfg::kReplyCapMs + 2000)
{
    xSemaphoreTake(cmdSem, 0);
    portENTER_CRITICAL(&lock);
    const bool go = !stopReq;
    xuWant        = go;
    xuGot         = false;
    portEXIT_CRITICAL(&lock);
    if (!go)
        return false;
    xSemaphoreTake(cmdSem, pdMS_TO_TICKS(timeoutMs));
    portENTER_CRITICAL(&lock);
    const bool ok = xuGot;
    if (ok)
    {
        std::snprintf(reply, cap, "%s", xuText);
        readStops = xuStops;
        readLcd   = xuLcd;
    }
    xuWant = xuGot = false;
    portEXIT_CRITICAL(&lock);
    return ok;
}

// A Motus STOP Iris did not write since the job began, as of the last :XU# read (an LCD STOP even when a move of
// ours overrode it, so tracking shows on again: the C2 window and the :MS race). Never with an older Motus (no count).
bool motusStopped()
{
    return readStops != runStops;
}

// Motus's LCD took the mount since the job began, as of the last :XU# read `r` (core lcdTaken): its flag, or a move
// start counted in field 22 (a whole LCD step between two polls, which also silently dropped our :hF# / :MAL).
bool lcdTakenAt(const char *r)
{
    return lcdTaken(lxXuLcd(r, std::strlen(r)), readLcd, runLcd);
}

bool readMount(RaDec &now)
{
    char r[64];
    return command(":GR#", r, sizeof(r)) && lxParseRa(r, std::strlen(r), now.ra) && command(":GD#", r, sizeof(r)) &&
           lxParseDec(r, std::strlen(r), now.dec);
}

// Julian date of now: the phone's time at the POST plus the time since, else the build date.
double jdNow(const Job &j)
{
    double jd = 0;
    const int64_t utcMs = j.req.time[0] ? 0 : sntp::utcMs();
    if (!j.req.time[0] && utcMs / 1000 >= nights::kClockFrom)  // no phone time: Iris's SNTP clock (precession)
        return 2440587.5 + static_cast<double>(utcMs) / 86400000.0;
    if (!(j.req.time[0] && solveJd(j.req.time, jd)))
    {
        static const char *months = "JanFebMarAprMayJunJulAugSepOctNovDec";
        char m[4] = {__DATE__[0], __DATE__[1], __DATE__[2], 0};
        const int mon = static_cast<int>((std::strstr(months, m) - months) / 3) + 1;
        char t[40];
        std::snprintf(t, sizeof(t), "%.4s%02d%02dT000000Z", __DATE__ + 7, mon, std::atoi(__DATE__ + 4));
        solveJd(t, jd);
    }
    return jd + (millis() - j.postMs) / 86400000.0;
}

// ---- Catalog (an SD job) ----
struct CatJob
{
    RaDec centre;  // J2000
    double radius;
    CatStar *out;
    int cap;
    int count;
    uint8_t *io;  // kIoBytes, internal
    const char *error;
};
bool fileRead(void *ctx, uint64_t off, uint8_t *buf, size_t n)
{
    FILE *f = static_cast<FILE *>(ctx);
    return std::fseek(f, static_cast<long>(off), SEEK_SET) == 0 && std::fread(buf, 1, n, f) == n;
}

// The cone's stars into the job (core/Solve catWalk): each tile brightest first up to a density cap (a Milky Way region
// stays in memory), all of them kept; more than the room sized for it ends the load ("catstars").
struct CatTake : CatVisit
{
    CatJob &j;
    const CatFile &cf;
    const CatBand *bands;
    CatTake(CatJob &job, const CatFile &f, const CatBand *b) : j(job), cf(f), bands(b) {}
    uint32_t cap(const CatTile &t) override
    {
        const double decMid = -90.0 + (t.band + 0.5) * cf.bandDeg;
        const double area   = 360.0 / bands[t.band].cells * cf.bandDeg * std::cos(decMid * PI / 180);
        return static_cast<uint32_t>(std::ceil(cfg::kSolveDensity * std::fmax(area, 0.05)));
    }
    int star(const CatTile &, const CatStar &s, uint32_t) override
    {
        if (j.count >= j.cap)
            return -1;
        j.out[j.count++] = s;
        return 1;
    }
};

bool catJob(void *p)
{
    auto *j    = static_cast<CatJob *>(p);
    j->count   = 0;
    j->error   = "nocatalog";
    FILE *f    = std::fopen(cfg::kSolveCatalogPath, "rb");
    if (!f)
        return false;
    j->error  = "catalog";
    bool ok   = std::fread(j->io, 1, kCatHeaderBytes, f) == kCatHeaderBytes;
    CatFile cf{};
    ok        = ok && catParseHeader(j->io, kCatHeaderBytes, cf);
    CatBand *bands = ok ? static_cast<CatBand *>(heap_caps_malloc(sizeof(CatBand) * cf.bands, MALLOC_CAP_SPIRAM))
                        : nullptr;
    constexpr int kMaxTiles = 2000;
    auto *tiles = static_cast<CatTile *>(heap_caps_malloc(sizeof(CatTile) * kMaxTiles, MALLOC_CAP_SPIRAM));
    if (ok && (!bands || !tiles))
    {
        j->error = "lowmem";
        ok       = false;
    }
    if (ok)
    {
        CatTake take(*j, cf, bands);
        int nt        = 0;
        const char *e = catWalk(cf, fileRead, f, bands, cf.bands, tiles, kMaxTiles, nt, j->io, kIoBytes, j->centre,
                                j->radius, take);
        if (e && std::strcmp(e, "stop") == 0)
            j->error = "catstars";  // more stars in the cone than the room sized for it
        ok = !e && nt > 0;          // a walk error or no tile: "catalog"
    }
    std::fclose(f);
    heap_caps_free(bands);
    heap_caps_free(tiles);
    if (ok)
        j->error = nullptr;
    return ok;
}

// Known from the mount scan, never a card job: the httpd task asks too, and a job waits for whatever the card does. True
// also while the scan has not run: the solve then reports a missing file itself.
bool catalogPresent() { return !catalog::missing(); }

bool cancelCb(void *ctx)
{
    // Yield now and then: the search is pure CPU for seconds and the idle task must run (task watchdog).
    auto *last = static_cast<uint32_t *>(ctx);
    if (millis() - *last > 20)
    {
        vTaskDelay(1);
        *last = millis();
    }
    return stopped() || (skyUntil && static_cast<int32_t>(millis() - skyUntil) > 0);
}

void publishMount(bool known, RaDec mount)
{
    portENTER_CRITICAL(&lock);
    st.hasMount = known && st.solved;
    if (st.hasMount)
    {
        double d = std::fmod(st.now.ra - mount.ra + 540.0, 360.0) - 180.0;
        st.dRa   = d * std::cos(st.now.dec * PI / 180) * 60;
        st.dDec  = (st.now.dec - mount.dec) * 60;
    }
    portEXIT_CRITICAL(&lock);
}

// One RAW frame from the camera task: its stars (ns) and clipped pixels (sat, percent); the status shows its exposure.
const char *expose(double exp, int gain, Star *stars, int &ns, double &sat)
{
    setState(SolveState::Exposing);
    xSemaphoreTake(expSem, 0);
    portENTER_CRITICAL(&lock);
    expReq    = {exp, gain, ++expSeq};
    expWanted = true;
    expDone   = false;
    st.exp    = exp;
    st.gain   = gain;
    const uint32_t mine = expSeq;
    portEXIT_CRITICAL(&lock);
    cam::wake();
    const uint32_t waitMs = static_cast<uint32_t>(exp * 3000) + 30000;
    const bool got        = xSemaphoreTake(expSem, pdMS_TO_TICKS(waitMs)) == pdTRUE;
    portENTER_CRITICAL(&lock);
    const bool done = got && expDone && expDoneSeq == mine;  // never a frame a stopped solve asked for
    const char *err = expError;
    ns              = done ? expCount : 0;
    sat             = done ? expSat : 0;
    std::memcpy(stars, expStars, sizeof(Star) * ns);
    expWanted = false;
    portEXIT_CRITICAL(&lock);
    if (!done)
        return stopped() ? "stopped" : "nocam";
    return err;
}

// One solve: hint, stars, catalog, search. On success `now` (JNow), rot and the JD of the frame; error otherwise.
// A solved frame's stars with the solve's scale and parity (Centre on target hands them to hw/Frame: the target's distance
// on every frame).
struct SolvedFrame
{
    Star stars[kSolveMaxImg];
    int n;
    double scale;
    int parity;
};

// The catalog around hint (J2000) and the search, in the window of the optics (or of the last good solve under the same
// optics) first, then the wide one; a good solve's scale and parity go to NVS. nullptr with r solved and the catalog
// in `cat` (nCat stars; the caller frees it), else the error. pairs (optional): the final fit's (core plateSolve).
const char *match(const SolveStar *img, int n, RaDec hint, double radius, uint32_t t0, SolveResult &r, CatStar *&cat,
                  int &nCat, SolvePair *pairs = nullptr, int pairCap = 0)
{
    // Scale: the optics' window (or the last good solve's, under the same optics) first, then the wide search.
    const double derived  = optics::scale();
    const SolveWindow win = opticsSolveWindow(derived, nvsScale, nvsDerived, cfg::kSolveScaleMin, cfg::kSolveScaleMax);
    // Catalog around the hint, field radius at the largest scale on top.
    const double margin = cfg::kSolveMaskPx * win.wideHi / 3600 * 1.3 + 0.2;
    // Room for the density cap over the cone (tiles stick out of it: 1.5x), at most kSolveMaxCatStars.
    const double rr  = radius + margin;
    const int capCat = static_cast<int>(std::fmin(cfg::kSolveMaxCatStars, 1.5 * PI * rr * rr * cfg::kSolveDensity + 2000));
    cat = static_cast<CatStar *>(heap_caps_malloc(sizeof(CatStar) * capCat, MALLOC_CAP_SPIRAM));
    auto *io  = static_cast<uint8_t *>(heap_caps_malloc(kIoBytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
    CatJob cj{hint, rr, cat, capCat, 0, io, cat && io ? "catalog" : "lowmem"};  // the job sets its own error
    const bool loaded = cat && io && sd::job(catJob, &cj);
    heap_caps_free(io);
    if (!loaded)
    {
        heap_caps_free(cat);
        cat = nullptr;
        return cj.error ? cj.error : "catalog";
    }
    const uint32_t t1 = millis();
    SolveParams p{win.wideLo, win.wideHi, 0, radius, cfg::kSolveMaskPx, cfg::kSolveMinMatch};
    uint32_t yieldMs = millis();
    {
        SolveParams q = p;  // the window with the last parity (the light path's mirrors, not the eyepiece), then all
        q.scaleMin    = win.lo;
        q.scaleMax    = win.hi;
        q.parity      = nvsParity;
        r             = plateSolve(img, n, cat, cj.count, hint, q, cancelCb, &yieldMs, pairs, pairCap);
    }
    if (!r.ok && !stopped())
        r = plateSolve(img, n, cat, cj.count, hint, p, cancelCb, &yieldMs, pairs, pairCap);
    nCat = cj.count;
    blog::printf("solve: %d stars, %d catalog stars (load %lu ms), window %.3f-%.3f (%s), %s in %lu ms (%ld patches, "
                  "%ld tries), scale %.3f par %d matched %d rms %.1f\"\n",
                  n, cj.count, static_cast<unsigned long>(t1 - t0), win.lo, win.hi, win.fromSolve ? "solve" : "optics",
                  r.ok ? "solved" : "no match",
                  static_cast<unsigned long>(millis() - t1), r.tiles, r.hypotheses, r.scale, r.parity, r.matched,
                  r.rmsArcsec);
    const char *e = stopped() ? "stopped" : !r.ok ? "nomatch" : nullptr;
    if (e)
    {
        heap_caps_free(cat);
        cat = nullptr;
        return e;
    }
    if (std::fabs(r.scale / nvsScale - 1) > 0.005 || r.parity != nvsParity ||
        std::fabs(derived / nvsDerived - 1) > 0.001)
    {
        nvsScale   = static_cast<float>(r.scale);
        nvsDerived = static_cast<float>(derived);
        nvsParity  = r.parity;
        Preferences prefs;
        if (prefs.begin(cfg::kNvsNamespace, false))
        {
            prefs.putFloat("slvScale", nvsScale);
            prefs.putFloat("slvOpt", nvsDerived);
            prefs.putChar("slvPar", static_cast<int8_t>(nvsParity));
            prefs.end();
        }
    }
    return nullptr;
}

// A pointing-model point from a good solve whose exposure began after the raw read `raw` with the mount tracking:
// kept only when no client moved the mount since (interventions) and a second raw read finds it where it was (the
// LCD's moves, any GoTo; tracking keeps the raw position fixed). The fit waits for pmWork (its stack, between jobs).
void pmCapture(const XprRead &raw, RaDec solved, uint32_t ivAtStart, uint32_t ms)
{
    char r[64];
    XprRead again{};
    const bool still = command(":XPR#", r, sizeof(r)) && lxParseXpr(r, std::strlen(r), again) && again.epoch == raw.epoch &&
                       again.side == raw.side &&
                       skySeparation(RaDec{again.raDeg, again.decDeg}, RaDec{raw.raDeg, raw.decDeg}) < 1.0 / 60;
    portENTER_CRITICAL(&lock);
    const bool unmoved = interv == ivAtStart;
    portEXIT_CRITICAL(&lock);
    if (!still || !unmoved || !pts->add(pmPointOf(raw, solved, ms)))
        return;
    ptsEpoch = raw.epoch;  // add() dropped points of any other epoch
    pmDirty  = true;
}

const char *solveOnce(const Job &j, RaDec &now, double &rot, double &jdFrame, SolvedFrame *out = nullptr)
{
    const uint32_t t0 = millis();
    portENTER_CRITICAL(&lock);
    const uint32_t ivAtStart = interv;  // a client move from here on makes this solve stale
    portEXIT_CRITICAL(&lock);
    RaDec mount{};
    const bool mountOk     = readMount(mount);
    const uint32_t mountMs = millis();
    // The raw read beside it (a v0.22 Motus): Sync's "moved?" and a pointing-model point (not from a session frame,
    // which may be minutes old), which also needs the mount tracking now (a fresh :XU#).
    portENTER_CRITICAL(&lock);
    const bool pmAsk = pmKnown;
    portEXIT_CRITICAL(&lock);
    char xr[64];
    XprRead raw{};
    const bool rawOk = pmAsk && command(":XPR#", xr, sizeof(xr)) && lxParseXpr(xr, std::strlen(xr), raw);
    int xuState = -1;
    const bool pmTrack = rawOk && j.kind != Kind::Session && pts && readXu(xr, sizeof(xr)) &&
                         lxParseUiState(xr, std::strlen(xr), xuState) && xuState == 1;
    if (stopped())
        return "stopped";
    if (!j.req.hasHint && !mountOk)
        return "nomount";
    const RaDec hintNow = j.req.hasHint ? RaDec{j.req.ra, j.req.dec} : mount;
    Star stars[kSolveMaxImg];
    int ns = 0;
    int fw = kW, fh = kH;  // the stars' frame in sensor pixels: a session's own (binned), else the RAW frame
    if (j.kind == Kind::Session)
    {
        uint32_t age = 0;
        setState(SolveState::Solving);
        ns = session::lastStars(stars, kSolveMaxImg, age, fw, fh);
        if (ns == 0 || age > cfg::kSolveSessionAgeMs)  // none since boot (age 0xFFFFFFFF), or too old
            return "noframe";
    }
    else if (j.fromFrame)
    {
        // The Frame loop's stars, of a frame whose exposure began after the last move and its settle (a frame from
        // before would repeat the last correction).
        setState(SolveState::Exposing);
        const uint32_t w0 = millis();
        while ((ns = session::frameStars(j.freshMs, stars, kSolveMaxImg)) < 0)
        {
            if (stopped())
                return "stopped";
            if (!session::frameLoop() || millis() - w0 > static_cast<uint32_t>(cfg::kFrameExpMax * 3000) + 15000)
                return "noframe";
            vTaskDelay(pdMS_TO_TICKS(100));
        }
        setState(SolveState::Solving);
    }
    else
    {
        // A typed exposure and gain: one frame. Auto (either left out): from the last auto frame's values, frames until
        // enough stars show and none clip (core autoExposureNext); the frame with the most stars is solved.
        AutoExposure ae{j.req.exp > 0 ? j.req.exp : autoExp, j.req.gain > 0 ? j.req.gain : autoGain, j.req.exp <= 0,
                        j.req.gain <= 0};
        Star got[kSolveMaxImg];
        ns = -1;
        for (;;)
        {
            int n     = 0;
            double sat = 0;
            if (const char *err = expose(ae.exp, ae.gain, got, n, sat))
                return err;
            if (n >= ns)
            {
                ns = n;
                std::memcpy(stars, got, sizeof(Star) * n);
            }
            if ((!ae.autoExp && !ae.autoGain) || autoExposureNext(ae, n, sat) == AutoExpStep::Use)
                break;
            if (stopped())
                return "stopped";
        }
        if (ae.autoExp)
            autoExp = ae.exp;  // the values of the frame judged last: the next auto solve starts there
        if (ae.autoGain)
            autoGain = ae.gain;
    }
    jdFrame = jdNow(j);
    SolveStar img[kSolveMaxImg];
    const int n = solveStarsFromBinned(stars, ns, fw, fh, static_cast<float>(cfg::kSolveMaskPx), img);
    portENTER_CRITICAL(&lock);
    st.stars = n;
    portEXIT_CRITICAL(&lock);
    if (n < cfg::kSolveMinMatch)
        return "stars";
    if (stopped())
        return "stopped";
    setState(SolveState::Solving);
    SolveResult r{};
    CatStar *cat = nullptr;
    int nCat     = 0;
    if (const char *e = match(img, n, precessToJ2000(hintNow, jdFrame), j.req.radius, t0, r, cat, nCat))
        return e;
    heap_caps_free(cat);
    now = precessFromJ2000(r.centre, jdFrame);
    rot = rotOfDate(r.centre, r.rotDeg, jdFrame);  // of date, as `now` (polar frames are of date)
    if (out)
    {
        out->n = fw == kW && fh == kH ? ns : 0;  // the RAW frame's geometry, as the Frame loop's (a session's binned: none)
        std::memcpy(out->stars, stars, sizeof(Star) * out->n);
        out->scale  = r.scale;
        out->parity = r.parity;
    }
    // Motus's last GoTo/Sync target now (the loop's :XU#, fields 10-12): a later change says the mount was sent
    // elsewhere, an LCD GoTo too (lastFix; not an intervention).
    const netview::Mount xm = netview::readMount();
    RaDec tgt{};
    const bool tgtOk = xm.xuMs && xuTarget(xm.xu, std::strlen(xm.xu), tgt);
    portENTER_CRITICAL(&lock);
    st.solved  = true;
    st.now     = now;
    st.rot     = rot;
    st.scale   = r.scale;
    st.mirror  = r.parity < 0;
    st.matched = r.matched;
    st.rms     = r.rmsArcsec;
    st.seconds = (millis() - t0) / 1000.0;
    solvedInterv  = ivAtStart;  // the loop clears st.solved at once if a client moved the mount meanwhile
    solvedMount   = mount;
    solvedMountOk = mountOk;
    solvedMs      = mountMs;
    solvedRaw     = RaDec{raw.raDeg, raw.decDeg};
    solvedRawOk   = rawOk;
    if (j.kind != Kind::Session)  // a session frame may be minutes old: never a fresh fix for the sky test
    {
        fixHave   = true;
        fixCentre = r.centre;
        fixMs     = millis();
        fixIv     = ivAtStart;
        fixEnd    = j.kind == Kind::Centre ? "run" : nullptr;
        fixTgtOk  = tgtOk;
        fixTgt    = tgt;
    }
    portEXIT_CRITICAL(&lock);
    publishMount(mountOk, mount);
    guide::solved(r.centre, r.rotDeg, r.scale, r.parity);  // the recalibrate hint
    lastSolved = true;
    lastNow    = now;
    if (pmTrack)
        pmCapture(raw, now, ivAtStart, mountMs);
    return nullptr;
}

// The sky meter's frame (sky()): its stars solved around the hint (else the mount's position), every catalog star the
// solution puts in the frame to core/Photometry with the frame's luminance. Leaves the solve status as it is.
constexpr int kSkyMaxStars = 1024;  // catalog stars handed to the photometry (16 B each, PSRAM); the brightest kept
void runSky(const Job &j)
{
    const SkyAsk &a = *skyAsk;  // the stack task waits on skySem: its buffers live until then
    SkyGot &g       = skyGot;
    g               = SkyGot{};
    g.altDeg        = NAN;
    g.pairRmsCells  = NAN;
    skyErr          = nullptr;
    const uint32_t t0 = millis();
    const int fw = a.lumW * kStackBin, fh = a.lumH * kStackBin;  // the binned frame in sensor pixels (2560 x 1896)
    SolveStar img[kSolveMaxImg];
    const int n = solveStarsFromBinned(a.stars, a.nStars, fw, fh, static_cast<float>(cfg::kSolveMaskPx), img);
    if (n < cfg::kSolveMinMatch)
    {
        skyErr = "stars";
        return;
    }
    const double jd = a.jd > 0 ? a.jd : jdNow(j);
    RaDec hint      = a.hint;
    if (!a.hasHint)
    {
        RaDec m{};
        if (!readMount(m))
        {
            skyErr = stopped() ? "stopped" : "nomount";
            return;
        }
        hint = precessToJ2000(m, jd);
    }
    SolveResult r{};
    CatStar *cat = nullptr;
    int nCat     = 0;
    SolvePair pairs[kMaxPhotPairs];
    if ((skyErr = match(img, n, hint, cfg::kSolveRadiusDeg, t0, r, cat, nCat, pairs, kMaxPhotPairs)))
        return;
    // The pairs against the projection the photometry measures at (its radial term left out): a check for the sky night.
    double ss = 0;
    for (int i = 0; i < r.matched && i < kMaxPhotPairs; ++i)
    {
        double x = 0, y = 0;
        if (solvePixelOf(r.centre, r.rotDeg, r.scale, r.parity, {cat[pairs[i].cat].ra, cat[pairs[i].cat].dec}, x, y))
            ss += (x - pairs[i].x) * (x - pairs[i].x) + (y - pairs[i].y) * (y - pairs[i].y);
        ++g.pairs;
    }
    if (g.pairs > 0)
        g.pairRmsCells = static_cast<float>(std::sqrt(ss / g.pairs) / kStackBin);
    auto *ps = static_cast<PhotStar *>(heap_caps_malloc(sizeof(PhotStar) * kSkyMaxStars, MALLOC_CAP_SPIRAM));
    int m    = 0;
    for (int i = 0; ps && i < nCat; ++i)
    {
        double x = 0, y = 0;
        float bx = 0, by = 0;
        if (!(cat[i].mag <= kPhotMaxVt) ||
            !solvePixelOf(r.centre, r.rotDeg, r.scale, r.parity, {cat[i].ra, cat[i].dec}, x, y))
            continue;
        solveBinnedOf(x, y, fw, fh, bx, by);
        if (!(bx >= 0 && by >= 0 && bx <= a.lumW - 1 && by <= a.lumH - 1))
            continue;
        const PhotStar s{bx, by, cat[i].mag, cat[i].bv};
        if (m < kSkyMaxStars)
        {
            ps[m++] = s;
            continue;
        }
        int worst = 0;  // full: the faintest goes when this one is brighter (the blend rule needs the bright ones)
        for (int k = 1; k < m; ++k)
            worst = ps[k].vt > ps[worst].vt ? k : worst;
        if (ps[worst].vt > s.vt)
            ps[worst] = s;
    }
    heap_caps_free(cat);
    if (!ps)
    {
        skyErr = "lowmem";
        return;
    }
    if (a.hasSite && a.jd > 0)
        g.altDeg = skyAltDeg(r.centre, a.jd, a.lat, a.lon);
    PhotIn in{};
    in.lum            = a.lum;
    in.w              = a.lumW;
    in.h              = a.lumH;
    in.expS           = a.expS;
    in.arcsecPerPx    = static_cast<float>(r.scale * kStackBin);  // a luminance cell is 4 x 4 sensor pixels
    in.darkSubtracted = a.darkSubtracted;
    in.stars          = ps;
    in.nStars         = m;
    in.jd             = a.jd;
    in.latDeg         = a.lat;
    in.lonDeg         = a.lon;
    in.hasSite        = a.hasSite;
    g.phot            = photMeasure(in);
    g.catStars        = m;
    g.stackLeft       = uxTaskGetStackHighWaterMark(nullptr);  // the solve task's, after the solve and the photometry
    heap_caps_free(ps);
}

double lstOf(double jd, double lon)
{
    return std::fmod(gmstDeg(jd) + lon + 720.0, 360.0);
}

void publishPolar(double angle)
{
    const PolarError e = polarErrorRefracted(axis, siteLat);
    portENTER_CRITICAL(&lock);
    st.polarKnown = true;
    st.polarAlt   = e.alt;
    st.polarAz    = e.az;
    st.polarAngle = angle;
    ++st.polarRun;  // a new result: Correct ALT and Correct AZ may go once each for it
    st.altDone = false;
    st.azDone  = false;
    portEXIT_CRITICAL(&lock);
    blog::printf("polar: axis %.1f' %s, %.1f' %s (RA turned %.1f deg)\n", std::fabs(e.alt),
                  e.alt > 0 ? "high" : "low", std::fabs(e.az), e.az > 0 ? "right" : "left", angle);
}

// The RA turn's halt (core SolveLink, one-shot): the loop writes :Q# at once (takeStop: outside the arbiter's idle
// gate, as the other STOPs), never a queued Iris command.
void setTurning(bool on)
{
    portENTER_CRITICAL(&lock);
    if (on && !stopReq)  // stopped before the move went: nothing to halt (its command is refused anyway)
        link.turnStarted();
    else
        link.turnEnded();
    portEXIT_CRITICAL(&lock);
}

// After a move this task started (the RA turn, an ALT/AZ correction): the mount state from Iris's one :XU# poll,
// each read judged by core MoveWait (back in the state `before` it, -1: idle or tracking; tracking -> idle twice is the
// LCD's STOP). Fails "stopped" (a stop, the LCD's STOP) or "move" (cfg::kPolarMoveMs). The caller owes the halt.
// refused (optional): on the normal end, field 14 of the last :XU# read here (-1: not there), Motus's AZ/ALT limit
// refusals, so a caller that sent silent :MAL/:MAZ needs no second read.
const char *waitStill(int before, int *refused = nullptr, uint32_t timeoutMs = cfg::kPolarMoveMs)
{
    const uint32_t t0 = millis();
    MoveWait w{before, timeoutMs};
    char r[96];
    for (;;)
    {
        if (stopped())
            return "stopped";
        vTaskDelay(pdMS_TO_TICKS(500));
        int state       = -1;
        const bool read = readXu(r, sizeof(r)) && lxParseUiState(r, std::strlen(r), state);
        XuMotors xm{};
        const int count = read && lxParseXuMotors(r, std::strlen(r), xm) ? xm.refused : -1;
        // The LCD took the mount over: not ours to wait for or halt (halt()); checked before the STOP count.
        if (const char *why = read ? moveWaitInterrupt(lcdTaken(xm.lcd, readLcd, runLcd), motusStopped()) : nullptr)
        {
            if (std::strcmp(why, "stopped") == 0)
                blog::printf("polar: a Motus STOP during the move (its count)\n");
            return why;
        }
        switch (w.step(read, state, millis() - t0))
        {
            case MoveWaitStep::Done:
                if (refused)
                    *refused = count;
                return nullptr;
            case MoveWaitStep::Timeout: return "move";
            case MoveWaitStep::Stopped:
                blog::printf("polar: tracking went off during the move (LCD STOP)\n");
                return "stopped";
            case MoveWaitStep::Wait: break;
        }
    }
}

// A client's move or STOP since the snapshot `iv` (Arbiter::interventions, noted by the loop every pass).
bool movedSince(uint32_t iv)
{
    portENTER_CRITICAL(&lock);
    const bool m = interv != iv;
    portEXIT_CRITICAL(&lock);
    return m;
}
uint32_t intervNow()
{
    portENTER_CRITICAL(&lock);
    const uint32_t n = interv;
    portEXIT_CRITICAL(&lock);
    return n;
}

const char *halt(const char *why);

// A move Motus refused: one :XU# read tells whether its LCD was the cause ("lcd", no :Q# in halt()) or not (`why`).
const char *refusedWhy(const char *why)
{
    char r[96];
    return lxRefusalReason(why, readXu(r, sizeof(r)) && lcdTakenAt(r));  // the count also names a step that ended already
}

// How far from home the RA axis may go, hours: Motus's own ring end (its raphys setting, the user's, kept across
// updates) when it is shorter than Iris's compile-time mirror, minus cfg::kPolarLimitGuardH. A v0.18 Motus checks a
// step move itself (it answers 0, reported as `move`); against a v0.17 Motus, which does not, this is the only guard.
double ringHours()
{
    char r[96], q[16];
    double ringH = cfg::kRaPhysicalLimitH, motusH = 0;
    std::snprintf(q, sizeof(q), ":XCL%d#", motusfw::kRaPhysRowId);
    if (command(q, r, sizeof(r)) && motusfw::ringEndHours(r, std::strlen(r), motusH) && motusH < ringH)
        ringH = motusH;
    return ringH - cfg::kPolarLimitGuardH;
}

// RA turns by `angle` degrees through the arbiter (or the other way when that one would pass the RA limit); back when
// the mount is back in its state `before` it (waitStill; -1: idle or tracking). Motus resumes tracking after a step
// move begun while tracking (Mount::moveStepperBy), so tracking -> idle meanwhile is the LCD's STOP.
const char *turnRa(double angle, double lat, int before)
{
    char r[96], cmd[32];
    double spd = 0, trkSpeed = 0;
    long raSteps = 0, trkSteps = 0;
    if (!command(":XCA0#", r, sizeof(r)) || !lxParseStepsPerDeg(r, std::strlen(r), spd))
        return stopped() ? "stopped" : "move";
    // Where the RA axis is now: a v0.17 Motus does not check a step move against its RA limits, so Iris does.
    if (!command(":GX#", r, sizeof(r)) || !lxParseGx(r, std::strlen(r), raSteps, trkSteps) ||
        !command(":XGT#", r, sizeof(r)) || !lxParseTrackingSpeed(r, std::strlen(r), trkSpeed))
        return stopped() ? "stopped" : "move";
    const double axisH = raAxisHours(raSteps, spd, trkSteps, trkSpeed, lat);
    double use = 0;
    if (!polarTurnFits(axisH, angle, lat, ringHours(), use))
    {
        blog::printf("polar: RA axis at %.2f h, a %.0f deg turn would pass the RA limit\n", axisH, angle);
        return "limit";
    }
    if (stopped())  // a STOP since: no move (SolveLink refuses it too)
        return "stopped";
    std::snprintf(cmd, sizeof(cmd), ":MXr%ld#", std::lround(use * spd));
    // Any end but the normal one halts the turn at once: the loop writes :Q# (takeStop), outside the idle gate.
    setTurning(true);  // from here a stop() owes the halt too
    if (!command(cmd, r, sizeof(r)) || std::strcmp(r, "1") != 0)
        return halt(stopped() ? "stopped" : refusedWhy("move"));
    if (const char *e = waitStill(before))
        return halt(e);
    setTurning(false);
    vTaskDelay(pdMS_TO_TICKS(cfg::kPolarSettleMs));
    return nullptr;
}

// The halt owed by a move this task started (setTurning(true) before it): once, on any end but the normal one.
const char *halt(const char *why)
{
    portENTER_CRITICAL(&lock);
    if (lxHaltOwed(why))
        link.haltTurn();  // once: nothing when a stop() already owed it
    else
        link.turnEnded();  // the LCD's move runs: a :Q# would be ours stopping it (Motus refuses our move already)
    portEXIT_CRITICAL(&lock);
    return why;
}

// The ALT and AZ motors take out (part of) a polar error: a fresh :XU# and the gate (core altAzGate: a client's move
// since `iv`, a missing motor or clock, the mount's state as `ask` needs it), then :MAL and :MAZ (both silent: a "no
// reply" is the normal end), then the wait until they stopped. A stop, a timeout or an LCD STOP ends it with the halt
// (:Q#). `sent`: something went to Motus. A Motus without the LCD UI (:XU# "#") gets "nomount".
const char *moveAltAz(double altErr, double azErr, double lat, const AltAzAsk &ask, uint32_t iv, bool &sent)
{
    char r[96], mal[24] = "", maz[24] = "";
    sent = false;
    XuMotors xu{};
    if (!readXu(r, sizeof(r)) || !lxParseXuMotors(r, std::strlen(r), xu))
        return stopped() ? "stopped" : "nomount";
    if (motusStopped() && !movedSince(iv))
        return "stopped";  // the LCD's STOP since the job began, also when tracking shows on again
    xu.lcd = lcdTakenAt(r);  // the flag now or an LCD move started since the job began
    if (const char *why = altAzGate(xu, ask, movedSince(iv)))
        return why;
    const bool doAlt = ask.alt && lxBuildMal(altErr, cfg::kPolarAltMaxArcmin, mal, sizeof(mal)) > 0;
    const bool doAz  = ask.az && lxBuildMaz(azErr, lat, cfg::kPolarAzMaxArcmin, maz, sizeof(maz)) > 0;
    if (stopped())  // a STOP since: no move (SolveLink refuses it too)
        return "stopped";
    setTurning(true);  // from here a stop() owes the halt too
    sent = doAlt || doAz;
    if (doAlt)
        command(mal, r, sizeof(r));
    if (doAz)
        command(maz, r, sizeof(r));
    blog::printf("polar: %s %s\n", mal, maz);
    int after = -1;
    if (const char *e = stopped() ? "stopped" : waitStill(xu.state, &after))
        return halt(e);
    setTurning(false);
    // Both are silent, so Motus's AZ/ALT limit shows only in :XU# field 14 (refusals counted; the last read of the
    // wait): did it refuse one? (An older Motus sends no count: as before.) `sent` stays true: the count is global, so a
    // refusal cannot prove that nothing of ours moved; the run ends and the user solves again.
    if (const char *why = altAzLimitVerdict(lxLimitRefusals(xu.refused, after)))
    {
        blog::printf("polar: Motus refused a move: past its AZ/ALT limit\n");
        return why;
    }
    vTaskDelay(pdMS_TO_TICKS(cfg::kPolarSettleMs));
    return nullptr;
}

// One more solve after the mount moved (knobs, ALT/AZ motors; DEC must not): the axis follows the frame.
const char *refresh(const Job &j)
{
    RaDec now{};
    double rot = 0, jd = 0;
    setPolarStep(6);
    const char *e = solveOnce(j, now, rot, jd);
    if (e)
        return e;
    const double lst = lstOf(jd, j.req.lon);
    const Orient o   = refractOrient(solveOrient(now, rot, lst), j.req.lat);  // where the camera points
    polarFollow(lastOrient, o, axis);
    lastOrient = o;
    publishPolar(polarTurn);
    return nullptr;
}

// The automatic run's gate before each of its own moves and before :XHS (core alignMoveGate): a fresh :XU# must say
// Tracking (idle is the LCD's STOP, which Iris sees only as tracking off: "trackoff") and no client moved or stopped
// the mount since the run began ("moved").
const char *alignGate(uint32_t iv)
{
    char r[96];
    int state       = -1;
    const bool read = readXu(r, sizeof(r)) && lxParseUiState(r, std::strlen(r), state);
    if (!read && stopped())
        return "stopped";
    if (read && motusStopped())
        state = 0;  // the LCD's STOP since the job began reads as tracking off ("trackoff"), even if a move overrode it
    const char *why = alignMoveGate(read, state, movedSince(iv), read && lcdTakenAt(r));
    if (why)
        blog::printf("align: no move (%s, state %d)\n", why, state);
    return why;
}

// Measure sky's gate before its zenith GoTo and its return (m27, core/Zenith zenithMoveGate) and the load check's: as alignGate, but the
// start from idle is allowed; an LCD STOP since the run began (Motus's STOP count) ends it, idle or not.
const char *zenithGate(uint32_t iv)
{
    char r[96];
    int state       = -1;
    const bool read = readXu(r, sizeof(r)) && lxParseUiState(r, std::strlen(r), state);
    if (!read && stopped())
        return "stopped";
    const char *why = zenithMoveGate(read, state, movedSince(iv), read && motusStopped(), read && lcdTakenAt(r));
    if (why)
        blog::printf("solve: no move (%s, state %d)\n", why, state);
    return why;
}

// The axis from scratch: solve, turn RA, solve again. The automatic kinds (iv: the run's interventions snapshot) need the
// mount tracking right before the RA turn (an LCD STOP during the first solve ends the run there).
const char *measure(const Job &j, uint32_t iv = 0)
{
    RaDec now{};
    double rot = 0, jd = 0;
    axisKnown = false;
    setPolarStep(1);
    const char *e = solveOnce(j, now, rot, jd);
    if (e)
        return e;
    const double lst1 = lstOf(jd, j.req.lon);
    const Orient o1   = refractOrient(solveOrient(now, rot, lst1), j.req.lat);  // where the camera points
    setPolarStep(2);
    setState(SolveState::Moving);
    char r[96];
    int before = -1;  // the mount state before the RA turn (waitStill); unknown: idle or tracking
    if (j.kind == Kind::PolarAuto || j.kind == Kind::Align)
    {
        if ((e = alignGate(iv)) != nullptr)
            return e;
        before = 1;
    }
    else if (!(readXu(r, sizeof(r)) && lxParseUiState(r, std::strlen(r), before) && (before == 0 || before == 1)))
        before = -1;
    if (motusStopped())
        return "stopped";  // a Motus STOP since the job began: no RA turn
    if ((e = turnRa(j.req.angle, j.req.lat, before)) != nullptr)
        return e;
    setPolarStep(3);
    if ((e = solveOnce(j, now, rot, jd)) != nullptr)
        return e;
    const double lst2 = lstOf(jd, j.req.lon);
    const Orient o2   = refractOrient(solveOrient(now, rot, lst2), j.req.lat);
    double angle    = 0;
    if (!polarAxis(o1, o2, j.req.lat, axis, angle))
        return "noaxis";
    axisKnown  = true;
    lastOrient = o2;
    polarTurn  = angle;
    publishPolar(angle);
    return nullptr;
}

// The automatic loop: the axis, then rounds of Correct ALT + AZ and a refresh until both errors are under
// cfg::kPolarLoopTargetArcmin, cfg::kPolarLoopRounds rounds, or the error grew twice in a row (core polarLoopNext).
// DEC never moves. It needs a tracking mount: the LCD's STOP is stopAll (tracking off), so it shows at the gate before
// every move ("stopped"), wherever it came (exposure, solve, settle); Iris's own moves keep tracking (Mount::moveBy,
// moveStepperBy). A client's move or STOP since the start ends it ("moved"): it would spoil the axis.
const char *autoLoop(const Job &j, uint32_t iv)
{
    char r[96];
    XuMotors xu{};
    if (!readXu(r, sizeof(r)) || !lxParseXuMotors(r, std::strlen(r), xu))
        return stopped() ? "stopped" : "nomount";
    if (const char *locked = lxLockVerdict(xu.lock))  // Motus's setup locks (v0.20): say which, before any exposure
        return locked;
    if (xu.state != 1)
        return xu.state == 0 ? "notracking" : "busy";
    const char *e = measure(j, iv);
    PolarLoop loop{};
    while (!e)
    {
        if (movedSince(iv))
            return "moved";
        const PolarError pe = polarErrorRefracted(axis, siteLat);
        const PolarLoopStep next = polarLoopNext(loop, pe, cfg::kPolarLoopTargetArcmin, cfg::kPolarLoopRounds);
        blog::printf("polar loop: round %d, ALT %.1f' AZ %.1f': %s\n", loop.round, pe.alt, pe.az,
                      next == PolarLoopStep::Done        ? "done"
                      : next == PolarLoopStep::Correct   ? "correct"
                      : next == PolarLoopStep::Rounds    ? "rounds"
                                                         : "diverging");
        if (next == PolarLoopStep::Done)
            return nullptr;
        if (next != PolarLoopStep::Correct)
            return next == PolarLoopStep::Rounds ? "rounds" : "diverging";
        portENTER_CRITICAL(&lock);
        st.autoRound = loop.round;
        st.polarStep = 7;
        st.state     = SolveState::Moving;
        portEXIT_CRITICAL(&lock);
        bool sent = false;
        e         = moveAltAz(pe.alt, pe.az, siteLat, AltAzAsk{true, true, true, true, false}, iv, sent);
        if (sent)
        {
            portENTER_CRITICAL(&lock);
            st.altDone = st.azDone = true;  // this result is used
            st.solved = st.hasMount = false;  // the mount moved: no Sync to the last solve
            portEXIT_CRITICAL(&lock);
        }
        if (!e)
            e = refresh(j);
    }
    return e;
}

// A Go home the automatic alignment sends (:hF#, silent) and its end: the mount tracking again at home (Motus's
// "track on arrival" with setup ready; the loop needed tracking). Idle twice meanwhile is the LCD's STOP; any other end
// but the normal one halts it. gate, before: as gotoAim's (Measure sky's return from an idle zenith: zenithGate, -1).
const char *goHome(uint32_t iv, const char *(*gate)(uint32_t) = alignGate, int before = 1)
{
    char r[16];
    if (const char *why = gate(iv))  // an LCD STOP since the last move: no Go home
        return why;
    if (stopped())
        return "stopped";
    setState(SolveState::Moving);
    setTurning(true);
    command(":hF#", r, sizeof(r));  // silent: no reply is the normal end
    if (const char *e = stopped() ? "stopped" : waitStill(before, nullptr, cfg::kAlignHomeMs))
        return halt(e);
    setTurning(false);
    return nullptr;
}

// DEC turns `angle` degrees off home (:XCA1# for the steps, :MXd), positive the way Motus's :XHS counts DEC from
// home (its counters' DEC degrees, Mount homeFromSolve; the other way is "homeside"); back when tracking again.
const char *turnDec(double angle, uint32_t iv)
{
    char r[96], cmd[32];
    double spd = 0;
    if (!command(":XCA1#", r, sizeof(r)) || !lxParseStepsPerDeg(r, std::strlen(r), spd))
        return stopped() ? "stopped" : "move";
    if (const char *why = alignGate(iv))  // an LCD STOP since the Go home: no DEC turn
        return why;
    if (stopped())
        return "stopped";
    std::snprintf(cmd, sizeof(cmd), ":MXd%ld#", std::lround(angle * spd));
    setState(SolveState::Moving);
    setTurning(true);
    if (!command(cmd, r, sizeof(r)) || std::strcmp(r, "1") != 0)
        return halt(stopped() ? "stopped" : refusedWhy("move"));
    if (const char *e = waitStill(1))
        return halt(e);
    setTurning(false);
    vTaskDelay(pdMS_TO_TICKS(cfg::kPolarSettleMs));
    return nullptr;
}

// The automatic alignment after the polar loop: Go home (the RA turn left the axis off home, and :XHS takes only 30 deg),
// DEC kAlignDecTurnDeg off the pole, a solve there, :XHS (the true home: the counters move by the solved offset), then
// Go home. It runs at every site, north or south. Before every move and before :XHS the mount must still track with no
// client move since the run began (alignGate). A refused :XHS ends the run where it is (DEC 20 deg off the pole).
const char *trueHome(const Job &j, uint32_t iv)
{
    setPolarStep(8);
    if (const char *e = goHome(iv))
        return e;
    setPolarStep(9);
    if (const char *e = turnDec(cfg::kAlignDecTurnDeg, iv))
        return e;
    char r[96];
    if (const char *why = alignGate(iv))  // :XHS needs tracking; idle here is the LCD's STOP
        return why;
    setPolarStep(10);
    RaDec now{};
    double rot = 0, jd = 0;
    if (const char *e = solveOnce(j, now, rot, jd))
        return e;
    if (const char *why = alignGate(iv))  // an LCD STOP during the solve reads as that, never as "hometrack"
        return why;
    char xhs[32];
    const bool got = lxBuildHomeFix(now.ra, now.dec, xhs, sizeof(xhs)) > 0 && command(xhs, r, sizeof(r));
    const char *why = got ? homeFixVerdict(r, std::strlen(r)) : stopped() ? "stopped" : "nohome";
    blog::printf("align: set home from %s %s\n", xhs, why ? why : "done");
    if (why)
        return why;
    double ra = 0, dec = 0;
    homeFixShifts(r, std::strlen(r), ra, dec);
    portENTER_CRITICAL(&lock);
    st.homeFixed = true;
    st.homeRa    = ra;
    st.homeDec   = dec;
    st.hasMount  = false;
    portEXIT_CRITICAL(&lock);
    setPolarStep(11);
    return goHome(iv);
}

// One line at the end of a night's own log (SKY.txt, MOUNT.txt). The caller holds `line`; false: logged why.
bool appendNight(uint32_t utc, const char *file, const char *line)
{
    struct Log
    {
        char dir[40];
        char path[56];
        const char *line;
    } w;
    nights::Stamp stamp{};
    if (!nights::stampOf(utc, 0, netview::readSite(), stamp))
    {
        blog::printf("%s not written: no clock\n", file);
        return false;
    }
    if (!sd::writable())
    {
        blog::printf("%s not written: card %s\n", file, sd::cardError());
        return false;
    }
    w.line = line;
    std::snprintf(w.dir, sizeof(w.dir), "/sd/OAC/NIGHTS/%s", stamp.night);
    std::snprintf(w.path, sizeof(w.path), "%s/%s", w.dir, file);
    const bool ok = sd::job(
        [](void *p) {
            auto *l = static_cast<Log *>(p);
            mkdir(l->dir, 0775);  // the night's first file: its folder (SdCheck makes NIGHTS)
            FILE *f = std::fopen(l->path, "a");
            const bool put = f && std::fputs(l->line, f) >= 0;
            return (f && std::fclose(f) == 0) && put;
        },
        &w);
    blog::printf("%s %s: %.*s\n", w.path + 4, ok ? "appended" : "NOT written",
                 static_cast<int>(std::min<size_t>(std::strcspn(line, "\n"), 200)), line);  // a load line's profiles stay out of the log
    return ok;
}

// ---- The mount's load check (m20, core/MountCheck; plans/m20-mount-check/) ----
// Motus runs and judges it; every finished run, whoever started it, is read and logged in one place (mcTake).

uint32_t utcNow()  // SNTP, else the last phone time a job came with; 0: no clock (never the build date)
{
    const int64_t s = sntp::utcMs() / 1000;
    if (s >= nights::kClockFrom)
        return static_cast<uint32_t>(s);
    portENTER_CRITICAL(&lock);
    const uint32_t u = phoneUtc ? phoneUtc + (millis() - phoneMs) / 1000 : 0;
    portEXIT_CRITICAL(&lock);
    return u;
}

// The newest guiding calibration's DEC backlash, from the guider's own record (read only).
Backlash newestBacklash()
{
    Backlash b;
    uint8_t blob[sizeof(GuideStore)];
    GuideStore g;
    Preferences prefs;
    if (!prefs.begin(cfg::kNvsNamespace, true))
        return b;
    const size_t n = prefs.getBytesLength("guide");
    if (n <= sizeof(blob) && prefs.getBytes("guide", blob, n) == n)
        guideStoreLoad(blob, n, optics::scale(), g);
    prefs.end();
    for (const GuidePosCal &p : g.pos)
        if (p.cal.valid && (b.ms == kLoadNone || p.utc > b.utc))
            b = Backlash{static_cast<int32_t>(std::lround(p.cal.backlashMs)), p.utc};
    return b;
}

void storeBase()  // mc->base to NVS (this task is its only writer)
{
    Preferences prefs;
    const bool ok = prefs.begin(cfg::kNvsNamespace, false) && prefs.putBytes("mntbase", &mc->base, sizeof(mc->base)) == sizeof(mc->base);
    prefs.end();
    if (!ok)
        blog::printf("load check: the baseline was not stored\n");
}

void pushRun(const LoadRun &r)  // mcMtx held
{
    mc->head           = (mc->head + 1) % kLoadRuns;
    mc->ring[mc->head] = r;
    mc->n              = mc->n < kLoadRuns ? mc->n + 1 : kLoadRuns;
}

// The last runs from the card's MOUNT.txt files, once, before the first run of this boot goes into the list.
// shortcut: only the newest 30 night folders are looked at, raise it if checks get rarer than that.
void loadHistory()
{
    static bool done = false;
    if (done || !sd::mounted())
        return;
    done = true;
    if (mc->n)  // a card that came later: the list goes on from this boot's runs
        return;
    sd::job(
        [](void *) {
            constexpr int kNights = 30;
            char night[kNights][nights::kNightMax];
            int n = 0;
            DIR *d = opendir("/sd/OAC/NIGHTS");
            if (!d)
                return false;
            while (const dirent *e = readdir(d))  // the newest, oldest first
            {
                const uint32_t key = nights::nightKey(e->d_name);
                if (!key || e->d_name[0] == 'N' || (n == kNights && key <= nights::nightKey(night[0])))  // NODATE holds none
                    continue;
                if (n == kNights)
                    std::memmove(night[0], night[1], sizeof(night[0]) * static_cast<size_t>(--n));
                int i = n++;
                for (; i > 0 && nights::nightKey(night[i - 1]) > key; --i)
                    std::memcpy(night[i], night[i - 1], sizeof(night[0]));
                std::snprintf(night[i], sizeof(night[0]), "%.10s", e->d_name);  // YYYY-MM-DD (nightKey checked it)
            }
            closedir(d);
            for (int i = 0; i < n; ++i)
            {
                char path[56];
                std::snprintf(path, sizeof(path), "/sd/OAC/NIGHTS/%s/MOUNT.txt", night[i]);
                FILE *f = std::fopen(path, "r");
                while (f && std::fgets(mc->line, sizeof(mc->line), f))
                    if (loadLineParse(mc->line, mc->parsed))
                    {
                        LoadLock l;
                        pushRun(mc->parsed);
                    }
                if (f)
                    std::fclose(f);
            }
            return true;
        },
        nullptr);
    LoadLock l;
    if (mc->n && !mc->hasLast)
    {
        mc->last    = mc->ring[mc->head];
        mc->hasLast = true;
    }
}

// A check that did not start: the page shows why; nothing was measured, so it is no run of the list or the card.
void noRun(LoadKind kind, const char *why)
{
    LoadRun r;
    r.kind = kind;
    r.utc  = utcNow();
    std::snprintf(r.why, sizeof(r.why), "%s", loadWhy(why));
    LoadLock l;
    mc->last    = r;
    mc->hasLast = true;
}

// Motus's four baseline rows (:XCL). One that is not read keeps all as they were (the next look or run asks again): false.
bool loadRows()
{
    portENTER_CRITICAL(&lock);
    mcRowsDue = false;
    mcRowsMs  = millis();
    portEXIT_CRITICAL(&lock);
    int rows[4];
    for (int i = 0; i < 4; ++i)
    {
        char q[12], r[96];
        std::snprintf(q, sizeof(q), ":XCL%d#", kLoadRowId + i);
        if (!command(q, r, sizeof(r)) || !loadRowParse(r, std::strlen(r), i, rows[i]))
            return false;
    }
    LoadLock l;
    std::memcpy(mc->rows, rows, sizeof(rows));
    return true;
}

// Motus's last run (:XKR#): one Iris has not seen is read whole (:XKP), judged and logged. False: no answer (or a stop).
// The task, between jobs (mcWork) and at a check's start.
bool mcTake()
{
    char r[96], c[12];
    LoadReply x;
    portENTER_CRITICAL(&lock);
    mcDue = false;  // an :XU# that asks for another read meanwhile is kept
    portEXIT_CRITICAL(&lock);
    const bool got = command(":XKR#", r, sizeof(r));
    if (!got || !lxParseXkr(r, std::strlen(r), x))
    {
        const bool none = got && std::strcmp(r, "#") == 0;     // built without it
        const bool give = none || (!stopped() && ++mcLost >= 2);  // an older Motus is silent, a reply cap each: twice, then never again
        portENTER_CRITICAL(&lock);
        if (none || (give && !got && mcHas < 0))
            mcHas = 0;
        mcDue = mcDue || !give;  // a stop, or a reply cut on the way: again
        portEXIT_CRITICAL(&lock);
        if (give)
        {
            mcLost = 0;
            blog::printf("load check: Motus %s\n", none ? "has none" : got ? "answers :XKR# wrong" : "does not answer :XKR#");
        }
        return false;
    }
    mcLost = 0;
    portENTER_CRITICAL(&lock);
    mcHas            = 1;
    mcHome           = false;  // until this run's legs are here (`live`)
    const bool first = mcFirst;
    if (x.state == 1 || x.state == 2)
        mcDue = true;  // still going: read again once the mount rests
    portEXIT_CRITICAL(&lock);
    if (x.state == 1 || x.state == 2)
        return true;
    const bool fresh = x.state != 0 && !first && x.seq != mcSeq;
    LoadRun &run     = mc->live;
    if (fresh)
    {
        static const char *const kLegs[4] = {"R+", "R-", "D+", "D-"};
        run   = LoadRun{};
        run.r = x;
        for (int i = 0; i < 4; ++i)
        {
            std::snprintf(c, sizeof(c), ":XKP%s#", kLegs[i]);
            for (int t = 0; t < 2 && !(command(c, r, sizeof(r)) && lxParseXkp(r, std::strlen(r), run.leg[i])); ++t)
            {
            }  // a reply lost on the way is asked for once more; then the leg stays empty
            if (stopped())
            {
                portENTER_CRITICAL(&lock);
                mcDue = true;  // the whole run again after this job
                portEXIT_CRITICAL(&lock);
                return false;
            }
        }
    }
    portENTER_CRITICAL(&lock);
    mcSeq   = x.seq;
    mcFirst = false;
    mcShown = mcShown && !fresh && !first;
    mcHome  = mcShown && loadSavable(x);  // a new one: once the page can see it (a save means the run it shows)
    portEXIT_CRITICAL(&lock);
    if (!fresh)
    {
        if (mcKind >= 0)  // ours left no result (its start never went out or was lost, or Motus restarted)
            noRun(static_cast<LoadKind>(mcKind), mcEnd);
        mcKind = -1;
        return true;
    }
    run.ok   = x.state == 3;
    run.kind = mcKind < 0 ? LoadKind::Lcd : static_cast<LoadKind>(mcKind);
    run.utc  = utcNow();
    run.why[0] = x.why;
    run.why[1] = '\0';
    const camtemp::Reading t = camtemp::read();
    if (t.have)
        run.temp10 = static_cast<int>(std::lround(t.celsius * 10));
    mcKind = -1;
    loadRows();  // what Motus judged it by
    const Backlash now = newestBacklash();
    {
        LoadLock l;
        loadJudge(run, mc->base, mc->rows, now);
        pushRun(run);
        mc->last    = run;
        mc->hasLast = true;
    }
    portENTER_CRITICAL(&lock);
    mcBaseErr = false;
    mcShown   = true;
    mcHome    = loadSavable(x);
    portEXIT_CRITICAL(&lock);
    if (loadLine(run, mc->line, sizeof(mc->line)))
        appendNight(run.utc, "MOUNT.txt", mc->line);
    return true;
}

// The check itself: gated as Iris's other moves, then Motus moves RA and DEC out and back on its own (:XKS, ~20 s)
// and this waits for its end; mcTake reads the result after the job, a stopped one's too. Motus keeps the tracking.
constexpr uint32_t kLoadCheckMs = 75000;  // four legs at Motus's own 15 s leg timeout, and the settles
const char *loadCheck(int mask, LoadKind kind, uint32_t iv)
{
    guide::yieldNow();  // guiding pauses before the move, its queued pulses go
    if (!mcTake())      // a run nobody read yet, and the seq before ours
        return stopped() ? "stopped" : "lost";
    if (const char *why = zenithGate(iv))
        return why;
    if (stopped())
        return "stopped";
    char r[96], cmd[8];
    std::snprintf(cmd, sizeof(cmd), ":XKS%d#", mask);
    mcKind = static_cast<int>(kind);
    portENTER_CRITICAL(&lock);
    mcDue = true;  // whatever comes of it, the result is read after the job
    portEXIT_CRITICAL(&lock);
    setTurning(true);  // from here a stop() owes the halt too
    if (!command(cmd, r, sizeof(r)))
        return halt(stopped() ? "stopped" : "lost");
    if (std::strcmp(r, "1#") != 0)  // nothing moves: no halt, it would end the tracking
    {
        setTurning(false);
        mcKind = -1;
        return refusedWhy("refused");
    }
    guide::yieldNow();
    const uint32_t t0 = millis();
    for (int lost = 0; lost < 3;)
    {
        vTaskDelay(pdMS_TO_TICKS(1000));
        if (stopped())
            return halt("stopped");
        if (millis() - t0 > kLoadCheckMs)
            return halt("lost");
        LoadReply x;
        if (!command(":XKR#", r, sizeof(r)) || !lxParseXkr(r, std::strlen(r), x))
        {
            ++lost;
            continue;
        }
        lost = 0;
        if (x.state == 1 || x.state == 2)
        {
            portENTER_CRITICAL(&lock);
            mcAxis = x.state == 1 ? "ra" : "dec";
            portEXIT_CRITICAL(&lock);
        }
        else if (loadEnded(x, mcSeq))  // done, or cancelled (an LCD STOP, a client's move): the reason is in the result
        {
            setTurning(false);
            return nullptr;
        }
    }
    return halt("lost");
}

void runCheck(int mask, LoadKind kind, uint32_t iv)
{
    portENTER_CRITICAL(&lock);
    mcRunning = true;
    mcAxis    = "";
    portEXIT_CRITICAL(&lock);
    const char *e = loadCheck(mask, kind, iv);
    blog::printf("load check: %s\n", e ? e : "ended");
    mcEnd = e ? e : "lost";
    if (!e)
        mcTake();  // before the page sees the run end; a stopped one is read after the job (a stopped link sends nothing)
    else if (mcKind < 0)  // never started: no result of Motus's will tell
        noRun(kind, e);
    portENTER_CRITICAL(&lock);
    mcRunning = false;
    portEXIT_CRITICAL(&lock);
}

// The load check's work between jobs: the setting to NVS, a result to read, the baseline asked for.
void mcWork()
{
    if (!mc)
        return;
    portENTER_CRITICAL(&lock);
    const bool idle = !running;
    if (idle)
        link.clearStop();  // as pmWork
    const bool store = mcAutoStore, on = mcAuto;
    mcAutoStore = false;
    // Fresh and at rest: Motus may be deaf while it moves or brakes.
    const bool rest = idle && pmXuState >= 0 && (pmXuState < 2 || pmXuState > 5) && millis() - pmXuMs < 5000;
    const bool due  = mcDue && mcHas != 0;
    const bool base = rest && mcBaseAsk;
    const bool rows = mcRowsDue;
    portEXIT_CRITICAL(&lock);
    if (store)
    {
        Preferences prefs;
        if (prefs.begin(cfg::kNvsNamespace, false))
            prefs.putBool("mntauto", on);
        prefs.end();
    }
    if (idle)
        loadHistory();
    if (!rest)
    {
        portENTER_CRITICAL(&lock);
        if (mcBaseAsk)  // a run or another move is going, or Motus is not there: a save never waits for a later run
        {
            mcBaseAsk = false;
            mcBaseErr = true;
        }
        portEXIT_CRITICAL(&lock);
        return;
    }
    bool ok = (due || base) && mcTake();
    portENTER_CRITICAL(&lock);
    const bool has = mcHas == 1;
    ok             = ok && mcHome && mcSeq == mcBaseSeq;  // the run the page showed, no newer one
    portEXIT_CRITICAL(&lock);
    if (!base)
    {
        if (rows && has)
            loadRows();
        return;
    }
    char r[16];
    ok = ok && command(":XKB#", r, sizeof(r)) && std::strcmp(r, "1#") == 0;
    const bool read = has && (loadRows() || loadRows());
    if (ok && !read)
        blog::printf("load check: the saved rows were not read: no profile kept with them\n");
    else if (ok)
    {
        const Backlash now = newestBacklash();
        const uint32_t utc = utcNow();
        {
            LoadLock l;
            loadBaseTake(mc->base, mc->live, mc->rows, utc, now);
        }
        storeBase();
    }
    blog::printf("load check: baseline %s\n", ok ? "saved" : "NOT saved");
    portENTER_CRITICAL(&lock);
    mcBaseAsk = false;
    mcBaseErr = !ok;
    portEXIT_CRITICAL(&lock);
}

void runPolar(const Job &j)
{
    siteLat = j.req.lat;
    portENTER_CRITICAL(&lock);
    st.polar = true;
    if (j.kind != Kind::PolarAgain)
        st.polarKnown = false;
    portEXIT_CRITICAL(&lock);
    if (j.kind == Kind::PolarAgain)
    {
        const char *e = refresh(j);
        setPolarStep(4);  // on a failure the axis from before stays shown
        setState(e ? SolveState::Failed : SolveState::Done, e);
        return;
    }
    // The run's interventions snapshot: the page's own from before its autofocus ("since", postSolve checked it), else now.
    const uint32_t iv = j.req.hasSince ? static_cast<uint32_t>(j.req.since) : intervNow();
    const char *e = j.kind == Kind::PolarAuto || j.kind == Kind::Align ? autoLoop(j, iv) : measure(j);
    if (!e && j.kind == Kind::Align)
        e = trueHome(j, iv);
    // The load check after a good alignment, at home and in the same lease (off by default). Its end is its own (last run),
    // never the alignment's; the status stays at "return" meanwhile: the page knows no later step.
    portENTER_CRITICAL(&lock);
    const bool check = !e && j.kind == Kind::Align && mcAuto && mcHas == 1;
    portEXIT_CRITICAL(&lock);
    if (check)
        runCheck(3, LoadKind::Align, iv);
    portENTER_CRITICAL(&lock);
    if (e && leaseGone && std::strcmp(e, "stopped") == 0)
        e = "lease";  // nobody read the status for a while: the phone locked or left
    st.failStep  = e ? st.polarStep : 0;
    st.polarStep = e ? 5 : 4;
    portEXIT_CRITICAL(&lock);
    setState(e ? SolveState::Failed : SolveState::Done, e);
}

// Sync refused when the mount moved since the solve: a client's move or STOP (interventions), or the LCD or
// Iris's own GoTos (the mount's :GR/:GD now against the solve's).
const char *syncStale()
{
    portENTER_CRITICAL(&lock);
    const bool same     = st.solved && interv == solvedInterv;
    const RaDec at      = solvedMount;
    const bool atOk     = solvedMountOk;
    const RaDec atRaw   = solvedRaw;
    const bool atRawOk  = solvedRawOk;
    const uint32_t atMs = solvedMs;
    portEXIT_CRITICAL(&lock);
    RaDec m{};
    if (!same)
        return "moved";
    const double dt = (millis() - atMs) / 1000.0;
    char r[64];
    XprRead raw{};
    if (atRawOk && command(":XPR#", r, sizeof(r)) && lxParseXpr(r, std::strlen(r), raw))  // a model loaded meanwhile is no move
        return syncMountMoved(atRaw, RaDec{raw.raDeg, raw.decDeg}, dt, cfg::kSolveSyncMoveArcmin) ? "moved" : nullptr;
    if (!atOk || !readMount(m))
        return stopped() ? "stopped" : "nomount";
    return syncMountMoved(at, m, dt, cfg::kSolveSyncMoveArcmin) ? "moved" : nullptr;
}

// home: set home from the solve instead (Motus's :XHS moves its step counters; core/Solve homeFixVerdict).
void runSync(bool home)
{
    char sr[24], sd[24], r[96];
    // Motus's setup locks (v0.20) first: it would refuse :CM / :XHS anyway; this names the reason. No :XU# reply or an
    // older Motus (no lock field): no lock info, Motus's own answer decides.
    XuMotors xu{};
    const char *locked = readXu(r, sizeof(r)) && lxParseXuMotors(r, std::strlen(r), xu) ? lxLockVerdict(xu.lock) : nullptr;
    if (const char *why = locked ? locked : syncStale())
    {
        blog::printf("solve: sync refused (%s)\n", why);
        portENTER_CRITICAL(&lock);
        st.sync      = SyncState::Failed;
        st.syncError = why;
        if (std::strcmp(why, "moved") == 0)
            st.solved = st.hasMount = false;  // stale for good
        portEXIT_CRITICAL(&lock);
        return;
    }
    if (home)
    {
        char xhs[32];
        const bool got = lxBuildHomeFix(lastNow.ra, lastNow.dec, xhs, sizeof(xhs)) > 0 && command(xhs, r, sizeof(r));
        // A reply is Motus's verdict even if a STOP came after it (the home moved then); no reply: stopped or none.
        const char *why = got ? homeFixVerdict(r, std::strlen(r)) : stopped() ? "stopped" : "nohome";
        blog::printf("solve: set home from %s %s\n", xhs, why ? why : "done");
        portENTER_CRITICAL(&lock);
        st.sync      = why ? SyncState::Failed : SyncState::Ok;
        st.syncError = why;
        if (!why)
        {
            st.hasMount = false;
            st.dRa = st.dDec = 0;
            solvedMount = lastNow;  // the mount reads the solve now: a Sync after it is not "moved"
            solvedRaw   = lastNow;  // and so does the raw read (the home move cleared the model)
            solvedMs    = millis();
        }
        portEXIT_CRITICAL(&lock);
        return;
    }
    lxBuildSr(lastNow.ra, sr, sizeof(sr));
    lxBuildSd(lastNow.dec, sd, sizeof(sd));
    // Each only after the previous one's reply: a lost reply must never shift onto the next command.
    const bool ok = command(sr, r, sizeof(r)) && std::strcmp(r, "1") == 0 && command(sd, r, sizeof(r)) &&
                    std::strcmp(r, "1") == 0 && command(":CM#", r, sizeof(r)) && r[0] && r[std::strlen(r) - 1] == '#' &&
                    std::strncmp(r, "FAIL", 4) != 0;
    blog::printf("solve: sync to %s %s %s\n", sr, sd, ok ? "done" : "FAILED");
    portENTER_CRITICAL(&lock);
    st.sync = ok ? SyncState::Ok : SyncState::Failed;
    if (ok)
    {
        st.hasMount = false;
        st.dRa = st.dDec = 0;
        solvedMount = lastNow;  // the mount reads the solve now: a Set home from solve after it is not "moved"
        solvedRaw   = lastNow;  // and so does the raw read (the Sync cleared the model)
        solvedMs    = millis();
    }
    portEXIT_CRITICAL(&lock);
}

// Correct ALT or AZ once (postSolve checked the result): the motor moves by the polar result's error, then it waits
// until the motor stopped (moveAltAz). A refusal that sent nothing gives the result back (altDone / azDone false).
void runCorrect(bool alt, uint32_t iv)
{
    portENTER_CRITICAL(&lock);
    const double a = st.polarAlt, z = st.polarAz;
    portEXIT_CRITICAL(&lock);
    AltAzAsk ask{};
    ask.alt       = alt;
    ask.az        = !alt;
    bool sent     = false;
    const char *e = moveAltAz(a, z, siteLat, ask, iv, sent);
    portENTER_CRITICAL(&lock);
    if (sent)
        st.solved = st.hasMount = false;  // the mount moved: no Sync to the last solve
    else
        (alt ? st.altDone : st.azDone) = false;
    portEXIT_CRITICAL(&lock);
    blog::printf("polar: correct %s %s\n", alt ? "ALT" : "AZ", e ? e : "done");
    setState(e ? SolveState::Failed : SolveState::Done, e);
}

// The guider's nudge (hw/Guide): refused when guiding ended or a client moved the mount since it was queued; the hour
// angle and latitude from Motus (:XGL# LST, :GR# RA, :Gt#), the split into ALT and AZ (core driftNudge), the move
// only while the mount tracks with its clock set. The result goes back to the guider.
void runNudge(const Job &j)
{
    char r[64];
    double lst = 0, ra = 0, lat = 0, ha = 0;
    PolarError m{};
    bool sent     = false;
    const char *e = nullptr;
    if (!guide::running())
        e = "stopped";
    else if (movedSince(j.iv))
        e = "moved";
    else if (!(command(":XGL#", r, sizeof(r)) && lxParseCompactHms(r, std::strlen(r), lst) && command(":GR#", r, sizeof(r)) &&
               lxParseRa(r, std::strlen(r), ra) && command(":Gt#", r, sizeof(r)) && lxParseDec(r, std::strlen(r), lat)))
        e = stopped() ? "stopped" : "nosite";
    else
    {
        m = driftNudge(j.nudge, lst, ra, millis(), lat, ha);
        e = moveAltAz(m.alt, m.az, lat, AltAzAsk{true, true, true, true, true}, j.iv, sent);
    }
    if (sent)
    {
        portENTER_CRITICAL(&lock);
        st.solved = st.hasMount = false;  // the mount moved: no Sync to the last solve
        portEXIT_CRITICAL(&lock);
    }
    guide::nudgeDone(e, sent, m, ha);
}

// ---- Framing (core/Frame): Centre on target and the nudges ----
void publishCentre(const CentreStatus &c)
{
    portENTER_CRITICAL(&lock);
    const uint32_t seq = cst.seq;  // queue() counts the runs
    cst                = c;
    cst.seq            = seq;
    portEXIT_CRITICAL(&lock);
}

bool settleWait(uint32_t ms)
{
    for (const uint32_t t0 = millis(); millis() - t0 < ms;)
    {
        if (stopped())
            return false;
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    return !stopped();
}

// One Centre GoTo: :Sr/:Sd to the aim (Motus's target is the aim from here: memo), :MS#, the wait for its end (the
// mount tracking again; tracking -> idle meanwhile is the LCD's STOP) and the settle. Any end but the normal one after
// :MS# halts it (:Q#).
// gate: the move's gate (alignGate: tracking; Measure sky's zenith GoTo: zenithGate), before: the state the wait expects
// back (waitStill; -1 from idle: Motus tracks on arrival, but idle cannot be told from an LCD STOP then), waitMs: the
// wait's timeout (Measure sky's long slews: cfg::kAlignHomeMs, as Go home).
const char *gotoAim(RaDec aim, RaDec target, uint32_t gotoIv, const char *(*gate)(uint32_t) = alignGate, int before = 1,
                    uint32_t waitMs = cfg::kPolarMoveMs)
{
    char sr[24], sd[24], r[96];
    lxBuildSr(aim.ra, sr, sizeof(sr));
    lxBuildSd(aim.dec, sd, sizeof(sd));
    if (stopped())
        return "stopped";
    if (!(command(sr, r, sizeof(r)) && std::strcmp(r, "1") == 0 && command(sd, r, sizeof(r)) && std::strcmp(r, "1") == 0))
        return stopped() ? "stopped" : "goto";
    portENTER_CRITICAL(&lock);  // the loop task reads it (ownArrival)
    memo = CentreMemo{true, aim, target};
    portEXIT_CRITICAL(&lock);
    // The arbiter's target hold keeps other clients' :Sr/:Sd/:MS out between ours (client 0 holds it too) for
    // cfg::kHoldMs; past that one could land between: the target is read back first and must still be the aim.
    RaDec back{};
    if (!(command(":Gr#", r, sizeof(r)) && lxParseRa(r, std::strlen(r), back.ra) && command(":Gd#", r, sizeof(r)) &&
          lxParseDec(r, std::strlen(r), back.dec)))
        return stopped() ? "stopped" : "goto";
    if (skySeparation(back, aim) * 3600 > 20)
        return "moved";
    // And a fresh :XU# gate right before the move (an LCD STOP shows only as tracking off; a client's STOP or move).
    if (const char *why = gate(gotoIv))
        return why;
    setTurning(true);  // from here a stop() owes the halt too
    if (!command(":MS#", r, sizeof(r)))
        return halt(stopped() ? "stopped" : "goto");
    if (std::strcmp(r, "0") != 0)  // "1<reason>#": refused, nothing moves
    {
        setTurning(false);
        blog::printf("centre: GoTo refused: %s\n", r);
        return std::strcmp(r, kLcdInUseReply) == 0 ? "lcd" : "goto";
    }
    guide::yieldNow();  // the move is going: a guiding run's hold starts again from here
    blog::printf("centre: GoTo %s %s\n", sr, sd);
    if (const char *e = waitStill(before, nullptr, waitMs))
        return halt(e);
    setTurning(false);
    return settleWait(guide::settleMs()) ? nullptr : "stopped";
}

struct CentreTask : CentrePort
{
    const Job &j;
    uint32_t freshMs;
    explicit CentreTask(const Job &job) : j(job), freshMs(job.freshMs) {}
    const char *solve(RaDec &c, RaDec &m, double &rot) override
    {
        Job k      = j;
        k.fromFrame = session::frameLoop();
        k.freshMs  = freshMs;
        double jd  = 0;
        // The page's and the automatic Centre's solves put the target on the frame for its distance on every frame
        // (hw/Frame); Keep centred's target is its spot, not the object.
        const bool aim = std::strcmp(j.source, "keep") != 0;
        auto *sf = aim ? static_cast<SolvedFrame *>(heap_caps_malloc(sizeof(SolvedFrame), MALLOC_CAP_SPIRAM)) : nullptr;
        const uint32_t epoch = frame::aimEpoch();  // a drop during the solve wins over it
        const char *e = solveOnce(k, c, rot, jd, sf);
        double x = 0, y = 0;
        if (!e && sf && sf->n > 0 && solvePixelOf(c, rot, sf->scale, sf->parity, target, x, y))
            frame::aim(sf->stars, sf->n, x, y, sf->scale, epoch);
        heap_caps_free(sf);
        if (e)
            return e;
        portENTER_CRITICAL(&lock);
        m             = solvedMount;
        const bool ok = solvedMountOk;
        portEXIT_CRITICAL(&lock);
        return ok ? nullptr : "nomount";
    }
    const char *gate() override
    {
        guide::yieldNow();  // guiding (Keep centred, the finder) pauses before the move, its queued pulses go
        return alignGate(j.iv);
    }
    const char *move(RaDec aim) override
    {
        setState(SolveState::Moving);
        const char *e = gotoAim(aim, target, j.iv);
        freshMs       = millis();  // the next frame must begin after the move and its settle
        return e;
    }
    bool stopped() override { return solve::stopRequested(); }
    void status(const CentreStatus &c) override { publishCentre(c); }
    RaDec target{};
};

void runCentre(const Job &j)
{
    CentreStatus cs{};
    cs.source = j.source;
    cs.rounds = j.rounds;
    cs.state  = "solving";
    publishCentre(cs);
    const char *e = nullptr;
    bool skip     = false;
    RaDec target  = j.target;
    const bool keep = std::strcmp(j.source, "keep") == 0;
    portENTER_CRITICAL(&lock);
    const bool anchored = keepAnchored;
    if (keep)
        target = keepAnchor;
    portEXIT_CRITICAL(&lock);
    if (keep && !anchored)
    {
        // Keep centred's first drift solve: the spot it holds is where the field is now (a nudge moved it there on
        // purpose); no move. The later ones bring the field back to it.
        CentreTask t(j);
        t.freshMs  = millis();
        RaDec c{}, m{};
        double rot = 0;
        e          = t.solve(c, m, rot);
        if (!e)
        {
            portENTER_CRITICAL(&lock);
            keepAnchored = true;
            keepAnchor   = c;
            portEXIT_CRITICAL(&lock);
            cs.hasOff = true;
            cs.off    = 0;
            cs.rot    = rot;
        }
        cs.state = e ? "failed" : "done";
        cs.error = e;
        portENTER_CRITICAL(&lock);
        if (fixEnd)
            fixEnd = e ? e : "done";
        portEXIT_CRITICAL(&lock);
        publishCentre(cs);
        setState(e ? SolveState::Failed : SolveState::Done, e);
        blog::printf("centre (keep): spot %s%s\n", e ? "not taken: " : "taken", e ? e : "");
        return;
    }
    if (!j.hasTarget && !keep)
    {
        char r[48];
        RaDec read{};
        if (command(":Gr#", r, sizeof(r)) && lxParseRa(r, std::strlen(r), read.ra) && command(":Gd#", r, sizeof(r)) &&
            lxParseDec(r, std::strlen(r), read.dec))
            target = centreTargetOf(read, memo);
        else
            e = stopped() ? "stopped" : "notarget";
    }
    if (!e && std::strcmp(j.source, "page") != 0)  // Iris's own: the skips the loop could not check
    {
        if ((e = markSkip(j.mark, target, millis(), cfg::kMarkTolArcmin, cfg::kMarkMaxMs)) ||
            (e = opticsScaleError(optics::scale())) || (e = catalogPresent() ? nullptr : "nocatalog"))
            skip = true;
    }
    if (!e && j.settleFirst)
    {
        cs.state = "settling";
        publishCentre(cs);
        if (!settleWait(guide::settleMs()))
            e = "stopped";
    }
    if (!e)
    {
        CentreTask t(j);
        t.freshMs = millis();
        t.target  = target;
        e         = centreRun(t, target, j.rounds, cs);
    }
    portENTER_CRITICAL(&lock);
    if (e && leaseGone && std::strcmp(e, "stopped") == 0)
        e = "lease";
    portEXIT_CRITICAL(&lock);
    cs.state = skip ? "skipped" : e ? "failed" : "done";
    cs.error = e;
    portENTER_CRITICAL(&lock);
    if (fixEnd)  // the last fix is a Centre round's: how that Centre ended (core/Bench benchPointed)
        fixEnd = e ? e : "done";
    portEXIT_CRITICAL(&lock);
    publishCentre(cs);
    setState(e ? SolveState::Failed : SolveState::Done, e);
    blog::printf("centre (%s): %s%s%s, %d move(s), %.2f' off\n", j.source, cs.state, e ? " " : "", e ? e : "", cs.round,
                  cs.hasOff ? cs.off : -1.0);
}

// A nudge: a fresh :XU# (idle or tracking), guiding paused, :XCM by cfg::kNudgeArcsec on the axis (a STOP since drops it
// unsent: SolveLink), guiding paused again from its send.
void runStep(const Job &j)
{
    char r[96], cmd[24] = "";
    int state = -1;
    // Guiding pauses first: its queued pulses are dropped by the loop (takeDrop) during the :XU# round trip below, so
    // the drop never takes our :XCM with them (a client-0 command queued in the same pass would be canned).
    guide::yieldNow();
    const bool read = readXu(r, sizeof(r)) && lxParseUiState(r, std::strlen(r), state);
    const char *e   = stopped() || (read && motusStopped()) ? "stopped" : frameNudgeGate(read, state, read && lcdTakenAt(r));
    if (!e && frameNudgeCmd(j.axis, j.sign, cfg::kNudgeArcsec, cmd, sizeof(cmd)) == 0)
        e = "invalid";
    if (!e)
    {
        e = command(cmd, r, sizeof(r)) ? frameNudgeVerdict(r) : stopped() ? "stopped" : "nomotus";
        if (e && std::strcmp(e, "refused") == 0)
            e = refusedWhy(e);  // the LCD's priority shows in :XU# field 21
        guide::yieldNow();  // the move runs now: Keep centred takes its new reference after the settle
    }
    portENTER_CRITICAL(&lock);
    stepErr = e;
    portEXIT_CRITICAL(&lock);
    if (e)
        blog::printf("nudge %s: %s\n", cmd, e);
}

// ---- Measure sky (m27, core/Zenith zenithRun) ----

// Measure sky's frame from the camera task (session::skyShot). Unlike expose(), a stop never gives up a frame the camera
// task has taken (its luminance buffer comes back with it; the camera task polls the stop): only one it never took.
// nullptr with `lum` (PSRAM, the caller frees it) and the stars, else skyShot's error, "stopped" or "nocam".
const char *skyFrame(double exp, int gain, float *&lum, Star *stars, int &ns)
{
    lum = nullptr;
    ns  = 0;
    xSemaphoreTake(expSem, 0);
    portENTER_CRITICAL(&lock);
    float *stale = expLum;  // a frame that came after a hung wait gave up (below)
    expLum       = nullptr;
    expReq       = Exposure{exp, gain, ++expSeq, true};
    expWanted    = true;
    expDone      = false;
    const uint32_t mine = expSeq;
    portEXIT_CRITICAL(&lock);
    heap_caps_free(stale);
    cam::wake();
    const uint32_t t0 = millis(), waitMs = static_cast<uint32_t>(exp * 3000) + 60000;
    for (;;)
    {
        xSemaphoreTake(expSem, pdMS_TO_TICKS(500));
        portENTER_CRITICAL(&lock);
        const uint32_t took = millis() - t0;
        const bool done     = expDone && expDoneSeq == mine;
        const bool untaken  = !done && expWanted && (stopReq || took > waitMs);  // nothing in the camera task's hands
        const bool hung     = !done && !expWanted && took > 2 * waitMs;
        if (untaken || hung)
            expWanted = false;
        const char *err = expError;
        if (done)
        {
            ns = expCount;
            std::memcpy(stars, expStars, sizeof(Star) * ns);
            lum    = expLum;
            expLum = nullptr;
        }
        portEXIT_CRITICAL(&lock);
        if (done)
            return err ? err : lum ? nullptr : "frame";
        if (untaken)
            return stopped() ? "stopped" : "nocam";
        if (hung)
        {
            blog::printf("zenith: the camera task never ended the frame\n");
            return "nocam";
        }
    }
}

struct ZenithTask : ZenithPort
{
    const Job &j;
    int startState = -1;  // the :XU# state at the start (the zenith GoTo's gate and wait, the return)
    bool tracked   = false;
    bool idle      = false;  // arrived at the zenith without tracking (core/Zenith zenithIdleArrival): no frame, idle return
    RaDec target{};  // Motus's target at the start (JNow, deg; Iris's own Centre aim read back as its target)
    RaDec zen{};     // the zenith (JNow, deg)
    explicit ZenithTask(const Job &job) : j(job) {}
    void step(ZenithStep s) override
    {
        portENTER_CRITICAL(&lock);
        zst.step = s;
        portEXIT_CRITICAL(&lock);
    }
    bool stopped() override { return solve::stopRequested(); }
    const char *aim() override
    {
        char r[96];
        // Started while the live view was coming back (cam::readySoon): no move until it is back, none if it failed.
        // As autofocus waits: the finder's guide loop's last frame (yielding to this job) or the Frame loop's close, then the
        // restore's two inits with the memory recover between.
        const uint32_t t0 = millis();
        while (cam::readySoon() && !cam::liveBack() && !solve::stopRequested() &&
               millis() - t0 < static_cast<uint32_t>(cfg::kGuideExpMax * 1000) + 15000)
            vTaskDelay(pdMS_TO_TICKS(50));
        if (!cam::liveBack())
            return solve::stopRequested() ? "stopped" : "nocam";
        if (!session::masterFor(j.zen.exp, j.zen.gain))  // ruling (a): no master dark, no move (this task may wait on the card)
        {
            blog::printf("zenith: no master dark for %.3f s x%d\n", j.zen.exp, j.zen.gain);
            return "nodark";
        }
        if (!(readXu(r, sizeof(r)) && lxParseUiState(r, std::strlen(r), startState)))
            return solve::stopRequested() ? "stopped" : "nomount";
        RaDec read{};
        const bool got = xuTarget(r, std::strlen(r), read);  // Motus's last GoTo/Sync target; none since its boot: home
        if (got)
            target = centreTargetOf(read, memo);
        tracked    = zenithBack(startState, got) == ZenithBack::Target;
        double lst = 0, lat = 0;
        if (!(command(":XGL#", r, sizeof(r)) && lxParseCompactHms(r, std::strlen(r), lst) && command(":Gt#", r, sizeof(r)) &&
              lxParseDec(r, std::strlen(r), lat)))
            return solve::stopRequested() ? "stopped" : "nosite";
        const ZenithTarget z = zenithTarget(lst / 15, lat);
        const RaRing ring{ringHours()};
        if (solve::stopRequested())
            return "stopped";
        if (!zenithInRing(z.raHours, lst / 15, lat, ring))
        {
            blog::printf("zenith: RA %.2f h at LST %.2f h is past the RA ring (%.2f h)\n", z.raHours, lst / 15, ring.limitH);
            return "limit";
        }
        zen = RaDec{z.raHours * 15, z.decDeg};
        blog::printf("zenith: from state %d, back to %s\n", startState, tracked ? "the target" : "home");
        return nullptr;
    }
    const char *go() override
    {
        guide::yieldNow();  // guiding pauses before the move, its queued pulses go
        // The wait ends idle or tracking from either start (-1): an idle arrival is told from a STOP by where it stopped.
        if (const char *e = gotoAim(zen, zen, j.iv, startState == 1 ? alignGate : zenithGate, -1, cfg::kAlignHomeMs))
            return e;
        const char *why = alignGate(j.iv);
        if (!why || std::strcmp(why, "trackoff") != 0)
            return why;
        RaDec now{};
        const bool got = readMount(now);
        const double sep = got ? skySeparation(now, zen) : NAN;
        idle             = zenithIdleArrival(got, sep);
        blog::printf("zenith: idle %.2f deg from the zenith: %s\n", sep, idle ? "not tracking, back" : "a STOP, stays");
        return idle ? nullptr : why;
    }
    const char *shoot(SkyCards &out) override
    {
        if (idle)  // ruling (b): the frame needs tracking (it would trail); the reason goes into SKY.txt, the mount returns
        {
            out = skyCardsErr("notrack");
            return nullptr;
        }
        if (const char *why = alignGate(j.iv))  // the frame needs the mount tracking (an LCD STOP since the arrival)
            return why;
        float *lum = nullptr;
        Star stars[kSolveMaxImg];
        int ns        = 0;
        const char *e = skyFrame(j.zen.exp, j.zen.gain, lum, stars, ns);
        if (e && std::strcmp(e, "stopped") == 0)
            return e;
        bool fallback = false;
        if (e)  // no frame (or no master, aim()'s backstop: "nodark", as m18 words it): no value, the mount still returns
        {
            blog::printf("zenith: frame: %s\n", e);
            out = skyCardsErr(std::strcmp(e, "nodark") == 0 ? "nodark" : skyReasonOf(e, fallback));
            return nullptr;
        }
        step(ZenithStep::Measure);
        const double jd          = jdNow(j);
        const nights::Site site  = netview::readSite();
        const SkyAsk a{stars, ns, lum, session::kSkyLumW, session::kSkyLumH,
                       static_cast<float>(sessionTiming(j.zen.exp).exposure), true, true, precessToJ2000(zen, jd), jd,
                       site.known && site.latKnown, site.latNorth, site.lonEast};
        skyAsk   = &a;
        skyUntil = millis() + cfg::kSkyMaxMs;  // m18's budget: past it the solve ends "nomatch"
        runSky(j);  // inline: this task runs it (sky() would queue behind this very job and answer busy)
        skyUntil = 0;
        skyAsk   = nullptr;
        heap_caps_free(lum);
        if (skyErr && solve::stopRequested())
            return "stopped";
        out = skyErr ? skyCardsErr(skyReasonOf(skyErr, fallback))
                     : skyCardsOf(skyGot.phot, skyGot.altDeg, skyWholeAlt(optics::location()));
        blog::printf("zenith: %s, %d matched pairs, %d catalog stars, %d in the zero point%s%s (solve task left %u B)\n",
                     skyErr ? skyErr : "measured", skyGot.pairs, skyGot.catStars, skyGot.phot.nStars,
                     out.err[0] ? ", " : "", out.err, skyGot.stackLeft);
        return nullptr;
    }
    void record(const SkyCards &c) override
    {
        portENTER_CRITICAL(&lock);
        zst.hasSky = true;
        zst.sky    = c;
        portEXIT_CRITICAL(&lock);
        const uint32_t utc = static_cast<uint32_t>((jdNow(j) - 2440587.5) * 86400.0);
        char compact[24], line[256];
        if (!nights::compactOf(utc, compact, sizeof(compact)) || !zenithSkyLine(c, compact, line, sizeof(line)))
        {
            blog::printf("zenith: no clock, SKY.txt not written\n");
            return;
        }
        appendNight(utc, "SKY.txt", line);
    }
    const char *back() override
    {
        if (!tracked)
            return idle ? goHome(j.iv, zenithGate, -1) : goHome(j.iv);
        if (const char *e = idle ? gotoAim(target, target, j.iv, zenithGate, -1, cfg::kAlignHomeMs)
                                 : gotoAim(target, target, j.iv, alignGate, 1, cfg::kAlignHomeMs))
            return e;
        char r[96];
        int state = -1;
        if (idle && !(readXu(r, sizeof(r)) && lxParseUiState(r, std::strlen(r), state) && state == 1))
        {
            centreSkip("goto", "trackoff");  // ruling (b): no Centre while the mount is idle (it needs tracking)
            return nullptr;
        }
        // Iris's Centre on the target (the automatic one never runs for Iris's own GoTos), unless "Centre after
        // every GoTo" is off or the camera is on the finder (core/Frame autoCentreSkip). Its outcome is in the Centre
        // status; only a STOP fails the run.
        AutoCentreIn in{guide::centreGoto(), optics::finder(), true, false, false};
        if (const char *why = autoCentreSkip(in))
        {
            centreSkip("goto", why);
            return nullptr;
        }
        Job k        = j;
        k.source     = "goto";
        k.hasTarget  = true;
        k.target     = target;
        CentreStatus cs{};
        cs.source = k.source;
        cs.rounds = cfg::kCentreRounds;
        cs.state  = "solving";
        portENTER_CRITICAL(&lock);
        ++cst.seq;
        portEXIT_CRITICAL(&lock);
        publishCentre(cs);
        CentreTask t(k);
        t.freshMs     = millis();
        t.target      = target;
        const char *e = centreRun(t, target, cfg::kCentreRounds, cs);
        cs.state      = e ? "failed" : "done";
        cs.error      = e;
        publishCentre(cs);
        blog::printf("zenith: centre %s%s\n", e ? "failed " : "done", e ? e : "");
        return e && std::strcmp(e, "stopped") == 0 ? e : nullptr;
    }
};

void runZenith(const Job &j)
{
    ZenithTask t(j);
    SkyCards sky;
    bool measured = false;
    const char *e = zenithRun(t, sky, measured);
    portENTER_CRITICAL(&lock);
    if (e && leaseGone && std::strcmp(e, "stopped") == 0)
        e = "lease";  // nobody read the status for a while: the phone locked or left; the mount stays where it is
    zst.step = e ? ZenithStep::Failed : ZenithStep::Done;
    zst.err  = e;
    portEXIT_CRITICAL(&lock);
    setState(e ? SolveState::Failed : SolveState::Done, e);
    blog::printf("zenith: %s%s\n", e ? "failed: " : "done", e ? e : "");
}

// The pointing model's own work, in the task between jobs only: so a push never falls between a job's mount read and the
// GoTo built from it (a Centre round, Align, Keep centred, a nudge, a plain solve). The asks first (points dropped), then
// the fit, then one Motus exchange: an owed :XPC# (re-sent each pass until "1#"), else a push (six :XPT, then :XPA, each
// after the previous reply) when the fit differs from what Motus took, only with the mount idle or tracking. A
// "0#" to :XPA (the geometry changed since the points) drops the points; a lost reply only waits for the next pass.
void pmWork()
{
    if (!pts)
        return;
    portENTER_CRITICAL(&lock);
    const bool idle = !running;  // a job queued meanwhile goes first
    if (idle)
        link.clearStop();  // a STOP-ended job leaves the link refusing until the next queue()
    const bool drop = pmClearAsk, seen = pmEpochNew;
    const uint16_t e = pmXuEpoch;
    const bool talk  = idle && pmKnown && millis() - pmXuMs < 5000;  // a v0.22 Motus that answers
    const bool still = pmXuState == 0 || pmXuState == 1;
    const bool clear = pmClearDue, off = pmOff, on = pmOn;
    pmClearAsk = pmEpochNew = false;
    portEXIT_CRITICAL(&lock);
    if (drop)
        pts->clear();
    else if (seen)
        pts->epochSeen(e);  // Motus's geometry changed: points of another epoch go
    if (drop || seen || pmDirty)
    {
        pmDirty                = false;
        const Pointing::Fit f  = pts->fit();
        const int n            = pts->points();
        portENTER_CRITICAL(&lock);
        pmFit    = f;
        pmPoints = n;
        portEXIT_CRITICAL(&lock);
    }
    if (!talk)
        return;
    char r[32], c[32];
    if (clear)
    {
        const bool ok = command(":XPC#", r, sizeof(r)) && std::strcmp(r, "1#") == 0;
        blog::printf("pointing: clear %s\n", ok ? "done" : "no reply");
        portENTER_CRITICAL(&lock);
        if (ok)
            pmClearDue = pmOn = false;  // any clear asked before this reply is served: only this task pushes
        portEXIT_CRITICAL(&lock);
        return;
    }
    portENTER_CRITICAL(&lock);
    const Pointing::Fit f = pmFit;
    portEXIT_CRITICAL(&lock);
    if (!still || !pmPushDue(f, off, on, pmSent, pmSentSides))
        return;
    for (int k = 0; k < oac_pointing::kTerms; ++k)
        if (!lxBuildXpt(k, f.t.v[k], c, sizeof(c)) || !command(c, r, sizeof(r)) || std::strcmp(r, "1#") != 0)
            return;  // a lost or refused term: the whole push again next pass (staging is overwritten)
    if (!lxBuildXpa(ptsEpoch, f.sides, c, sizeof(c)) || !command(c, r, sizeof(r)))
        return;
    const bool took = std::strcmp(r, "1#") == 0;
    blog::printf("pointing: %s %c, %d points, rms %.2f' -> %.2f', sides %d: %s\n", c, f.group, f.used, f.rms0, f.rms1,
                 f.sides, took ? "on" : "refused (geometry changed), points dropped");
    const bool refused = std::strcmp(r, "0#") == 0;
    if (took)
    {
        pmSent      = f.t;
        pmSentSides = f.sides;
    }
    Pointing::Fit none{};
    if (refused)
    {
        pts->clear();
        none = pts->fit();  // "few"
    }
    portENTER_CRITICAL(&lock);
    if (took)
        pmOn = !pmEpochNew;  // an epoch change seen since this pass began dropped it again
    else if (refused)
    {
        pmOn     = false;  // Motus dropped its model with the geometry change
        pmFit    = none;
        pmPoints = 0;
    }
    portEXIT_CRITICAL(&lock);
}

void run(void *)
{
    for (;;)
    {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(500));  // a pass of the pointing model's work at least this often
        portENTER_CRITICAL(&lock);
        const bool have = jobQueued;
        const Job j     = job;
        jobQueued       = false;
        runStops = readStops = have ? j.stops : dstops;
        runLcd = readLcd = have ? j.lcd : dlcd;
        portEXIT_CRITICAL(&lock);
        if (!have)
        {
            pmWork();
            mcWork();
            continue;
        }
        if (j.kind == Kind::Sync)
            runSync(j.req.home);
        else if (j.kind == Kind::Alt || j.kind == Kind::Az)
            runCorrect(j.kind == Kind::Alt, j.iv);
        else if (j.kind == Kind::Nudge)
            runNudge(j);
        else if (j.kind == Kind::Step)
            runStep(j);
        else if (j.kind == Kind::Sky)
            runSky(j);
        else if (j.kind == Kind::Zenith)
        {
            portENTER_CRITICAL(&lock);
            st.polar = false;  // its Centre's solves fill the plain solve status
            portEXIT_CRITICAL(&lock);
            runZenith(j);
        }
        else if (j.kind == Kind::Check)
            runCheck(j.mask, LoadKind::Manual, j.iv);
        else if (j.kind == Kind::Centre)
        {
            portENTER_CRITICAL(&lock);
            st.polar = false;
            portEXIT_CRITICAL(&lock);
            runCentre(j);
        }
        else if (j.kind == Kind::Polar || j.kind == Kind::PolarAgain || j.kind == Kind::PolarAuto ||
                 j.kind == Kind::Align)
            runPolar(j);
        else
        {
            portENTER_CRITICAL(&lock);
            st.polar = false;
            portEXIT_CRITICAL(&lock);
            RaDec now{};
            double rot = 0, jd = 0;
            const char *e = solveOnce(j, now, rot, jd);
            portENTER_CRITICAL(&lock);
            if (e && leaseGone && std::strcmp(e, "stopped") == 0)
                e = "lease";
            portEXIT_CRITICAL(&lock);
            setState(e ? SolveState::Failed : SolveState::Done, e);
        }
        if (j.kind != Kind::Sync && j.kind != Kind::Alt && j.kind != Kind::Az && j.kind != Kind::Nudge &&
            j.kind != Kind::Step && j.kind != Kind::Check)
            mem::log("solve end");
        portENTER_CRITICAL(&lock);
        running = false;
        stopReq = false;
        lease.end();
        portEXIT_CRITICAL(&lock);
        if (j.kind == Kind::Sky)
            xSemaphoreGive(skySem);  // after `running` is down: the stack task's next frame may queue at once
    }
}

bool queue(const Job &j)
{
    const uint32_t utc = j.req.time[0] ? nights::phoneUtc(j.req.time) : 0;
    portENTER_CRITICAL(&lock);
    const bool free = !running;
    if (utc)
    {
        phoneUtc = utc;
        phoneMs  = j.postMs;
    }
    if (free)
    {
        running   = true;
        stopReq   = false;
        leaseGone = false;
        lease.start(j.req.lease, millis());
        if (j.req.lease)
            ++leaseRun;
        link.clearStop();
        job       = j;
        job.stops = dstops;
        job.lcd   = dlcd;
        jobQueued = true;
        if (j.kind == Kind::Sync)
        {
            st.sync      = SyncState::Busy;
            st.syncError = nullptr;
        }
        else if (j.kind == Kind::Alt || j.kind == Kind::Az)
        {
            st.state = SolveState::Moving;
            st.error = nullptr;
            (j.kind == Kind::Alt ? st.altDone : st.azDone) = true;  // once per polar result (postSolve checked it)
        }
        else if (j.kind == Kind::Step)
            stepErr = nullptr;
        if (j.kind == Kind::Check)
        {
            mcRunning = true;  // the page's GET right after its POST already shows it
            mcAxis    = "";
        }
        if (j.kind == Kind::Zenith)
        {
            zst      = ZenithStatus{};
            zst.step = ZenithStep::Goto;
        }
        if (j.kind == Kind::Centre)
        {
            const uint32_t seq = cst.seq + 1;
            cst                = CentreStatus{};
            cst.state          = "solving";
            cst.source         = j.source;
            cst.rounds         = j.rounds;
            cst.seq            = seq;
        }
        if (j.kind != Kind::Nudge && j.kind != Kind::Step && j.kind != Kind::Sync && j.kind != Kind::Alt &&
            j.kind != Kind::Az && j.kind != Kind::Sky && j.kind != Kind::Check)  // these leave the status as it is
        {
            st.autoRound  = 0;
            st.autoRounds = j.kind == Kind::PolarAuto || j.kind == Kind::Align ? cfg::kPolarLoopRounds : 0;
            st.failStep   = 0;
            st.polarStep  = 0;  // no stage of an earlier run shows as done
            st.homeFixed  = false;
            st.exp        = 0;
            st.state    = j.kind == Kind::Session ? SolveState::Solving : SolveState::Exposing;
            st.error    = nullptr;
            st.stars    = 0;
            st.solved   = false;  // an old result is never shown (or synced to) after a new run started
            st.hasMount = false;
            st.sync     = SyncState::Idle;
        }
    }
    portEXIT_CRITICAL(&lock);
    if (free)
        xTaskNotifyGive(task);
    return free;
}
}  // namespace

bool begin()
{
    expSem = xSemaphoreCreateBinary();
    cmdSem = xSemaphoreCreateBinary();
    skySem = xSemaphoreCreateBinary();
    if (!expSem || !cmdSem || !skySem)
        return false;
    Preferences prefs;
    if (prefs.begin(cfg::kNvsNamespace, true))
    {
        nvsScale   = prefs.getFloat("slvScale", 0);
        nvsDerived = prefs.getFloat("slvOpt", 0);
        nvsParity  = prefs.getChar("slvPar", 0);
        prefs.end();
    }
    mcMtx = xSemaphoreCreateMutex();
    if (void *m = mcMtx ? heap_caps_malloc(sizeof(LoadStore), MALLOC_CAP_SPIRAM) : nullptr)
    {
        mc = new (m) LoadStore();  // never freed; nullptr: no load check
        if (prefs.begin(cfg::kNvsNamespace, true))
        {
            mcAuto = prefs.getBool("mntauto", false);
            uint8_t blob[sizeof(LoadBase)];
            const size_t n = prefs.isKey("mntbase") ? prefs.getBytesLength("mntbase") : 0;
            if (n == sizeof(blob) && prefs.getBytes("mntbase", blob, n) == n)
                loadBaseLoad(blob, n, mc->base);
            prefs.end();
        }
    }
    if (!(nvsScale > 0 && nvsScale < 100))  // any optics' scale, not only the fixed search range
        nvsScale = 0;
    if (!(nvsDerived > 0 && nvsDerived < 100))
        nvsDerived = 0;
    st.state = SolveState::Idle;
    if (void *m = heap_caps_malloc(sizeof(Pointing), MALLOC_CAP_SPIRAM))
        pts = new (m) Pointing();  // never freed
    return xTaskCreatePinnedToCore(run, "solve", kStack, nullptr, tskIDLE_PRIORITY + 1, &task, 0) == pdPASS;
}

const char *skyCheck()
{
    if (opticsScaleError(optics::scale()))  // no telescope or preset: a guessed scale would give a wrong answer
        return "noscale";
    return catalogPresent() ? nullptr : "nocatalog";
}

const char *sky(const SkyAsk &a, SkyGot &out, bool (*cancel)(), uint32_t untilMs)
{
    if (const char *e = skyCheck())
        return e;
    xSemaphoreTake(skySem, 0);
    portENTER_CRITICAL(&lock);
    skyAsk = &a;
    portEXIT_CRITICAL(&lock);
    Job j{};
    j.kind   = Kind::Sky;
    j.postMs = millis();
    if (!queue(j))
        return "busy";
    // Never given up while the task runs it (it reads `a`): a cancel or the deadline stops the run, which ends at its
    // next check.
    while (xSemaphoreTake(skySem, pdMS_TO_TICKS(500)) != pdTRUE)
        if ((cancel && cancel()) || static_cast<int32_t>(millis() - untilMs) > 0)
            stop();
    out = skyGot;
    return skyErr;
}

bool busy()
{
    portENTER_CRITICAL(&lock);
    const bool b = running;
    portEXIT_CRITICAL(&lock);
    return b;
}

void stop()
{
    portENTER_CRITICAL(&lock);
    if (running)
    {
        stopReq = true;
        link.stop();  // a queued command (the RA turn among them) is dropped, never sent; a turn going halts at once
    }
    portEXIT_CRITICAL(&lock);
    if (expSem)
        xSemaphoreGive(expSem);  // a wait for the camera ends now
    if (cmdSem)
        xSemaphoreGive(cmdSem);  // and a wait for a command's reply
}

bool stopRequested()
{
    return stopped();
}

bool nudge(const DriftNudge &n)
{
    Job j{};
    j.kind      = Kind::Nudge;
    j.nudge     = n;
    j.nudge.cap = std::fmin(n.cap, cfg::kGuideNudgeMaxArcmin);  // never more than a nudge, whoever asks
    j.iv        = intervNow();
    j.postMs    = millis();
    return task && queue(j);
}

// ---- Framing (hw/Frame) ----

namespace
{
Job centreJob(const char *source, int rounds)
{
    Job j{};
    j.kind       = Kind::Centre;
    j.postMs     = millis();
    j.req.radius = cfg::kSolveRadiusDeg;  // the hint is the mount's position, as a solve's
    j.source     = source;
    j.rounds     = rounds;
    j.iv         = intervNow();
    return j;
}
}  // namespace

const char *centrePage(bool hasTarget, double ra, double dec, const char *time, bool lease, uint32_t &run, int &status)
{
    status     = 409;
    run        = 0;
    Job j      = centreJob("page", cfg::kCentreRounds);
    j.hasTarget = hasTarget;
    j.target   = RaDec{ra, dec};
    j.req.lease = lease;
    std::snprintf(j.req.time, sizeof(j.req.time), "%s", time ? time : "");
    const bool frames   = session::frameLoop();  // its frames are solved: the camera stays with the loop
    const bool autoLoop = guide::autoLoop();     // the finder's automatic guide loop yields to the exposure
    if (busy() || guide::calibrating())
        return "busy";
    if (const char *why = opticsScaleError(optics::scale()))
        return why;
    if (!frames && session::cameraTaken())
        return "busy";
    if (sd::formatting() || catalog::uploading())
        return "busy";
    status = 503;
    if (!frames && !cam::ready())
        return "nocam";
    if (!sd::mounted())
        return "nocard";
    if (!catalogPresent())
        return "nocatalog";
    if (mem::refusal("centre", memNeedCatalog(static_cast<uint32_t>(sizeof(CatStar) * cfg::kSolveMaxCatStars))) ||
        (!frames && !autoLoop && mem::refusal("centre exposure", memNeedRaw(kMemBinned))))
        return "lowmem";
    status = 409;
    if (!queue(j))
        return "busy";
    if (lease)
    {
        portENTER_CRITICAL(&lock);
        run = leaseRun;
        portEXIT_CRITICAL(&lock);
    }
    return nullptr;
}

const char *centreAuto(const char *source, const FrameMark &mark, const uint32_t *iv)
{
    // As the page's Centre: no move during a calibration, no catalog read during an upload or a format.
    if (busy() || guide::calibrating() || catalog::uploading() || sd::formatting())
        return "busy";
    const bool keep = std::strcmp(source, "keep") == 0;
    Job j           = centreJob(source, keep ? 1 : cfg::kCentreRounds);
    if (iv)
        j.iv = *iv;  // the arrival's: a client move since (while an old Centre ended) refuses its moves
    j.mark          = mark;
    j.settleFirst   = !keep;  // after a GoTo: the settle time first (Keep centred's frames come from a settled mount)
    return task && queue(j) ? nullptr : "busy";
}

void keepReset()
{
    portENTER_CRITICAL(&lock);
    keepAnchored = false;
    portEXIT_CRITICAL(&lock);
}

void centreSkip(const char *source, const char *why)
{
    portENTER_CRITICAL(&lock);
    const uint32_t seq = cst.seq + 1;
    cst                = CentreStatus{};
    cst.state          = "skipped";
    cst.error          = why;
    cst.source         = source;
    cst.seq            = seq;
    portEXIT_CRITICAL(&lock);
    blog::printf("centre (%s): skipped %s\n", source, why);
}

bool centring()
{
    portENTER_CRITICAL(&lock);
    const bool c = running && job.kind == Kind::Centre;
    portEXIT_CRITICAL(&lock);
    return c;
}

bool ownArrival(const RaDec *tgt)
{
    portENTER_CRITICAL(&lock);
    const bool c       = running && (job.kind == Kind::Centre || job.kind == Kind::Zenith);  // their GoTos are Iris's
    const CentreMemo m = memo;
    portEXIT_CRITICAL(&lock);
    return centreOwnArrival(c, m, tgt);
}

void centreStop()
{
    if (centring())
        stop();
}

void centreDrop()
{
    portENTER_CRITICAL(&lock);
    const bool c = running && job.kind == Kind::Centre;
    if (c)
        link.turnEnded();  // the mount already tracks at another GoTo's target: no :Q# for the Centre's own move
    portEXIT_CRITICAL(&lock);
    if (c)
        stop();
}

void centreStatus(CentreStatus &out, uint32_t &leased)
{
    portENTER_CRITICAL(&lock);
    out    = cst;
    leased = running && job.kind == Kind::Centre && lease.on ? leaseRun : 0;
    portEXIT_CRITICAL(&lock);
}

void renew(uint32_t run)
{
    portENTER_CRITICAL(&lock);
    if (run == leaseRun)
        lease.renew(millis());
    portEXIT_CRITICAL(&lock);
}

const char *step(int axis, int sign)
{
    if (busy() || guide::calibrating())  // a move would spoil the calibration
        return "busy";
    Job j{};
    j.kind   = Kind::Step;
    j.postMs = millis();
    j.axis   = axis;
    j.sign   = sign;
    return task && queue(j) ? nullptr : "busy";
}

const char *stepError()
{
    portENTER_CRITICAL(&lock);
    const char *e = stepErr;
    portEXIT_CRITICAL(&lock);
    return e;
}

bool takeStop()
{
    portENTER_CRITICAL(&lock);
    const bool h = link.takeHalt();
    portEXIT_CRITICAL(&lock);
    return h;
}

void noteMotusStops(uint32_t n)
{
    portENTER_CRITICAL(&lock);
    dstops = n;
    portEXIT_CRITICAL(&lock);
}

void noteLcdStarts(uint32_t n)
{
    portENTER_CRITICAL(&lock);
    dlcd = n;
    portEXIT_CRITICAL(&lock);
}

void lastFix(LastFix &out)
{
    portENTER_CRITICAL(&lock);
    out.have      = fixHave;
    out.centre    = fixCentre;
    out.ageMs     = millis() - fixMs;
    out.moved     = interv != fixIv;
    out.centreEnd = fixEnd;
    out.tgtKnown  = fixTgtOk;
    out.tgt       = fixTgt;
    portEXIT_CRITICAL(&lock);
}

uint32_t interventions()
{
    portENTER_CRITICAL(&lock);
    const uint32_t n = interv;
    portEXIT_CRITICAL(&lock);
    return n;
}

void noteInterventions(uint32_t n)
{
    portENTER_CRITICAL(&lock);
    interv = n;
    st.iv  = n;
    if (st.solved && n != solvedInterv)  // a client moved or stopped the mount since the solve: no Sync to it
        st.solved = st.hasMount = false;
    portEXIT_CRITICAL(&lock);
}

bool takeExposure(Exposure &e)
{
    portENTER_CRITICAL(&lock);
    const bool want = expWanted && !expDone && !stopReq;
    if (want)
    {
        e         = expReq;
        expWanted = false;
    }
    portEXIT_CRITICAL(&lock);
    return want;
}

void exposureDone(uint32_t seq, const Star *stars, int n, const char *error, double satPct, float *lum)
{
    portENTER_CRITICAL(&lock);
    float *drop = lum && (seq != expSeq || expLum) ? lum : nullptr;  // nobody waits for it: freed below
    if (lum && !drop)
        expLum = lum;
    expDoneSeq = seq;
    expSat     = satPct;
    expCount = n < 0 ? 0 : n > kSolveMaxImg ? kSolveMaxImg : n;
    std::memcpy(expStars, stars, sizeof(Star) * expCount);
    expError = n < 0 ? (error ? error : "frame") : nullptr;
    expDone  = true;
    portEXIT_CRITICAL(&lock);
    heap_caps_free(drop);
    xSemaphoreGive(expSem);
}

size_t nextCommand(char *out, size_t cap)
{
    portENTER_CRITICAL(&lock);
    const size_t n     = link.take(out, cap);  // never anything but a STOP after a stop
    const bool dropped = link.state() == SolveLink::State::Lost;
    portEXIT_CRITICAL(&lock);
    if (dropped)
        xSemaphoreGive(cmdSem);
    return n;
}

void onReply(const char *p, size_t n)
{
    portENTER_CRITICAL(&lock);
    const bool mine = link.state() == SolveLink::State::Sent;
    link.reply(p, n);
    portEXIT_CRITICAL(&lock);
    if (mine)
        xSemaphoreGive(cmdSem);
}

bool wantsXu()
{
    portENTER_CRITICAL(&lock);
    const bool w = xuWant && !xuGot && !stopReq;
    portEXIT_CRITICAL(&lock);
    return w;
}

void onXu(const char *p, size_t n)
{
    portENTER_CRITICAL(&lock);
    const bool mine = xuWant && !xuGot;
    if (mine && p)
    {
        const size_t k = n < sizeof(xuText) - 1 ? n : sizeof(xuText) - 1;
        std::memcpy(xuText, p, k);
        xuText[k] = '\0';
        xuStops   = dstops;
        xuLcd     = dlcd;
        xuGot     = true;
    }
    else if (mine)
        xuWant = false;  // lost: the task wakes with false
    portEXIT_CRITICAL(&lock);
    if (mine)
        xSemaphoreGive(cmdSem);
}

void noReply()
{
    portENTER_CRITICAL(&lock);
    const bool mine = link.state() == SolveLink::State::Sent;
    link.lost();
    portEXIT_CRITICAL(&lock);
    if (mine)
        xSemaphoreGive(cmdSem);
}

const char *statusBody(char *out, size_t cap)
{
    PmStatus pm{};
    pm.finder = optics::finder();
    portENTER_CRITICAL(&lock);
    const SolveStatus s = st;
    const bool withPm   = pmKnown && pts;  // a Motus without the model: no card
    pm.on     = pmOn;
    pm.off    = pmOff;
    pm.points = pmPoints;
    pm.fit    = pmFit;
    pm.epoch  = pmXuEpoch;
    portEXIT_CRITICAL(&lock);
    return solveStatusPmJson(s, withPm ? &pm : nullptr, out, cap) ? "200 OK" : nullptr;
}

void pointingXu(long epoch, int state)
{
    portENTER_CRITICAL(&lock);
    const bool known = epoch >= 0;
    if (known && (!pmEpochOk || epoch != pmXuEpoch))
    {
        pmEpochNew = true;   // Motus bumped it: its model is gone
        pmOn       = false;
    }
    pmKnown   = pmEpochOk = known;
    // The load check: a state 3 that ended may have been one from the LCD, one in a gap too.
    if (state == 3)
        mcMoved = true;
    else if (state >= 0 && mcMoved)
    {
        mcMoved = false;
        mcDue   = true;
    }
    if (millis() - pmXuMs > 10000)
        mcDue = mcRowsDue = true;  // mcHas stays: a silent :XKR# makes a gap itself (a restarted Motus: pointingMotusReset)
    pmXuEpoch = known ? static_cast<uint16_t>(epoch) : pmXuEpoch;
    pmXuState = state;
    pmXuMs    = millis();
    portEXIT_CRITICAL(&lock);
}

void pointingMotusReset()
{
    portENTER_CRITICAL(&lock);
    pmClearAsk = true;  // its model is gone with it, and its epoch may be back at the points' number
    pmOn       = false;
    mcDue = mcFirst = mcRowsDue = true;  // the load check: its seq starts again, and it may be another firmware
    mcHas  = -1;
    mcHome = false;  // its last run went with it, a save of it too
    mcBaseSeq = -1;
    portEXIT_CRITICAL(&lock);
}

void pointingClear()
{
    portENTER_CRITICAL(&lock);
    pmClearAsk = pmClearDue = true;
    portEXIT_CRITICAL(&lock);
}

void tick(uint32_t now)
{
    portENTER_CRITICAL(&lock);
    const bool gone = running && !stopReq && lease.expired(now, cfg::kRunLeaseMs);
    if (gone)
    {
        leaseGone = true;
        lease.end();
    }
    portEXIT_CRITICAL(&lock);
    if (gone)
    {
        blog::printf("solve: nobody read the status for %lu s: the run stops\n",
                      static_cast<unsigned long>(cfg::kRunLeaseMs / 1000));
        stop();  // as any STOP: a move going halts at once (takeStop)
    }
}

void leaseLapse()
{
    const uint32_t now = millis();
    portENTER_CRITICAL(&lock);
    lease.lapse(now, cfg::kRunLeaseMs);
    portEXIT_CRITICAL(&lock);
}

namespace
{
// Only the phone that started a leased run renews it (its GET carries ?run=<n> from the POST reply): another phone
// reading the status, or a push, does not keep alive a run whose own phone locked.
void renewOf(httpd_req_t *req)
{
    char query[32], val[12];
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK &&
        httpd_query_key_value(query, "run", val, sizeof(val)) == ESP_OK && http::controlGet(req))  // never a watcher's (P20)
        renew(static_cast<uint32_t>(std::strtoul(val, nullptr, 10)));
}
}  // namespace

esp_err_t getSolve(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return http::sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"host\"}");
    renewOf(req);
    char body[1024];  // core test PmWire.StatusBodyWithPmFits: the fullest status with the pm object
    return http::sendBody(req, statusBody(body, sizeof(body)), body);
}

esp_err_t postSolve(httpd_req_t *req)
{
    char body[320];
    const int got = http::readPost(req, body, sizeof(body));
    if (got < 0)
        return ESP_FAIL;
    Job j{};
    j.postMs = millis();
    switch (solvePostVerdict(body, static_cast<size_t>(got), cfg::kSolveRadiusDeg, j.req))
    {
    case SolvePost::BadRequest:
        return http::sendJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"invalid\"}");
    case SolvePost::Stop:
        stop();
        return http::sendJson(req, "200 OK", "{\"ok\":true}");
    case SolvePost::Pm:  // never a job: the task acts between jobs (pmWork)
        if (j.req.pm == 'c')
            pointingClear();
        else
        {
            portENTER_CRITICAL(&lock);
            pmOff = j.req.pm == 'f';
            if (pmOff)
                pmClearDue = true;  // the points stay and keep collecting
            portEXIT_CRITICAL(&lock);
        }
        return http::sendJson(req, "200 OK", "{\"ok\":true}");
    case SolvePost::Sync:
        j.kind = Kind::Sync;
        break;
    case SolvePost::Start:
        j.kind = Kind::Solve;
        break;
    case SolvePost::Session:
        j.kind = Kind::Session;
        break;
    case SolvePost::Polar:
        j.kind = Kind::Polar;
        break;
    case SolvePost::PolarAgain:
        j.kind = Kind::PolarAgain;
        break;
    case SolvePost::PolarAuto:
        j.kind = Kind::PolarAuto;
        break;
    case SolvePost::Align:
        j.kind = Kind::Align;
        break;
    case SolvePost::Alt:
        j.kind = Kind::Alt;
        break;
    case SolvePost::Az:
        j.kind = Kind::Az;
        break;
    }
    // A polar run's RA turn or the ALT/AZ motors would also break guiding. The finder's
    // automatic guiding steps aside instead (hw/Guide pauses it while a solve runs).
    const bool polar = j.kind == Kind::Polar || j.kind == Kind::PolarAgain || j.kind == Kind::PolarAuto || j.kind == Kind::Align ||
                       j.kind == Kind::Alt || j.kind == Kind::Az;
    const bool autoLoop = guide::autoLoop();  // the camera's job is the finder's automatic guide loop: it yields
    if (busy() || (polar && guide::running() && !autoLoop))
        return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"busy\"}");
    if (j.kind == Kind::Sync)
    {
        portENTER_CRITICAL(&lock);
        const bool solved = st.solved && st.state == SolveState::Done;
        portEXIT_CRITICAL(&lock);
        if (!solved)
            return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"nosolve\"}");
    }
    else if (j.kind == Kind::Alt || j.kind == Kind::Az)
    {
        const bool alt = j.kind == Kind::Alt;
        portENTER_CRITICAL(&lock);
        const char *why = polarAltVerdict(st.polarKnown, st.polarRun, alt ? st.altDone : st.azDone, j.req.run, !alt);
        portEXIT_CRITICAL(&lock);
        j.iv = intervNow();
        if (why)
        {
            char reply[48];
            std::snprintf(reply, sizeof(reply), "{\"ok\":false,\"error\":\"%s\"}", why);
            return http::sendJson(req, "409 Conflict", reply);
        }
    }
    else
    {
        if (j.kind == Kind::PolarAgain && !axisKnown)
            return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"nopolar\"}");
        // No pixel scale (no telescope or no preset in use): refuse, a guessed scale would give a wrong answer or a
        // blind search of the whole range.
        if (const char *why = opticsScaleError(optics::scale()))
        {
            char reply[48];
            std::snprintf(reply, sizeof(reply), "{\"ok\":false,\"error\":\"%s\"}", why);
            return http::sendJson(req, "409 Conflict", reply);
        }
        const bool camera = j.kind != Kind::Session;
        if (camera && session::cameraTaken())
            return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"busy\"}");
        if (sd::formatting() || catalog::uploading())  // an upload may be swapping stars.bin
            return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"busy\"}");
        if (camera && !cam::ready())
            return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"nocam\"}");
        if (!sd::mounted())
            return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"nocard\"}");
        if (!catalogPresent())
            return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"nocatalog\"}");
        // Loose totals (core/MemBudget): the catalog stars at their cap and one DMA block, and the RAW exposure's PSRAM
        // from the live view.
        if (mem::refusal("solve", memNeedCatalog(static_cast<uint32_t>(sizeof(CatStar) * cfg::kSolveMaxCatStars))) ||
            (camera && !autoLoop && mem::refusal("solve exposure", memNeedRaw(kMemBinned))))  // the loop's RAW goes first
            return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"lowmem\"}");
    }
    // The page's interventions snapshot from before its autofocus: a client's STOP or move since refuses the run.
    if (j.kind == Kind::Align && j.req.hasSince && static_cast<uint32_t>(j.req.since) != intervNow())
        return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"moved\"}");
    // These move the mount: any guiding run (the finder's, Keep centred paused or not) pauses now and its queued pulses
    // go; it resumes after the run and the settle.
    if (polar)
        guide::yieldNow();
    if (!queue(j))
        return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"busy\"}");
    if (!j.req.lease)
        return http::sendJson(req, "202 Accepted", "{\"ok\":true}");
    portENTER_CRITICAL(&lock);
    const uint32_t run = leaseRun;
    portEXIT_CRITICAL(&lock);
    char reply[48];
    std::snprintf(reply, sizeof(reply), "{\"ok\":true,\"run\":%lu}", static_cast<unsigned long>(run));
    return http::sendJson(req, "202 Accepted", reply);
}

bool loadChecking()
{
    portENTER_CRITICAL(&lock);
    const bool r = mcRunning;
    portEXIT_CRITICAL(&lock);
    return r;
}

void loadCheckStop()
{
    if (loadChecking())
        stop();
}

const char *checkBody(bool runs, char *out, size_t cap)
{
    LoadView v;
    portENTER_CRITICAL(&lock);
    v.motus   = mc ? mcHas : 0;
    v.run     = mcRunning;
    v.axis    = mcAxis;
    v.autoOn  = mcAuto;
    v.baseErr = mcBaseErr;
    if (millis() - mcRowsMs > 10000)
        mcRowsDue = true;  // someone looks: a row changed on the LCD or in the settings shows within 10 s
    portEXIT_CRITICAL(&lock);
    if (!mc)
        return loadJson(v, runs, out, cap) ? "200 OK" : nullptr;
    LoadLock l(pdMS_TO_TICKS(100));  // held for copies only, never over a command or the card
    if (!l.ok)
        return nullptr;
    v.last = mc->hasLast ? &mc->last : nullptr;
    v.base = &mc->base;
    std::memcpy(v.rows, mc->rows, sizeof(v.rows));
    for (; v.nRuns < mc->n; ++v.nRuns)
        v.runs[v.nRuns] = &mc->ring[(mc->head + kLoadRuns - v.nRuns) % kLoadRuns];
    return loadJson(v, runs, out, cap) ? "200 OK" : nullptr;
}

esp_err_t getCheck(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return http::sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"host\"}");
    // The controlling phone's read renews its run's lease: the route is the check's own, so it carries no run number.
    portENTER_CRITICAL(&lock);
    const bool leased  = running && job.kind == Kind::Check;
    const uint32_t run = leaseRun;
    portEXIT_CRITICAL(&lock);
    if (leased && http::controlGet(req))
        renew(run);
    char *body = static_cast<char *>(heap_caps_malloc(kLoadBody, MALLOC_CAP_SPIRAM));
    const esp_err_t e = http::sendBody(req, body ? checkBody(true, body, kLoadBody) : nullptr, body);
    heap_caps_free(body);
    return e;
}

esp_err_t postCheck(httpd_req_t *req)
{
    char body[96];
    const int got = http::readPost(req, body, sizeof(body));  // the controlling phone only
    if (got < 0)
        return ESP_FAIL;
    Job j{};
    j.kind      = Kind::Check;
    j.postMs    = millis();
    j.req.lease = true;
    bool on     = false;
    const LoadPost p = loadPostParse(body, static_cast<size_t>(got), j.mask, on, j.req.time, sizeof(j.req.time));
    if (p == LoadPost::Bad)
        return http::sendJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"invalid\"}");
    auto refuse = [&](const char *why) {
        char reply[48];
        std::snprintf(reply, sizeof(reply), "{\"ok\":false,\"error\":\"%s\"}", why);
        return http::sendJson(req, "409 Conflict", reply);
    };
    portENTER_CRITICAL(&lock);
    const bool none = !mc || mcHas == 0, home = mcHome, saving = mcBaseAsk;  // not known yet: the job finds out
    portEXIT_CRITICAL(&lock);
    if (none)
        return refuse("nocheck");
    if (p == LoadPost::Auto)
    {
        portENTER_CRITICAL(&lock);
        mcAuto = on;
        mcAutoStore = true;  // NVS in the solve task
        portEXIT_CRITICAL(&lock);
    }
    else if (p == LoadPost::Base)
    {
        if (busy())
            return refuse("busy");
        if (!home)
            return refuse("norun");
        portENTER_CRITICAL(&lock);
        mcBaseAsk = true;
        mcBaseSeq = mcSeq;
        mcBaseErr = false;
        portEXIT_CRITICAL(&lock);
        xTaskNotifyGive(task);
    }
    else
    {
        const netview::Mount m = netview::readMount();
        XuMotors xu{};
        const bool known = m.xuMs && millis() - m.xuMs < 5000 && lxParseXuMotors(m.xu, std::strlen(m.xu), xu);
        // Guiding only pauses (loadCheck); a session, its stack (the sky measurement is a solve job), darks, a sky test, autofocus and a calibration would be spoiled.
        const bool taken = saving || busy() || autofocus::running() || guide::calibrating() || session::imaging() ||
                           session::stacking() || darks::running() || bench::running();
        if (const char *why = loadRefusal(taken, known, xu.state, xu.lcd))
            return refuse(why);
        j.iv = intervNow();  // a client's move or STOP from here ends the run
        if (!queue(j))
            return refuse("busy");
    }
    return http::sendJson(req, "202 Accepted", "{\"ok\":true}");
}

esp_err_t getZenith(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return http::sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"host\"}");
    renewOf(req);
    portENTER_CRITICAL(&lock);
    const ZenithStatus z = zst;
    portEXIT_CRITICAL(&lock);
    char body[320];
    return http::sendBody(req, zenithStatusJson(z, body, sizeof(body)) ? "200 OK" : nullptr, body);
}

esp_err_t postZenith(httpd_req_t *req)
{
    char body[160];
    const int got = http::readPost(req, body, sizeof(body));  // the controlling phone only
    if (got < 0)
        return ESP_FAIL;
    Job j{};
    j.kind       = Kind::Zenith;
    j.postMs     = millis();
    j.req.radius = cfg::kSolveRadiusDeg;  // the Centre's solves after the return: the mount's position as the hint
    if (!zenithPostParse(body, static_cast<size_t>(got), j.req.lease, j.req.time, sizeof(j.req.time)))
        return http::sendJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"invalid\"}");
    if (j.req.time[0] && !nights::phoneUtc(j.req.time))
        j.req.time[0] = '\0';  // a phone clock never set: Iris's own, if any (jdNow)
    auto refuse = [&](const char *status, const char *why) {
        char reply[48];
        std::snprintf(reply, sizeof(reply), "{\"ok\":false,\"error\":\"%s\"}", why);
        return http::sendJson(req, status, reply);
    };
    // The phone's order (core/Zenith zenithRefusal on the last :XU# poll), then the catalog, the optics and the card.
    const netview::Mount m = netview::readMount();
    XuMotors xu{};
    ZenithAsk a{};
    a.xu      = m.xuMs && millis() - m.xuMs < 5000 && lxParseXuMotors(m.xu, std::strlen(m.xu), xu);
    a.state   = xu.state;
    a.lock    = xu.lock;
    a.session = session::imaging() || session::stacking() || darks::running() || bench::running();
    a.busy    = busy() || autofocus::running() || guide::calibrating() || (guide::running() && !guide::autoLoop()) ||
             session::cameraTaken() || sd::formatting() || catalog::uploading();
    if (const char *why = zenithRefusal(a))
        return refuse("409 Conflict", why);
    if (!j.req.time[0] && sntp::utcMs() / 1000 < nights::kClockFrom)  // never the build date (SKY.txt's night, the Moon)
        return refuse("409 Conflict", "noclock");
    if (!sd::mounted())
        return refuse("503 Service Unavailable", "nocard");
    if (!catalogPresent())
        return refuse("409 Conflict", "nocat");
    if (const char *why = opticsScaleError(optics::scale()))
        return refuse("409 Conflict", why);
    if (!cam::readySoon())
        return refuse("503 Service Unavailable", "nocam");
    // Loose totals (core/MemBudget): the binned frame's RAW and buffers, then the photometry's catalog.
    // (the finder's automatic guide loop gives its RAW buffers back first: not counted, as a solve's).
    if ((!guide::autoLoop() &&
         mem::refusal("zenith exposure", memNeedRaw(kMemSessionPsram + kMemSessionBinned * 2, kMemSessionRaw))) ||
        mem::refusal("zenith solve", memNeedCatalog(static_cast<uint32_t>(sizeof(CatStar) * cfg::kSolveMaxCatStars))))
        return refuse("503 Service Unavailable", "lowmem");
    DarkPlan plan{};
    darks::presets(plan);
    j.zen = zenithPreset(plan);
    j.iv  = intervNow();  // a client's move or STOP from here ends the run
    if (!queue(j))
        return refuse("409 Conflict", "busy");
    blog::printf("zenith: started, %.3f s x%d\n", j.zen.exp, j.zen.gain);
    if (!j.req.lease)
        return http::sendJson(req, "202 Accepted", "{\"ok\":true}");
    portENTER_CRITICAL(&lock);
    const uint32_t run = leaseRun;
    portEXIT_CRITICAL(&lock);
    char reply[48];
    std::snprintf(reply, sizeof(reply), "{\"ok\":true,\"run\":%lu}", static_cast<unsigned long>(run));
    return http::sendJson(req, "202 Accepted", reply);
}
}  // namespace iris::solve
