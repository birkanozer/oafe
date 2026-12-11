// Bench only (-DOAFE_CARDDUMP): copies files from the SD card to the PC over the USB serial port, read-only.
// Commands, one per line: "ls" -> "F <size> <path>" per file under /sd/OAFE and /sd/DCIM, then "LS END";
// "get <path>" -> "BEGIN <size>\n", the raw bytes, then "\nEND <crc32 hex>\n" (or "ERR", also after BEGIN when the card
// read fails or the port stalls). All card access is an SD job.
#ifdef OAFE_CARDDUMP
#include <Arduino.h>
#include <dirent.h>
#include <esp_log.h>
#include <esp_rom_crc.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <sys/stat.h>

#include <cstdio>
#include <cstring>

#include "hw/Sd.hpp"
#include "net/Log.hpp"

namespace bridge::carddump
{
namespace
{
void list(const char *dir, int depth)
{
    DIR *d = opendir(dir);
    if (!d)
        return;
    while (dirent *e = readdir(d))
    {
        char path[300];
        std::snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
        if (e->d_type == DT_DIR)
        {
            if (depth < 4)
                list(path, depth + 1);
            continue;
        }
        struct stat st{};
        stat(path, &st);
        Serial.printf("F %ld %s\n", static_cast<long>(st.st_size), path);
    }
    closedir(d);
}

bool lsJob(void *)
{
    list("/sd/OAFE", 0);
    list("/sd/DCIM", 0);
    return true;
}

// A get: the card reads are SD jobs of one block each and the port writes happen in this task between them, so a
// stalled port never holds the SD task (probes and other jobs go on). Logs stay off the port meanwhile (blog's ring
// keeps its lines): a log line inside the data broke the CRC on the bench. A port that takes nothing for kStallMs ends
// the get with "ERR" (the PC's CRC check fails and it retries) instead of hanging.
constexpr uint32_t kStallMs = 20000;
constexpr size_t kBlock     = 16384;  // per SD job: 4 KB jobs would cost the old one-job get's throughput
struct Get
{
    const char *path;
    FILE *f;
    long size;
    uint8_t *buf;
    size_t got;
};
bool openJob(void *p)
{
    auto *g = static_cast<Get *>(p);
    g->f    = std::fopen(g->path, "rb");
    if (!g->f)
        return false;
    std::fseek(g->f, 0, SEEK_END);
    g->size = std::ftell(g->f);
    std::fseek(g->f, 0, SEEK_SET);
    return g->size >= 0;
}
bool readJob(void *p)
{
    auto *g = static_cast<Get *>(p);
    g->got  = std::fread(g->buf, 1, kBlock, g->f);
    return !std::ferror(g->f);
}
bool closeJob(void *p)
{
    std::fclose(static_cast<Get *>(p)->f);
    return true;
}

bool writeAll(const uint8_t *p, size_t n)
{
    uint32_t last = millis();
    for (size_t off = 0; off < n;)
    {
        const size_t w = Serial.write(p + off, n - off);
        off += w;
        if (w)
            last = millis();
        else if (millis() - last > kStallMs)
            return false;
    }
    return true;
}

void get(const char *path)
{
    static uint8_t buf[kBlock];
    Get g{path, nullptr, 0, buf, 0};
    if (!sd::job(openJob, &g))
    {
        if (g.f)
            sd::job(closeJob, &g);
        Serial.println("ERR");
        return;
    }
    // Setting "*" clears the per-tag levels: hw/Sd's sdmmc_init (NONE) is put back after.
    const esp_log_level_t level = esp_log_level_get("*"), sdmmc = esp_log_level_get("sdmmc_init");
    esp_log_level_set("*", ESP_LOG_NONE);
    blog::mute(true);
    Serial.printf("BEGIN %ld\n", g.size);
    uint32_t crc = 0;
    bool ok      = true;
    for (long sent = 0; ok && sent < g.size; sent += static_cast<long>(g.got))
    {
        ok = sd::job(readJob, &g) && g.got > 0 && writeAll(buf, g.got);
        crc = esp_rom_crc32_le(crc, buf, g.got);
    }
    sd::job(closeJob, &g);
    if (ok)
        Serial.printf("\nEND %08lx\n", static_cast<unsigned long>(crc));
    else
        Serial.println("\nERR");
    Serial.flush();
    blog::mute(false);
    esp_log_level_set("*", level);
    esp_log_level_set("sdmmc_init", sdmmc);
}

void run(void *)
{
    char line[300];
    size_t len = 0;
    for (;;)
    {
        while (Serial.available())
        {
            const int c = Serial.read();
            if (c == '\n' || c == '\r')
            {
                if (!len)
                    continue;
                line[len] = 0;
                len       = 0;
                if (!std::strcmp(line, "ls"))
                {
                    sd::job(lsJob, nullptr);
                    Serial.println("LS END");
                }
                else if (!std::strncmp(line, "get ", 4))
                    get(line + 4);
            }
            else if (len < sizeof(line) - 1)
                line[len++] = static_cast<char>(c);
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
}  // namespace

void begin()
{
    Serial.setTxTimeoutMs(1000);  // per ring-buffer wait; a short write is retried (writeAll)
    xTaskCreatePinnedToCore(run, "carddump", 4096, nullptr, 1, nullptr, tskNO_AFFINITY);
}
}  // namespace bridge::carddump
#endif
