#include "hw/Optics.hpp"

#include <Arduino.h>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <cstdio>
#include <cstring>

#include "IrisConfig.hpp"
#include "hw/Guide.hpp"
#include "hw/Mem.hpp"
#include "hw/Session.hpp"
#include "hw/Solve.hpp"
#include "net/Http.hpp"

namespace iris::optics
{
namespace
{
constexpr const char *kKey = "optics";
constexpr const char *kDecidedKey = "optboot";  // set by the first boot with the legacy-kit decision (core opticsBootChoice)
constexpr uint32_t kMagic   = 0x3754504F;  // "OPT7": layout of Stored (OPT6 plus the finder's aperture)
constexpr uint32_t kMagicV6 = 0x3654504F;  // "OPT6": the same layout with padding where finderAp is (up to v0.24.0-beta.2),
                                           // read once by opticsFromV6: finder aperture not set
constexpr uint32_t kMagicV5 = 0x3554504F;  // "OPT5": the location setting, no telescope type (up to v0.24.0-beta.1), read
                                           // once by opticsFromV5: mirror
constexpr uint32_t kMagicV4 = 0x3454504F;  // "OPT4": presets with their camera position, no location (v0.21, v0.22
                                           // betas), read once by opticsFromV4: location Off
constexpr uint32_t kMagicV3 = 0x3354504F;  // "OPT3": presets without a position (v0.20 and earlier), read once by
                                           // opticsFromV3: every preset on the eyepiece
constexpr uint32_t kMagicV2 = 0x3254504F;  // "OPT2": one eyepiece / Barlow selection, read once by opticsFromV2
                                           // (OPT1 had no white balance: back to the defaults)
constexpr size_t kMaxBody   = 256;
constexpr size_t kMaxJson   = 4096;  // core test OpticsTest.JsonFullest: the fullest state fits

struct Stored
{
    uint32_t magic;
    Optics o;
};
struct StoredV5
{
    uint32_t magic;
    OpticsV5 o;
};
static_assert(sizeof(StoredV5) == 672 && sizeof(Stored) == 672, "OPT5 and OPT7 blob size");
struct StoredV4
{
    uint32_t magic;
    OpticsV4 o;
};
static_assert(sizeof(StoredV4) == 668, "OPT4 blob size");
struct StoredV3
{
    uint32_t magic;
    OpticsV3 o;
};
static_assert(sizeof(StoredV3) == 568, "OPT3 blob size");
struct StoredV2
{
    uint32_t magic;
    OpticsV2 o;
};
static_assert(sizeof(StoredV2) == 128, "OPT2 blob size");

portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
Optics cur{};            // under lock
double curScale = 0;     // opticsDerive(cur).scale (lock)
bool curFinder  = false; // opticsFinder(cur) (lock)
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

// The pixel scale and the camera position are in use: an imaging session exposes (its FITS and guiding), a solve or
// polar run goes, or a guide calibration runs (it is stored for this position at this scale). Automatic guiding does not
// count: its run just stops for the switch and starts again with the new position's calibration (hw/Guide).
bool inUse()
{
    return session::imaging() || solve::busy() || guide::calibrating();
}

char (&json)[kMaxJson] = mem::psramArray<char, kMaxJson>();  // httpd task only, one handler at a time

esp_err_t reply(httpd_req_t *req, const Optics &o)
{
    if (!opticsJson(o, cfg::kOpticsLensOpeningMm, inUse(), json, sizeof(json)))
        return http::sendJson(req, "500 Internal Server Error", "{\"ok\":false,\"error\":\"internal\"}");
    return http::sendJson(req, "200 OK", json);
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
        static union  // setup() only; too big for comfort on the loop task's stack; one layout read at a time
        {
            Stored s;
            StoredV5 v5;
            StoredV4 v4;
            StoredV3 v3;
        } blob;
        Stored &s    = blob.s;
        StoredV5 &v5 = blob.v5;
        StoredV4 &v4 = blob.v4;
        StoredV3 &v3 = blob.v3;
        StoredV2 v{};
        const bool full = len == sizeof(s) && prefs.getBytes(kKey, &s, sizeof(s)) == sizeof(s);
        if (full && s.magic == kMagic && opticsValid(s.o))
        {
            o      = s.o;
            stored = true;
        }
        else if (full && s.magic == kMagicV6)
            stored = migrated = opticsFromV6(s.o, o);
        else if (len == sizeof(v5) && prefs.getBytes(kKey, &v5, sizeof(v5)) == sizeof(v5) && v5.magic == kMagicV5)
            stored = migrated = opticsFromV5(v5.o, o);
        else if (len == sizeof(v4) && prefs.getBytes(kKey, &v4, sizeof(v4)) == sizeof(v4) && v4.magic == kMagicV4)
            stored = migrated = opticsFromV4(v4.o, o);
        else if (len == sizeof(v3) && prefs.getBytes(kKey, &v3, sizeof(v3)) == sizeof(v3) && v3.magic == kMagicV3)
            stored = migrated = opticsFromV3(v3.o, o);
        else if (len == sizeof(v) && prefs.getBytes(kKey, &v, sizeof(v)) == sizeof(v) && v.magic == kMagicV2)
            stored = migrated = opticsFromV2(v.o, o);
        decided = prefs.isKey(kDecidedKey);
        // Keys earlier firmware wrote on every boot ("nets": the saved hotspot list, v0.8 and later; "ssid": the single
        // hotspot before it) or on a user's change: this namespace has been used. Read before wifi::begin, which writes
        // "nets" on a fresh Iris's first boot (setup() calls this first).
        for (const char *k : {"nets", "ssid", "appass", "updch"})
            upgraded = upgraded || prefs.isKey(k);
        prefs.end();
    }
    // v0.16.0 and older never stored the optics until the user edited them: an upgraded Iris without a copy had the
    // built-in kit, and keeps it. A fresh Iris stays empty. The marker settles this once (a fresh Iris's later boots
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
    cur       = o;
    curScale  = sc;
    curFinder = opticsFinder(o);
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

bool finder()
{
    portENTER_CRITICAL(&lock);
    const bool f = curFinder;
    portEXIT_CRITICAL(&lock);
    return f;
}

uint8_t location()
{
    portENTER_CRITICAL(&lock);
    const uint8_t l = cur.location;
    portEXIT_CRITICAL(&lock);
    return l;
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
    const double before   = opticsDerive(o, cfg::kOpticsLensOpeningMm).scale;
    const bool wasFinder  = opticsFinder(o);
    const char *err       = opticsApply(o, body, static_cast<size_t>(got));
    const double after    = opticsDerive(o, cfg::kOpticsLensOpeningMm).scale;
    const bool nowFinder  = opticsFinder(o);
    // The scale and the camera position do not change under a session, a solve or a calibration (a session keeps the
    // optics of its start for its files, but its guiding and a solve read them live).
    if (!err && (after != before || nowFinder != wasFinder) && inUse())
        err = "inuse";
    if (err)
    {
        char r[48];
        std::snprintf(r, sizeof(r), "{\"ok\":false,\"error\":\"%s\"}", err);
        return http::sendJson(req, std::strcmp(err, "invalid") == 0 ? "400 Bad Request" : "409 Conflict", r);
    }
    portENTER_CRITICAL(&lock);
    cur       = o;
    curScale  = after;
    curFinder = nowFinder;
    portEXIT_CRITICAL(&lock);
    if (nowFinder != wasFinder)
        solve::pointingClear();  // one pointing model per camera position: the module was re-seated
    save();
    return reply(req, o);
}
}  // namespace iris::optics
