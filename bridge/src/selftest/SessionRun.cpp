// Bench run of imaging sessions over loopback HTTP, built only with -DOAE_SESSIONTEST (never part of a release).
// About 12 s after boot: formats the card (POST /api/sd/format), checks the interlocks and a stop during a short session,
// formats again, then runs the sessions in kRuns one after another, each stacked, re-stacks the first one, and dumps
// every stack preview JPEG as hex lines ("SR JPG <id> <offset> <hex>") for a look on the PC. Prints "SR ..." lines and
// "SR DONE" at the end. It leaves the sessions on the card.
#ifdef OAE_SESSIONTEST
#include "selftest/SessionRun.hpp"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <cstdint>
#include <cstdio>
#include <cstring>

#include "core/JsonLite.hpp"
#include "net/NetView.hpp"
#include "selftest/StNet.hpp"

namespace bridge::sessionrun
{
namespace
{
using selftest::Resp;

struct Run
{
    const char *exp;
    int count;
    int gain;
};
#ifdef OAE_SESSIONTEST_QUICK
#define OAE_SESSIONTEST_RUNS {"0.1", 4, 1}
#endif
#ifndef OAE_SESSIONTEST_RUNS
// The lit bench scene (lens open, a screen in the room) clips gain x1 between 0.5 and 1 s (bench 2026-11-30), so the
// ladder stops at 1 s.
#define OAE_SESSIONTEST_RUNS {"0.1", 20, 1}, {"0.25", 20, 1}, {"0.5", 10, 1}, {"1", 10, 1}
#endif
const Run kRuns[] = {OAE_SESSIONTEST_RUNS};

int post(const char *path, const char *body, Resp &r)
{
    selftest::request("POST", path, r, body, selftest::origin());
    return r.status;
}

int get(const char *path, Resp &r)
{
    selftest::request("GET", path, r);
    return r.status;
}

void body(const Resp &r, char *out, size_t cap)
{
    const size_t n = r.bodyLen < cap - 1 ? r.bodyLen : cap - 1;
    std::memcpy(out, r.body, n);
    out[n] = '\0';
}

bool format()
{
    Resp r;
    const int st = post("/api/sd/format", "{\"confirm\":\"format\"}", r);
    Serial.printf("SR format -> %d\n", st);
    if (st != 202)
        return false;
    const uint32_t t0 = millis();
    while (millis() - t0 < 300000)
    {
        vTaskDelay(pdMS_TO_TICKS(2000));
        get("/api/sd", r);
        char b[160];
        body(r, b, sizeof(b));
        if (std::strstr(b, "\"busy\":false"))
        {
            Serial.printf("SR format done in %lu s: %s\n", static_cast<unsigned long>((millis() - t0) / 1000), b);
            return std::strstr(b, "\"present\":true") != nullptr && std::strstr(b, "error") == nullptr;
        }
    }
    return false;
}

// Polls GET /api/cam/session until done or failed (printing changes); out = the last body.
bool waitSession(char *out, size_t cap, uint32_t limitMs)
{
    Resp r;
    char last[320] = "";
    const uint32_t t0 = millis();
    while (millis() - t0 < limitMs)
    {
        vTaskDelay(pdMS_TO_TICKS(2000));
        get("/api/cam/session", r);
        body(r, out, cap);
        char st[16];
        bool found = false;
        jsonFlatString(out, std::strlen(out), "state", st, sizeof(st), found);
        if (std::strcmp(out, last) != 0)
        {
            Serial.printf("SR %6lu s %s\n", static_cast<unsigned long>((millis() - t0) / 1000), out);
            std::snprintf(last, sizeof(last), "%s", out);
        }
        if (!std::strcmp(st, "done") || !std::strcmp(st, "failed"))
            return !std::strcmp(st, "done");
    }
    return false;
}

void dumpJpeg(const char *id, const char *rel)
{
    Resp r;
    char path[160];
    std::snprintf(path, sizeof(path), "/api/cam/file?path=%s", rel);
    const int st = get(path, r);
    const bool jpeg = st == 200 && r.bodyLen > 4 && r.body[0] == 0xFF && r.body[1] == 0xD8 &&
                      r.body[r.bodyLen - 2] == 0xFF && r.body[r.bodyLen - 1] == 0xD9;  // whole: SOI to EOI
    Serial.printf("SR file %s -> %d, %u bytes, %s\n", rel, st, static_cast<unsigned>(r.bodyLen), jpeg ? "JPEG" : "NOT JPEG");
    if (!jpeg)
        return;
    char line[160];
    for (size_t off = 0; off < r.bodyLen; off += 48)
    {
        int n = std::snprintf(line, sizeof(line), "SR JPG %s %u ", id, static_cast<unsigned>(off));
        for (size_t i = off; i < off + 48 && i < r.bodyLen; ++i)
            n += std::snprintf(line + n, sizeof(line) - n, "%02X", r.body[i]);
        Serial.println(line);
        vTaskDelay(pdMS_TO_TICKS(2));
    }
}

void checkRefusals()
{
    Resp r;
    vTaskDelay(pdMS_TO_TICKS(3000));
    Serial.printf("SR refuse: second session -> %d\n", post("/api/cam/session", "{\"exp\":1,\"count\":1}", r));
    Serial.printf("SR refuse: capture -> %d\n", post("/api/cam/capture", "{}", r));
    Serial.printf("SR refuse: format -> %d\n", post("/api/sd/format", "{\"confirm\":\"format\"}", r));
    Serial.printf("SR refuse: autofocus -> %d\n", post("/api/focus/auto", "{\"start\":true,\"range\":400,\"step\":100}", r));
    Serial.printf("SR refuse: camera setting -> %d\n", post("/api/cam", "{\"quality\":10}", r));
    Serial.printf("SR refuse: file -> %d\n", get("/api/cam/file?path=DCIM/OAE_0001.jpg", r));
    char host[64];
    std::snprintf(host, sizeof(host), "%s:81", selftest::host());
    selftest::request("GET", "/stream", r, nullptr, nullptr, host, SIZE_MAX, 81);
    Serial.printf("SR refuse: live view -> %d\n", r.status);
    Serial.printf("SR refuse: bad path -> %d\n", get("/api/cam/file?path=OAE/RAW/x/x_0001.fits", r));
    Serial.printf("SR refuse: bad body -> %d\n", post("/api/cam/session", "{\"exp\":100,\"count\":1}", r));
}

void run(void *)
{
    netview::View v{};
    const uint32_t t0 = millis();
    while (millis() - t0 < 60000 && (v = netview::read()).apIp == 0 && v.staIp == 0)
        vTaskDelay(pdMS_TO_TICKS(500));
    const uint32_t ip = v.apIp ? v.apIp : v.staIp;
    char dotted[16];
    std::snprintf(dotted, sizeof(dotted), "%u.%u.%u.%u", static_cast<unsigned>(ip & 0xFF),
                  static_cast<unsigned>((ip >> 8) & 0xFF), static_cast<unsigned>((ip >> 16) & 0xFF),
                  static_cast<unsigned>(ip >> 24));
    selftest::setHost(dotted);
    // Waits for "go" on the USB serial port: a reboot (an esptool reset, a serial tool) must never reformat a card that
    // already holds the bench sessions.
    Serial.println("SR READY: send 'go' to format the card and run the sessions");
    char go[8];
    size_t gl = 0;
    for (;;)
    {
        while (Serial.available())
        {
            const int c = Serial.read();
            if (c == '\n' || c == '\r')
            {
                go[gl] = 0;
                if (!std::strcmp(go, "go"))
                    goto start;
                gl = 0;
            }
            else if (gl < sizeof(go) - 1)
                go[gl++] = static_cast<char>(c);
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
start:
    vTaskDelay(pdMS_TO_TICKS(2000));
    Serial.printf("SR START host %s, %u runs\n", dotted, static_cast<unsigned>(sizeof(kRuns) / sizeof(kRuns[0])));
    if (!format())
    {
        Serial.println("SR FAIL format");
        Serial.println("SR DONE");
        vTaskDelete(nullptr);
    }
    // Interlocks and a stop: 1 s x 6, stopped after the second frame, frames kept and stacked.
    Resp r;
    char b[320];
    int st = post("/api/cam/session", "{\"exp\":1,\"count\":6,\"gain\":1,\"target\":\"STOPTEST\"}", r);
    body(r, b, sizeof(b));
    Serial.printf("SR stop-test start -> %d %s\n", st, b);
    checkRefusals();
    for (int i = 0; i < 120; ++i)
    {
        vTaskDelay(pdMS_TO_TICKS(1000));
        get("/api/cam/session", r);
        body(r, b, sizeof(b));
        if (std::strstr(b, "\"done\":2"))
            break;
    }
    Serial.printf("SR stop -> %d\n", post("/api/cam/session", "{\"stop\":true}", r));
    Serial.printf("SR stop-test %s\n", waitSession(b, sizeof(b), 600000) ? "ok" : "FAILED");
    Serial.printf("SR stop-test end: %s\n", b);

    // Long exposures through the session code (8 s; 20 s takes the HTS branch), a capture at the finest quality, the
    // camera settings and the live view after a session. All formatted away below.
    get("/api/cam", r);
    char before[768];
    body(r, before, sizeof(before));
    for (const char *req : {"{\"exp\":8,\"count\":2,\"gain\":1,\"target\":\"LONG8\"}",
                            "{\"exp\":20,\"count\":1,\"gain\":1,\"target\":\"LONG20\"}"})
    {
        st = post("/api/cam/session", req, r);
        body(r, b, sizeof(b));
        Serial.printf("SR long %s -> %d %s\n", req, st, b);
        Serial.printf("SR long %s\n", waitSession(b, sizeof(b), 900000) ? "ok" : "FAILED");
    }
    get("/api/cam", r);
    char after[768];
    body(r, after, sizeof(after));
    // fps and viewer change on their own; compare the settings part (up to "streamPort").
    const char *cb = std::strstr(before, "\"streamPort\"");
    const char *ca = std::strstr(after, "\"streamPort\"");
    const bool same = cb && ca && (cb - before) == (ca - after) && !std::strncmp(before, after, cb - before);
    Serial.printf("SR settings after sessions %s: %s\n", same ? "restored" : "DIFFER", after);
    char host[64];
    std::snprintf(host, sizeof(host), "%s:81", selftest::host());
    selftest::request("GET", "/stream", r, nullptr, nullptr, host, SIZE_MAX, 81);
    Serial.printf("SR live view after sessions -> %d\n", r.status);
    st = post("/api/cam/capture", "{}", r);
    body(r, b, sizeof(b));
    Serial.printf("SR capture -> %d %s\n", st, b);
    for (int i = 0; i < 40; ++i)
    {
        vTaskDelay(pdMS_TO_TICKS(1000));
        get("/api/cam", r);
        body(r, after, sizeof(after));
        if (!std::strstr(after, "\"capture\":\"busy\""))
            break;
    }
    const char *cap = std::strstr(after, "\"capture\"");
    Serial.printf("SR capture end: %s\n", cap ? cap : after);
    format();  // the card holds only the real sessions afterwards

    char firstId[48] = "";
    for (const Run &run : kRuns)
    {
        char req[128];
        std::snprintf(req, sizeof(req), "{\"exp\":%s,\"count\":%d,\"gain\":%d,\"target\":\"ROOM\"}", run.exp, run.count,
                      run.gain);
        st = post("/api/cam/session", req, r);
        body(r, b, sizeof(b));
        Serial.printf("SR session %s x%d gain %d -> %d %s\n", run.exp, run.count, run.gain, st, b);
        if (st != 202)
            continue;
        char id[48];
        bool found = false;
        jsonFlatString(b, std::strlen(b), "id", id, sizeof(id), found);
        if (!firstId[0])
            std::snprintf(firstId, sizeof(firstId), "%s", id);
        const bool ok = waitSession(b, sizeof(b), 3600000);
        Serial.printf("SR session %s %s\n", id, ok ? "ok" : "FAILED");
        char stack[96];
        if (ok && jsonFlatString(b, std::strlen(b), "stack", stack, sizeof(stack), found) && stack[0])
            dumpJpeg(id, stack);
    }
    if (firstId[0])
    {
        char req[96];
        std::snprintf(req, sizeof(req), "{\"id\":\"%s\"}", firstId);
        Serial.printf("SR re-stack %s -> %d\n", firstId, post("/api/cam/stack", req, r));
        Serial.printf("SR re-stack %s\n", waitSession(b, sizeof(b), 3600000) ? "ok" : "FAILED");
    }
    get("/api/sd", r);
    body(r, b, sizeof(b));
    Serial.printf("SR card %s\n", b);
    Serial.println("SR DONE");
    vTaskDelete(nullptr);
}
}  // namespace

void begin()
{
    Serial.setTxTimeoutMs(200);  // the preview hex dump must not lose lines (bench build only)
    xTaskCreatePinnedToCore(run, "sessionrun", 12288, nullptr, 1, nullptr, tskNO_AFFINITY);
}
}  // namespace bridge::sessionrun
#endif
