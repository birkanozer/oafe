#include "net/Log.hpp"
#include "hw/RobinUpdate.hpp"
#include "hw/Sd.hpp"

#include <Arduino.h>
#include <driver/sdmmc_host.h>
#include <esp_err.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_vfs_fat.h>
#include <ff.h>
#include <diskio_sdmmc.h>  // after ff.h: it uses BYTE
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <sdmmc_cmd.h>

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "BridgeConfig.hpp"
#include "core/SdApi.hpp"
#include "core/SdCheck.hpp"
#include "core/Nights.hpp"
#include "core/Session.hpp"
#include "core/Version.hpp"
#include "hw/BayerFix.hpp"
#include "hw/Catalog.hpp"
#include "hw/Session.hpp"
#include "net/Http.hpp"
#include "net/NetView.hpp"
#include "net/Sntp.hpp"

namespace bridge::sd
{
namespace
{
constexpr const char *kMount = "/sd";
constexpr size_t kMaxBody    = 64;  // {"confirm":"format"} is 20 bytes
// Priority 1 on core 0: the loop (priority 1) runs on core 1 and never waits for it; httpd (5), lwIP and WiFi
// preempt it. Mount, probe and format block on the card's DMA most of the time. 6 KB: FatFs keeps LFN buffers on the
// stack here and esp_vfs_fat's mount/format call chain is deep.
constexpr uint32_t kStack      = 10240;  // +2 KB for the folder check at mount (core/SdCheck: stat, readdir, the scan)
constexpr UBaseType_t kPrio    = tskIDLE_PRIORITY + 1;  // above IDLE0, which shared its time slices and halved card throughput
constexpr BaseType_t kCore     = 0;
// The BAYERPAT walk waits this long after the last job or post: a run of jobs (a solve's catalog reads, a stack's
// reads) leaves the queue empty between two of them, and a walk step there would slow each one down.
constexpr uint32_t kWalkQuietMs = 500;

// Shared with the httpd task. Only the httpd task sets busy (one handler at a time, so two POSTs never both get 202);
// only the SD task clears it, after the format's result is in `shared`.
portMUX_TYPE lock    = portMUX_INITIALIZER_UNLOCKED;
SdStatus shared{};          // what GET /api/sd answers
char checkJson[1024] = "";  // the last mount's folder check (core/SdCheck reportJson), "" = none for this card
bool layoutPending   = false;  // the card's layout is unknown: nothing written until Format or Use anyway
bool layoutQueued    = false;  // Use anyway asked (the SD task writes the marker and checks the card again)
bool formatQueued    = false;
TaskHandle_t task    = nullptr;
// The next S nnnn of NODATE (sessions and dark runs share it); 0 = no FAT mounted (scanned at each mount, 1 after
// a format).
uint32_t nextSession  = 0;
// Jobs (sd::job): one at a time (jobMutex, held by the caller until its job ran), run by this task between probes.
SemaphoreHandle_t jobMutex = nullptr;
SemaphoreHandle_t jobDone  = nullptr;
bool (*jobFn)(void *)      = nullptr;
void *jobCtx               = nullptr;
bool jobResult             = false;
// The one posted job (sd::post), run when no job() waits; its caller collects it with posted().
SemaphoreHandle_t postDone = nullptr;
bool (*postFn)(void *)     = nullptr;
void *postCtx              = nullptr;
bool postResult            = false;

// SD task only.
sdmmc_card_t *card  = nullptr;  // the mounted card (the FAT VFS owns it); nullptr = nothing mounted
uint32_t mounts     = 0;        // mountGen(): SD task only
bool seen           = false;    // a card answered and is published as present; cleared when it stops answering
bool noFat          = false;    // that card has no FAT we can mount: no remount try while it stays
uint8_t fatFails    = 0;        // ESP_FAIL mounts in a row on that card
int seenMfg         = 0;        // CID of that card, to tell it from a swapped one
int seenSerial      = 0;
// IDF maps FR_DISK_ERR / FR_NOT_READY to ESP_FAIL too, so one read glitch must not make a card with data "unformatted".
constexpr uint8_t kNoFatTries = 3;
uint64_t cardBytes  = 0;
// The driver's bounce for a read or write whose buffer is in PSRAM (FatFs' own sectors, a download's PSRAM chunk):
// one internal DMA block for life, taken in begin(). Without it every such transfer mallocs up to 8 KB of internal DMA
// RAM (16 sectors, halving down to 512 B, failing below): with the camera on that competed with WiFi's TX buffers and
// a failed malloc failed the read (bench t02/t02d). 4 sectors a transfer; nullptr: the driver mallocs as before.
constexpr size_t kBounceBytes = 2048;
void *bounce                  = nullptr;

sdmmc_host_t hostConfig()
{
    sdmmc_host_t h       = SDMMC_HOST_DEFAULT();
    h.flags              = SDMMC_HOST_FLAG_1BIT | SDMMC_HOST_FLAG_DEINIT_ARG;
    h.max_freq_khz       = cfg::kSdFreqKhz;
    h.dma_aligned_buffer = bounce;  // never freed by the driver (no SDMMC_HOST_FLAG_ALLOC_ALIGNED_BUF)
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
    ++mounts;  // a new volume, or none: an FF_DIR from before is stale either way
    const esp_err_t e               = esp_vfs_fat_sdmmc_mount(kMount, &h, &s, &m, &card);
    if (e != ESP_OK)
    {
        card = nullptr;
        blog::printf("sd: mount: %s\n", esp_err_to_name(e));
    }
    return e;  // ESP_FAIL: the card answered but holds no FAT that mounts; anything else: card or driver error
}

void unmount()
{
    esp_vfs_fat_sdcard_unmount(kMount, card);
    card = nullptr;
}

// The folder check's view of the card (core/SdCheck), POSIX on /sd. SD task only.
class CardFs : public sdcheck::Fs
{
  public:
    sdcheck::Kind kind(const std::string &path) override
    {
        struct stat sb {};
        if (stat(path.c_str(), &sb) != 0)
            return sdcheck::Kind::None;
        return S_ISDIR(sb.st_mode) ? sdcheck::Kind::Dir : sdcheck::Kind::File;
    }
    bool makeDir(const std::string &path) override { return mkdir(path.c_str(), 0775) == 0; }
    bool rename(const std::string &from, const std::string &to) override
    {
        return kind(to) == sdcheck::Kind::None && std::rename(from.c_str(), to.c_str()) == 0;  // never over a name
    }
    bool remove(const std::string &path) override { return std::remove(path.c_str()) == 0; }
    bool list(const std::string &dir, std::vector<sdcheck::Entry> &out) override
    {
        DIR *d = opendir(dir.c_str());
        if (d == nullptr)
            return false;
        while (const dirent *e = readdir(d))
            if (std::strcmp(e->d_name, ".") != 0 && std::strcmp(e->d_name, "..") != 0)
                out.push_back({e->d_name, e->d_type == DT_DIR});
        closedir(d);
        return true;
    }
    long head(const std::string &path, char *buf, size_t n) override
    {
        struct stat sb {};
        FILE *f = stat(path.c_str(), &sb) == 0 ? std::fopen(path.c_str(), "rb") : nullptr;
        if (!f)
            return -1;
        std::memset(buf, 0, n);
        const size_t got = std::fread(buf, 1, n, f);
        std::fclose(f);
        return got == n || got == static_cast<size_t>(sb.st_size) ? static_cast<long>(sb.st_size) : -1;
    }
    bool writeFile(const std::string &path, const char *text) override
    {
        FILE *f = std::fopen(path.c_str(), "wb");
        if (!f)
            return false;
        const bool ok = std::fputs(text, f) >= 0;
        return std::fclose(f) == 0 && ok;
    }
};

// The BAYERPAT walk's card id: CID serial << 32 | FAT volume serial (f_mkfs makes it from the size and the time, so two
// cards formatted alike by a Link without a clock could share it; the CID tells them apart). 0 = unknown.
uint64_t cardId()
{
    const BYTE pdrv = ff_diskio_get_pdrv_card(card);
    DWORD vsn       = 0;
    if (pdrv == 0xFF)
        return 0;
    const char drv[] = {static_cast<char>('0' + pdrv), ':', '\0'};
    if (f_getlabel(drv, nullptr, &vsn) != FR_OK || vsn == 0)
        return 0;
    return static_cast<uint64_t>(static_cast<uint32_t>(seenSerial)) << 32 | vsn;
}

bool cardAnswersNow() { return card != nullptr && sdmmc_get_status(card) == ESP_OK; }

// At every mount, before the card is published as mounted (so no job or file download can run yet): the
// folder check and repair, its report in /OAFE/boot-check.txt and GET /api/sd, then the catalog's header. Never formats.
// A card whose layout is unknown (core/SdCheck) gets nothing written: `layoutPending` until Format or Use anyway, and
// writable() is false meanwhile, so no writer reaches it (readers do: mounted()).
void checkCard(bool useAnyway = false)
{
    CardFs fs;
    const uint32_t t0       = millis();
    const sdcheck::Report r = sdcheck::check(fs, kMount, useAnyway);
    if (!r.unknown)
    {
        const std::string text = sdcheck::reportText(r, kBridgeVersion);
        if (FILE *f = std::fopen("/sd/OAFE/boot-check.txt", "w"))
        {
            std::fwrite(text.data(), 1, text.size(), f);
            std::fclose(f);
        }
    }
    char json[sizeof(checkJson)];
    if (!sdcheck::reportJson(r, json, sizeof(json)))
        std::snprintf(json, sizeof(json), "{\"state\":\"%s\",%s\"unstacked\":%d,\"errors\":%d,\"strangers\":%d}",
                      r.unknown ? "unknown" : r.errors ? "errors" : "repaired",
                      r.markerFailed ? "\"error\":\"marker\"," : "", r.unstacked, r.errors, r.strangers);
    portENTER_CRITICAL(&lock);
    std::memcpy(checkJson, json, sizeof(checkJson));
    layoutPending = r.unknown;
    portEXIT_CRITICAL(&lock);
    blog::printf("sd: check: %d created, %d temp removed, %d unstacked, %d errors, layout %s (%d not the Link's)%s "
                 "(%lu ms, sd stack left %u)\n",
                 r.created, r.removed, r.unstacked, r.errors, r.unknown ? "UNKNOWN, nothing written" : "ok", r.strangers,
                 r.marked ? ", marker written" : "", static_cast<unsigned long>(millis() - t0),
                 static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
    catalog::onMount();  // reads only: the catalogs serve solves and the search on an unknown card too
    bayerfix::arm(cardId());  // the old binned FITS' BAYERPAT, in steps once the card is writable (the loop below)
}

void forgetCard()
{
    portENTER_CRITICAL(&lock);
    checkJson[0]  = '\0';
    layoutPending = false;
    portEXIT_CRITICAL(&lock);
    catalog::onUnmount();
    bayerfix::disarm();
}

uint32_t freeMB()
{
    uint64_t total = 0;
    uint64_t avail = 0;
    return esp_vfs_fat_info(kMount, &total, &avail) == ESP_OK ? bytesToMB(avail) : 0;
}

// Card fields only: `busy` belongs to the format handshake. nextSeq: the next S nnnn (0 = no FAT mounted).
void publish(bool present, uint32_t freeMb, const char *error, uint32_t nextSeq = 0)
{
    portENTER_CRITICAL(&lock);
    shared.present = present;
    shared.sizeMB  = present ? bytesToMB(cardBytes) : 0;
    shared.freeMB  = freeMb;
    shared.error   = error;
    nextSession    = nextSeq;
    portEXIT_CRITICAL(&lock);
}

// The number after the highest S nnnn in NODATE's RAWS, STACKED (a JPEG named as its run, kept when its folder went)
// and DARKRUNS, and in DARKS/RUNS (1 when there is none).
uint32_t scanNextSession()
{
    uint32_t max = 0;
    for (const char *dir : {"/sd/OAFE/NIGHTS/NODATE/RAWS", "/sd/OAFE/NIGHTS/NODATE/STACKED",
                            "/sd/OAFE/NIGHTS/NODATE/DARKRUNS", "/sd/OAFE/DARKS/RUNS"})
    {
        DIR *d = opendir(dir);
        if (d == nullptr)
            continue;
        while (const dirent *e = readdir(d))
        {
            char name[sizeof(e->d_name)];
            std::snprintf(name, sizeof(name), "%s", e->d_name);
            const size_t n = std::strlen(name);
            if (n > 4 && std::strcmp(name + n - 4, ".jpg") == 0)
                name[n - 4] = '\0';  // a STACKED JPEG's run name
            const uint32_t i = sessionSeqOf(name);
            max              = i > max ? i : max;
        }
        closedir(d);
    }
    return max + 1;
}

void probe()
{
    if (card)
    {
        if (sdmmc_get_status(card) == ESP_OK)
            return;
        blog::printf("sd: card gone\n");
        unmount();
        seen     = false;
        noFat    = false;
        fatFails = 0;
        forgetCard();
        publish(false, 0, nullptr);
        return;
    }
    sdmmc_card_t c{};
    if (!cardAnswers(c))
    {
        if (seen)
        {
            blog::printf("sd: card gone\n");
            seen     = false;
            noFat    = false;
            fatFails = 0;
            forgetCard();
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
    blog::printf("sd: card %lu MB, %s\n", static_cast<unsigned long>(bytesToMB(cardBytes)),
                  e == ESP_OK ? "mounted" : noFat ? "no FAT" : "mount failed");
    if (e == ESP_OK)
        checkCard();
    else
        forgetCard();  // unreadable: reported (GET /api/sd "check"), never formatted on its own
    publish(true, e == ESP_OK ? freeMB() : 0, e == ESP_OK ? nullptr : noFat ? "unformatted" : "mount failed",
            e == ESP_OK ? scanNextSession() : 0);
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
        ++mounts;  // the format remounts the volume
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
            blog::printf("sd: format: remount failed, card released by the IDF\n");
        }
        else
        {
            ok = e == ESP_OK;
            if (!ok)
                blog::printf("sd: format: %s\n", esp_err_to_name(e));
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
    blog::printf("sd: format %s\n", ok ? "done" : "FAILED");
    if (ok)
    {
        bayerfix::forget();  // the same volume serial without a clock: the reformatted card is walked again
        checkCard();         // the empty card gets its folders
    }
    else
        forgetCard();
    portENTER_CRITICAL(&lock);
    if (ok)
    {
        shared.present = true;
        shared.sizeMB  = bytesToMB(cardBytes);
        shared.freeMB  = freeMb;
        shared.error   = nullptr;
        nextSession    = 1;  // NODATE went with the rest
    }
    else
    {
        shared.present = false;  // matches seen = false, so a pulled card does not stay "present"
        shared.sizeMB  = 0;
        shared.freeMB  = 0;
        shared.error   = "format failed";
        nextSession    = 0;
    }
    shared.busy  = false;
    formatQueued = false;
    portEXIT_CRITICAL(&lock);
}

// Use anyway (POST /api/sd/layout): the marker, then the folder check again, now as the Link's card (its folders made,
// temp files, the catalog's header); the unknown entries stay as they are and are never listed.
void useAnyway()
{
    blog::printf("sd: use anyway\n");
    if (card != nullptr)
        checkCard(true);  // a marker that cannot be written: still unknown, "error":"marker" in GET /api/sd
    portENTER_CRITICAL(&lock);
    layoutQueued = false;
    portEXIT_CRITICAL(&lock);
}

// What the BAYERPAT walk steps aside for: a job or post waiting, a format or layout choice, a session, a file transfer,
// listing or delete, a catalog upload or build.
bool walkHeld()
{
    portENTER_CRITICAL(&lock);
    const bool queued = jobFn || postFn || formatQueued || layoutQueued;
    portEXIT_CRITICAL(&lock);
    return queued || session::busy() || session::fileBusy() || catalog::busy();
}

void run(void *)
{
    uint32_t lastProbe = 0, lastJob = 0;
    for (;;)
    {
        portENTER_CRITICAL(&lock);
        const bool doFormat = formatQueued;
        bool (*fn)(void *)  = jobFn;
        void *ctx           = jobCtx;
        jobFn               = nullptr;
        const bool isPost   = !fn && postFn;
        if (isPost)
        {
            fn     = postFn;
            ctx    = postCtx;
            postFn = nullptr;
        }
        portEXIT_CRITICAL(&lock);
        if (fn)
        {
            // A job (session frames, session.txt, the stacker's reads and writes, a download's read): it fails without a
            // mounted card, but it still runs, so a close after a pulled card frees its FILE (the unmount dropped the fd
            // and /sd itself: POSIX calls fail on their own; direct FatFs calls check cardUp()).
            const bool ran = fn(ctx);
            const bool ok  = card != nullptr && ran;
            (isPost ? postResult : jobResult) = ok;
            lastJob                           = millis();
            xSemaphoreGive(isPost ? postDone : jobDone);
            if (!ok && card && sdmmc_get_status(card) != ESP_OK)
                probe();  // a failed job on a card that stopped answering: unmount now
            continue;  // more jobs usually follow at once
        }
        portENTER_CRITICAL(&lock);
        const bool doLayout = layoutQueued && !doFormat;
        portEXIT_CRITICAL(&lock);
        // The BAYERPAT walk: one file (or one folder listing) a pass, while nothing else wants the card; the card is still
        // probed every kSdProbeMs meanwhile (removal, free space).
        const bool canWalk = !doLayout && !doFormat && bayerfix::pending() && writable() && !walkHeld() &&
                             millis() - lastJob >= kWalkQuietMs;
        const bool fixStep = canWalk && millis() - lastProbe < cfg::kSdProbeMs;
        if (doLayout)
            useAnyway();
        else if (doFormat)
            format();
        else if (fixStep)
            bayerfix::step(cardAnswersNow);
        else
        {
            probe();
            lastProbe = millis();
        }
        // A queued format, layout choice or job wakes it early; during a walk it waits one tick (the idle task runs), and
        // a walk held off only by the quiet time waits that out.
        const bool quietOnly = !canWalk && bayerfix::pending() && writable() && !walkHeld();
        ulTaskNotifyTake(pdTRUE, canWalk ? 1 : pdMS_TO_TICKS(quietOnly ? kWalkQuietMs : cfg::kSdProbeMs));
    }
}

}  // namespace

const char *statusBody(char *out, size_t cap)
{
    char check[sizeof(checkJson)];
    portENTER_CRITICAL(&lock);
    SdStatus s = shared;
    std::memcpy(check, checkJson, sizeof(check));
    portEXIT_CRITICAL(&lock);
    s.check = check[0] && s.present && !s.busy ? check : nullptr;
    return sdStatusJson(s, out, cap) ? "200 OK" : nullptr;
}

esp_err_t getSd(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return http::sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"host\"}");
    char body[128 + sizeof(checkJson)];
    return http::sendBody(req, statusBody(body, sizeof(body)), body);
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
    switch (sdFormatVerdict(body, static_cast<size_t>(got), s.present, s.busy,
                            session::busy() || session::fileBusy() || catalog::busy() || robinfw::busy()))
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

esp_err_t postLayout(httpd_req_t *req)
{
    char body[kMaxBody];
    const int got = http::readPost(req, body, sizeof(body));
    if (got < 0)
        return ESP_FAIL;
    portENTER_CRITICAL(&lock);
    const SdStatus s   = shared;
    const bool pending = layoutPending;
    portEXIT_CRITICAL(&lock);
    switch (sdLayoutVerdict(body, static_cast<size_t>(got), s.present && s.error == nullptr, s.busy || layoutQueued, pending))
    {
    case SdLayoutVerdict::BadRequest:
        return http::sendJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"invalid\"}");
    case SdLayoutVerdict::NoCard:
        return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"nocard\"}");
    case SdLayoutVerdict::Busy:
        return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"busy\"}");
    case SdLayoutVerdict::NotPending:
        return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"notpending\"}");
    case SdLayoutVerdict::Start:
        break;
    }
    portENTER_CRITICAL(&lock);
    layoutQueued = true;  // the SD task writes the marker and checks the card again
    portEXIT_CRITICAL(&lock);
    xTaskNotifyGive(task);
    return http::sendJson(req, "202 Accepted", "{\"ok\":true}");
}

bool job(bool (*fn)(void *), void *ctx)
{
    if (jobMutex == nullptr || xSemaphoreTake(jobMutex, portMAX_DELAY) != pdTRUE)
        return false;
    xSemaphoreTake(jobDone, 0);
    portENTER_CRITICAL(&lock);
    jobFn  = fn;
    jobCtx = ctx;
    portEXIT_CRITICAL(&lock);
    xTaskNotifyGive(task);
    xSemaphoreTake(jobDone, portMAX_DELAY);  // the SD task always finishes a job (card errors end it early)
    const bool ok = jobResult;
    xSemaphoreGive(jobMutex);
    return ok;
}

bool cardUp() { return card != nullptr; }
uint32_t mountGen() { return mounts; }

namespace
{
constexpr int kMaxKept = 8;  // a catalog build keeps 2, an object query 1, a download 1, a stack 2 (its JPEG part, the FITS it reads back)
struct Kept
{
    FILE *f;
    uint32_t gen;
};
Kept kept[kMaxKept] = {};  // SD task only
Kept *keptOf(FILE *f)
{
    for (Kept &k : kept)
        if (f && k.f == f)
            return &k;
    return nullptr;
}
}  // namespace

FILE *open(const char *path, const char *mode)
{
    Kept *slot = nullptr;
    for (Kept &k : kept)
        if (!slot && !k.f)
            slot = &k;
    FILE *f = slot ? std::fopen(path, mode) : nullptr;
    if (f)
        *slot = Kept{f, mounts};
    return f;
}

bool live(FILE *f)
{
    const Kept *k = keptOf(f);
    return card != nullptr && (!k || k->gen == mounts);
}

bool close(FILE *f)
{
    if (!f)
        return false;
    Kept *k          = keptOf(f);
    const bool stale = !live(f);
    if (k)
        *k = Kept{};
    if (stale)
        f->_file = -1;  // its fd may be a new volume's file now: fclose frees the FILE, close(-1) fails harmlessly
    return std::fclose(f) == 0 && !stale;
}

void post(bool (*fn)(void *), void *ctx)
{
    xSemaphoreTake(postDone, 0);
    portENTER_CRITICAL(&lock);
    postFn  = fn;
    postCtx = ctx;
    portEXIT_CRITICAL(&lock);
    xTaskNotifyGive(task);
}

bool posted()
{
    xSemaphoreTake(postDone, portMAX_DELAY);  // the SD task always finishes a job (card errors end it early)
    return postResult;
}

bool mounted()
{
    portENTER_CRITICAL(&lock);
    const bool m = shared.present && shared.error == nullptr && !shared.busy;
    portEXIT_CRITICAL(&lock);
    return m;
}

bool writable()
{
    portENTER_CRITICAL(&lock);
    const bool w = shared.present && shared.error == nullptr && !shared.busy && !layoutPending;
    portEXIT_CRITICAL(&lock);
    return w;
}

bool layoutUnknown()
{
    portENTER_CRITICAL(&lock);
    const bool p = layoutPending && shared.present && shared.error == nullptr;
    portEXIT_CRITICAL(&lock);
    return p;
}

const char *cardError() { return layoutUnknown() ? "layout" : "nocard"; }

const char *cardErrorJson()
{
    return layoutUnknown() ? "{\"ok\":false,\"error\":\"layout\"}" : "{\"ok\":false,\"error\":\"nocard\"}";
}

uint32_t freeSpaceMB()
{
    portENTER_CRITICAL(&lock);
    const uint32_t f = shared.freeMB;
    portEXIT_CRITICAL(&lock);
    return f;
}

namespace
{
bool freeJob(void *)
{
    const uint32_t f = freeMB();
    portENTER_CRITICAL(&lock);
    shared.freeMB = f;
    portEXIT_CRITICAL(&lock);
    return true;
}
}  // namespace

void refreshFreeSpace()
{
    job(freeJob, nullptr);
}

bool formatting()
{
    portENTER_CRITICAL(&lock);
    const bool b = shared.busy;
    portEXIT_CRITICAL(&lock);
    return b;
}

uint32_t reserveSessionSeq()
{
    portENTER_CRITICAL(&lock);
    const uint32_t seq = nextSession >= 1 && nextSession <= kSessionSeqMax ? nextSession++ : 0;
    portEXIT_CRITICAL(&lock);
    return seq;
}

unsigned stackLeft() { return task ? static_cast<unsigned>(uxTaskGetStackHighWaterMark(task)) : 0; }

bool begin()
{
    jobMutex = xSemaphoreCreateMutex();
    jobDone  = xSemaphoreCreateBinary();
    postDone = xSemaphoreCreateBinary();
    if (jobMutex == nullptr || jobDone == nullptr || postDone == nullptr)
        return false;
    bounce = heap_caps_malloc(kBounceBytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);  // a heap block: the driver sizes it
    esp_log_level_set("sdmmc_init", ESP_LOG_NONE);  // a probe with no card fails card init every kSdProbeMs; our own lines say what happened
    return xTaskCreatePinnedToCore(run, "sd", kStack, nullptr, kPrio, &task, kCore) == pdPASS;
}
}  // namespace bridge::sd
