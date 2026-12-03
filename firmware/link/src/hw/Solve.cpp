#include "net/Log.hpp"
#include "hw/Solve.hpp"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <cmath>
#include <cstdio>
#include <cstring>

#include "BridgeConfig.hpp"
#include "core/RobinFw.hpp"
#include "core/Solve.hpp"
#include "hw/Autofocus.hpp"
#include "hw/Cam.hpp"
#include "hw/Catalog.hpp"
#include "hw/Sd.hpp"
#include "hw/Guide.hpp"
#include "hw/Mem.hpp"
#include "hw/Optics.hpp"
#include "hw/Session.hpp"
#include "net/Http.hpp"
#include "net/Planes.hpp"

namespace bridge::solve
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
    Alt,
    Az,
    Sync,
    Nudge,  // the guider's polar nudge (hw/Guide): ALT/AZ between frames, nothing in the solve status but `solved`
};
struct Job
{
    Kind kind;
    SolveRequest req;
    uint32_t postMs;  // millis() at the POST: the phone time plus the time since
    DriftNudge nudge;  // Nudge: the guider's window (core/Guide driftNudge splits it into ALT and AZ)
    uint32_t iv;       // Alt, Az, Nudge: Arbiter::interventions when queued (a client's move since refuses the move)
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
SemaphoreHandle_t expSem = nullptr;
// Bridge command channel (core SolveLink): Want (task) -> Sent (loop) -> Replied/Lost (loop) -> the task reads it.
// After a stop nothing but a STOP is handed out.
SolveLink link;
SemaphoreHandle_t cmdSem = nullptr;
// The mount state from the bridge's one :XU# poll (main.cpp): the task asks (xuWant), the loop hands over the next
// reply (xuGot, xuText) or its loss, and gives cmdSem.
bool xuWant = false;
bool xuGot  = false;
char xuText[48];
// Stale solves: the loop's Arbiter::interventions() now, and at the last good solve with the mount's :GR/:GD then.
uint32_t interv       = 0;
uint32_t solvedInterv = 0;
RaDec solvedMount{};
bool solvedMountOk = false;
uint32_t solvedMs  = 0;  // millis() of that mount read

// ---- Task-only state ----
float nvsScale   = 0;  // arcsec/px of the last good solve, 0 = none
float nvsDerived = 0;  // the optics' scale when it was stored (hw/Optics), 0 = stored before the optics settings
int nvsParity    = 0;
bool lastSolved = false;
Orient lastOrient{};  // polar: the last frame's orientation, and the axis
double axis[3] = {0, 0, 1};
bool axisKnown = false;
double siteLat = 0;
double polarTurn = 0;  // deg RA turned in the last polar run
RaDec lastNow{};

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

// One bridge command through the loop and the arbiter; the reply (NUL-terminated) or false (no reply, stop).
bool command(const char *text, char *reply, size_t cap, uint32_t timeoutMs = cfg::kReplyCapMs + 2000)
{
    xSemaphoreTake(cmdSem, 0);
    portENTER_CRITICAL(&lock);
    const bool queued = link.want(text);  // refused after a stop (a STOP itself still goes)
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

// A fresh :XU# reply (NUL-terminated) from the bridge's poll, or false (no reply, stop, timeout).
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
        std::snprintf(reply, cap, "%s", xuText);
    xuWant = xuGot = false;
    portEXIT_CRITICAL(&lock);
    return ok;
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
    ok = ok && std::fseek(f, static_cast<long>(catBandsOffset()), SEEK_SET) == 0;
    for (uint32_t b = 0; ok && b < cf.bands; ++b)
    {
        ok       = std::fread(j->io, 1, 8, f) == 8;
        bands[b] = {static_cast<uint32_t>(j->io[0] | j->io[1] << 8 | j->io[2] << 16) | (uint32_t(j->io[3]) << 24),
                    static_cast<uint32_t>(j->io[4] | j->io[5] << 8 | j->io[6] << 16) | (uint32_t(j->io[7]) << 24)};
    }
    const int nt = ok ? catConeTiles(cf, bands, j->centre, j->radius, tiles, kMaxTiles) : -1;
    ok           = ok && nt > 0;
    for (int t = 0; ok && t < nt; ++t)
    {
        uint8_t se[8];
        ok = std::fseek(f, static_cast<long>(catStartsOffset(cf) + 4u * tiles[t].tile), SEEK_SET) == 0 &&
             std::fread(se, 1, 8, f) == 8;
        if (!ok)
            break;
        const uint32_t s0 = se[0] | se[1] << 8 | se[2] << 16 | uint32_t(se[3]) << 24;
        const uint32_t s1 = se[4] | se[5] << 8 | se[6] << 16 | uint32_t(se[7]) << 24;
        // Brightest first within a tile: a density cap keeps a Milky Way region in memory.
        const double decMid = -90.0 + (tiles[t].band + 0.5) * cf.bandDeg;
        const double area   = 360.0 / bands[tiles[t].band].cells * cf.bandDeg * std::cos(decMid * PI / 180);
        uint32_t take       = s1 > s0 ? s1 - s0 : 0;
        const uint32_t cap  = static_cast<uint32_t>(std::ceil(cfg::kSolveDensity * std::fmax(area, 0.05)));
        take                = take < cap ? take : cap;
        ok = std::fseek(f, static_cast<long>(catStarsOffset(cf) + kCatStarBytes * s0), SEEK_SET) == 0;
        while (ok && take > 0)
        {
            const uint32_t chunk = take < kIoBytes / kCatStarBytes ? take : kIoBytes / kCatStarBytes;
            ok = std::fread(j->io, kCatStarBytes, chunk, f) == chunk;
            for (uint32_t k = 0; ok && k < chunk; ++k)
            {
                if (j->count >= j->cap)
                {
                    ok       = false;
                    j->error = "catstars";  // more stars in the cone than the room sized for it
                    break;
                }
                j->out[j->count++] = catDecode(cf, bands, tiles[t], j->io + kCatStarBytes * k);
            }
            take -= chunk;
        }
    }
    std::fclose(f);
    heap_caps_free(bands);
    heap_caps_free(tiles);
    if (ok)
        j->error = nullptr;
    return ok;
}

bool catalogPresent()
{
    struct P
    {
        bool there;
    } p{false};
    sd::job(
        [](void *c) {
            FILE *f = std::fopen(cfg::kSolveCatalogPath, "rb");
            static_cast<P *>(c)->there = f != nullptr;
            if (f)
                std::fclose(f);
            return true;
        },
        &p);
    return p.there;
}

bool cancelCb(void *ctx)
{
    // Yield now and then: the search is pure CPU for seconds and the idle task must run (task watchdog).
    auto *last = static_cast<uint32_t *>(ctx);
    if (millis() - *last > 20)
    {
        vTaskDelay(1);
        *last = millis();
    }
    return stopped();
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

// One solve: hint, stars, catalog, search. On success `now` (JNow), rot and the JD of the frame; error otherwise.
const char *solveOnce(const Job &j, RaDec &now, double &rot, double &jdFrame)
{
    const uint32_t t0 = millis();
    portENTER_CRITICAL(&lock);
    const uint32_t ivAtStart = interv;  // a client move from here on makes this solve stale
    portEXIT_CRITICAL(&lock);
    RaDec mount{};
    const bool mountOk     = readMount(mount);
    const uint32_t mountMs = millis();
    if (stopped())
        return "stopped";
    if (!j.req.hasHint && !mountOk)
        return "nomount";
    const RaDec hintNow = j.req.hasHint ? RaDec{j.req.ra, j.req.dec} : mount;
    Star stars[kSolveMaxImg];
    int ns = 0;
    if (j.kind == Kind::Session)
    {
        uint32_t age = 0;
        setState(SolveState::Solving);
        ns = session::lastStars(stars, kSolveMaxImg, age);
        if (ns == 0 || age > cfg::kSolveSessionAgeMs)  // none since boot (age 0xFFFFFFFF), or too old
            return "noframe";
    }
    else
    {
        setState(SolveState::Exposing);
        xSemaphoreTake(expSem, 0);
        portENTER_CRITICAL(&lock);
        expReq    = {j.req.exp, j.req.gain, ++expSeq};
        expWanted = true;
        expDone   = false;
        const uint32_t mine = expSeq;
        portEXIT_CRITICAL(&lock);
        cam::wake();
        const uint32_t waitMs = static_cast<uint32_t>(j.req.exp * 3000) + 30000;
        const bool got        = xSemaphoreTake(expSem, pdMS_TO_TICKS(waitMs)) == pdTRUE;
        portENTER_CRITICAL(&lock);
        const bool done   = got && expDone && expDoneSeq == mine;  // never a frame a stopped solve asked for
        const char *err   = expError;
        ns                = done ? expCount : 0;
        std::memcpy(stars, expStars, sizeof(Star) * ns);
        expWanted = false;
        portEXIT_CRITICAL(&lock);
        if (!done)
            return stopped() ? "stopped" : "nocam";
        if (err)
            return err;
    }
    jdFrame = jdNow(j);
    SolveStar img[kSolveMaxImg];
    const int n = solveStarsFromBinned(stars, ns, kW, kH, static_cast<float>(cfg::kSolveMaskPx), img);
    portENTER_CRITICAL(&lock);
    st.stars = n;
    portEXIT_CRITICAL(&lock);
    if (n < cfg::kSolveMinMatch)
        return "stars";
    if (stopped())
        return "stopped";
    setState(SolveState::Solving);
    // Scale: the optics' window (or the last good solve's, under the same optics) first, then the wide search.
    const double derived  = optics::scale();
    const SolveWindow win = opticsSolveWindow(derived, nvsScale, nvsDerived, cfg::kSolveScaleMin, cfg::kSolveScaleMax);
    // Catalog around the hint (J2000), field radius at the largest scale on top.
    const RaDec hint = precessToJ2000(hintNow, jdFrame);
    const double margin = cfg::kSolveMaskPx * win.wideHi / 3600 * 1.3 + 0.2;
    // Room for the density cap over the cone (tiles stick out of it: 1.5x), at most kSolveMaxCatStars.
    const double rr  = j.req.radius + margin;
    const int capCat = static_cast<int>(std::fmin(cfg::kSolveMaxCatStars, 1.5 * PI * rr * rr * cfg::kSolveDensity + 2000));
    auto *cat = static_cast<CatStar *>(heap_caps_malloc(sizeof(CatStar) * capCat, MALLOC_CAP_SPIRAM));
    auto *io  = static_cast<uint8_t *>(heap_caps_malloc(kIoBytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
    CatJob cj{hint, rr, cat, capCat, 0, io, cat && io ? "catalog" : "lowmem"};  // the job sets its own error
    const bool loaded = cat && io && sd::job(catJob, &cj);
    heap_caps_free(io);
    if (!loaded)
    {
        heap_caps_free(cat);
        return cj.error ? cj.error : "catalog";
    }
    const uint32_t t1 = millis();
    SolveParams p{win.wideLo, win.wideHi, 0, j.req.radius, cfg::kSolveMaskPx, cfg::kSolveMinMatch};
    uint32_t yieldMs = millis();
    SolveResult r{};
    {
        SolveParams q = p;  // the window with the last parity (the light path's mirrors, not the eyepiece), then all
        q.scaleMin    = win.lo;
        q.scaleMax    = win.hi;
        q.parity      = nvsParity;
        r             = plateSolve(img, n, cat, cj.count, hint, q, cancelCb, &yieldMs);
    }
    if (!r.ok && !stopped())
        r = plateSolve(img, n, cat, cj.count, hint, p, cancelCb, &yieldMs);
    heap_caps_free(cat);
    blog::printf("solve: %d stars, %d catalog stars (load %lu ms), window %.3f-%.3f (%s), %s in %lu ms (%ld patches, "
                  "%ld tries), scale %.3f par %d matched %d rms %.1f\"\n",
                  n, cj.count, static_cast<unsigned long>(t1 - t0), win.lo, win.hi, win.fromSolve ? "solve" : "optics",
                  r.ok ? "solved" : "no match",
                  static_cast<unsigned long>(millis() - t1), r.tiles, r.hypotheses, r.scale, r.parity, r.matched,
                  r.rmsArcsec);
    if (stopped())
        return "stopped";
    if (!r.ok)
        return "nomatch";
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
    now = precessFromJ2000(r.centre, jdFrame);
    rot = rotOfDate(r.centre, r.rotDeg, jdFrame);  // of date, as `now` (polar frames are of date)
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
    portEXIT_CRITICAL(&lock);
    publishMount(mountOk, mount);
    lastSolved = true;
    lastNow    = now;
    return nullptr;
}

double lstOf(double jd, double lon)
{
    return std::fmod(gmstDeg(jd) + lon + 720.0, 360.0);
}

void publishPolar(double angle)
{
    const PolarError e = polarError(axis, siteLat);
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
// gate, as the plane tracker's STOP), never a queued bridge command.
void setTurning(bool on)
{
    portENTER_CRITICAL(&lock);
    if (on)
        link.turnStarted();
    else
        link.turnEnded();
    portEXIT_CRITICAL(&lock);
}

// After a move this task started (the RA turn, an ALT/AZ correction): the mount state from the Link's one :XU# poll,
// each read judged by core MoveWait (back in the state `before` it, -1: idle or tracking; tracking -> idle twice is the
// LCD's STOP). Fails "stopped" (a stop, the LCD's STOP) or "move" (cfg::kPolarMoveMs). The caller owes the halt.
const char *waitStill(int before)
{
    const uint32_t t0 = millis();
    MoveWait w{before, cfg::kPolarMoveMs};
    char r[96];
    for (;;)
    {
        if (stopped())
            return "stopped";
        vTaskDelay(pdMS_TO_TICKS(500));
        int state       = -1;
        const bool read = readXu(r, sizeof(r)) && lxParseUiState(r, std::strlen(r), state);
        switch (w.step(read, state, millis() - t0))
        {
            case MoveWaitStep::Done: return nullptr;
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

// RA turns by `angle` degrees through the arbiter (or the other way when that one would pass the RA limit); back when
// the mount is back in its state `before` it (waitStill; -1: idle or tracking). The Drive resumes tracking after a step
// move begun while tracking (Mount::moveStepperBy), so tracking -> idle meanwhile is the LCD's STOP.
const char *turnRa(double angle, double lat, int before)
{
    char r[96], cmd[32];
    double spd = 0, trkSpeed = 0;
    long raSteps = 0, trkSteps = 0;
    if (!command(":XCA0#", r, sizeof(r)) || !lxParseStepsPerDeg(r, std::strlen(r), spd))
        return stopped() ? "stopped" : "move";
    // Where the RA axis is now: a v0.17 Drive does not check a step move against its RA limits, so the bridge does.
    if (!command(":GX#", r, sizeof(r)) || !lxParseGx(r, std::strlen(r), raSteps, trkSteps) ||
        !command(":XGT#", r, sizeof(r)) || !lxParseTrackingSpeed(r, std::strlen(r), trkSpeed))
        return stopped() ? "stopped" : "move";
    const double axisH = raAxisHours(raSteps, spd, trkSteps, trkSpeed, lat);
    // The Robin's own ring end (its raphys setting, the user's, kept across updates) when it is shorter than the
    // bridge's compile-time mirror. A v0.18 Drive checks a step move itself (it answers 0, reported as `move`); against
    // a v0.17 Drive, which does not, this is the only guard.
    double ringH = cfg::kRaPhysicalLimitH, robinH = 0;
    char q[16];
    std::snprintf(q, sizeof(q), ":XCL%d#", robinfw::kRaPhysRowId);
    if (command(q, r, sizeof(r)) && robinfw::ringEndHours(r, std::strlen(r), robinH) && robinH < ringH)
        ringH = robinH;
    double use = 0;
    if (!polarTurnFits(axisH, angle, lat, ringH - cfg::kPolarLimitGuardH, use))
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
        return halt(stopped() ? "stopped" : "move");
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
    link.haltTurn();  // once: nothing when a stop() already owed it
    portEXIT_CRITICAL(&lock);
    return why;
}

// The ALT and AZ motors take out (part of) a polar error: a fresh :XU# and the gate (core altAzGate: a client's move
// since `iv`, a missing motor or clock, the mount's state as `ask` needs it), then :MAL and :MAZ (both silent: a "no
// reply" is the normal end), then the wait until they stopped. A stop, a timeout or an LCD STOP ends it with the halt
// (:Q#). `sent`: something went to the Drive. A Drive without the LCD UI (:XU# "#") gets "nomount".
const char *moveAltAz(double altErr, double azErr, double lat, const AltAzAsk &ask, uint32_t iv, bool &sent)
{
    char r[96], mal[24] = "", maz[24] = "";
    sent = false;
    XuMotors xu{};
    if (!readXu(r, sizeof(r)) || !lxParseXuMotors(r, std::strlen(r), xu))
        return stopped() ? "stopped" : "nomount";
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
    if (const char *e = stopped() ? "stopped" : waitStill(xu.state))
        return halt(e);
    setTurning(false);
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
    const Orient o = solveOrient(now, rot, lstOf(jd, j.req.lon));
    polarFollow(lastOrient, o, axis);
    lastOrient = o;
    publishPolar(polarTurn);
    return nullptr;
}

// The axis from scratch: solve, turn RA, solve again.
const char *measure(const Job &j)
{
    RaDec now{};
    double rot = 0, jd = 0;
    axisKnown = false;
    setPolarStep(1);
    const char *e = solveOnce(j, now, rot, jd);
    if (e)
        return e;
    const Orient o1 = solveOrient(now, rot, lstOf(jd, j.req.lon));
    setPolarStep(2);
    setState(SolveState::Moving);
    char r[96];
    int before = -1;  // the mount state before the RA turn (waitStill); unknown: idle or tracking
    if (!(readXu(r, sizeof(r)) && lxParseUiState(r, std::strlen(r), before) && (before == 0 || before == 1)))
        before = -1;
    if ((e = turnRa(j.req.angle, j.req.lat, before)) != nullptr)
        return e;
    setPolarStep(3);
    if ((e = solveOnce(j, now, rot, jd)) != nullptr)
        return e;
    const Orient o2 = solveOrient(now, rot, lstOf(jd, j.req.lon));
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
// every move ("stopped"), wherever it came (exposure, solve, settle); the Link's own moves keep tracking (Mount::moveBy,
// moveStepperBy). A client's move or STOP since the start ends it ("moved"): it would spoil the axis.
const char *autoLoop(const Job &j)
{
    const uint32_t iv = intervNow();
    char r[96];
    XuMotors xu{};
    if (!readXu(r, sizeof(r)) || !lxParseXuMotors(r, std::strlen(r), xu))
        return stopped() ? "stopped" : "nomount";
    if (xu.state != 1)
        return xu.state == 0 ? "notracking" : "busy";
    const char *e = measure(j);
    PolarLoop loop{};
    while (!e)
    {
        if (movedSince(iv))
            return "moved";
        const PolarError pe = polarError(axis, siteLat);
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
    const char *e = j.kind == Kind::PolarAuto ? autoLoop(j) : measure(j);
    setPolarStep(e ? 5 : 4);
    setState(e ? SolveState::Failed : SolveState::Done, e);
}

// Sync refused when the mount moved since the solve: a client's move or STOP (interventions), or the LCD or the
// bridge's own GoTos (the mount's :GR/:GD now against the solve's).
const char *syncStale()
{
    portENTER_CRITICAL(&lock);
    const bool same     = st.solved && interv == solvedInterv;
    const RaDec at      = solvedMount;
    const bool atOk     = solvedMountOk;
    const uint32_t atMs = solvedMs;
    portEXIT_CRITICAL(&lock);
    RaDec m{};
    if (!same)
        return "moved";
    if (!atOk || !readMount(m))
        return stopped() ? "stopped" : "nomount";
    return syncMountMoved(at, m, (millis() - atMs) / 1000.0, cfg::kSolveSyncMoveArcmin) ? "moved" : nullptr;
}

// home: set home from the solve instead (the Drive's :XHS moves its step counters; core/Solve homeFixVerdict).
void runSync(bool home)
{
    char sr[24], sd[24], r[64];
    if (const char *why = syncStale())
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
        // A reply is the Drive's verdict even if a STOP came after it (the home moved then); no reply: stopped or none.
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
// angle and latitude from the Drive (:XGL# LST, :GR# RA, :Gt#), the split into ALT and AZ (core driftNudge), the move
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

void run(void *)
{
    for (;;)
    {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        portENTER_CRITICAL(&lock);
        const bool have = jobQueued;
        const Job j     = job;
        jobQueued       = false;
        portEXIT_CRITICAL(&lock);
        if (!have)
            continue;
        if (j.kind == Kind::Sync)
            runSync(j.req.home);
        else if (j.kind == Kind::Alt || j.kind == Kind::Az)
            runCorrect(j.kind == Kind::Alt, j.iv);
        else if (j.kind == Kind::Nudge)
            runNudge(j);
        else if (j.kind == Kind::Polar || j.kind == Kind::PolarAgain || j.kind == Kind::PolarAuto)
            runPolar(j);
        else
        {
            portENTER_CRITICAL(&lock);
            st.polar = false;
            portEXIT_CRITICAL(&lock);
            RaDec now{};
            double rot = 0, jd = 0;
            const char *e = solveOnce(j, now, rot, jd);
            setState(e ? SolveState::Failed : SolveState::Done, e);
        }
        if (j.kind != Kind::Sync && j.kind != Kind::Alt && j.kind != Kind::Az && j.kind != Kind::Nudge)
            mem::log("solve end");
        portENTER_CRITICAL(&lock);
        running = false;
        stopReq = false;
        portEXIT_CRITICAL(&lock);
    }
}

bool queue(const Job &j)
{
    portENTER_CRITICAL(&lock);
    const bool free = !running;
    if (free)
    {
        running   = true;
        stopReq   = false;
        link.clearStop();
        job       = j;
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
        else if (j.kind != Kind::Nudge)  // a nudge leaves the status as it is
        {
            st.autoRound  = 0;
            st.autoRounds = j.kind == Kind::PolarAuto ? cfg::kPolarLoopRounds : 0;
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
    if (!expSem || !cmdSem)
        return false;
    Preferences prefs;
    if (prefs.begin(cfg::kNvsNamespace, true))
    {
        nvsScale   = prefs.getFloat("slvScale", 0);
        nvsDerived = prefs.getFloat("slvOpt", 0);
        nvsParity  = prefs.getChar("slvPar", 0);
        prefs.end();
    }
    if (!(nvsScale > 0 && nvsScale < 100))  // any optics' scale, not only the fixed search range
        nvsScale = 0;
    if (!(nvsDerived > 0 && nvsDerived < 100))
        nvsDerived = 0;
    st.state = SolveState::Idle;
    return xTaskCreatePinnedToCore(run, "solve", kStack, nullptr, tskIDLE_PRIORITY + 1, &task, 0) == pdPASS;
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

bool takeStop()
{
    portENTER_CRITICAL(&lock);
    const bool h = link.takeHalt();
    portEXIT_CRITICAL(&lock);
    return h;
}

void noteInterventions(uint32_t n)
{
    portENTER_CRITICAL(&lock);
    interv = n;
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

void exposureDone(uint32_t seq, const Star *stars, int n, const char *error)
{
    portENTER_CRITICAL(&lock);
    expDoneSeq = seq;
    expCount = n < 0 ? 0 : n > kSolveMaxImg ? kSolveMaxImg : n;
    std::memcpy(expStars, stars, sizeof(Star) * expCount);
    expError = n < 0 ? (error ? error : "frame") : nullptr;
    expDone  = true;
    portEXIT_CRITICAL(&lock);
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
    portENTER_CRITICAL(&lock);
    const SolveStatus s = st;
    portEXIT_CRITICAL(&lock);
    return solveStatusJson(s, out, cap) ? "200 OK" : nullptr;
}

esp_err_t getSolve(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return http::sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"host\"}");
    char body[600];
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
    case SolvePost::Alt:
        j.kind = Kind::Alt;
        break;
    case SolvePost::Az:
        j.kind = Kind::Az;
        break;
    }
    // A plane track owns the mount; a polar run's RA turn or the ALT/AZ motors would also break guiding.
    const bool polar = j.kind == Kind::Polar || j.kind == Kind::PolarAgain || j.kind == Kind::PolarAuto ||
                       j.kind == Kind::Alt || j.kind == Kind::Az;
    if (busy() || planes::tracking() || (polar && guide::running()))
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
        if (camera && (session::busy() || sd::captureActive() || autofocus::running()))
            return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"busy\"}");
        if (sd::formatting() || catalog::uploading())  // an upload may be swapping stars.bin (a build steps aside)
            return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"busy\"}");
        if (camera && !cam::ready())
            return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"nocam\"}");
        if (!sd::mounted())
            return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"nocard\"}");
        // The stat waits behind session frame writes: only when no session runs (the task reports it otherwise).
        if (!session::busy() && !catalogPresent())
            return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"nocatalog\"}");
        // Loose totals (core/MemBudget): the catalog stars at their cap and one DMA block, and the RAW exposure's PSRAM
        // from the live view; PSRAM unchecked while a catalog build runs (it steps aside: mem::refusal).
        if (mem::refusal("solve", memNeedCatalog(static_cast<uint32_t>(sizeof(CatStar) * cfg::kSolveMaxCatStars))) ||
            (camera && mem::refusal("solve exposure", memNeedRaw(kMemBinned))))
            return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"lowmem\"}");
    }
    if (!queue(j))
        return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"busy\"}");
    return http::sendJson(req, "202 Accepted", "{\"ok\":true}");
}
}  // namespace bridge::solve
