// Bench only (-DOAFE_CARDDUMP): copies files from the SD card to the PC over the USB serial port, read-only.
// Commands, one per line: "ls" -> "F <size> <path>" per file under /sd/OAFE and /sd/DCIM, then "LS END";
// "get <path>" -> "BEGIN <size>\n", the raw bytes, then "\nEND <crc32 hex>\n" (or "ERR"). All card access is an SD job.
#ifdef OAFE_CARDDUMP
#include <Arduino.h>
#include <dirent.h>
#include <esp_rom_crc.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <sys/stat.h>

#include <cstdio>
#include <cstring>

#include "hw/Sd.hpp"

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

bool getJob(void *p)
{
    const char *path = static_cast<const char *>(p);
    FILE *f          = std::fopen(path, "rb");
    if (!f)
        return false;
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    Serial.printf("BEGIN %ld\n", size);
    static uint8_t buf[4096];
    uint32_t crc = 0;
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0)
    {
        crc = esp_rom_crc32_le(crc, buf, n);
        size_t off = 0;
        while (off < n)
            off += Serial.write(buf + off, n - off);
    }
    std::fclose(f);
    Serial.printf("\nEND %08lx\n", static_cast<unsigned long>(crc));
    return true;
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
                {
                    if (!sd::job(getJob, line + 4))
                        Serial.println("ERR");
                }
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
    Serial.setTxTimeoutMs(1000);  // never drop: the PC reads every byte
    xTaskCreatePinnedToCore(run, "carddump", 4096, nullptr, 1, nullptr, tskNO_AFFINITY);
}
}  // namespace bridge::carddump
#endif
