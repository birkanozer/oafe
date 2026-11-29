#include "hw/Sd.hpp"

#include <Arduino.h>
#include <driver/sdmmc_host.h>
#include <esp_err.h>
#include <esp_log.h>
#include <esp_vfs_fat.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <sdmmc_cmd.h>

#include "BridgeConfig.hpp"
#include "core/SdApi.hpp"
#include "net/Http.hpp"

namespace bridge::sd
{
namespace
{
constexpr const char *kMount = "/sd";
constexpr size_t kMaxBody    = 64;  // {"confirm":"format"} is 20 bytes
// Idle priority on core 0: the loop (priority 1) runs on core 1 and never waits for it; httpd (5), lwIP and WiFi
// preempt it. Mount, probe and format block on the card's DMA most of the time. 6 KB: FatFs keeps LFN buffers on the
// stack here and esp_vfs_fat's mount/format call chain is deep.
constexpr uint32_t kStack      = 6144;
constexpr UBaseType_t kPrio    = tskIDLE_PRIORITY;
constexpr BaseType_t kCore     = 0;

// Shared with the httpd task. Only the httpd task sets busy (one handler at a time, so two POSTs never both get 202);
// only the SD task clears it, after the format's result is in `shared`.
portMUX_TYPE lock    = portMUX_INITIALIZER_UNLOCKED;
SdStatus shared{};          // what GET /api/sd answers
bool formatQueued    = false;
TaskHandle_t task    = nullptr;

// SD task only.
sdmmc_card_t *card  = nullptr;  // the mounted card (the FAT VFS owns it); nullptr = nothing mounted
bool seen           = false;    // a card answered and is published as present; cleared when it stops answering
bool noFat          = false;    // that card has no FAT we can mount: no remount try while it stays
uint8_t fatFails    = 0;        // ESP_FAIL mounts in a row on that card
int seenMfg         = 0;        // CID of that card, to tell it from a swapped one
int seenSerial      = 0;
// IDF maps FR_DISK_ERR / FR_NOT_READY to ESP_FAIL too, so one read glitch must not make a card with data "unformatted".
constexpr uint8_t kNoFatTries = 3;
uint64_t cardBytes  = 0;

// ponytail: stub until slice camera-live writes frames to the card; then true while a capture runs (format refused).
bool captureActive()
{
    return false;
}

sdmmc_host_t hostConfig()
{
    sdmmc_host_t h = SDMMC_HOST_DEFAULT();
    h.flags        = SDMMC_HOST_FLAG_1BIT | SDMMC_HOST_FLAG_DEINIT_ARG;
    return h;
}

sdmmc_slot_config_t slotConfig()
{
    sdmmc_slot_config_t s = SDMMC_SLOT_CONFIG_DEFAULT();
    s.clk                 = static_cast<gpio_num_t>(cfg::kSdClkPin);
    s.cmd                 = static_cast<gpio_num_t>(cfg::kSdCmdPin);
    s.d0                  = static_cast<gpio_num_t>(cfg::kSdD0Pin);
    // The S3 defaults put D1-D7 on camera (4, 12, 13) and PSRAM (35, 36) pins: never touch them.
    s.d1 = s.d2 = s.d3 = s.d4 = s.d5 = s.d6 = s.d7 = GPIO_NUM_NC;
    s.cd                  = SDMMC_SLOT_NO_CD;
    s.wp                  = SDMMC_SLOT_NO_WP;
    s.width               = 1;
    s.flags               = SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    return s;
}

esp_vfs_fat_mount_config_t mountConfig(bool formatIfNoFat)
{
    esp_vfs_fat_mount_config_t m = VFS_FAT_MOUNT_DEFAULT_CONFIG();
    m.format_if_mount_failed     = formatIfNoFat;
    m.max_files                  = 4;
    m.allocation_unit_size       = sdAllocUnit(cardBytes, cfg::kSdAllocUnit);  // used only when it formats
    return m;
}

uint64_t bytesOf(const sdmmc_card_t &c)
{
    return static_cast<uint64_t>(static_cast<uint32_t>(c.csd.capacity)) * static_cast<uint32_t>(c.csd.sector_size);
}

// Whether a card answers, without mounting it (so an unformatted card still shows its size). Host up and down again.
bool cardAnswers(sdmmc_card_t &c)
{
    const sdmmc_host_t h       = hostConfig();
    const sdmmc_slot_config_t s = slotConfig();
    if (sdmmc_host_init() != ESP_OK)
        return false;
    const bool ok = sdmmc_host_init_slot(h.slot, &s) == ESP_OK && sdmmc_card_init(&h, &c) == ESP_OK;
    sdmmc_host_deinit_slot(h.slot);
    return ok;
}

esp_err_t mount(bool formatIfNoFat)
{
    const sdmmc_host_t h            = hostConfig();
    const sdmmc_slot_config_t s     = slotConfig();
    const esp_vfs_fat_mount_config_t m = mountConfig(formatIfNoFat);
    const esp_err_t e               = esp_vfs_fat_sdmmc_mount(kMount, &h, &s, &m, &card);
    if (e != ESP_OK)
    {
        card = nullptr;
        Serial.printf("sd: mount: %s\n", esp_err_to_name(e));
    }
    return e;  // ESP_FAIL: the card answered but holds no FAT that mounts; anything else: card or driver error
}

void unmount()
{
    esp_vfs_fat_sdcard_unmount(kMount, card);
    card = nullptr;
}

uint32_t freeMB()
{
    uint64_t total = 0;
    uint64_t avail = 0;
    return esp_vfs_fat_info(kMount, &total, &avail) == ESP_OK ? bytesToMB(avail) : 0;
}

// Card fields only: `busy` belongs to the format handshake.
void publish(bool present, uint32_t freeMb, const char *error)
{
    portENTER_CRITICAL(&lock);
    shared.present = present;
    shared.sizeMB  = present ? bytesToMB(cardBytes) : 0;
    shared.freeMB  = freeMb;
    shared.error   = error;
    portEXIT_CRITICAL(&lock);
}

void probe()
{
    if (card)
    {
        if (sdmmc_get_status(card) == ESP_OK)
            return;
        Serial.println("sd: card gone");
        unmount();
        seen     = false;
        noFat    = false;
        fatFails = 0;
        publish(false, 0, nullptr);
        return;
    }
    sdmmc_card_t c{};
    if (!cardAnswers(c))
    {
        if (seen)
        {
            Serial.println("sd: card gone");
            seen     = false;
            noFat    = false;
            fatFails = 0;
            publish(false, 0, nullptr);
        }
        return;
    }
    const bool sameCard = c.cid.mfg_id == seenMfg && c.cid.serial == seenSerial;
    if (noFat && sameCard)
        return;  // the same card without a FAT: wait for it to go (or a format)
    if (!sameCard)
        fatFails = 0;
    seen              = true;
    seenMfg           = c.cid.mfg_id;
    seenSerial        = c.cid.serial;
    cardBytes         = bytesOf(c);
    const esp_err_t e = mount(false);
    fatFails          = e == ESP_FAIL ? fatFails + 1 : 0;
    noFat             = fatFails >= kNoFatTries;  // until then (and on other errors) it retries on the next probe
    Serial.printf("sd: card %lu MB, %s\n", static_cast<unsigned long>(bytesToMB(cardBytes)),
                  e == ESP_OK ? "mounted" : noFat ? "no FAT" : "mount failed");
    publish(true, e == ESP_OK ? freeMB() : 0, e == ESP_OK ? nullptr : noFat ? "unformatted" : "mount failed");
}

void format()
{
    // esp_vfs_fat_sdcard_format_cfg needs a mounted card: a card that is not mounted is mounted with format-if-no-FAT
    // first. The format below then runs on every path, so "format" always means formatted, even when that mount found
    // an existing FAT after all; an unformatted card is formatted (and TRIMmed) twice, which costs time only.
    bool ok = card || mount(true) == ESP_OK;
    if (ok)
    {
        cardBytes                    = bytesOf(*card);
        esp_vfs_fat_mount_config_t m = mountConfig(false);
        const esp_err_t e            = esp_vfs_fat_sdcard_format_cfg(kMount, card, &m);
        uint64_t total               = 0;
        uint64_t avail               = 0;
        // In this IDF, format_cfg remounts after f_mkfs and returns f_mkfs's result only. When that remount fails it
        // frees the card, deinits the host and unregisters /sd itself: /sd is then gone, and `card` must not be used
        // or unmounted again (double free).
        // ponytail: that path also leaks the IDF's context slot for the card (CONFIG_FATFS_VOLUME_COUNT is 2); the
        // stale entry keeps the freed card pointer, so a later mount may fail ("mount failed") until a reboot, at the
        // latest after the second such failure. Not seen on the bench yet. Upgrade path: reboot the bridge after a
        // second such failure; later an IDF fix, or our own f_mkfs on the raw card.
        if (esp_vfs_fat_info(kMount, &total, &avail) == ESP_ERR_INVALID_STATE)
        {
            card = nullptr;
            ok   = false;
            Serial.println("sd: format: remount failed, card released by the IDF");
        }
        else
        {
            ok = e == ESP_OK;
            if (!ok)
                Serial.printf("sd: format: %s\n", esp_err_to_name(e));
        }
    }
    const uint32_t freeMb = ok ? freeMB() : 0;
    if (!ok)
    {
        if (card)
            unmount();
        seen = false;  // the next probe starts over: present again within kSdProbeMs if the card still answers
    }
    noFat    = false;
    fatFails = 0;
    Serial.printf("sd: format %s\n", ok ? "done" : "FAILED");
    portENTER_CRITICAL(&lock);
    if (ok)
    {
        shared.present = true;
        shared.sizeMB  = bytesToMB(cardBytes);
        shared.freeMB  = freeMb;
        shared.error   = nullptr;
    }
    else
    {
        shared.present = false;  // matches seen = false, so a pulled card does not stay "present"
        shared.sizeMB  = 0;
        shared.freeMB  = 0;
        shared.error   = "format failed";
    }
    shared.busy  = false;
    formatQueued = false;
    portEXIT_CRITICAL(&lock);
}

void run(void *)
{
    for (;;)
    {
        portENTER_CRITICAL(&lock);
        const bool doFormat = formatQueued;
        portEXIT_CRITICAL(&lock);
        if (doFormat)
            format();
        else
            probe();
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(cfg::kSdProbeMs));  // a queued format wakes it early
    }
}

}  // namespace

esp_err_t getSd(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return http::sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"host\"}");
    portENTER_CRITICAL(&lock);
    const SdStatus s = shared;
    portEXIT_CRITICAL(&lock);
    char body[128];
    if (!sdStatusJson(s, body, sizeof(body)))
        return http::sendJson(req, "500 Internal Server Error", "{\"ok\":false,\"error\":\"internal\"}");
    return http::sendJson(req, "200 OK", body);
}

esp_err_t postFormat(httpd_req_t *req)
{
    char body[kMaxBody];
    const int got = http::readPost(req, body, sizeof(body));
    if (got < 0)
        return ESP_FAIL;

    portENTER_CRITICAL(&lock);
    const SdStatus s = shared;
    portEXIT_CRITICAL(&lock);
    // Parsed outside the lock. busy cannot turn true meanwhile (only this task sets it); a card pulled meanwhile makes
    // the format fail, which it reports.
    switch (sdFormatVerdict(body, static_cast<size_t>(got), s.present, s.busy, captureActive()))
    {
    case SdFormatVerdict::BadRequest:
        return http::sendJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"invalid\"}");
    case SdFormatVerdict::Busy:
        return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"busy\"}");
    case SdFormatVerdict::NoCard:
        return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"nocard\"}");
    case SdFormatVerdict::Start:
        break;
    }
    portENTER_CRITICAL(&lock);
    shared.busy  = true;  // before the reply, so the page's first poll already sees it
    formatQueued = true;
    portEXIT_CRITICAL(&lock);
    xTaskNotifyGive(task);
    return http::sendJson(req, "202 Accepted", "{\"ok\":true}");
}

bool begin()
{
    esp_log_level_set("sdmmc_init", ESP_LOG_NONE);  // a probe with no card fails card init every kSdProbeMs; our own lines say what happened
    return xTaskCreatePinnedToCore(run, "sd", kStack, nullptr, kPrio, &task, kCore) == pdPASS;
}
}  // namespace bridge::sd
