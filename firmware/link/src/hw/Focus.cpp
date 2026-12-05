#include "hw/Focus.hpp"

#include <Arduino.h>
#include <Preferences.h>
#include <driver/gpio.h>
#include <esp_timer.h>
#include <freertos/semphr.h>

#include <atomic>
#include <cstdio>

#include "BridgeConfig.hpp"
#include "core/FocusStepper.hpp"
#include "hw/Autofocus.hpp"
#include "net/Http.hpp"

namespace bridge::focus
{
namespace
{
constexpr gpio_num_t kPins[4] = {static_cast<gpio_num_t>(cfg::kFocusIn1Pin), static_cast<gpio_num_t>(cfg::kFocusIn2Pin),
                                 static_cast<gpio_num_t>(cfg::kFocusIn3Pin), static_cast<gpio_num_t>(cfg::kFocusIn4Pin)};
constexpr uint32_t kKickUs = 100;     // first step of a move this soon after the command
constexpr const char *kKey = "focus";  // NVS: position << 3 | phase
constexpr const char *kDirKey = "focusdir";  // NVS: the last motion, -1 / +1 (0: unknown), the backlash's side
constexpr const char *kBlKey  = "focusbl";   // NVS: backlash, half steps
constexpr const char *kTurnKey = "focusturn";  // NVS: the mm settings (v0.20): half steps per motor turn,
constexpr const char *kGearKey = "focusgear";  // gear * 100,
constexpr const char *kMmKey   = "focusmm";    // drawtube mm per knob turn * 100
constexpr uint32_t kStack  = 4096;
constexpr UBaseType_t kPrio = 1;
constexpr BaseType_t kCore  = 0;

FocusStepper stepper(cfg::kFocusMaxSteps, cfg::kFocusSpeed, cfg::kFocusAccel, cfg::kFocusHoldMs * 1000, cfg::kFocusInvert);
SemaphoreHandle_t mtx      = nullptr;
esp_timer_handle_t timer   = nullptr;
TaskHandle_t saver         = nullptr;
bool started               = false;
std::atomic<uint32_t> zeros{0};  // setPosition(0) calls (zeroCount)
FocusScale scale;                // the mm settings (under mtx)

bool scaleOk(const FocusScale &s)
{
    return s.turnSteps >= 1 && s.turnSteps <= 100000 && s.gearX100 >= 1 && s.gearX100 <= 100000 && s.mmX100 >= 1 &&
           s.mmX100 <= 100000;
}

void writeCoils(int8_t c)
{
    for (int i = 0; i < 4; ++i)
        gpio_set_level(kPins[i], (c >> i) & 1);
}

// Under mtx: a finished move or a set counter wakes the NVS task.
void noteStop()
{
    if (stepper.takeStopped())
        xTaskNotifyGive(saver);
}

// esp_timer task. A command that started the timer while this fire waited for the mutex makes it stale (the timer is
// armed again): skip it, or the move would get two steps at once.
void onTimer(void *)
{
    xSemaphoreTake(mtx, portMAX_DELAY);
    if (!esp_timer_is_active(timer))
    {
        const FocusStepper::Tick t = stepper.onTimer();
        if (t.coils != FocusStepper::kKeep)
            writeCoils(t.coils);
        if (t.waitUs)
            esp_timer_start_once(timer, t.waitUs);
        noteStop();
    }
    xSemaphoreGive(mtx);
}

// NVS writes stall the flash (both cores) for a few ms, an erase longer: never in the timer or the loop.
void saveTask(void *)
{
    Preferences prefs;
    const bool ok = prefs.begin(cfg::kNvsNamespace, false);
    int32_t last  = prefs.getInt(kKey, -1);
    int32_t lastDir = prefs.getInt(kDirKey, 0), lastBl = prefs.getInt(kBlKey, 0);
    FocusScale lastScale{prefs.getInt(kTurnKey, 4096), prefs.getInt(kGearKey, 400), prefs.getInt(kMmKey, 2000)};
    for (;;)
    {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        xSemaphoreTake(mtx, portMAX_DELAY);
        const bool moving = stepper.moving();
        const int32_t v   = stepper.position() << 3 | stepper.phase();
        const int32_t dir = stepper.lastDir(), bl = stepper.backlash();
        const FocusScale sc = scale;
        xSemaphoreGive(mtx);
        if (ok && bl != lastBl && prefs.putInt(kBlKey, bl) != 0)
            lastBl = bl;
        if (ok && sc.turnSteps != lastScale.turnSteps && prefs.putInt(kTurnKey, sc.turnSteps) != 0)
            lastScale.turnSteps = sc.turnSteps;
        if (ok && sc.gearX100 != lastScale.gearX100 && prefs.putInt(kGearKey, sc.gearX100) != 0)
            lastScale.gearX100 = sc.gearX100;
        if (ok && sc.mmX100 != lastScale.mmX100 && prefs.putInt(kMmKey, sc.mmX100) != 0)
            lastScale.mmX100 = sc.mmX100;
        if (!ok || moving)  // moving: a new move began, its end saves
            continue;
        if (v != last && prefs.putInt(kKey, v) != 0)
            last = v;
        if (dir != lastDir && prefs.putInt(kDirKey, dir) != 0)
            lastDir = dir;
    }
}

struct Motor : FocusPort
{
    template <class F>
    void cmd(F f)
    {
        if (!started)
            return;
        xSemaphoreTake(mtx, portMAX_DELAY);
        if (f())  // the timer was off or holding the coils: first step now
        {
            esp_timer_stop(timer);
            esp_timer_start_once(timer, kKickUs);
        }
        noteStop();
        xSemaphoreGive(mtx);
    }
    void moveBy(int32_t n) override
    {
        cmd([&] { return stepper.moveBy(n); });
    }
    void moveTo(int32_t p) override
    {
        cmd([&] { return stepper.moveTo(p); });
    }
    void run(int8_t d) override
    {
        cmd([&] { return stepper.run(d); });
    }
    void stop() override
    {
        cmd([] {
            stepper.stop();
            return false;
        });
    }
    void setRate(int r) override
    {
        cmd([&] {
            stepper.setRate(r);
            return false;
        });
    }
    void setPosition(int32_t p) override
    {
        cmd([&] {
            stepper.setPosition(p);
            return false;
        });
        if (started && p == 0)
            zeros.fetch_add(1);
    }
    void setBacklash(int32_t n) override
    {
        if (!started)
            return;
        xSemaphoreTake(mtx, portMAX_DELAY);
        stepper.setBacklash(n);
        xSemaphoreGive(mtx);
        xTaskNotifyGive(saver);  // stored by the NVS task
    }
    void setScale(const FocusScale &s) override
    {
        if (!started || !scaleOk(s))
            return;
        xSemaphoreTake(mtx, portMAX_DELAY);
        scale = s;
        xSemaphoreGive(mtx);
        xTaskNotifyGive(saver);  // stored by the NVS task
    }
    FocusState state() override
    {
        if (!started)
            return {0, 0, false, cfg::kFocusMaxSteps};
        xSemaphoreTake(mtx, portMAX_DELAY);
        const FocusState s{stepper.position(), stepper.target(), stepper.moving(), stepper.maxSteps(), stepper.backlash(), scale};
        xSemaphoreGive(mtx);
        return s;
    }
} motor;
}  // namespace

bool begin()
{
    for (gpio_num_t p : kPins)
    {
        gpio_reset_pin(p);
        gpio_set_direction(p, GPIO_MODE_OUTPUT);
        gpio_set_level(p, 0);
    }
    {
        Preferences prefs;
        int32_t v = -1, dir = 0, bl = 0;
        FocusScale sc;
        if (prefs.begin(cfg::kNvsNamespace, true))
        {
            v   = prefs.getInt(kKey, -1);
            dir = prefs.getInt(kDirKey, 0);
            bl  = prefs.getInt(kBlKey, 0);
            sc  = FocusScale{prefs.getInt(kTurnKey, 4096), prefs.getInt(kGearKey, 400), prefs.getInt(kMmKey, 2000)};
            prefs.end();
        }
        if (scaleOk(sc))
            scale = sc;
        stepper.setBacklash(bl >= 0 && bl <= cfg::kFocusBacklashMax ? bl : 0);
        if (v >= 0)
            stepper.restore(v >> 3, static_cast<uint8_t>(v & 7), static_cast<int8_t>(dir));
        else
            stepper.restore(cfg::kFocusStartPos, 0);
    }
    mtx = xSemaphoreCreateMutex();
    esp_timer_create_args_t a{};
    a.callback        = onTimer;
    a.dispatch_method = ESP_TIMER_TASK;
    a.name            = "focus";
    if (!mtx || esp_timer_create(&a, &timer) != ESP_OK)
        return false;
    if (xTaskCreatePinnedToCore(saveTask, "focus", kStack, nullptr, kPrio, &saver, kCore) != pdPASS)
        return false;
    started = true;
    return true;
}

FocusPort &port()
{
    return motor;
}

uint32_t zeroCount()
{
    return zeros.load();
}

void moveTo(int32_t pos)
{
    motor.moveTo(pos);
}

int32_t position()
{
    return motor.state().pos;
}

bool waitStopped(uint32_t timeoutMs)
{
    if (!started)
        return false;
    const uint32_t t0 = millis();
    while (motor.state().moving)
    {
        if (millis() - t0 >= timeoutMs)
            return false;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return true;
}

const char *statusBody(char *out, size_t cap)
{
    if (!started)
    {
        std::snprintf(out, cap, "{\"ok\":false,\"error\":\"off\"}");
        return "503 Service Unavailable";
    }
    return focusStatusJson(motor.state(), out, cap) ? "200 OK" : nullptr;
}

esp_err_t getFocus(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return http::sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"host\"}");
    char body[192];  // the widest body fits (FocusApiTest.StatusJson)
    return http::sendBody(req, statusBody(body, sizeof(body)), body);
}

esp_err_t postFocus(httpd_req_t *req)
{
    char body[96];  // the mm settings body is the longest
    const int got = http::readPost(req, body, sizeof(body));
    if (got < 0)
        return ESP_FAIL;
    if (!started)
        return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"off\"}");
    const FocusRequest r = parseFocusPost(body, static_cast<size_t>(got));
    if (r.op == FocusOp::Bad)
        return http::sendJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"invalid\"}");
    applyFocus(r, motor);
    if (r.op == FocusOp::Stop)
        autofocus::stop();  // a STOP on the focus page ends an autofocus run too
    return http::sendJson(req, "200 OK", "{\"ok\":true}");
}
}  // namespace bridge::focus
