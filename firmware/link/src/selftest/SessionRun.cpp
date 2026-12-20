// Bench run of imaging sessions over loopback HTTP, built only with -DOAFE_SESSIONTEST (never part of a release).
// About 12 s after boot: formats the card (POST /api/sd/format), checks the interlocks and a stop during a short session,
// formats again, then runs the sessions in kRuns one after another, each stacked, re-stacks the first one, and dumps
// every stack preview JPEG as hex lines ("SR JPG <id> <offset> <hex>") for a look on the PC. Prints "SR ..." lines and
// "SR DONE" at the end. It leaves the sessions on the card.
#ifdef OAFE_SESSIONTEST
#include "selftest/SessionRun.hpp"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <dirent.h>
#include <esp_heap_caps.h>
#include <img_converters.h>
#include <unistd.h>
#include <lwip/sockets.h>

#include <cstdint>
#include <cstdio>
#include <cstring>

#include "core/JsonLite.hpp"
#include "core/Nights.hpp"
#include "core/Session.hpp"
#include "hw/CamTemp.hpp"
#include "hw/Sd.hpp"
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
#ifdef OAFE_SESSIONTEST_QUICK
#define OAFE_SESSIONTEST_RUNS {"0.1", 4, 1}
#endif
#ifndef OAFE_SESSIONTEST_RUNS
// The lit bench scene (lens open, a screen in the room) clips gain x1 between 0.5 and 1 s (bench 2026-11-30), so the
// ladder stops at 1 s.
#define OAFE_SESSIONTEST_RUNS {"0.1", 20, 1}, {"0.25", 20, 1}, {"0.5", 10, 1}, {"1", 10, 1}
#endif
const Run kRuns[] = {OAFE_SESSIONTEST_RUNS};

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
#ifdef OAFE_SESSIONTEST_NOFORMAT
    Serial.println("SR format SKIPPED (no-format build)");  // the card holds the user's sessions
    return false;
#endif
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
        {
            vTaskDelay(pdMS_TO_TICKS(3000));  // the live view comes back only after the stack (hw/Cam runSession)
            return !std::strcmp(st, "done");
        }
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
    Serial.printf("SR refuse: format -> %d\n", post("/api/sd/format", "{\"confirm\":\"format\"}", r));
    Serial.printf("SR refuse: autofocus -> %d\n", post("/api/focus/auto", "{\"start\":true,\"range\":400,\"step\":100}", r));
    Serial.printf("SR refuse: camera setting -> %d\n", post("/api/cam", "{\"quality\":10}", r));
    char host[64];
    std::snprintf(host, sizeof(host), "%s:81", selftest::host());
    selftest::request("GET", "/stream", r, nullptr, nullptr, host, SIZE_MAX, 81);
    Serial.printf("SR refuse: live view -> %d\n", r.status);
    Serial.printf("SR refuse: bad path -> %d\n", get("/api/cam/file?path=OAFE/RAW/x/x_0001.fits", r));
    Serial.printf("SR refuse: bad body -> %d\n", post("/api/cam/session", "{\"exp\":100,\"count\":1}", r));
}


#ifdef OAFE_SESSIONTEST_NOFORMAT
// The no-format bench run (-DOAFE_SESSIONTEST -DOAFE_SESSIONTEST_NOFORMAT): never formats or deletes anything. The live
// view streams for 60 s (sensor warm-up as at the telescope), then each body in OAFE_SESSIONTEST_NIGHT_RUNS runs as a
// session (target NIGHTTEST, so the folders are easy to find and remove), each followed by a live view check.
#ifdef OAFE_SESSIONTEST_DARKCHECK
// The level over a session right after the live view (short frames, unclipped in a lit room), then a dark session and
// a light one with the same settings: the light stack subtracts the new master dark (same scene: its level near 0).
#define OAFE_SESSIONTEST_NIGHT_RUNS \
    "{\"exp\":0.1,\"count\":10,\"gain\":1,\"target\":\"NIGHTTEST\"}", \
    "{\"exp\":0.5,\"count\":3,\"gain\":1,\"target\":\"NIGHTTEST\",\"dark\":true}", \
    "{\"exp\":0.5,\"count\":3,\"gain\":1,\"target\":\"NIGHTTEST\"}"
#endif
#ifndef OAFE_SESSIONTEST_NIGHT_RUNS
#define OAFE_SESSIONTEST_NIGHT_RUNS \
    "{\"exp\":5,\"count\":10,\"gain\":1,\"target\":\"NIGHTTEST\"}", \
    "{\"exp\":26,\"count\":2,\"gain\":1,\"target\":\"NIGHTTEST\"}", \
    "{\"exp\":20,\"count\":3,\"gain\":1,\"target\":\"NIGHTTEST\"}", \
    "{\"exp\":25,\"count\":3,\"gain\":1,\"target\":\"NIGHTTEST\"}", \
    "{\"exp\":5,\"count\":3,\"gain\":1,\"target\":\"NIGHTTEST\"}", \
    "{\"exp\":5,\"count\":3,\"gain\":4,\"target\":\"NIGHTTEST\"}", \
    "{\"exp\":10,\"count\":3,\"gain\":1,\"target\":\"NIGHTTEST\"}", \
    "{\"exp\":10,\"count\":3,\"gain\":4,\"target\":\"NIGHTTEST\"}", \
    "{\"exp\":20,\"count\":3,\"gain\":4,\"target\":\"NIGHTTEST\"}", \
    "{\"exp\":25,\"count\":3,\"gain\":4,\"target\":\"NIGHTTEST\"}", \
    "{\"exp\":26,\"count\":2,\"gain\":4,\"target\":\"NIGHTTEST\"}"
#endif
const char *const kNightRuns[] = {OAFE_SESSIONTEST_NIGHT_RUNS};

// Reads the MJPEG stream on :81 for `ms`; prints the bytes it got.
void streamFor(uint32_t ms)
{
    const int fd = selftest::dial(81, 3000);
    if (fd < 0)
    {
        Serial.println("SR stream: no connection");
        return;
    }
    char req[96];
    std::snprintf(req, sizeof(req), "GET /stream HTTP/1.1\r\nHost: %s:81\r\n\r\n", selftest::host());
    selftest::sendStr(fd, req);
    static uint8_t buf[2048];
    size_t total      = 0;
    const uint32_t t0 = millis();
    while (millis() - t0 < ms)
    {
        const size_t n = selftest::readN(fd, buf, sizeof(buf));
        total += n;
        if (n == 0)
            break;
    }
    ::close(fd);
    Serial.printf("SR stream %lu s: %u bytes\n", static_cast<unsigned long>((millis() - t0) / 1000),
                  static_cast<unsigned>(total));
}

// Read-only listing of a card folder (names only), through the SD task.
bool listJob(void *p)
{
    const char *dir = static_cast<const char *>(p);
    DIR *d          = opendir(dir);
    if (!d)
    {
        Serial.printf("SR ls %s: none\n", dir);
        return true;
    }
    while (dirent *e = readdir(d))
        Serial.printf("SR ls %s/%s\n", dir, e->d_name);
    closedir(d);
    return true;
}

// The nights tree: OAFE/DARKS, OAFE/DARKS/RUNS and each night's STACKED, RAWS and DARKRUNS (the first 16 nights).
bool listNightsJob(void *)
{
    static char nights[16][16];  // static: the SD task stack is small
    int n  = 0;
    DIR *d = opendir("/sd/OAFE/NIGHTS");
    if (d)
    {
        while (dirent *e = readdir(d))
            if (e->d_name[0] != '.' && n < 16)
                std::snprintf(nights[n++], sizeof(nights[0]), "%s", e->d_name);
        closedir(d);
    }
    for (int i = 0; i < n; ++i)
        for (const char *g : {"STACKED", "RAWS", "DARKRUNS"})
        {
            char dir[64];
            std::snprintf(dir, sizeof(dir), "/sd/OAFE/NIGHTS/%s/%s", nights[i], g);
            listJob(dir);
        }
    return true;
}

void listCard()
{
    sd::job(listNightsJob, nullptr);
    sd::job(listJob, const_cast<char *>("/sd/OAFE/DARKS"));
    sd::job(listJob, const_cast<char *>("/sd/OAFE/DARKS/RUNS"));
}

// The master a 0.5 s x1 lit-room dark run writes: the step of the camera sensor now (hw/CamTemp; the sensor Off:
// 0.5s_x1_b2ispB_notemp.fits). shortcut: the run keys its master by its frames' median, which can land one step off
// at a step boundary; read the run's master= line if a bench ever needs it exact.
[[maybe_unused]] bool benchMaster(char *name, size_t cap)
{
    const camtemp::Reading r = camtemp::read();
    char key[12];
    tempKey(r.have, r.celsius, key, sizeof(key));
    return darkName(sessionTiming(0.5).exposure, 1, key, name, cap);
}

#ifdef OAFE_SESSIONTEST_FILECHECK
// Downloads one file over loopback (raw socket): status, bytes, seconds, whether the chunked end came; halfway it
// asks GET /api/sd on another connection and times it (the httpd task must stay free during a download).
void download(const char *rel)
{
    const int fd = selftest::dial(80, 10000);
    if (fd < 0)
        return void(Serial.printf("SR file %s: no connection\n", rel));
    char req[256];
    std::snprintf(req, sizeof(req), "GET /api/cam/file?path=%s HTTP/1.1\r\nHost: %s\r\n\r\n", rel, selftest::host());
    selftest::sendStr(fd, req);
    char head[512];
    selftest::readHead(fd, head, sizeof(head));
    int status = 0;
    std::sscanf(head, "HTTP/1.1 %d", &status);
    static uint8_t buf[4096];
    uint64_t total = 0;
    uint8_t tail[5] = {};
    const uint32_t t0 = millis();
    bool probed = false;
    for (;;)
    {
        const size_t n = selftest::readN(fd, buf, sizeof(buf));
        if (n == 0)
            break;
        total += n;
        for (size_t i = 0; i < n; ++i)
        {
            std::memmove(tail, tail + 1, 4);
            tail[4] = buf[i];
        }
        if (!probed && total > 4u * 1024 * 1024)
        {
            probed = true;
            Resp r;
            const uint32_t p0 = millis();
            get("/api/sd", r);
            Serial.printf("SR file probe: GET /api/sd -> %d in %lu ms during the download\n", r.status,
                          static_cast<unsigned long>(millis() - p0));
        }
        if (!std::memcmp(tail, "0\r\n\r\n", 5))
            break;
    }
    ::close(fd);
    const uint32_t ms = millis() - t0;
    Serial.printf("SR file %s -> %d, %llu bytes (chunked), %lu ms, %.2f MB/s, end %s\n", rel, status,
                  static_cast<unsigned long long>(total), static_cast<unsigned long>(ms),
                  ms ? total / 1048.576 / ms : 0.0, !std::memcmp(tail, "0\r\n\r\n", 5) ? "ok" : "MISSING");
}

void fileCheck()
{
    // A bench card's numbered (no clock) light run; the S number is the card's, set it for the card at hand.
    download("OAFE/NIGHTS/NODATE/RAWS/NIGHTTEST_0.5s_x1_n3_S0012/NIGHTTEST_0.5s_x1_n3_S0012.txt");
    download("OAFE/NIGHTS/NODATE/STACKED/NIGHTTEST_0.5s_x1_n3_S0012.jpg");
    download("OAFE/NIGHTS/NODATE/RAWS/NIGHTTEST_0.5s_x1_n3_S0012/NIGHTTEST_0.5s_x1_n3_S0012_001.fits");
    download("OAFE/NIGHTS/NODATE/RAWS/NIGHTTEST_0.5s_x1_n3_S0012/NIGHTTEST_0.5s_x1_n3_S0012.fits");
    char master[96], name[48];
    benchMaster(name, sizeof(name));
    std::snprintf(master, sizeof(master), "OAFE/DARKS/%s", name);
    download(master);
    download("OAFE/DARKS/nothere.fits");
    download("OAFE/NIGHTS/../x.fits");
    Serial.println("SR DONE");
}
#endif

#ifdef OAFE_SESSIONTEST_CLEANUP
// Removes the bench's own data only: run folders whose name starts with "NIGHTTEST_" (light runs; or has "_NIGHTTEST_",
// an old name) or "target=NIGHTTEST" in their session text (dark runs are named DARK) in every night and in
// OAFE/DARKS/RUNS, with their files, and the lit-room master dark of 0.5 s x1 (/OAFE/DARKS/<darkName>, e.g. 0.5s_x1_b2ispB_notemp.fits) with its .txt.
// Never anything else.
bool benchDarkRun(const char *dir)
{
    char path[300], name[80], head[512] = "";
    const char *leaf = std::strrchr(dir, '/');
    if (!nights::runFile(nights::RunFile::Text, leaf ? leaf + 1 : dir, 0, name, sizeof(name)))
        return false;
    std::snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *f = std::fopen(path, "rb");
    if (!f)
        return false;
    const size_t n = std::fread(head, 1, sizeof(head) - 1, f);
    std::fclose(f);
    head[n] = '\0';
    return std::strstr(head, "\ntarget=NIGHTTEST\n") != nullptr;
}

// A run folder and its files, 64 names a round (a run may hold 999 frames). True when the folder is gone.
bool removeRun(const char *path)
{
    static char files[64][80];  // static: the SD task stack is small
    for (;;)
    {
        DIR *sub = opendir(path);
        if (!sub)
            return false;
        int m = 0;
        while (m < 64)
        {
            const dirent *e = readdir(sub);
            if (!e)
                break;
            if (e->d_name[0] != '.')
                std::snprintf(files[m++], sizeof(files[0]), "%s", e->d_name);
        }
        closedir(sub);
        int gone = 0;
        for (int k = 0; k < m; ++k)
        {
            char f[256];
            std::snprintf(f, sizeof(f), "%s/%s", path, files[k]);
            const int rc = std::remove(f);
            Serial.printf("SR rm %s -> %d\n", f, rc);
            gone += rc == 0;
        }
        if (m == 0 || gone == 0)
            break;
    }
    const int rc = rmdir(path);
    Serial.printf("SR rmdir %s -> %d\n", path, rc);
    return rc == 0;
}

// One folder's bench entries (a night's STACKED JPEGs, a night's RAWS or DARKRUNS, OAFE/DARKS/RUNS), a batch at a time
// while the listing streams (a folder may hold many), removed after it is closed; again until a batch finds none or
// removes none.
void cleanFolder(const char *top, bool stacked, bool darkRuns)
{
    static char names[24][64];
    for (;;)
    {
        DIR *d = opendir(top);
        if (!d)
            break;
        int n = 0;
        while (n < 24)
        {
            const dirent *e = readdir(d);
            if (!e)
                break;
            char path[160];
            std::snprintf(path, sizeof(path), "%s/%s", top, e->d_name);
            const bool ours = std::strncmp(e->d_name, "NIGHTTEST_", 10) == 0 ||
                              (!stacked && std::strstr(e->d_name, "_NIGHTTEST_")) || (darkRuns && benchDarkRun(path));
            if (e->d_name[0] != '.' && ours)
                std::snprintf(names[n++], sizeof(names[0]), "%s", e->d_name);
        }
        closedir(d);
        int gone = 0;
        for (int k = 0; k < n; ++k)
        {
            char path[160];
            std::snprintf(path, sizeof(path), "%s/%s", top, names[k]);
            if (stacked)  // a light run's JPEG
            {
                const int rc = std::remove(path);
                Serial.printf("SR rm %s -> %d\n", path, rc);
                gone += rc == 0;
            }
            else
                gone += removeRun(path);
        }
        if (n == 0 || gone == 0)
            break;
    }
}

bool cleanJob(void *)
{
    static char nights[32][16];
    int nn = 0;
    if (DIR *d = opendir("/sd/OAFE/NIGHTS"))
    {
        while (dirent *e = readdir(d))
            if (e->d_name[0] != '.' && nn < 32)
                std::snprintf(nights[nn++], sizeof(nights[0]), "%s", e->d_name);
        closedir(d);
    }
    for (int i = 0; i < nn; ++i)
        for (const char *g : {"STACKED", "RAWS", "DARKRUNS"})
        {
            char top[64];
            std::snprintf(top, sizeof(top), "/sd/OAFE/NIGHTS/%s/%s", nights[i], g);
            cleanFolder(top, std::strcmp(g, "STACKED") == 0, std::strcmp(g, "DARKRUNS") == 0);
        }
    cleanFolder("/sd/OAFE/DARKS/RUNS", false, true);
    char name[48], fits[96], txt[96];
    if (benchMaster(name, sizeof(name)))
    {
        std::snprintf(fits, sizeof(fits), "/sd/OAFE/DARKS/%s", name);
        std::snprintf(txt, sizeof(txt), "/sd/OAFE/DARKS/%.*s.txt", static_cast<int>(std::strlen(name) - 5), name);
        Serial.printf("SR rm %s -> %d\n", fits, std::remove(fits));
        Serial.printf("SR rm %s -> %d\n", txt, std::remove(txt));
    }
    return true;
}

// Reads `cap` bytes of a card file from `off` (SD job).
struct PartJob
{
    const char *path;
    long off;
    uint8_t *buf;
    size_t cap;
    size_t len;
    long size;
};
bool partJob(void *p)
{
    auto *j = static_cast<PartJob *>(p);
    FILE *f = std::fopen(j->path, "rb");
    if (!f)
        return false;
    std::fseek(f, 0, SEEK_END);
    j->size = std::ftell(f);
    std::fseek(f, j->off, SEEK_SET);
    j->len = std::fread(j->buf, 1, j->cap, f);
    std::fclose(f);
    return true;
}

// The stack JPEG of a session: size from SOF0, the end marker, then the bytes as hex lines ("SR JPG <offset> <hex>")
// for a decoder on the PC. Read in 48 KB parts (no big buffer).
void checkJpeg(const char *rel)
{
    char path[160];
    std::snprintf(path, sizeof(path), "/sd/%s", rel);
    constexpr size_t kPart = 48 * 1024;
    auto *buf = static_cast<uint8_t *>(heap_caps_malloc(kPart, MALLOC_CAP_SPIRAM));
    PartJob j{path, 0, buf, kPart, 0, 0};
    if (!buf || !sd::job(partJob, &j))
        return void(Serial.printf("SR jpeg %s: cannot read\n", rel));
    int w = 0, h = 0;
    for (size_t i = 0; i + 9 < j.len; ++i)
        if (buf[i] == 0xFF && buf[i + 1] == 0xC0)
        {
            h = buf[i + 5] << 8 | buf[i + 6];
            w = buf[i + 7] << 8 | buf[i + 8];
            break;
        }
    const long size = j.size;
    char line[160];
    uint8_t last[2] = {};
    for (long off = 0; off < size; off += kPart)
    {
        PartJob q{path, off, buf, kPart, 0, 0};
        if (!sd::job(partJob, &q) || q.len == 0)
            break;
        for (size_t o = 0; o < q.len; o += 64)
        {
            int n = std::snprintf(line, sizeof(line), "SR JPG %lu ", static_cast<unsigned long>(off + o));
            for (size_t i = o; i < o + 64 && i < q.len; ++i)
                n += std::snprintf(line + n, sizeof(line) - n, "%02X", buf[i]);
            Serial.println(line);
        }
        last[0] = q.len >= 2 ? buf[q.len - 2] : last[1];
        last[1] = buf[q.len - 1];
    }
    Serial.printf("SR JPG END %ld\n", size);
    Serial.printf("SR jpeg %s: %ld bytes, SOF %dx%d (%s), EOI %s\n", rel, size, w, h,
                  w == 1280 && h == 948 ? "binned 1280x948 ok" : "NOT 1280x948",
                  last[0] == 0xFF && last[1] == 0xD9 ? "ok" : "MISSING");
    heap_caps_free(buf);
}

void cleanupRun()
{
    Resp r;
    char b[320];
    listCard();
    sd::job(cleanJob, nullptr);
    listCard();
    // A short session for the colour JPEG, checked, then removed like the rest.
    const int st = post("/api/cam/session", "{\"exp\":0.5,\"count\":3,\"gain\":1,\"target\":\"NIGHTTEST\"}", r);
    body(r, b, sizeof(b));
    Serial.printf("SR session -> %d %s\n", st, b);
    if (st == 202 && waitSession(b, sizeof(b), 900000))
    {
        char stack[128];
        bool found = false;
        if (jsonFlatString(b, std::strlen(b), "stack", stack, sizeof(stack), found) && stack[0])
            checkJpeg(stack);
    }
    else
        Serial.printf("SR session FAILED: %s\n", b);
    streamFor(3000);
    sd::job(cleanJob, nullptr);
    sd::refreshFreeSpace();
    vTaskDelay(pdMS_TO_TICKS(2000));
    get("/api/sd", r);
    body(r, b, sizeof(b));
    Serial.printf("SR card %s\n", b);
    listCard();
    Serial.println("SR DONE");
}
#endif

void nightRun()
{
    Resp r;
    char b[320];
#ifdef OAFE_SESSIONTEST_CLEANUP
    return cleanupRun();
#endif
    listCard();
#ifdef OAFE_SESSIONTEST_FILECHECK
    return fileCheck();
#endif
    streamFor(60000);
    for (const char *req : kNightRuns)
    {
        const int st = post("/api/cam/session", req, r);
        body(r, b, sizeof(b));
        Serial.printf("SR session %s -> %d %s\n", req, st, b);
        if (st != 202)
            continue;
        char id[48];
        bool found = false;
        jsonFlatString(b, std::strlen(b), "id", id, sizeof(id), found);
        const uint32_t t0 = millis();
        const bool ok     = waitSession(b, sizeof(b), 3600000);
        Serial.printf("SR session %s %s in %lu s: %s\n", id, ok ? "ok" : "FAILED",
                      static_cast<unsigned long>((millis() - t0) / 1000), b);
        streamFor(3000);  // the live view is back
    }
    get("/api/sd", r);
    body(r, b, sizeof(b));
    Serial.printf("SR card %s\n", b);
    Serial.println("SR DONE");
}
#endif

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
#ifdef OAFE_SESSIONTEST_NOFORMAT
    Serial.printf("SR START host %s, no-format night run, %u sessions\n", dotted,
                  static_cast<unsigned>(sizeof(kNightRuns) / sizeof(kNightRuns[0])));
    nightRun();
    vTaskDelete(nullptr);
#endif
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

    // A Moon start (m23): with the cap on it ends "nomoon" after the settle and the probes, and leaves no folder (an
    // empty "dir"). On the lit bench scene it may pass the check and run: the outcome is printed, nothing waits on it.
    st = post("/api/cam/session", "{\"moon\":true,\"count\":50}", r);
    body(r, b, sizeof(b));
    Serial.printf("SR moon start -> %d %s\n", st, b);
    if (st == 202)
    {
        waitSession(b, sizeof(b), 900000);
        const bool refused = std::strstr(b, "\"error\":\"nomoon\"") && std::strstr(b, "\"dir\":\"\"");
        Serial.printf("SR moon (cap on: nomoon, no folder) %s: %s\n", refused ? "ok" : "FAILED", b);
    }

    // Long exposures through the session code (8 s; 20 s takes the HTS branch, one frame as a single shot), the camera
    // settings and the live view after a session. All formatted away below.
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
    format();  // the card holds only the real sessions afterwards

    char firstId[48] = "", firstDir[96] = "";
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
        if (!firstDir[0])  // the run folder from the status body: what a re-stack names
            jsonFlatString(b, std::strlen(b), "dir", firstDir, sizeof(firstDir), found);
        char stack[128];
        if (ok && jsonFlatString(b, std::strlen(b), "stack", stack, sizeof(stack), found) && stack[0])
            dumpJpeg(id, stack);
    }
    if (firstId[0])
    {
        char req[160];
        std::snprintf(req, sizeof(req), "{\"dir\":\"%s\"}", firstDir);
        Serial.printf("SR re-stack %s -> %d\n", firstDir, post("/api/cam/stack", req, r));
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
