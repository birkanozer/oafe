#include "net/Prime.hpp"

#include <Arduino.h>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <cstring>

#include "BridgeConfig.hpp"
#include "net/Log.hpp"

namespace bridge::prime
{
namespace
{
constexpr const char *kKey = "prime";

portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
State st;              // under lock
uint32_t savedGen = 0;  // the gen the NVS key holds (lock)
bool saving       = false;  // a save task runs (lock)
uint32_t failMs   = 0;      // the last save task that could not be created (0: none); retried after kRetryMs
constexpr uint32_t kRetryMs = 5000;

// NVS writes stall the flash for a few ms: in a short task of its own (as hw/Optics), again while a change came in.
void saveTask(void *)
{
    for (;;)
    {
        uint8_t blob[kBlob];
        portENTER_CRITICAL(&lock);
        const uint32_t g = st.gen();
        const size_t n   = st.save(blob, sizeof(blob));
        portEXIT_CRITICAL(&lock);
        Preferences prefs;
        bool ok = prefs.begin(cfg::kNvsNamespace, false);
        if (ok)
        {
            ok = n ? prefs.putBytes(kKey, blob, n) == n : (!prefs.isKey(kKey) || prefs.remove(kKey));
            prefs.end();
        }
        if (!ok)
            blog::printf("prime: save failed (kept until reboot)\n");
        portENTER_CRITICAL(&lock);
        savedGen         = g;  // a failed write is not retried until the next change
        const bool again = st.gen() != g;
        if (!again)
            saving = false;
        portEXIT_CRITICAL(&lock);
        if (!again)
            break;
    }
    vTaskDelete(nullptr);
}

// Call with the lock held: starts the save task when the stored id changed and none runs.
bool saveDue()
{
    if (saving || st.gen() == savedGen || (failMs && millis() - failMs < kRetryMs))
        return false;
    saving = true;
    return true;
}

void startSave()
{
    if (xTaskCreatePinnedToCore(saveTask, "primesave", 4096, nullptr, tskIDLE_PRIORITY + 1, nullptr, 0) != pdPASS)
    {
        portENTER_CRITICAL(&lock);
        saving = false;
        failMs = millis() | 1;  // tried again by tick() after kRetryMs, not every pass
        portEXIT_CRITICAL(&lock);
        return;
    }
    portENTER_CRITICAL(&lock);
    failMs = 0;
    portEXIT_CRITICAL(&lock);
}

void saveIfDue()
{
    portENTER_CRITICAL(&lock);
    const bool go = saveDue();
    portEXIT_CRITICAL(&lock);
    if (go)
        startSave();
}

uint32_t now()
{
    return millis();
}
}  // namespace

void begin()
{
    uint8_t blob[kBlob + 1] = {};
    size_t n                = 0;
    Preferences prefs;
    if (prefs.begin(cfg::kNvsNamespace, true))
    {
        if (prefs.isKey(kKey))
            n = prefs.getBytes(kKey, blob, sizeof(blob));
        prefs.end();
    }
    portENTER_CRITICAL(&lock);
    const bool ok = st.load(blob, n);
    savedGen      = st.gen();
    portEXIT_CRITICAL(&lock);
    blog::printf("prime: %s\n", ok ? "a phone is stored" : n ? "stored value unreadable, none" : "none stored");
}

bool control(const char *id)
{
    portENTER_CRITICAL(&lock);
    const bool c = st.control(id);
    portEXIT_CRITICAL(&lock);
    return c;
}

bool claim(const char *id)
{
    portENTER_CRITICAL(&lock);
    const bool c = st.claim(id);
    portEXIT_CRITICAL(&lock);
    if (c)
    {
        blog::printf("prime: claimed by the first phone\n");
        saveIfDue();
    }
    return c;
}

bool has()
{
    portENTER_CRITICAL(&lock);
    const bool h = st.has();
    portEXIT_CRITICAL(&lock);
    return h;
}

void clear()
{
    portENTER_CRITICAL(&lock);
    st.clear();
    portEXIT_CRITICAL(&lock);
    saveIfDue();
}

void primeLive(bool open)
{
    const uint32_t t = now();
    portENTER_CRITICAL(&lock);
    st.primeLive(open, t);
    portEXIT_CRITICAL(&lock);
}

void tick()
{
    const uint32_t t = now();
    portENTER_CRITICAL(&lock);
    const bool handed = st.tick(t);
    portEXIT_CRITICAL(&lock);
    if (handed)
        blog::printf("prime: handed over (no refusal)\n");
    saveIfDue();  // also retries a save task that could not start
}

uint32_t handovers()
{
    portENTER_CRITICAL(&lock);
    const uint32_t h = st.handovers();
    portEXIT_CRITICAL(&lock);
    return h;
}

void stellarium(const char *cmd, size_t len)
{
    const Kind k = stelKind(cmd, len);
    if (k == Kind::None)
        return;
    const uint32_t t = now();
    portENTER_CRITICAL(&lock);
    st.stellarium(k, t);
    portEXIT_CRITICAL(&lock);
}

Take take(const char *id)
{
    const uint32_t t = now();
    portENTER_CRITICAL(&lock);
    const Take r = st.take(id, t);
    portEXIT_CRITICAL(&lock);
    if (r == Take::Handed)
        blog::printf("prime: handed over (no prime socket)\n");
    else if (r == Take::Pending)
        blog::printf("prime: a phone asks for control\n");
    saveIfDue();
    return r;
}

bool keep(const char *id)
{
    portENTER_CRITICAL(&lock);
    const bool k = st.keep(id);
    portEXIT_CRITICAL(&lock);
    if (k)
        blog::printf("prime: request refused\n");
    return k;
}

bool give(const char *id)
{
    const uint32_t t = now();
    portENTER_CRITICAL(&lock);
    const bool g = st.give(id, t);
    portEXIT_CRITICAL(&lock);
    if (g)
        blog::printf("prime: handed over by the prime\n");
    saveIfDue();
    return g;
}

bool cancel(const char *id)
{
    portENTER_CRITICAL(&lock);
    const bool c = st.cancel(id);
    portEXIT_CRITICAL(&lock);
    return c;
}

size_t getBody(const char *id, char *out, size_t cap)
{
    const uint32_t t = now();
    portENTER_CRITICAL(&lock);
    st.renew(id, t);
    const State s = st;  // formatted outside the critical section
    portEXIT_CRITICAL(&lock);
    return s.getBody(id, t, out, cap);
}

size_t pushBody(char *out, size_t cap)
{
    const uint32_t t = now();
    portENTER_CRITICAL(&lock);
    const State s = st;
    portEXIT_CRITICAL(&lock);
    return s.pushBody(t, out, cap);
}

View view()
{
    const uint32_t t = now();
    portENTER_CRITICAL(&lock);
    const View v{st.has(), st.pending(), st.live(t), st.left(t)};
    portEXIT_CRITICAL(&lock);
    return v;
}

void idFrom(const char *value, char out[kIdLen + 1])
{
    out[0] = '\0';
    if (value && idOk(value, std::strlen(value)))
        std::memcpy(out, value, kIdLen + 1);
}
}  // namespace bridge::prime
