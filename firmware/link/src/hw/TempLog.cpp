#include "hw/TempLog.hpp"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/idf_additions.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <sys/stat.h>

#include <atomic>
#include <cstdio>

#include "core/Nights.hpp"
#include "hw/CamTemp.hpp"
#include "hw/Sd.hpp"
#include "net/Http.hpp"
#include "net/Log.hpp"
#include "net/Sntp.hpp"

namespace bridge::templog
{
namespace
{
constexpr int kQueueLen    = 12;  // two minutes of samples while the card is busy
constexpr size_t kChunk    = 1024;
constexpr char kDir[]      = "/sd/OAFE/LOGS";

Ring *ring          = nullptr;
Sample *snap        = nullptr;  // the copy GET /api/temps sends from (httpd task only)
SemaphoreHandle_t mtx = nullptr;  // ring
QueueHandle_t queue   = nullptr;
std::atomic<uint32_t> dropped{0};
std::atomic<uint32_t> ringMissed{0};  // samples left out of the ring (mutex busy)

struct Job
{
    char path[48];
    char line[64];
};

// One line; a new file gets the header first, a file whose last byte is not '\n' (power pulled mid-append) a newline.
bool append(void *p)
{
    const auto *j = static_cast<const Job *>(p);
    if (!sd::writable())  // the card may have been swapped for one with an unknown layout while this job waited
        return false;
    mkdir(kDir, 0775);  // SdCheck makes it at every mount
    FILE *f = std::fopen(j->path, "a+");
    if (!f)
        return false;
    bool ok         = std::fseek(f, 0, SEEK_END) == 0;
    const long size = ok ? std::ftell(f) : -1;
    ok              = ok && size >= 0;
    if (ok && size == 0)
        ok = std::fputs(kCsvHeader, f) >= 0;
    else if (ok && std::fseek(f, -1, SEEK_END) == 0 && std::fgetc(f) != '\n')
        ok = std::fseek(f, 0, SEEK_END) == 0 && std::fputc('\n', f) != EOF;
    ok = ok && std::fseek(f, 0, SEEK_END) == 0 && std::fputs(j->line, f) >= 0;
    return std::fclose(f) == 0 && ok;
}

void writer(void *)
{
    static Job j;  // this task only
    bool lastOk          = true;
    uint32_t reported    = 0, missedSeen = 0;
    for (;;)
    {
        Sample s;
        if (xQueueReceive(queue, &s, portMAX_DELAY) != pdTRUE || !sd::writable())
            continue;  // no card or an unknown layout: this sample stays in RAM only
        char name[24];
        int n = 0;
        if (!csvName(s.utc, name, sizeof(name)) || !csvLine(s, j.line, sizeof(j.line)))
            continue;
        n = std::snprintf(j.path, sizeof(j.path), "%s/%s", kDir, name);
        if (n <= 0 || static_cast<size_t>(n) >= sizeof(j.path))
            continue;
        const bool ok = sd::job(append, &j);
        if (ok != lastOk)  // a line on each change, not one per sample
            blog::printf("templog: card write %s\n", ok ? "ok again" : "failed");
        lastOk = ok;
        const uint32_t d = dropped.load();
        if (d != reported)
        {
            blog::printf("templog: %lu samples dropped (card busy)\n", static_cast<unsigned long>(d));
            reported = d;
        }
        const uint32_t m = ringMissed.load();
        if (m != missedSeen)
        {
            blog::printf("templog: %lu samples left out of the chart (ring busy)\n", static_cast<unsigned long>(m));
            missedSeen = m;
        }
    }
}
}  // namespace

bool begin()
{
    auto *buf = static_cast<Sample *>(heap_caps_malloc(2 * kRingCap * sizeof(Sample), MALLOC_CAP_SPIRAM));
    mtx       = xSemaphoreCreateMutex();
    queue     = xQueueCreate(kQueueLen, sizeof(Sample));
    if (!buf || !mtx || !queue || xTaskCreatePinnedToCoreWithCaps(writer, "templog", 4096, nullptr, tskIDLE_PRIORITY + 1, nullptr, 0,
                                                              MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS)  // PSRAM stack: it never touches flash
    {
        heap_caps_free(buf);
        return false;
    }
    snap = buf + kRingCap;
    ring = new Ring(buf, kRingCap);
    return true;
}

void add(float chipC, uint32_t nowMs)
{
    if (!ring)
        return;
    const camtemp::Reading c = camtemp::read();
    const int64_t sec        = sntp::utcMs() / 1000;
    const Sample s{sec >= static_cast<int64_t>(nights::kClockFrom) ? static_cast<uint32_t>(sec) : 0u, nowMs / 1000, tenths(chipC),
                   c.have ? tenths(c.celsius) : kNone};
    if (xSemaphoreTake(mtx, 0) == pdTRUE)  // never wait in the loop task (STOP latency): httpd may be copying the ring
    {
        ring->push(s);
        xSemaphoreGive(mtx);
    }
    else
        ringMissed.fetch_add(1);  // the sample still goes to the card; the chart has a one-sample gap
    if (xQueueSend(queue, &s, 0) != pdTRUE)  // full: the oldest goes
    {
        Sample old;
        xQueueReceive(queue, &old, 0);
        dropped.fetch_add(1);
        xQueueSend(queue, &s, 0);
    }
}

esp_err_t getTemps(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return http::sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"host\"}");
    size_t n = 0;
    if (ring)
    {
        xSemaphoreTake(mtx, portMAX_DELAY);
        n = ring->copyTo(snap);
        xSemaphoreGive(mtx);
        n = minuteMeans(snap, n, snap);  // one-minute means: ~4 KB of JSON on the httpd task, not ~25 KB
    }
    // The newest point's clock and uptime: point i is at now - (n - 1 - i) x step (a minute).
    const uint32_t now = n ? snap[n - 1].utc : 0, up = n ? snap[n - 1].up : millis() / 1000;
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    char b[kChunk];
    size_t len = jsonHead(b, sizeof(b), now, up);
    if (httpd_resp_send_chunk(req, b, static_cast<ssize_t>(len)) != ESP_OK)
        return ESP_FAIL;
    for (const bool cam : {false, true})
    {
        for (size_t from = 0, next = 0; from < n; from = next)
        {
            len = jsonSeries(snap, n, from, cam, b, sizeof(b), next);
            if (next == from || httpd_resp_send_chunk(req, b, static_cast<ssize_t>(len)) != ESP_OK)
                return ESP_FAIL;
        }
        if (httpd_resp_send_chunk(req, cam ? kJsonTail : kJsonMid, -1) != ESP_OK)
            return ESP_FAIL;
    }
    return httpd_resp_send_chunk(req, nullptr, 0);
}
}  // namespace bridge::templog
