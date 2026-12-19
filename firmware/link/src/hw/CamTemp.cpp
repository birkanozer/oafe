#include "hw/CamTemp.hpp"

#include <Arduino.h>
#include <driver/gpio.h>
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
constexpr uint32_t kPhaseMs   = 5;  // between the passes of one read cycle (see tick)
constexpr int kProbeSamples   = 4;
constexpr int kProbeMaxMv     = 200;  // with the pull-down on, a pin below this has no divider (floating, or an LED to GND)

struct Stored
{
    uint8_t ver;  // 1
    uint8_t on;
    uint8_t pad[2];
    float b, r25, rFixed;
};
static_assert(sizeof(Stored) == 16, "ntc1 blob size");

portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
Cfg cur{kNtcDefaultOn, NtcCfg{}};  // under lock
bool have     = false;           // under lock: trusted (NtcTrust), not merely in range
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

// One read cycle (2 s) is three loop passes at least kPhaseMs apart, so no pass waits (a loop pass stays under 5 ms):
//  0 -> 1: the pad goes into ADC use and the internal pull-down is switched on;
//  1 -> 2: 4 probe samples, the pull-down is switched off (a pin under kProbeMaxMv has no divider);
//  2 -> 0: the pull-down has been off for kPhaseMs (the 100 nF settles), the 32-sample read, NtcTrust, publish.
// The pull-down is off whenever a cycle is abandoned (a setting change, the sensor Off).
void tick(uint32_t now)
{
    static uint32_t at = 0, phaseAt = 0;
    static int phase = 0;
    static bool fitted = false;
    static NtcTrust trust;
    static Cfg seen{kNtcDefaultOn, NtcCfg{}};
    const Cfg c      = cfg();
    const bool usable = c.on && cfg::kCamTempPin >= 0;
    const auto pad    = static_cast<gpio_num_t>(cfg::kCamTempPin);
    if (c.on != seen.on || c.ntc.b != seen.ntc.b || c.ntc.r25 != seen.ntc.r25 || c.ntc.rFixed != seen.ntc.rFixed)
    {
        trust.reset();  // a new setting: the readings so far were made with the old one
        seen = c;
        if (phase == 1)
            gpio_pulldown_dis(pad);
        phase = 0;
    }
    if (phase == 1 && !usable)
    {
        gpio_pulldown_dis(pad);
        phase = 0;
    }
    int v   = 0;
    float t = 0;
    bool ok = false;
    if (phase == 0)
    {
        if (at != 0 && now - at < kPeriodMs)
            return;
        at = now ? now : 1;
        if (usable)
        {
            // Pin probe: the Link is On by default, but most boards have no NTC (GPIO2 floats, or carries the IO2 LED), and
            // their readings must not key master darks. With the chip's internal pull-down (~45 k) on, a pin with no
            // divider reads near 0 V; with the divider fitted the pull-down only lowers the node a little. The first read
            // puts the pad in ADC use (the pull-down is set after it so that does not undo it). Unverified on hardware:
            // bench test in the BACKLOG.
            analogReadMilliVolts(cfg::kCamTempPin);
            gpio_pulldown_en(pad);
            phase   = 1;
            phaseAt = now;
            return;
        }
    }
    else if (now - phaseAt < kPhaseMs)
        return;
    else if (phase == 1)
    {
        uint32_t p = 0;
        for (int i = 0; i < kProbeSamples; ++i)
            p += analogReadMilliVolts(cfg::kCamTempPin);
        gpio_pulldown_dis(pad);
        fitted  = static_cast<int>(p / kProbeSamples) >= kProbeMaxMv;
        phase   = 2;
        phaseAt = now;
        return;
    }
    else
    {
        uint32_t sum = 0;
        for (int i = 0; i < kSamples; ++i)
            sum += analogReadMilliVolts(cfg::kCamTempPin);
        v     = static_cast<int>((sum + kSamples / 2) / kSamples);
        ok    = fitted && ntcCelsius(v, c.ntc, t);
        phase = 0;
    }
    trust.feed(ok, t);
    ok = trust.trusted();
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
