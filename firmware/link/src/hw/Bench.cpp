#include "net/Log.hpp"
#include "hw/Bench.hpp"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/idf_additions.h>
#include <freertos/task.h>

#include <cstdio>
#include <cstring>

#include "core/Guide.hpp"
#include "core/Nights.hpp"
#include "core/Session.hpp"
#include "hw/Cam.hpp"
#include "hw/Darks.hpp"
#include "hw/Sd.hpp"
#include "hw/Session.hpp"
#include "hw/Solve.hpp"
#include "net/Http.hpp"
#include "net/NetView.hpp"
#include "net/Sntp.hpp"

namespace bridge::bench
{
namespace
{
constexpr uint32_t kStack      = 4096;  // PSRAM: the task never touches flash (the card through sd::job)
constexpr int kBusyTries       = 40;    // 40 x 500 ms, as hw/Darks: the live view coming back after a stack
constexpr size_t kMaxBody      = 512;   // the result body's cap (design "Results")
constexpr uint32_t kXuFreshMs  = 5000;  // the start needs an :XU# poll this recent showing Tracking
constexpr int kRunsMax         = kBenchPairsMax + 1;  // a short test's repeat adds one

enum class State : uint8_t
{
    Idle,
    Checking,
    Shooting,
    Done,
    Failed,
};
const char *stateName(State s)
{
    switch (s)
    {
    case State::Idle: return "idle";
    case State::Checking: return "checking";
    case State::Shooting: return "shooting";
    case State::Done: return "done";
    case State::Failed: return "failed";
    }
    return "idle";
}

portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
State state      = State::Idle;
BenchReq want{};         // the start's (httpd -> task)
uint32_t runUtc  = 0;    // the start's phone UTC (0: none) at millis() runMs
uint32_t runMs   = 0;
uint32_t runIv   = 0;    // solve::interventions at the start
uint8_t tryN = 1, pairNow = 0, pairs = 1;
char ids[kRunsMax][nights::kLeafMax];
int nIds          = 0;
BenchEnd endNow   = BenchEnd::Run;
const char *error = nullptr;
char missing[48]  = "";

const char *refusal(session::StartResult r)
{
    switch (r)
    {
    case session::StartResult::Ok: return nullptr;
    case session::StartResult::Busy: return "busy";
    case session::StartResult::NoCam: return "nocam";
    case session::StartResult::NoCard: return sd::cardError();
    case session::StartResult::Space: return "space";
    case session::StartResult::LowMem: return "lowmem";
    case session::StartResult::Full: return "full";
    }
    return "busy";
}

// The mount after the start: core/Bench benchTrackingLost on the loop's last :XU# reply (only one that came after
// `since`; the one :XU# sender rule) and the interventions count.
bool trackingLost(uint32_t since, uint32_t iv)
{
    const netview::Mount m = netview::readMount();
    const bool fresh       = m.xuMs && static_cast<int32_t>(m.xuMs - since) > 0;
    const XuMount x        = fresh ? guideXuMount(m.xu, std::strlen(m.xu)) : XuMount::Unknown;
    return benchTrackingLost(x != XuMount::Unknown, x == XuMount::Tracking, solve::interventions() != iv);
}

// A run's text: the last `bench:` line read (the card is untrusted: parseBenchLine checks every value), then either a
// new end line (`end` set) or, for a result, the line `text` after the end check. status: 200, 404 (no text or no
// line), 409 (end=run or retried: refused), 500 (the append failed).
struct TextJob
{
    const char *path;
    bool setEnd;
    BenchEnd end;
    const char *text;  // the result line
    int status = 500;
    const char *why = "card";
};
bool textJob(void *p)
{
    auto *j = static_cast<TextJob *>(p);
    static char line[320];  // the SD task only (off its stack)
    BenchInfo b;
    bool found = false;
    FILE *f    = std::fopen(j->path, "r");
    if (f)
    {
        while (std::fgets(line, sizeof(line), f))
            found = parseBenchLine(line, b) || found;  // the last valid one wins
        std::fclose(f);
    }
    if (!found)
    {
        j->status = 404;
        j->why    = "norun";
        return true;
    }
    if (!j->setEnd && (b.end == BenchEnd::Run || b.end == BenchEnd::Retried))
    {
        j->status = 409;
        j->why    = b.end == BenchEnd::Run ? "running" : "retried";
        return true;
    }
    if (j->setEnd)
    {
        b.end = j->end;
        if (!benchLine(b, line, sizeof(line)))
            return false;
    }
    const char *out = j->setEnd ? line : j->text;
    f               = std::fopen(j->path, "a");
    const size_t n  = std::strlen(out);
    const bool ok   = f && std::fwrite(out, 1, n, f) == n;
    if (f && std::fclose(f) != 0)
        return false;
    if (!ok)
        return false;
    j->status = 200;
    return true;
}

bool textPath(const char *dir, const char *id, char *out, size_t cap)
{
    char name[nights::kLeafMax + 8];
    if (!nights::runFile(nights::RunFile::Text, id, 0, name, sizeof(name)))
        return false;
    const int n = std::snprintf(out, cap, "/sd/%s/%s", dir, name);
    return n > 0 && static_cast<size_t>(n) < cap;
}

void writeEnd(const session::LastRun &r, BenchEnd end)
{
    char path[nights::kRunDirMax + nights::kLeafMax + 16];
    TextJob j{path, true, end, nullptr};
    if (!r.id[0] || !textPath(r.dir, r.id, path, sizeof(path)) || !sd::job(textJob, &j) || j.status != 200)
        blog::printf("bench: %s: end=%s not written (%s)\n", r.id, benchEndName(end), j.why);
}

void finish(State s, BenchEnd end, const char *err)
{
    portENTER_CRITICAL(&lock);
    state  = s;
    endNow = end;
    error  = err;
    portEXIT_CRITICAL(&lock);
    blog::printf("bench: %s, end=%s%s%s\n", stateName(s), benchEndName(end), err ? ", " : "", err ? err : "");
    session::holdEnd();
}

// The camera is held (session::holdBegin by the handler). Every exit ends it (finish).
void doRun()
{
    // The big locals are static (this task only, one batch at a time): the task's stack is 4 KB of PSRAM, and
    // session::start, blog::printf and the tracking watch need most of it (finish logs the high-water mark).
    static BenchReq q;
    portENTER_CRITICAL(&lock);
    q                    = want;
    const uint32_t since = runMs, iv = runIv;
    portEXIT_CRITICAL(&lock);
    const BenchPair *bp = nullptr;
    const int n         = benchPairs(q.test, bp);
    // The masters, as each session would pick them, before any exposure (user ruling 1: refused, the page offers darks).
    static char miss[sizeof(missing)];  // this task only
    miss[0] = '\0';
    for (int i = 0; i < n; ++i)
        if (!session::masterFor(bp[i].exp, bp[i].gain))
        {
            const size_t k = std::strlen(miss);
            std::snprintf(miss + k, sizeof(miss) - k, "%s%gx%d", k ? "," : "", bp[i].exp, bp[i].gain);
        }
    if (miss[0])
    {
        portENTER_CRITICAL(&lock);
        std::memcpy(missing, miss, sizeof(missing));
        portEXIT_CRITICAL(&lock);
        finish(State::Failed, BenchEnd::Error, "nodark");
        return;
    }
    if (!session::roomFor(n * kBenchCount))
    {
        finish(State::Failed, BenchEnd::Error, "space");
        return;
    }
    portENTER_CRITICAL(&lock);
    state = State::Shooting;
    portEXIT_CRITICAL(&lock);
    nights::Site site{};    // the batch's night: its first run's site and start, so it never splits in two
    uint32_t nightUtc = 0;
    BenchEnd end      = BenchEnd::Ok;
    const char *err   = nullptr;
    uint8_t tryN1     = 1;
    static session::LastRun pending, last;  // pending: a short test's first run, waiting for its repeat's end
    pending         = session::LastRun{};
    bool hasPending = false;
    for (int k = 0; k < n;)
    {
        if (session::holdCancelled())
        {
            end = BenchEnd::Cancel;
            break;
        }
        if (trackingLost(since, iv))
        {
            end = BenchEnd::Tracking;
            break;
        }
        session::holdAt(k + 1, n, bp[k].gain);
        portENTER_CRITICAL(&lock);
        tryN    = tryN1;
        pairNow = static_cast<uint8_t>(k + 1);
        portEXIT_CRITICAL(&lock);
        char id[nights::kLeafMax] = "";
        session::StartResult r    = session::StartResult::Busy;
        bool lost                 = false;
        for (int tries = 0; tries < kBusyTries; ++tries)
        {
            SessionStart s{};
            s.exp   = bp[k].exp;
            s.count = kBenchCount;
            s.gain  = bp[k].gain;
            s.mode  = SessionMode::Preset;
            std::snprintf(s.target, sizeof(s.target), "%s", kBenchTarget);
            s.tzMin          = q.tzMin;
            s.bench          = true;
            s.loc            = q.loc;  // always 0..3: hw/Session writes the bench: line only then
            s.benchAt.test   = q.test;
            s.benchAt.tryN   = tryN1;
            s.benchAt.pair   = static_cast<uint8_t>(k + 1);
            s.benchAt.n      = static_cast<uint8_t>(n);
            if (runUtc)  // the phone's time at the start, carried on: each run's folder gets its own UTC start
                nights::compactOf(runUtc + (millis() - runMs) / 1000, s.time, sizeof(s.time));
            else if (sntp::utcMs() > 0)
                nights::compactOf(static_cast<uint32_t>(sntp::utcMs() / 1000), s.time, sizeof(s.time));
            if (!nightUtc)
            {
                site     = netview::readSite();
                nightUtc = nights::phoneUtc(s.time);  // 0 with no clock: NODATE anyway
            }
            s.site     = site;
            s.nightUtc = nightUtc;
            r          = session::start(s, true, id, sizeof(id));
            if ((r != session::StartResult::Busy && r != session::StartResult::LowMem &&
                 r != session::StartResult::NoCam) ||
                session::holdCancelled() || (lost = trackingLost(since, iv)))
                break;
            vTaskDelay(pdMS_TO_TICKS(500));
        }
        if (r != session::StartResult::Ok)
        {
            end = session::holdCancelled() ? BenchEnd::Cancel : lost ? BenchEnd::Tracking : BenchEnd::Error;
            err = end == BenchEnd::Error ? refusal(r) : nullptr;
            break;
        }
        portENTER_CRITICAL(&lock);
        if (nIds < kRunsMax)
            std::memcpy(ids[nIds++], id, sizeof(id));
        portEXIT_CRITICAL(&lock);
        blog::printf("bench: pair %d of %d, try %u: %g s x%d as %s\n", k + 1, n, tryN1, bp[k].exp, bp[k].gain, id);
        if (session::holdCancelled() && session::imaging())
            session::stop(true, "cancel");  // a Cancel that came before this run was queued
        lost = false;
        while (session::pairBusy())
        {
            if (!lost && trackingLost(since, iv))
            {
                lost = true;
                if (session::imaging())  // still exposing: stop with the frames so far stacked (never a stack's cancel)
                    session::stop(true, "tracking");
            }
            vTaskDelay(pdMS_TO_TICKS(250));
        }
        const char *e = nullptr;
        const bool ok = session::lastDone(&e);
        const BenchEnd runEnd = benchRunEnd(lost, session::holdCancelled(), ok);
        last = session::LastRun{};
        session::lastRun(last);
        portENTER_CRITICAL(&lock);
        if (nIds > 0)  // the folder as made (a clash suffix)
            std::memcpy(ids[nIds - 1], last.id, sizeof(last.id));
        portEXIT_CRITICAL(&lock);
        if (benchRepeat(q.test, tryN1, runEnd, last.skyErr))
        {
            blog::printf("bench: %s: too few stars for a zero point, shot once more\n", last.id);
            pending    = last;
            hasPending = true;
            tryN1      = 2;
            portENTER_CRITICAL(&lock);
            --nIds;  // the repeat's run replaces it in the list
            portEXIT_CRITICAL(&lock);
            continue;
        }
        if (hasPending)  // the repeat ended: only a whole repeat replaces the first run, else the first run stays the result
        {
            writeEnd(pending, benchFirstTryEnd(runEnd));
            portENTER_CRITICAL(&lock);
            if (runEnd != BenchEnd::Ok && nIds < kRunsMax)
                std::memcpy(ids[nIds++], pending.id, sizeof(pending.id));
            portEXIT_CRITICAL(&lock);
            hasPending = false;
        }
        writeEnd(last, runEnd);
        if (runEnd != BenchEnd::Ok)
        {
            end = runEnd;
            err = runEnd == BenchEnd::Error ? e : nullptr;
            break;
        }
        ++k;
    }
    if (hasPending)  // the batch ended before the repeat started (or it was refused): the first run is the result
    {
        writeEnd(pending, BenchEnd::Ok);
        portENTER_CRITICAL(&lock);
        if (nIds < kRunsMax)
            std::memcpy(ids[nIds++], pending.id, sizeof(pending.id));
        portEXIT_CRITICAL(&lock);
    }
    finish(end == BenchEnd::Error ? State::Failed : State::Done, end, err);
}

// As hw/Darks: a task with a PSRAM stack is deleted by another task; this one suspends itself at its end and the next
// start deletes it.
TaskHandle_t runH = nullptr;  // httpd task only

void runTask(void *)
{
    doRun();
    // The 4 KB PSRAM stack's margin (bench step: read it in the log after a test).
    blog::printf("bench: stack %u bytes never used\n", static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
    vTaskSuspend(nullptr);
}

bool spawnRun()
{
    if (runH)
    {
        for (int i = 0; i < 50 && eTaskGetState(runH) != eSuspended; ++i)
            vTaskDelay(2);
        if (eTaskGetState(runH) != eSuspended)
            return false;
        vTaskDeleteWithCaps(runH);
        runH = nullptr;
    }
    return xTaskCreatePinnedToCoreWithCaps(runTask, "benchrun", kStack, nullptr, tskIDLE_PRIORITY + 1, &runH, 0,
                                           MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) == pdPASS;
}

// The mount points at NPS1 and tracks (the last :XU# poll, recent).
bool pointed()
{
    LastFix f;
    solve::lastFix(f);
    const netview::Mount m = netview::readMount();
    const bool tracking    = m.xuMs && millis() - m.xuMs < kXuFreshMs &&
                          guideXuMount(m.xu, std::strlen(m.xu)) == XuMount::Tracking;
    RaDec tgt{};
    const bool tgtOk = m.xuMs && xuTarget(m.xu, std::strlen(m.xu), tgt);
    return tracking && benchPointed(f) && !benchTargetMoved(f, tgtOk, tgt);
}

esp_err_t postStart(httpd_req_t *req, const BenchReq &q)
{
    // No session::busy() here: holdBegin below decides, as hw/Darks does (it takes the hold over the finder's automatic
    // guide loop; the first run's start then waits for that loop's end through its Busy retries).
    if (running() || darks::running() || solve::busy())
        return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"busy\"}");
    if (!pointed())
        return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"notpointed\"}");
    if (!cam::readySoon())
        return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"nocam\"}");
    if (!sd::writable())
        return http::sendJson(req, "503 Service Unavailable", sd::cardErrorJson());
    if (!session::holdBegin())
        return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"busy\"}");
    const BenchPair *bp = nullptr;
    const int n         = benchPairs(q.test, bp);
    session::holdAt(0, n, bp[0].gain);
    portENTER_CRITICAL(&lock);
    want       = q;
    runUtc     = nights::phoneUtc(q.time);
    runMs      = millis();
    state      = State::Checking;
    tryN       = 1;
    pairNow    = 0;
    pairs      = static_cast<uint8_t>(n);
    nIds       = 0;
    endNow     = BenchEnd::Run;
    error      = nullptr;
    missing[0] = '\0';
    portEXIT_CRITICAL(&lock);
    runIv = solve::interventions();  // the batch counts client moves and STOPs from here
    if (!spawnRun())
    {
        portENTER_CRITICAL(&lock);
        state = State::Idle;
        portEXIT_CRITICAL(&lock);
        session::holdEnd();
        return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"lowmem\"}");
    }
    blog::printf("bench: %s test started, location %s\n", benchTestName(q.test), opticsLocName(q.loc));
    return http::sendJson(req, "202 Accepted", "{\"ok\":true}");
}

// Results waiting for the card (the httpd task never waits on it: a STOP must not queue behind card work). A short task
// of its own takes them oldest first, each through one sd::job, and ends with the queue empty (`saving` false under the
// lock, so a result added later starts a new one).
constexpr int kResults = 4;
struct Result
{
    char path[nights::kRunDirMax + nights::kLeafMax + 16];
    char line[320];  // benchResultLine's 12 keys at worst ~280
};
Result results[kResults];  // lock
int nResults = 0;
bool saving  = false;

void saveTask(void *)
{
    static Result r;  // this task only (one at a time)
    for (;;)
    {
        portENTER_CRITICAL(&lock);
        const bool got = nResults > 0;
        if (got)
        {
            r = results[0];
            for (int i = 1; i < nResults; ++i)
                results[i - 1] = results[i];
            --nResults;
        }
        else
            saving = false;
        portEXIT_CRITICAL(&lock);
        if (!got)
            break;
        TextJob j{r.path, false, BenchEnd::Run, r.line};
        const bool ran = sd::job(textJob, &j);
        blog::printf("bench: result for %s: %s\n", r.path, ran && j.status == 200 ? "saved" : ran ? j.why : "card");
    }
    vTaskDelete(nullptr);
}

esp_err_t postResult(httpd_req_t *req, const BenchReq &q)
{
    if (!sd::writable())
        return http::sendJson(req, "503 Service Unavailable", sd::cardErrorJson());
    static Result r;  // httpd task only
    char dir[nights::kRunDirMax];
    if (!nights::runDir(q.night, nights::Group::Sessions, q.id, dir, sizeof(dir)) ||
        !textPath(dir, q.id, r.path, sizeof(r.path)) || !benchResultLine(q.meas, r.line, sizeof(r.line)))
        return http::sendJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"invalid\"}");
    portENTER_CRITICAL(&lock);
    const bool room  = nResults < kResults;
    const bool start = room && !saving;
    if (room)
    {
        results[nResults++] = r;
        saving              = true;
    }
    portEXIT_CRITICAL(&lock);
    if (!room)
        return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"busy\"}");
    if (start && xTaskCreatePinnedToCore(saveTask, "benchres", 4096, nullptr, tskIDLE_PRIORITY + 1, nullptr, 0) != pdPASS)
    {
        portENTER_CRITICAL(&lock);
        --nResults;  // nothing else can have queued meanwhile: the httpd task is the only adder
        saving = false;
        portEXIT_CRITICAL(&lock);
        return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"lowmem\"}");
    }
    return http::sendJson(req, "202 Accepted", "{\"ok\":true,\"queued\":true}");
}
}  // namespace

bool running()
{
    portENTER_CRITICAL(&lock);
    const bool r = state == State::Checking || state == State::Shooting;
    portEXIT_CRITICAL(&lock);
    return r;
}

esp_err_t getBench(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return http::sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"host\"}");
    char idsCopy[kRunsMax][nights::kLeafMax], miss[sizeof(missing)];
    const char *list[kRunsMax];
    BenchStatus s;
    portENTER_CRITICAL(&lock);
    s.state     = stateName(state);
    s.test      = want.test;
    s.tryN      = tryN;
    s.pair      = pairNow;
    s.n         = pairs;
    s.nSessions = nIds;
    s.end       = endNow;
    s.err       = error;
    std::memcpy(idsCopy, ids, sizeof(idsCopy));
    std::memcpy(miss, missing, sizeof(miss));
    portEXIT_CRITICAL(&lock);
    for (int i = 0; i < s.nSessions; ++i)
        list[i] = idsCopy[i];
    s.sessions = list;
    s.missing  = miss;
    char body[640];
    return http::sendBody(req, benchStatusJson(s, body, sizeof(body)) ? "200 OK" : nullptr, body);
}

esp_err_t postBench(httpd_req_t *req)
{
    char body[kMaxBody + 1];
    const int got = http::readPost(req, body, kMaxBody);  // over 512 B: 400 size; a watcher: 409 notprime
    if (got < 0)
        return ESP_FAIL;
    body[got] = '\0';
    BenchReq q{};
    switch (benchPostVerdict(body, static_cast<size_t>(got), q))
    {
    case BenchPost::Start: return postStart(req, q);
    case BenchPost::Result: return postResult(req, q);
    case BenchPost::BadRequest: break;
    }
    return http::sendJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"invalid\"}");
}
}  // namespace bridge::bench
