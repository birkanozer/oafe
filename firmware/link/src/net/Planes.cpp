#include "net/Planes.hpp"

#include <Arduino.h>
#include <esp_crt_bundle.h>
#include <esp_heap_caps.h>
#include <esp_http_client.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <Preferences.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#include "BridgeConfig.hpp"
#include "core/JsonLite.hpp"
#include "core/PlaneTrack.hpp"
#include "core/Planes.hpp"
#include "core/UpdateApi.hpp"
#include "hw/Guide.hpp"
#include "hw/Session.hpp"
#include "hw/Solve.hpp"
#include "net/Http.hpp"
#include "net/NetView.hpp"
#include "net/Outbound.hpp"
#include "net/Sntp.hpp"
#include "net/TlsMem.hpp"

namespace bridge::planes
{
namespace
{
constexpr uint32_t kStack   = 9216;  // mbedTLS handshake (~6 KB) + the 1 KB read chunk
constexpr UBaseType_t kPrio = 1;     // below the camera task (2) and httpd (5)
constexpr BaseType_t kCore  = 0;     // the loop runs on core 1
constexpr size_t kChunk     = 1024;
constexpr size_t kMaxBody   = 192;
constexpr int kHosts        = sizeof(cfg::kPlanesHosts) / sizeof(cfg::kPlanesHosts[0]);
constexpr uint32_t kStatusMs = 100;  // the loop republishes the track status this often

constexpr const char *kKeyNvs = "planesKey";  // the adsb.lol API key (Preferences, cfg::kNvsNamespace)

enum class Err : uint8_t { None, Pending, Offline, Upstream, Busy, Memory, Quota };
const char *errName(Err e)
{
    static const char *const kNames[] = {"", "pending", "offline", "upstream", "busy", "memory", "quota"};
    return kNames[static_cast<int>(e)];
}

// ---- small state shared by the httpd task, the fetch task and the loop: copies only, under `lock` ----
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
PlanesQuery want{};  // httpd -> task: the last GET's query
uint32_t wantGen = 0;  // bumped by each GET: the list is fetched once per GET
bool haveWant    = false;
DailyQuota quota;     // task (take) and httpd (remaining)
char apiKey[65] = {};  // "" = none; sent only to api.adsb.lol (kPlanesHosts[0]) as x-api-key
bool trackOn    = false;  // loop -> task: a track runs (fetch on without GETs) and its plane
char trackHex[8] = {};
TrackFix fix{};  // task -> loop: the tracked plane's newest fix
uint32_t fixGen  = 0;
TrackStart startReq{};  // httpd -> loop
bool reqStart = false, reqStop = false;
char status[200] = "{\"state\":\"idle\",\"hex\":\"\",\"end\":\"\",\"msg\":\"\",\"el\":0.0,\"az\":0.0,\"n\":0}";  // loop -> httpd
Err lastErr = Err::Pending;  // task -> httpd: the last fetch

// ---- the list: task -> httpd under cacheMtx (the handler sends straight from it) ----
SemaphoreHandle_t cacheMtx = nullptr;
char *cache     = nullptr;  // PSRAM, kPlanesJsonCap
size_t cacheLen = 0;
PlanesQuery cacheQ{};
uint32_t cacheMs = 0;
int cacheHost    = 0;

// ---- fetch task only ----
TaskHandle_t task      = nullptr;
AdsbSplitter *splitter = nullptr;  // PSRAM
PlaneList *list        = nullptr;  // PSRAM
uint32_t backoffUntil[kHosts] = {};
int firstHost = 0;

// ---- loop only ----
PlaneTrack tracker;
uint32_t seenGen  = 0;
uint32_t statusMs = 0;

struct Ctx
{
    Site site;
    char hex[8];
    bool found;
    Plane tracked;
};

void onAircraft(const char *obj, size_t n, void *c)
{
    Ctx &x = *static_cast<Ctx *>(c);
    Plane p;
    if (!parsePlane(obj, n, p))
        return;
    list->add(p, lookAngle(x.site, p.lat, p.lon, p.alt));
    if (x.hex[0] && std::strcmp(p.hex, x.hex) == 0)
    {
        x.found   = true;
        x.tracked = p;
    }
}

// UTC days since 1970 once SNTP has synced, else -1 (core DailyQuota counts per boot then).
int32_t utcDay()
{
    const int64_t ms = sntp::utcMs();
    return ms > 0 ? static_cast<int32_t>(ms / 86400000) : -1;
}

uint32_t dayLimit()  // under lock
{
    return apiKey[0] ? cfg::kPlanesDayLimitKey : cfg::kPlanesDayLimit;
}

// One host. Fills `list` (and ctx's tracked plane); status = the HTTP status, 0 when none came.
Err fetchOne(int host, const PlanesQuery &q, Ctx &ctx, int &status)
{
    char url[112];
    if (!planesUrl(cfg::kPlanesHosts[host], q, url, sizeof(url)))
        return Err::Upstream;
    esp_http_client_config_t c{};
    c.url                   = url;
    c.crt_bundle_attach     = esp_crt_bundle_attach;
    c.timeout_ms            = cfg::kPlanesTimeoutMs;
    c.user_agent            = "esp32-http";  // generic: nothing about the user or the project
    c.buffer_size           = kChunk;
    c.buffer_size_tx        = 512;
    c.disable_auto_redirect = true;
    const uint32_t fails0      = tlsmem::taskFails();
    tlsmem::log("tls open (planes)");
    esp_http_client_handle_t h = esp_http_client_init(&c);
    if (!h)
        return Err::Memory;
    char key[sizeof(apiKey)];
    portENTER_CRITICAL(&lock);
    std::memcpy(key, apiKey, sizeof(key));
    portEXIT_CRITICAL(&lock);
    if (host == 0 && key[0])
        esp_http_client_set_header(h, "x-api-key", key);
    Err e = Err::Offline;  // DNS, connect or TLS failed: no internet behind the hotspot
    if (esp_http_client_open(h, 0) == ESP_OK && esp_http_client_fetch_headers(h) >= 0)
    {
        status = esp_http_client_get_status_code(h);
        e      = Err::Upstream;
        if (status == 200)
        {
            splitter->reset();
            list->clear();
            ctx.found = false;
            char buf[kChunk];
            const uint32_t t0 = millis();
            int n             = 0;
            while ((n = esp_http_client_read(h, buf, sizeof(buf))) > 0 &&
                   millis() - t0 < 3u * static_cast<uint32_t>(cfg::kPlanesTimeoutMs))
                splitter->feed(buf, static_cast<size_t>(n), onAircraft, &ctx);
            if (n == 0 && splitter->complete())
                e = Err::None;
        }
    }
    else
    {
        int mbed = 0, flags = 0;
        const int esp = static_cast<int>(esp_http_client_get_and_clear_last_tls_error(h, &mbed, &flags));
        if (updapi::tlsNoMemory(esp, mbed) || tlsmem::taskFails() > fails0)
        {
            tlsmem::log("tls out of memory (planes)");
            e = Err::Memory;
        }
    }
    esp_http_client_close(h);
    esp_http_client_cleanup(h);
    return e;
}

Err fetch(const PlanesQuery &q, const char *hex)
{
    Ctx ctx{};
    ctx.site = Site{q.lat, q.lon, static_cast<double>(q.h)};
    std::strncpy(ctx.hex, hex, sizeof(ctx.hex) - 1);
    Err e = Err::Upstream;  // every host backed off
    for (int i = 0; i < kHosts; ++i)
    {
        const int host = (firstHost + i) % kHosts;
        if (backoffUntil[host] && static_cast<int32_t>(millis() - backoffUntil[host]) < 0)
            continue;
        backoffUntil[host] = 0;
        const int32_t day  = utcDay();  // never inside the critical section (libc time takes a lock)
        portENTER_CRITICAL(&lock);
        const bool allowed = quota.take(day, dayLimit());
        portEXIT_CRITICAL(&lock);
        if (!allowed)
            return Err::Quota;
        int status = 0;
        e          = fetchOne(host, q, ctx, status);
        const uint32_t now = millis();
        if (e == Err::None)
        {
            firstHost = host;
            xSemaphoreTake(cacheMtx, portMAX_DELAY);  // the handler holds it only while it sends one reply
            cacheLen  = list->json(cache, kPlanesJsonCap);
            cacheQ    = q;
            cacheMs   = now;
            cacheHost = host;
            xSemaphoreGive(cacheMtx);
            portENTER_CRITICAL(&lock);
            if (ctx.found)
            {
                fix.p    = ctx.tracked;
                fix.atMs = now - static_cast<uint32_t>(ctx.tracked.seen * 1000);
                ++fixGen;
            }
            portEXIT_CRITICAL(&lock);
            return cacheLen ? Err::None : Err::Upstream;  // 0: never (kPlanesJsonCap fits kPlanesMax)
        }
        const uint32_t wait = status == 403 ? 3600000 : status == 429 ? 60000 : status >= 500 ? 10000 : 0;
        if (wait)
            backoffUntil[host] = (now + wait) | 1;  // 0 = no backoff
    }
    return e;
}

void run(void *)
{
    bool fetched     = false;
    uint32_t lastMs  = 0;
    uint32_t doneGen = 0;
    for (;;)
    {
        vTaskDelay(pdMS_TO_TICKS(100));
        const uint32_t now = millis();
        PlanesQuery q;
        char hex[8];
        portENTER_CRITICAL(&lock);
        const uint32_t gen = wantGen;
        const bool track   = haveWant && trackOn;
        const bool list    = haveWant && gen != doneGen;
        q                  = want;
        std::memcpy(hex, trackOn ? trackHex : "", trackOn ? sizeof(hex) : 1);
        portEXIT_CRITICAL(&lock);
        // A track: every kPlanesGapMs. The list alone: once per GET, no closer than kPlanesListGapMs.
        const uint32_t gap = track ? cfg::kPlanesGapMs : cfg::kPlanesListGapMs;
        if (!(track || list) || (fetched && now - lastMs < gap))
            continue;
        fetched = true;
        lastMs  = now;
        doneGen = gen;
        Err e;
        if (session::busy())
            e = Err::Busy;  // the session's camera, card and RAW buffer come first
        else if (netview::read().staIp == 0)
            e = Err::Offline;
        else if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < cfg::kTlsMinInternal ||
                 heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) < cfg::kTlsMinBlock)
        {
            tlsmem::log("planes: too little for HTTPS");
            e = Err::Memory;
        }
        else if (!outbound::take())
            e = Err::Busy;  // a GitHub update download holds the one outbound HTTPS socket
        else
        {
            e = fetch(q, hex);
            outbound::give();
        }
        portENTER_CRITICAL(&lock);
        lastErr = e;
        portEXIT_CRITICAL(&lock);
    }
}

// The API key to NVS in a short task of its own (the httpd task never writes NVS; as hw/Optics). Writes the newest key.
bool keySaving = false, keyDirty = false;  // under lock
void keySaveTask(void *)
{
    for (;;)
    {
        char k[sizeof(apiKey)];
        portENTER_CRITICAL(&lock);
        keyDirty = false;
        std::memcpy(k, apiKey, sizeof(k));
        portEXIT_CRITICAL(&lock);
        Preferences prefs;
        if (prefs.begin(cfg::kNvsNamespace, false))
        {
            if (k[0])
                prefs.putString(kKeyNvs, k);
            else if (prefs.isKey(kKeyNvs))
                prefs.remove(kKeyNvs);
            prefs.end();
        }
        portENTER_CRITICAL(&lock);
        const bool again = keyDirty;
        if (!again)
            keySaving = false;
        portEXIT_CRITICAL(&lock);
        if (!again)
            break;
    }
    vTaskDelete(nullptr);
}

// httpd task only (the only caller): the buffers and the task, once.
bool ensureTask()
{
    if (task)
        return true;
    if (!splitter)
        if (void *m = heap_caps_malloc(sizeof(AdsbSplitter), MALLOC_CAP_SPIRAM))
            splitter = new (m) AdsbSplitter();
    if (!list)
        if (void *m = heap_caps_malloc(sizeof(PlaneList), MALLOC_CAP_SPIRAM))
            list = new (m) PlaneList();
    if (!cache)
        cache = static_cast<char *>(heap_caps_malloc(kPlanesJsonCap, MALLOC_CAP_SPIRAM));
    return splitter && list && cache &&
           xTaskCreatePinnedToCore(run, "planes", kStack, nullptr, kPrio, &task, kCore) == pdPASS;
}

esp_err_t sendChunks(httpd_req_t *req, const char *head, const char *mid, size_t midLen)
{
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    if (httpd_resp_send_chunk(req, head, static_cast<ssize_t>(std::strlen(head))) != ESP_OK ||
        httpd_resp_send_chunk(req, mid, static_cast<ssize_t>(midLen)) != ESP_OK ||
        httpd_resp_send_chunk(req, "}", 1) != ESP_OK)
        return ESP_FAIL;
    return httpd_resp_send_chunk(req, nullptr, 0);
}

bool validHex(const char *h)
{
    const size_t n = std::strlen(h);
    if (n < 1 || n > 7)
        return false;
    for (const char *c = h; *c; ++c)
        if (!((*c >= '0' && *c <= '9') || (*c >= 'a' && *c <= 'z') || *c == '~'))
            return false;
    return true;
}
// cfg::kPlanesOn false: every plane route answers this, nothing else runs.
esp_err_t sendDisabled(httpd_req_t *req)
{
    return http::sendJson(req, "404 Not Found", "{\"ok\":false,\"error\":\"disabled\"}");
}
}  // namespace

bool begin()
{
    if (!cfg::kPlanesOn)
        return true;  // no lock, no key read: nothing of planes runs
    Preferences prefs;
    if (prefs.begin(cfg::kNvsNamespace, true))
    {
        char k[sizeof(apiKey)] = {};
        if (prefs.isKey(kKeyNvs) && prefs.getString(kKeyNvs, k, sizeof(k)) > 0 && validApiKey(k))
            std::memcpy(apiKey, k, sizeof(apiKey));
        prefs.end();
    }
    cacheMtx = xSemaphoreCreateMutex();
    return cacheMtx != nullptr;
}

esp_err_t getPlanes(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return http::sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"host\"}");
    if (!cfg::kPlanesOn)
        return sendDisabled(req);  // no fetch task, no request
    char qs[160];
    PlanesQuery q{};
    if (httpd_req_get_url_query_str(req, qs, sizeof(qs)) != ESP_OK || !parsePlanesQuery(qs, q))
        return http::sendJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"invalid\"}");
    char st[sizeof(status)];
    Err err;
    const uint32_t now = millis();
    const int32_t day  = utcDay();
    portENTER_CRITICAL(&lock);
    want     = q;
    ++wantGen;
    haveWant = true;
    std::memcpy(st, status, sizeof(st));
    err                = lastErr;
    const uint32_t left = quota.remaining(day, dayLimit());
    const bool keyed    = apiKey[0] != '\0';
    portEXIT_CRITICAL(&lock);
    if (left == 0)
        err = Err::Quota;
    // quota: requests left today (UTC); key: an adsb.lol API key is stored (never sent back).
    char qk[40];
    std::snprintf(qk, sizeof(qk), "\"quota\":%lu,\"key\":%s,", static_cast<unsigned long>(left),
                  keyed ? "true" : "false");
    char head[168 + sizeof(st)];  // the longest head: ~95 bytes + quota/key ~30 + the status
    if (!ensureTask())
    {
        std::snprintf(head, sizeof(head), "{\"ok\":false,\"error\":\"memory\",%s\"track\":%s}", qk, st);
        return http::sendJson(req, "503 Service Unavailable", head);
    }
    if (err == Err::Quota)
        (void)0;  // nothing is fetched until the next UTC day (or the next boot without a clock)
    else if (session::busy())
        err = Err::Busy;
    else if (netview::read().staIp == 0)
        err = Err::Offline;
    if (xSemaphoreTake(cacheMtx, pdMS_TO_TICKS(2000)) != pdTRUE)  // the task only copies under it
        err = Err::Pending;
    else
    {
        if (cacheLen && sameQuery(cacheQ, q) && now - cacheMs < cfg::kPlanesKeepMs)
        {
            const bool e = err != Err::None && err != Err::Pending;
            std::snprintf(head, sizeof(head), "{\"ok\":true,\"age\":%lu,\"src\":\"%s\",%s%s%s%s\"track\":%s,\"planes\":",
                          static_cast<unsigned long>(now - cacheMs), cfg::kPlanesHosts[cacheHost],
                          e ? "\"error\":\"" : "", e ? errName(err) : "", e ? "\"," : "", qk, st);
            const esp_err_t r = sendChunks(req, head, cache, cacheLen);
            xSemaphoreGive(cacheMtx);
            return r;
        }
        xSemaphoreGive(cacheMtx);
        if (err == Err::None)
            err = Err::Pending;  // the next fetch is for this query
    }
    std::snprintf(head, sizeof(head), "{\"ok\":false,\"error\":\"%s\",%s\"track\":%s}", errName(err), qk, st);
    return http::sendJson(req, "503 Service Unavailable", head);
}

esp_err_t postPlanes(httpd_req_t *req)
{
    char body[kMaxBody];
    const int len = http::readPost(req, body, sizeof(body));
    if (len < 0)
        return ESP_FAIL;
    if (!cfg::kPlanesOn)
        return sendDisabled(req);
    char k[sizeof(apiKey)] = {};
    bool has               = false;
    if (!jsonFlatString(body, static_cast<size_t>(len), "key", k, sizeof(k), has) || !has || (k[0] && !validApiKey(k)))
        return http::sendJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"invalid\"}");
    portENTER_CRITICAL(&lock);
    std::memcpy(apiKey, k, sizeof(apiKey));  // in use at once
    keyDirty         = true;
    const bool start = !keySaving;
    keySaving        = true;
    portEXIT_CRITICAL(&lock);
    if (start && xTaskCreatePinnedToCore(keySaveTask, "plkey", 4096, nullptr, tskIDLE_PRIORITY + 1, nullptr, 0) != pdPASS)
    {
        portENTER_CRITICAL(&lock);
        keySaving = false;
        portEXIT_CRITICAL(&lock);
        return http::sendJson(req, "500 Internal Server Error", "{\"ok\":false,\"error\":\"store\"}");
    }
    return http::sendJson(req, "200 OK", "{\"ok\":true}");
}

esp_err_t postTrack(httpd_req_t *req)
{
    char body[kMaxBody];
    const int len = http::readPost(req, body, sizeof(body));
    if (len < 0)
        return ESP_FAIL;
    if (!cfg::kPlanesOn)
        return sendDisabled(req);  // no track can start
    const size_t n = static_cast<size_t>(len);
    bool stop = false, hasStop = false;
    if (!jsonFlatBool(body, n, "stop", stop, hasStop))
        return http::sendJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"invalid\"}");
    if (hasStop)
    {
        if (!stop)
            return http::sendJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"invalid\"}");
        portENTER_CRITICAL(&lock);
        reqStop  = true;
        reqStart = false;
        portEXIT_CRITICAL(&lock);
        return http::sendJson(req, "200 OK", "{\"ok\":true}");
    }
    TrackStart s{};
    char utc[16] = {};
    double lat = 0, lon = 0;
    long h = 0, minAlt = 0;
    bool hHex = false, hLat = false, hLon = false, hH = false, hUtc = false, hMin = false;
    const bool parsed = jsonFlatString(body, n, "hex", s.hex, sizeof(s.hex), hHex) &&
                        jsonFlatDecimal(body, n, "lat", lat, hLat) && jsonFlatDecimal(body, n, "lon", lon, hLon) &&
                        jsonFlatInt(body, n, "h", h, hH) && jsonFlatString(body, n, "utc", utc, sizeof(utc), hUtc) &&
                        jsonFlatInt(body, n, "minAlt", minAlt, hMin);
    char *end = nullptr;
    const long long ms = hUtc ? std::strtoll(utc, &end, 10) : 0;
    if (!parsed || !hHex || !hLat || !hLon || !hUtc || !validHex(s.hex) || lat < -90 || lat > 90 || lon < -180 ||
        lon > 180 || h < -500 || h > 9000 || minAlt < -10 || minAlt > 90 || std::strlen(utc) != 13 || *end != '\0' ||
        ms < 1700000000000LL || ms > 4100000000000LL)
        return http::sendJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"invalid\"}");
    if (session::busy() || guide::running() || solve::busy())  // guiding or a solve/polar run owns the mount
        return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"busy\"}");
    const int32_t day = utcDay();
    portENTER_CRITICAL(&lock);
    const uint32_t left = quota.remaining(day, dayLimit());
    portEXIT_CRITICAL(&lock);
    if (left == 0)  // a track needs fresh positions every cfg::kPlanesGapMs
        return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"quota\"}");
    if (netview::read().staIp == 0)
        return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"offline\"}");
    char key[24];
    std::snprintf(key, sizeof(key), "\"hex\":\"%s\"", s.hex);
    bool known = false;
    if (xSemaphoreTake(cacheMtx, pdMS_TO_TICKS(2000)) == pdTRUE)
    {
        if (cacheLen && millis() - cacheMs < cfg::kPlanesKeepMs)
        {
            cache[cacheLen < kPlanesJsonCap ? cacheLen : kPlanesJsonCap - 1] = '\0';
            known = std::strstr(cache, key) != nullptr;
        }
        xSemaphoreGive(cacheMtx);
    }
    if (!known)
        return http::sendJson(req, "404 Not Found", "{\"ok\":false,\"error\":\"unknown\"}");
    s.site   = Site{lat, lon, static_cast<double>(h)};
    s.utcMs  = ms;
    s.atMs   = millis();
    s.minAlt = static_cast<int>(minAlt);
    portENTER_CRITICAL(&lock);
    startReq = s;
    reqStart = true;
    reqStop  = false;
    portEXIT_CRITICAL(&lock);
    return http::sendJson(req, "202 Accepted", "{\"ok\":true}");
}

void loop(uint32_t now, uint32_t epoch)
{
    if (!cfg::kPlanesOn)
        return;
    TrackStart s;
    TrackFix f;
    portENTER_CRITICAL(&lock);
    const bool start = reqStart, stop = reqStop;
    s                = startReq;
    reqStart = reqStop = false;
    if (start)
        trackOn = true;  // no gap where tracking() is false between the POST and the start (the status follows below)
    const bool fresh   = fixGen != seenGen;
    seenGen            = fixGen;
    f                  = fix;
    portEXIT_CRITICAL(&lock);
    if (stop)
        tracker.stop(TrackEnd::User);
    if (start)
    {
        tracker.start(s, epoch, now);
        if (guide::running() || solve::busy())  // one started after the POST's check: it keeps the mount
            tracker.stop(TrackEnd::Busy);
    }
    if (fresh && tracker.state() == TrackState::Running && std::strcmp(f.p.hex, tracker.hex()) == 0)
        tracker.fix(f);
    if (!start && !stop && now - statusMs < kStatusMs)
        return;
    statusMs = now;
    char st[sizeof(status)];
    if (!tracker.json(st, sizeof(st)))
        return;
    const bool on = tracker.state() == TrackState::Running;
    portENTER_CRITICAL(&lock);
    std::memcpy(status, st, sizeof(st));
    trackOn = on;
    std::memcpy(trackHex, tracker.hex(), sizeof(trackHex));
    portEXIT_CRITICAL(&lock);
}

size_t next(uint32_t nowMs, uint32_t epoch, char *out, size_t cap)
{
    if (!cfg::kPlanesOn)
        return 0;
    return tracker.next(nowMs, epoch, out, cap);
}

void reply(const char *p, size_t n)
{
    tracker.reply(p, n);
}

void unanswered()
{
    tracker.unanswered();
}

bool takeStop()
{
    return tracker.takeStop();
}

bool wantsXu()
{
    if (!cfg::kPlanesOn)
        return false;
    return tracker.wantsXu();
}

void xuReply(const char *p, size_t n)
{
    if (tracker.wantsXu())
        tracker.reply(p, n);
}

void xuUnanswered()
{
    if (tracker.wantsXu())
        tracker.unanswered();
}

bool tracking()
{
    if (!cfg::kPlanesOn)
        return false;  // never in the update gate or the guide/solve interlocks
    portENTER_CRITICAL(&lock);
    const bool on = trackOn || reqStart;  // a track POSTed and not yet started counts (guide and solve POSTs check it)
    portEXIT_CRITICAL(&lock);
    return on;
}
}  // namespace bridge::planes
