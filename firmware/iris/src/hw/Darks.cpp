#include "net/Log.hpp"
#include "hw/Darks.hpp"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/idf_additions.h>
#include <freertos/task.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "IrisConfig.hpp"
#include "core/Session.hpp"
#include "hw/Cam.hpp"
#include "hw/CamTemp.hpp"
#include "hw/Mem.hpp"
#include "hw/Sd.hpp"
#include "hw/Session.hpp"
#include "net/Http.hpp"
#include "net/NetView.hpp"
#include "net/Sntp.hpp"

namespace iris::darks
{
namespace
{
constexpr const char *kPairsKey  = "darkpairs2";
constexpr const char *kFramesKey = "darkfrm2";
constexpr uint32_t kStack        = 4096;  // the run's PSRAM stack; the check and save tasks (on demand) take it from internal RAM
constexpr int kBusyTries         = 40;    // 40 x 500 ms: autofocus holding the camera between two pairs, or the live
                                          // view still coming back after the last pair's stack (nocam, lowmem)
constexpr size_t kMaxBody        = 384;

enum class Run : uint8_t
{
    Idle,
    Running,
    Done,
    Stopped,
    Failed,
};

portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
DarkPlan plan{};          // lock
Run run          = Run::Idle;
int todo         = 0;
int made         = 0;
int skipped      = 0;
const char *error = nullptr;
DarkChecks checks;       // lock: each phone's check and its answer (core/Darks)
bool checking    = false;  // a check task exists (it takes every waiting check before it ends)
char chkHave[kDarkPairsMax + 1] = "";  // darkHaveText of the last whole-list check ("" after a list change: check again)
uint32_t planGen = 0;                    // counts pair list changes (a mark set from an older copy of the plan is dropped)
// httpd -> task
bool wantRun     = false;
bool saving      = false;  // a save task exists
bool dirty       = false;  // the plan changed since it copied it
bool hasOnly     = false;  // the run is for `only`, not the plan
bool runBench    = false;  // the run is for the sky test's pairs (`benchOf`), not the plan (m21)
BenchTest benchOf = BenchTest::Short;
uint32_t runUtc  = 0;      // the start's phone UTC (0 = none: Iris's clock, else NODATE) at millis() runMs
uint32_t runMs   = 0;
DarkPair only{};

const char *stateName(Run r)
{
    switch (r)
    {
    case Run::Idle: return "idle";
    case Run::Running: return "running";
    case Run::Done: return "done";
    case Run::Stopped: return "stopped";
    case Run::Failed: return "failed";
    }
    return "idle";
}

struct HaveCtx
{
    const char *name;
    bool found;
};

char (&statHdr)[2880] = mem::psramArray<char, 2880>();  // SD task only (off its 10 KB stack)

bool statJob(void *p)
{
    auto *c = static_cast<HaveCtx *>(p);
    char path[96];
    std::snprintf(path, sizeof(path), "/sd/OAC/DARKS/%s", c->name);
    struct stat st{};
    const bool there = stat(path, &st) == 0;
    const int err    = there ? 0 : errno;  // not ENOENT: a card error, the master may be there (core/Darks masterHave)
    bool current     = false;
    if (there && st.st_size > 0)  // a master made before the exposure fix counts as missing (darkCurrent)
    {
        const int fd = open(path, O_RDONLY);
        const ssize_t n = fd >= 0 ? read(fd, statHdr, sizeof(statHdr)) : 0;
        if (fd >= 0)
            close(fd);
        current = n > 0 && darkCurrent(statHdr, static_cast<size_t>(n));
    }
    c->found = masterHave(err, there ? static_cast<long>(st.st_size) : -1, current);
    return true;
}

bool haveMaster(void *, const char *name)
{
    HaveCtx c{name, false};
    sd::job(statJob, &c);
    return c.found;
}

// The step a check or a batch makes, read at its start (hw/CamTemp; the sensor Off: notemp): only its master counts.
void batchKey(char *key, size_t cap)
{
    const camtemp::Reading r = camtemp::read();
    tempKey(r.have, r.celsius, key, cap);
}

// The plan, only the pair the request names (the page's modal for one light session's exposure and gain), or the sky
// test's pairs (core/Darks darkPlanOf). True: the whole plan (its "have" marks may change).
bool planOf(DarkPlan &out, bool one, const DarkPair &pair, bool bench, BenchTest test)
{
    DarkPlan list;
    portENTER_CRITICAL(&lock);
    list = plan;
    portEXIT_CRITICAL(&lock);
    return darkPlanOf(list, one, pair, bench, test, out);
}

void check(const DarkCheckReq &r)
{
    static DarkPlan p;  // this task only
    const bool whole = planOf(p, r.hasPair, r.pair, r.hasBench, r.bench);
    uint8_t idx[kDarkPairsMax];
    char key[12];
    batchKey(key, sizeof(key));
    const int n = darkTodo(p, key, haveMaster, nullptr, idx);
    char have[kDarkPairsMax + 1];
    if (!darkHaveText(p, idx, n, have, sizeof(have)))
        have[0] = '\0';
    const uint32_t secs = darkRunSeconds(p, idx, n);
    portENTER_CRITICAL(&lock);
    if (whole)  // the marks are the whole list's; a one-pair or sky test check leaves them
        std::memcpy(chkHave, have, sizeof(chkHave));
    checks.answer(DarkCheckAns{r.seq, n, p.n - n, secs});
    portEXIT_CRITICAL(&lock);
}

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

// The camera is held (session::holdBegin by the handler). Ends it, whatever happens.
void doRun()
{
    static DarkPlan p;  // this task only
    portENTER_CRITICAL(&lock);
    const bool one      = hasOnly;
    const DarkPair pair = only;
    const bool bench    = runBench;
    const BenchTest t   = benchOf;
    portEXIT_CRITICAL(&lock);
    planOf(p, one, pair, bench, t);
    uint8_t idx[kDarkPairsMax];
    portENTER_CRITICAL(&lock);
    wantRun = false;
    portEXIT_CRITICAL(&lock);
    char key[12];
    batchKey(key, sizeof(key));
    const int n = darkTodo(p, key, haveMaster, nullptr, idx);
    portENTER_CRITICAL(&lock);
    todo    = n;
    made    = 0;
    skipped = p.n - n;
    portEXIT_CRITICAL(&lock);
    Run end           = Run::Done;
    const char *err   = nullptr;
    if (n > 0 && !session::roomFor(n * p.frames))
    {
        end = Run::Failed;
        err = "space";
    }
    blog::printf("darks: %d pair(s) to make, %d skipped (master dark there), %d frames each, step %s\n", n, p.n - n,
                 p.frames, key);
    nights::Site site{};    // the batch's night: its first pair's site and start, so it never splits in two
    uint32_t nightUtc = 0;  // 0 until the first pair starts
    for (int k = 0; end == Run::Done && k < n; ++k)
    {
        if (session::holdCancelled())
        {
            end = Run::Stopped;
            break;
        }
        const DarkPair &pr = p.pair[idx[k]];
        session::holdAt(k + 1, n, pr.gain);
        char id[nights::kLeafMax];
        session::StartResult r = session::StartResult::Busy;
        for (int tries = 0; tries < kBusyTries; ++tries)
        {
            SessionStart s = darkStart(pr, p.frames);
            portENTER_CRITICAL(&lock);
            const uint32_t utc0 = runUtc, ms0 = runMs;
            portEXIT_CRITICAL(&lock);
            if (utc0)  // the phone's time at the start, carried on: each pair's folder gets its own UTC start
                nights::compactOf(utc0 + (millis() - ms0) / 1000, s.time, sizeof(s.time));
            else if (sntp::utcMs() > 0)  // Iris's clock (what session::start would take)
                nights::compactOf(static_cast<uint32_t>(sntp::utcMs() / 1000), s.time, sizeof(s.time));
            if (!nightUtc)
            {
                site     = netview::readSite();
                nightUtc = nights::phoneUtc(s.time);  // 0 with no clock: NODATE anyway
            }
            s.site     = site;
            s.nightUtc = nightUtc;
            r = session::start(s, true, id, sizeof(id));
            if ((r != session::StartResult::Busy && r != session::StartResult::LowMem && r != session::StartResult::NoCam) ||
                session::holdCancelled())
                break;
            vTaskDelay(pdMS_TO_TICKS(500));
        }
        if (r != session::StartResult::Ok)
        {
            end = session::holdCancelled() ? Run::Stopped : Run::Failed;
            err = end == Run::Failed ? refusal(r) : nullptr;
            break;
        }
        // Started: a Cancel that came meanwhile is carried out by the wait below.
        blog::printf("darks: pair %d of %d: %.4g s x%d as %s\n", k + 1, n, pr.exp, pr.gain, id);
        while (session::pairBusy())
        {
            if (session::holdCancelled())
                session::stop(false, "cancel");  // a Cancel that came before this pair was queued
            vTaskDelay(pdMS_TO_TICKS(250));
        }
        if (session::holdCancelled())
        {
            end = Run::Stopped;
            break;
        }
        const char *e = nullptr;
        if (!session::lastDone(&e))
        {
            end = Run::Failed;
            err = e;
            break;
        }
        portENTER_CRITICAL(&lock);
        ++made;
        portEXIT_CRITICAL(&lock);
    }
    blog::printf("darks: %s, %d of %d made%s%s\n", stateName(end), made, n, err ? ": " : "", err ? err : "");
    portENTER_CRITICAL(&lock);
    run   = end;
    error = err;
    portEXIT_CRITICAL(&lock);
    session::holdEnd();
}

// The run never writes flash or NVS (the SD task does the card work, the save task the NVS write), so its stack is in
// PSRAM and internal RAM is untouched at run start. A task with a PSRAM stack is deleted by another task
// (vTaskDeleteWithCaps): this one suspends itself at its end and the next start deletes it.
TaskHandle_t runH = nullptr;  // httpd task only (the handlers run one at a time)

void runTask(void *)
{
    doRun();
    vTaskSuspend(nullptr);
}

// Every waiting check, oldest first; `checking` ends under the lock with the queue empty, so a check added later starts
// a new task.
void checkTask(void *)
{
    for (;;)
    {
        DarkCheckReq r{};
        portENTER_CRITICAL(&lock);
        const bool got = checks.take(r);
        if (!got)
            checking = false;
        portEXIT_CRITICAL(&lock);
        if (!got)
            break;
        check(r);
    }
    vTaskDelete(nullptr);
}

// NVS writes stall the flash for a few ms: a short task of its own, again while the plan changed meanwhile.
void saveTask(void *)
{
    static char text[kDarkPairsTextMax];  // one save task at a time
    for (;;)
    {
        DarkPlan p;
        portENTER_CRITICAL(&lock);
        dirty = false;
        p     = plan;
        portEXIT_CRITICAL(&lock);
        Preferences prefs;
        if (darkPairsText(p, text, sizeof(text)) && prefs.begin(cfg::kNvsNamespace, false))
        {
            prefs.putString(kPairsKey, text);
            prefs.putUChar(kFramesKey, static_cast<uint8_t>(p.frames));
            prefs.end();
        }
        portENTER_CRITICAL(&lock);
        const bool again = dirty;
        if (!again)
            saving = false;
        portEXIT_CRITICAL(&lock);
        if (!again)
            break;
    }
    vTaskDelete(nullptr);
}

bool spawn(void (*fn)(void *), const char *name)
{
    return xTaskCreatePinnedToCore(fn, name, kStack, nullptr, tskIDLE_PRIORITY + 1, nullptr, 0) == pdPASS;
}

bool spawnRun()
{
    if (runH)
    {
        for (int i = 0; i < 50 && eTaskGetState(runH) != eSuspended; ++i)
            vTaskDelay(2);
        if (eTaskGetState(runH) != eSuspended)
            return false;  // the last run has not let go yet (not seen in practice): refuse this start
        vTaskDeleteWithCaps(runH);
        runH = nullptr;
    }
    return xTaskCreatePinnedToCoreWithCaps(runTask, "darkrun", kStack, nullptr, tskIDLE_PRIORITY + 1, &runH, 0,
                                           MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) == pdPASS;
}

// False: no memory for the save task (the plan is not stored this time).
bool saveSoon()
{
    portENTER_CRITICAL(&lock);
    dirty            = true;
    const bool start = !saving;
    saving           = true;
    portEXIT_CRITICAL(&lock);
    if (start && !spawn(saveTask, "darksave"))
    {
        portENTER_CRITICAL(&lock);
        saving = false;
        portEXIT_CRITICAL(&lock);
        return false;
    }
    return true;
}

// `chk`: the check whose answer "chk" carries (0: the newest; one not answered yet, or no longer kept: the newest too,
// so the page sees another seq and asks again).
const char *statusBody(char *out, size_t cap, char *pairs, size_t pairsCap, uint32_t chk = 0)
{
    DarksStatus s{};
    DarkPlan p;
    portENTER_CRITICAL(&lock);
    p         = plan;
    s.state   = stateName(run);
    s.todo    = todo;
    s.made    = made;
    s.skipped = skipped;
    s.error   = run == Run::Failed ? error : nullptr;
    const DarkCheckAns *a = checks.find(chk);
    if (!a)
        a = checks.find(0);
    if (a)
    {
        s.chkSeq  = a->seq;
        s.chkTodo = a->todo;
        s.chkSkip = a->skip;
        s.chkSecs = a->secs;
    }
    char have[sizeof(chkHave)];
    std::memcpy(have, chkHave, sizeof(have));
    portEXIT_CRITICAL(&lock);
    s.chkHave = have;
    if (!darkPairsText(p, pairs, pairsCap))
        return nullptr;
    s.pairs  = pairs;
    s.frames = p.frames;
    return darksStatusJson(s, out, cap) ? "200 OK" : nullptr;
}

esp_err_t replyStatus(httpd_req_t *req, uint32_t chk = 0)
{
    char pairs[kDarkPairsTextMax], body[kDarksJsonMax];
    return http::sendBody(req, statusBody(body, sizeof(body), pairs, sizeof(pairs), chk), body);
}
}  // namespace

bool begin()
{
    DarkPlan p;
    darkPlanDefault(p);
    Preferences prefs;
    if (prefs.begin(cfg::kNvsNamespace, true))
    {
        char text[kDarkPairsTextMax] = "";
        DarkPlan stored              = p;
        if (prefs.getString(kPairsKey, text, sizeof(text)) > 0 && darkPairsParse(text, stored, true))
            p = stored;
        const int f = prefs.getUChar(kFramesKey, 0);
        if (f >= 1 && f <= kDarkFramesMax)
            p.frames = f;
        prefs.end();
    }
    portENTER_CRITICAL(&lock);
    plan = p;
    portEXIT_CRITICAL(&lock);
    return true;
}

bool listed(double exp, int gain)
{
    DarkPlan p;  // copied under the lock, searched outside it (snprintf with interrupts off: no)
    portENTER_CRITICAL(&lock);
    p = plan;
    portEXIT_CRITICAL(&lock);
    return darkPlanHas(p, exp, gain);
}

void presets(DarkPlan &out)
{
    portENTER_CRITICAL(&lock);
    out = plan;
    portEXIT_CRITICAL(&lock);
}

void masterMade(double exposure, int gain)
{
    static DarkPlan p;  // the stack task only
    portENTER_CRITICAL(&lock);
    p                  = plan;
    const uint32_t gen = planGen;
    portEXIT_CRITICAL(&lock);
    const int i = darkPlanIndex(p, exposure, gain);
    if (i < 0)
        return;
    portENTER_CRITICAL(&lock);
    if (gen == planGen && chkHave[0] && static_cast<size_t>(i) < std::strlen(chkHave))
        chkHave[i] = '1';
    portEXIT_CRITICAL(&lock);
}

bool running()
{
    portENTER_CRITICAL(&lock);
    const bool r = run == Run::Running;
    portEXIT_CRITICAL(&lock);
    return r;
}

esp_err_t getDarks(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return http::sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"host\"}");
    char query[32], v[12];
    uint32_t chk = 0;  // ?chk=<seq>: that check's answer (a value that is not a number reads as the newest)
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK &&
        httpd_query_key_value(query, "chk", v, sizeof(v)) == ESP_OK)
        chk = static_cast<uint32_t>(std::strtoul(v, nullptr, 10));
    return replyStatus(req, chk);
}

esp_err_t postDarks(httpd_req_t *req)
{
    char body[kMaxBody];
    const int got = http::readPost(req, body, sizeof(body));
    if (got < 0)
        return ESP_FAIL;
    DarksReq q{};
    const DarksPost verdict = darksPostVerdict(body, static_cast<size_t>(got), q);
    if (verdict == DarksPost::BadRequest)
        return http::sendJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"invalid\"}");
    if (verdict == DarksPost::Stop)
    {
        if (running())
            session::stop(false, "cancel");  // ends the pair that runs and, through the hold, the run
        return http::sendJson(req, "200 OK", "{\"ok\":true}");
    }
    portENTER_CRITICAL(&lock);
    const bool running = run == Run::Running || wantRun, waiting = checking;  // `checking`: checks still to answer
    portEXIT_CRITICAL(&lock);
    if (running || (verdict != DarksPost::Check && waiting))
        return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"busy\"}");
    static const char *kNoMem = "{\"ok\":false,\"error\":\"lowmem\"}";
    if (verdict == DarksPost::Set)
    {
        DarkPlan p, before;
        portENTER_CRITICAL(&lock);
        p      = plan;
        before = plan;
        portEXIT_CRITICAL(&lock);
        if (q.hasPairs)
            darkPairsParse(q.pairs, p);  // checked by the verdict
        if (q.frames)
            p.frames = q.frames;
        portENTER_CRITICAL(&lock);
        plan = p;
        portEXIT_CRITICAL(&lock);
        if (!saveSoon())
        {
            portENTER_CRITICAL(&lock);
            plan = before;
            portEXIT_CRITICAL(&lock);
            return http::sendJson(req, "503 Service Unavailable", kNoMem);
        }
        char was[kDarkPairsTextMax], now[kDarkPairsTextMax];
        if (!darkPairsText(before, was, sizeof(was)) || !darkPairsText(p, now, sizeof(now)) || std::strcmp(was, now) != 0)
        {
            portENTER_CRITICAL(&lock);
            chkHave[0] = '\0';  // marks for the old pair list: the page checks the new one (a frames change keeps them)
            ++planGen;
            portEXIT_CRITICAL(&lock);
        }
        return replyStatus(req);
    }
    if (verdict == DarksPost::Check)  // queued behind any other phone's check: its own seq, its own answer
    {
        portENTER_CRITICAL(&lock);
        const uint32_t seq = checks.add(q.hasPair, q.pair, q.hasBench, q.bench);
        const bool start   = seq && !checking;
        if (start)
            checking = true;
        portEXIT_CRITICAL(&lock);
        if (!seq)
            return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"busy\"}");
        if (start && !spawn(checkTask, "darkchk"))
        {
            portENTER_CRITICAL(&lock);
            checks.drop(seq);
            checking = false;
            portEXIT_CRITICAL(&lock);
            return http::sendJson(req, "503 Service Unavailable", kNoMem);
        }
        char reply[40];
        std::snprintf(reply, sizeof(reply), "{\"ok\":true,\"seq\":%lu}", static_cast<unsigned long>(seq));
        return http::sendJson(req, "202 Accepted", reply);
    }
    // Start: the camera is claimed here, so nothing slips in before the task begins, and the run shows in the session
    // status ("pairs" 1, "pair" 0: starting) from this answer on, so even a run that fails at once reaches the page.
    if (!cam::readySoon())
        return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"nocam\"}");
    if (!sd::writable())
        return http::sendJson(req, "503 Service Unavailable", sd::cardErrorJson());
    if (!session::holdBegin())
        return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"busy\"}");
    session::holdAt(0, 1, 0);
    portENTER_CRITICAL(&lock);
    hasOnly = q.hasPair;
    only    = q.pair;
    runBench = q.hasBench;
    benchOf  = q.bench;
    runUtc  = nights::phoneUtc(q.time);
    runMs   = millis();
    run     = Run::Running;
    error   = nullptr;
    todo    = 0;
    made    = 0;
    skipped = 0;
    wantRun = true;
    portEXIT_CRITICAL(&lock);
    if (!spawnRun())
    {
        portENTER_CRITICAL(&lock);
        run     = Run::Idle;
        wantRun = false;
        portEXIT_CRITICAL(&lock);
        session::holdEnd();
        return http::sendJson(req, "503 Service Unavailable", kNoMem);
    }
    return http::sendJson(req, "202 Accepted", "{\"ok\":true}");
}
}  // namespace iris::darks
