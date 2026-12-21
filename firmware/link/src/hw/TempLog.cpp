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
#include <cerrno>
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
Sample *snap        = nullptr;  // the copy GET /api/temps slots from (httpd task only)
Slot *slots         = nullptr;  // its kSlots one-minute slots (httpd task only)
std::atomic<bool> stamped{false};  // the loop gave this boot's unclocked samples their time (the backfill waits for it)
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

// A card file's tail (the last kTailBytes, or all of it) for the backfill; a missing file is fine (got 0).
constexpr size_t kTailBytes = kRingCap * 48;  // a row is ~37 B; 6 h of rows and room for this boot's own
struct Tail
{
    const char *path;
    char *buf;
    size_t got;
    bool cut;  // the tail starts mid-file
};

bool readTail(void *p)
{
    auto *t = static_cast<Tail *>(p);
    t->got  = 0;
    FILE *f = std::fopen(t->path, "rb");
    if (!f)
        return errno == ENOENT;
    bool ok = std::fseek(f, 0, SEEK_END) == 0;
    const long size = ok ? std::ftell(f) : -1;
    t->cut          = size > static_cast<long>(kTailBytes);
    ok              = ok && size >= 0 && std::fseek(f, t->cut ? size - static_cast<long>(kTailBytes) : 0, SEEK_SET) == 0;
    if (ok)
        t->got = std::fread(t->buf, 1, kTailBytes, f);
    return std::fclose(f) == 0 && ok;
}

// After a reboot (the clock valid, the card writable): the card's rows of the last 6 h older than this boot's first
// sample go into the ring before it (writer task only: never the loop or httpd). False when a card read failed: nothing
// went in, the writer tries again after its next good card write.
bool backfill()
{
    const uint32_t nowS = static_cast<uint32_t>(sntp::utcMs() / 1000);
    xSemaphoreTake(mtx, portMAX_DELAY);
    const uint32_t before = ring->oldestUtc();
    const bool room       = ring->size() < kRingCap;
    xSemaphoreGive(mtx);
    if (!room || !before || nowS < kRingCap * kStepS)
        return true;
    const uint32_t from = nowS - kRingCap * kStepS;
    if (before <= from)
        return true;
    auto *buf  = static_cast<char *>(heap_caps_malloc(kTailBytes, MALLOC_CAP_SPIRAM));
    auto *rows = static_cast<Sample *>(heap_caps_malloc(kRingCap * sizeof(Sample), MALLOC_CAP_SPIRAM));
    size_t n   = 0;
    bool ok    = buf && rows;
    for (uint32_t day = from / 86400; ok && day <= (before - 1) / 86400; ++day)  // oldest day first
    {
        char name[24], path[48];
        Tail t{path, buf, 0, false};
        if (!csvName(day * 86400, name, sizeof(name)) || std::snprintf(path, sizeof(path), "%s/%s", kDir, name) >= static_cast<int>(sizeof(path)))
            continue;
        ok = sd::job(readTail, &t);  // a missing file is ok; a failed read: none of the days go in (no duplicates later)
        if (ok)
            n = csvRows(buf, t.got, t.cut, from, before, rows, n, kRingCap);
    }
    const bool mem = buf && rows;
    heap_caps_free(buf);
    if (!ok)
    {
        heap_caps_free(rows);
        blog::printf("templog: earlier samples: %s, tried again after the next card write\n",
                     mem ? "card read failed" : "no PSRAM for the read");
        return false;
    }
    if (n)
    {
        xSemaphoreTake(mtx, portMAX_DELAY);
        ring->prepend(rows, n);
        xSemaphoreGive(mtx);
    }
    blog::printf("templog: %lu earlier samples from the card\n", static_cast<unsigned long>(n));
    heap_caps_free(rows);
    return true;
}

void writer(void *)
{
    static Job j;  // this task only
    bool lastOk          = true, backfilled = false;
    bool backfillNow     = true;  // false after a failed try, until the next good card write
    int backfillTries    = 0;     // a card whose read keeps failing is not read for the whole boot
    uint32_t reported    = 0, missedSeen = 0;
    for (;;)
    {
        Sample s;
        const bool got = xQueueReceive(queue, &s, pdMS_TO_TICKS(5000)) == pdTRUE;
        if (!backfilled && backfillNow && backfillTries < 5 && stamped.load() && sd::writable())
        {
            ++backfillTries;
            backfilled  = backfill();
            backfillNow = backfilled;
        }
        if (!got || !sd::writable())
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
        backfillNow = backfillNow || ok;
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
    auto *buf = static_cast<Sample *>(heap_caps_malloc(2 * kRingCap * sizeof(Sample) + kSlots * sizeof(Slot), MALLOC_CAP_SPIRAM));
    mtx       = xSemaphoreCreateMutexWithCaps(MALLOC_CAP_SPIRAM);  // PSRAM: never taken from an ISR or with the cache off
    queue     = xQueueCreateWithCaps(kQueueLen, sizeof(Sample), MALLOC_CAP_SPIRAM);
    if (!buf || !mtx || !queue || xTaskCreatePinnedToCoreWithCaps(writer, "templog", 4096, nullptr, tskIDLE_PRIORITY + 1, nullptr, 0,
                                                              MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS)  // PSRAM stack: it never touches flash
    {
        heap_caps_free(buf);
        if (mtx)
            vSemaphoreDeleteWithCaps(mtx);
        if (queue)
            vQueueDeleteWithCaps(queue);
        mtx   = nullptr;
        queue = nullptr;
        return false;
    }
    snap  = buf + kRingCap;
    slots = reinterpret_cast<Slot *>(buf + 2 * kRingCap);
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
        if (s.utc && !stamped.load())  // the clock just became valid: the samples before it get their time
        {
            ring->stampClock(s.utc, s.up);
            stamped.store(true);
        }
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
    }
    // The 6 h ending at the current UTC minute, placed by time (a power-off is a run of null); no clock: empty arrays.
    const int64_t sec  = sntp::utcMs() / 1000;
    const uint32_t now = ring && sec >= static_cast<int64_t>(nights::kClockFrom) ? static_cast<uint32_t>(sec / kSlotS * kSlotS + kSlotS) : 0;
    if (now)
        slotMeans(snap, n, now, slots);
    n = now ? kSlots : 0;
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    char b[kChunk];
    size_t len = jsonHead(b, sizeof(b), now);
    if (httpd_resp_send_chunk(req, b, static_cast<ssize_t>(len)) != ESP_OK)
        return ESP_FAIL;
    for (const bool cam : {false, true})
    {
        for (size_t from = 0, next = 0; from < n; from = next)
        {
            len = jsonSeries(slots, n, from, cam, b, sizeof(b), next);
            if (next == from || httpd_resp_send_chunk(req, b, static_cast<ssize_t>(len)) != ESP_OK)
                return ESP_FAIL;
        }
        if (httpd_resp_send_chunk(req, cam ? kJsonTail : kJsonMid, -1) != ESP_OK)
            return ESP_FAIL;
    }
    return httpd_resp_send_chunk(req, nullptr, 0);
}
}  // namespace bridge::templog
