#include "hw/Optics.hpp"

#include <Arduino.h>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <cstdio>
#include <cstring>

#include "BridgeConfig.hpp"
#include "hw/Guide.hpp"
#include "hw/Session.hpp"
#include "hw/Solve.hpp"
#include "net/Http.hpp"

namespace bridge::optics
{
namespace
{
constexpr const char *kKey = "optics";
constexpr const char *kDecidedKey = "optboot";  // set by the first boot with the legacy-kit decision (core opticsBootChoice)
constexpr uint32_t kMagic   = 0x3354504F;  // "OPT3": layout of Stored (presets)
constexpr uint32_t kMagicV2 = 0x3254504F;  // "OPT2": one eyepiece / Barlow selection, read once by opticsFromV2
                                           // (OPT1 had no white balance: back to the defaults)
constexpr size_t kMaxBody   = 256;
constexpr size_t kMaxJson   = 4096;  // core test OpticsTest.JsonFullest: the fullest state fits

struct Stored
{
    uint32_t magic;
    Optics o;
};
struct StoredV2
{
    uint32_t magic;
    OpticsV2 o;
};
static_assert(sizeof(StoredV2) == 128, "OPT2 blob size");

portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
Optics cur{};            // under lock
double curScale = 0;     // opticsDerive(cur).scale (lock)
bool saving = false;     // a save task runs (lock)
bool dirty  = false;     // cur changed since the save task copied it (lock)

// NVS writes stall the flash for a few ms: in a short task of its own, again while a change came in meanwhile.
void saveTask(void *)
{
    for (;;)
    {
        static Stored s;  // this task only (one runs at a time)
        s.magic = kMagic;
        portENTER_CRITICAL(&lock);
        dirty = false;
        s.o   = cur;
        portEXIT_CRITICAL(&lock);
        Preferences prefs;
        if (prefs.begin(cfg::kNvsNamespace, false))
        {
            prefs.putBytes(kKey, &s, sizeof(s));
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

void save()
{
    portENTER_CRITICAL(&lock);
    dirty             = true;
    const bool start  = !saving;
    saving            = true;
    portEXIT_CRITICAL(&lock);
    if (start && xTaskCreatePinnedToCore(saveTask, "optsave", 4096, nullptr, tskIDLE_PRIORITY + 1, nullptr, 0) != pdPASS)
    {
        portENTER_CRITICAL(&lock);
        saving = false;  // not stored this time; the next change tries again
        portEXIT_CRITICAL(&lock);
    }
}

// The pixel scale is in use: a session or the guide loop exposes, a solve or polar run goes, or guiding runs.
bool inUse()
{
    return session::active() || solve::busy() || guide::running();
}

esp_err_t reply(httpd_req_t *req, const Optics &o)
{
    static char body[kMaxJson];  // httpd task only, one handler at a time
    if (!opticsJson(o, cfg::kOpticsLensOpeningMm, inUse(), body, sizeof(body)))
        return http::sendJson(req, "500 Internal Server Error", "{\"ok\":false,\"error\":\"internal\"}");
    return http::sendJson(req, "200 OK", body);
}
}  // namespace

bool begin()
{
    Optics o      = opticsDefaults();
    bool migrated = false;
    bool stored   = false;
    bool decided  = false;
    bool upgraded = false;
    Preferences prefs;
    if (prefs.begin(cfg::kNvsNamespace, true))
    {
        const size_t len = prefs.getBytesLength(kKey);
        static Stored s;  // setup() only; too big for comfort on the loop task's stack
        StoredV2 v{};
        if (len == sizeof(s) && prefs.getBytes(kKey, &s, sizeof(s)) == sizeof(s) && s.magic == kMagic &&
            opticsValid(s.o))
        {
            o      = s.o;
            stored = true;
        }
        else if (len == sizeof(v) && prefs.getBytes(kKey, &v, sizeof(v)) == sizeof(v) && v.magic == kMagicV2)
            stored = migrated = opticsFromV2(v.o, o);
        decided = prefs.isKey(kDecidedKey);
        // Keys earlier firmware wrote on every boot ("nets": the saved hotspot list, v0.8 and later; "ssid": the single
        // hotspot before it) or on a user's change: this namespace has been used. Read before wifi::begin, which writes
        // "nets" on a fresh Link's first boot (setup() calls this first).
        for (const char *k : {"nets", "ssid", "appass", "updch"})
            upgraded = upgraded || prefs.isKey(k);
        prefs.end();
    }
    // v0.16.0 and older never stored the optics until the user edited them: an upgraded Link without a copy had the
    // built-in kit, and keeps it. A fresh Link stays empty. The marker settles this once (a fresh Link's later boots
    // have the keys too, so they must not read as an upgrade).
    const OpticsBoot choice = opticsBootChoice(stored, decided, upgraded);
    if (choice == OpticsBoot::LegacyKit)
    {
        o        = opticsLegacyKit();
        migrated = true;  // stored in the current layout at once
    }
    if (!decided && prefs.begin(cfg::kNvsNamespace, false))
    {
        prefs.putUChar(kDecidedKey, 1);
        prefs.end();
    }
    const double sc = opticsDerive(o, cfg::kOpticsLensOpeningMm).scale;
    portENTER_CRITICAL(&lock);
    cur      = o;
    curScale = sc;
    portEXIT_CRITICAL(&lock);
    if (migrated)
        save();
    return true;
}

Optics get()
{
    portENTER_CRITICAL(&lock);
    const Optics o = cur;
    portEXIT_CRITICAL(&lock);
    return o;
}

void get(Optics &out)
{
    portENTER_CRITICAL(&lock);
    out = cur;
    portEXIT_CRITICAL(&lock);
}

double scale()
{
    portENTER_CRITICAL(&lock);
    const double s = curScale;
    portEXIT_CRITICAL(&lock);
    return s;
}

void whiteBalance(float &r, float &b)
{
    portENTER_CRITICAL(&lock);
    r = cur.wbR;
    b = cur.wbB;
    portEXIT_CRITICAL(&lock);
}

esp_err_t getOptics(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return http::sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"host\"}");
    return reply(req, get());
}

esp_err_t postOptics(httpd_req_t *req)
{
    char body[kMaxBody];
    const int got = http::readPost(req, body, sizeof(body));
    if (got < 0)
        return ESP_FAIL;
    // Read, edit, write back: httpd runs one handler at a time, so two POSTs never interleave.
    static Optics o;  // httpd task only
    portENTER_CRITICAL(&lock);
    o = cur;
    portEXIT_CRITICAL(&lock);
    const double before = opticsDerive(o, cfg::kOpticsLensOpeningMm).scale;
    const char *err     = opticsApply(o, body, static_cast<size_t>(got));
    const double after  = opticsDerive(o, cfg::kOpticsLensOpeningMm).scale;
    // The scale the solver and guider use does not change under them (a session keeps the optics of its start, but
    // its guide loop and a solve read it live).
    if (!err && after != before && inUse())
        err = "inuse";
    if (err)
    {
        char r[48];
        std::snprintf(r, sizeof(r), "{\"ok\":false,\"error\":\"%s\"}", err);
        return http::sendJson(req, std::strcmp(err, "invalid") == 0 ? "400 Bad Request" : "409 Conflict", r);
    }
    portENTER_CRITICAL(&lock);
    cur      = o;
    curScale = after;
    portEXIT_CRITICAL(&lock);
    save();
    return reply(req, o);
}
}  // namespace bridge::optics
