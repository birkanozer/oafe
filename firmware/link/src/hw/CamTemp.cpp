#include "hw/CamTemp.hpp"

#include <Arduino.h>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "BridgeConfig.hpp"

namespace bridge::camtemp
{
namespace
{
constexpr const char *kKey    = "ntc1";
constexpr uint32_t kPeriodMs  = 2000;
constexpr int kSamples        = 32;

struct Stored
{
    uint8_t ver;  // 1
    uint8_t on;
    uint8_t pad[2];
    float b, r25, rFixed;
};
static_assert(sizeof(Stored) == 16, "ntc1 blob size");

portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
Cfg cur{false, NtcCfg{}};        // under lock
bool have     = false;           // under lock
float celsius = 0;               // under lock
int mv        = 0;               // under lock
bool saving   = false;           // a save task runs (lock)
bool dirty    = false;           // cur changed since the save task copied it (lock)

// NVS writes stall the flash for a few ms: in a short task of its own (as hw/Optics), again while a change came in.
void saveTask(void *)
{
    for (;;)
    {
        Stored s{1, 0, {0, 0}, 0, 0, 0};
        portENTER_CRITICAL(&lock);
        dirty    = false;
        s.on     = cur.on;
        s.b      = cur.ntc.b;
        s.r25    = cur.ntc.r25;
        s.rFixed = cur.ntc.rFixed;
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
}  // namespace

void setup()
{
    Preferences prefs;
    if (prefs.begin(cfg::kNvsNamespace, true))
    {
        Stored s;
        if (prefs.getBytesLength(kKey) == sizeof(s) && prefs.getBytes(kKey, &s, sizeof(s)) == sizeof(s) && s.ver == 1)
        {
            const NtcCfg n{s.b, s.r25, s.rFixed};
            if (ntcCfgValid(n))
                cur = {s.on != 0, n};
        }
        prefs.end();
    }
    // No pin setup: the first analogReadMilliVolts makes it an ADC pin, and 12 dB (ADC_11db, 0.15-3.1 V) is the core's
    // default attenuation (esp32-hal-adc.c); analogSetPinAttenuation before that read only logs an error.
}

void tick(uint32_t now)
{
    static uint32_t at = 0;
    if (at != 0 && now - at < kPeriodMs)
        return;
    at = now ? now : 1;
    const Cfg c = cfg();
    int v       = 0;
    float t     = 0;
    bool ok     = false;
    if (c.on && cfg::kCamTempPin >= 0)
    {
        uint32_t sum = 0;
        for (int i = 0; i < kSamples; ++i)
            sum += analogReadMilliVolts(cfg::kCamTempPin);
        v  = static_cast<int>((sum + kSamples / 2) / kSamples);
        ok = ntcCelsius(v, c.ntc, t);
    }
    portENTER_CRITICAL(&lock);
    if (cur.on == c.on && cur.ntc.b == c.ntc.b && cur.ntc.r25 == c.ntc.r25 && cur.ntc.rFixed == c.ntc.rFixed)
        // else set() ran meanwhile: this reading is for the old setting
    {
        have    = ok;
        celsius = t;
        mv      = v;
    }
    portEXIT_CRITICAL(&lock);
}

Reading read()
{
    portENTER_CRITICAL(&lock);
    const Reading r{cur.on, have, celsius, mv, cur.ntc};
    portEXIT_CRITICAL(&lock);
    return r;
}

Cfg cfg()
{
    portENTER_CRITICAL(&lock);
    const Cfg c = cur;
    portEXIT_CRITICAL(&lock);
    return c;
}

bool set(bool on, const NtcCfg &ntc)
{
    if (!ntcCfgValid(ntc))
        return false;
    portENTER_CRITICAL(&lock);
    cur   = {on, ntc};
    have  = false;  // the next tick reads with the new values (within 2 s)
    dirty = true;
    const bool start = !saving;
    saving           = true;
    portEXIT_CRITICAL(&lock);
    if (start && xTaskCreatePinnedToCore(saveTask, "ntcsave", 4096, nullptr, tskIDLE_PRIORITY + 1, nullptr, 0) != pdPASS)
    {
        portENTER_CRITICAL(&lock);
        saving = false;  // not stored this time; the next change tries again
        portEXIT_CRITICAL(&lock);
    }
    return true;
}
}  // namespace bridge::camtemp
