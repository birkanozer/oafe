#include "net/Log.hpp"
#include "hw/RobinUpdate.hpp"
#include "hw/Sd.hpp"

#include <Arduino.h>
#include <driver/sdmmc_host.h>
#include <esp_err.h>
#include <esp_log.h>
#include <esp_vfs_fat.h>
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
// stack here and esp_vfs_fat's mount/format call chain is deep; 8 KB since it also writes captures (the capture log
// line prints the stack left, to trim it from bench numbers).
constexpr uint32_t kStack      = 10240;  // +2 KB for the folder check at mount (core/SdCheck: stat, readdir, the scan)
constexpr UBaseType_t kPrio    = tskIDLE_PRIORITY + 1;  // above IDLE0, which shared its time slices and halved card throughput
constexpr BaseType_t kCore     = 0;

// Shared with the httpd task. Only the httpd task sets busy (one handler at a time, so two POSTs never both get 202);
// only the SD task clears it, after the format's result is in `shared`.
portMUX_TYPE lock    = portMUX_INITIALIZER_UNLOCKED;
SdStatus shared{};          // what GET /api/sd answers
char checkJson[1024] = "";  // the last mount's folder check (core/SdCheck reportJson), "" = none for this card
bool layoutPending   = false;  // the card's layout is unknown: nothing written until Format or Use anyway
bool layoutQueued    = false;  // Use anyway asked (the SD task writes the marker and checks the card again)
bool formatQueued    = false;
TaskHandle_t task    = nullptr;
// Camera captures. Only the httpd task reserves (one handler at a time); the camera task hands the frame over (capBuf)
// or gives up; only the SD task (or a give-up) ends it.
bool capActive        = false;    // from the reservation until the write ends
CaptureState capState = CaptureState::Idle;
char capPath[kShotPathMax] = "";  // the last reserved file (card path; the SD task adds "-<n>" when the name is taken)
char capTarget[nights::kTargetMax + 1] = "";  // the reserved shot's target ("" = SHOT), for shots.txt
uint32_t capUtc       = 0;        // its UTC time, 0 = no clock (NODATE)
char capExposure[16]  = "";       // shots.txt's exposure and gain of the frame, from the camera task
char capGain[16]      = "";
uint8_t *capBuf       = nullptr;  // the frame waiting for the SD task (heap_caps_malloc'd by the camera task)
size_t capLen         = 0;
// The next S nnnn of NODATE (sessions, dark runs and shots share it); 0 = no FAT mounted (scanned at each mount, 1 after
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
bool seen           = false;    // a card answered and is published as present; cleared when it stops answering
bool noFat          = false;    // that card has no FAT we can mount: no remount try while it stays
uint8_t fatFails    = 0;        // ESP_FAIL mounts in a row on that card
int seenMfg         = 0;        // CID of that card, to tell it from a swapped one
int seenSerial      = 0;
// IDF maps FR_DISK_ERR / FR_NOT_READY to ESP_FAIL too, so one read glitch must not make a card with data "unformatted".
constexpr uint8_t kNoFatTries = 3;
uint64_t cardBytes  = 0;

sdmmc_host_t hostConfig()
{
    sdmmc_host_t h = SDMMC_HOST_DEFAULT();
    h.flags        = SDMMC_HOST_FLAG_1BIT | SDMMC_HOST_FLAG_DEINIT_ARG;
    h.max_freq_khz = cfg::kSdFreqKhz;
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
    bool writeFile(const std::string &path, const char *text) override
    {
        FILE *f = std::fopen(path.c_str(), "wb");
        if (!f)
            return false;
        const bool ok = std::fputs(text, f) >= 0;
        return std::fclose(f) == 0 && ok;
    }
};

// At every mount, before the card is published as mounted (so no job, capture or file download can run yet): the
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
}

void forgetCard()
{
    portENTER_CRITICAL(&lock);
    checkJson[0]  = '\0';
    layoutPending = false;
    portEXIT_CRITICAL(&lock);
    catalog::onUnmount();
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

// The number after the highest S nnnn in NODATE's RAWS, STACKED (a JPEG named as its run, kept when its folder went),
// DARKRUNS and SHOTS (1 when there is none).
uint32_t scanNextSession()
{
    uint32_t max = 0;
    for (const char *dir : {"/sd/OAFE/NIGHTS/NODATE/RAWS", "/sd/OAFE/NIGHTS/NODATE/STACKED",
                            "/sd/OAFE/NIGHTS/NODATE/DARKRUNS", "/sd/OAFE/NIGHTS/NODATE/SHOTS"})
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

// mkdir of every folder on the way to `dir` (absolute, below /sd); EEXIST is fine, any other failure shows at fopen.
void makeDirs(const char *dir)
{
    char part[kShotPathMax + 8];
    for (const char *p = std::strchr(dir + 4, '/'); p; p = std::strchr(p + 1, '/'))
    {
        std::snprintf(part, sizeof(part), "%.*s", static_cast<int>(p - dir), dir);
        mkdir(part, 0775);
    }
    mkdir(dir, 0775);
}

// One shot to the card (SD task): the reserved name in its SHOTS folder (made if missing; a taken name gets "-<n>", never
// overwritten), the bytes from `write` (false: the file is removed), the shots.txt line, then the capture state.
bool saveShot(bool (*write)(FILE *f, void *ctx), void *ctx, const char *exposure, const char *gain)
{
    char rel[kShotPathMax];
    portENTER_CRITICAL(&lock);
    const uint32_t utc = capUtc;
    std::memcpy(rel, capPath, sizeof(rel));
    char target[sizeof(capTarget)];
    std::memcpy(target, capTarget, sizeof(target));
    portEXIT_CRITICAL(&lock);
    char dir[kShotPathMax + 8], path[kShotPathMax + 8];
    const char *name = std::strrchr(rel, '/');
    std::snprintf(dir, sizeof(dir), "%s/%.*s", kMount, name ? static_cast<int>(name - rel) : 0, rel);
    name             = name ? name + 1 : rel;
    std::snprintf(path, sizeof(path), "%s/%s", dir, name);
    bool ok = false;
    if (card)  // nullptr: gone since the reservation (a failed format remount); a pulled card fails at fopen/fwrite
    {
        makeDirs(dir);
        struct stat st{};
        char alt[48];
        for (int n = 1; n <= 99 && stat(path, &st) == 0; ++n)  // taken (two shots in one second): never overwritten
            if (clashName(name, n, true, alt, sizeof(alt)))
                std::snprintf(path, sizeof(path), "%s/%s", dir, alt);
        FILE *f = stat(path, &st) != 0 ? std::fopen(path, "wb") : nullptr;
        if (f)
        {
            ok = write(f, ctx);
            ok = std::fclose(f) == 0 && ok;
            if (!ok)
                std::remove(path);  // no half file
        }
    }
    if (ok)
    {
        char iso[24], line[160], log[kShotPathMax + 24];
        const bool dated = nights::isoOf(utc, iso, sizeof(iso));
        shotLine(dated ? iso : nullptr, std::strrchr(path, '/') + 1, exposure, gain, target, line, sizeof(line));
        std::snprintf(log, sizeof(log), "%s/shots.txt", dir);
        if (FILE *t = std::fopen(log, "a"))
        {
            std::fputs(line, t);
            std::fclose(t);
        }
    }
    const uint32_t freeMb = ok ? freeMB() : 0;
    blog::printf("sd: capture %s %s, sd stack left %u\n", path, ok ? "saved" : "FAILED",
                 static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
    portENTER_CRITICAL(&lock);
    if (ok)
    {
        shared.freeMB = freeMb;
        std::snprintf(capPath, sizeof(capPath), "%s", path + std::strlen(kMount) + 1);  // the name it got
    }
    capState  = ok ? CaptureState::Saved : CaptureState::Failed;
    capActive = false;
    portEXIT_CRITICAL(&lock);
    return ok;
}

struct Bytes
{
    const uint8_t *p;
    size_t n;
};
bool writeBytes(FILE *f, void *ctx)
{
    const auto *b = static_cast<const Bytes *>(ctx);
    return std::fwrite(b->p, 1, b->n, f) == b->n;
}

void writeCapture()
{
    char exposure[sizeof(capExposure)], gain[sizeof(capGain)];
    portENTER_CRITICAL(&lock);
    uint8_t *buf     = capBuf;
    const size_t len = capLen;
    std::memcpy(exposure, capExposure, sizeof(exposure));
    std::memcpy(gain, capGain, sizeof(gain));
    capBuf           = nullptr;
    portEXIT_CRITICAL(&lock);
    Bytes b{buf, len};
    saveShot(writeBytes, &b, exposure, gain);
    std::free(buf);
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
        checkCard();  // the empty card gets its folders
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

void run(void *)
{
    for (;;)
    {
        portENTER_CRITICAL(&lock);
        const bool doFormat = formatQueued;
        const bool doWrite  = capBuf != nullptr;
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
            // A job (session frames, session.txt, the stacker's reads and writes, a download's read): only on a mounted card.
            const bool ok = card != nullptr && fn(ctx);
            (isPost ? postResult : jobResult) = ok;
            xSemaphoreGive(isPost ? postDone : jobDone);
            if (!ok && card && sdmmc_get_status(card) != ESP_OK)
                probe();  // a failed job on a card that stopped answering: unmount now
            continue;  // more jobs usually follow at once
        }
        // Never both: a format is refused while a capture is reserved, a capture while a format is queued.
        portENTER_CRITICAL(&lock);
        const bool doLayout = layoutQueued && !doFormat;
        portEXIT_CRITICAL(&lock);
        if (doLayout)
            useAnyway();
        else if (doFormat)
            format();
        else if (doWrite)
            writeCapture();
        else
            probe();
        if (!doWrite)  // after a capture: probe at once (the card may be gone), then the period again
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(cfg::kSdProbeMs));  // a queued format or capture wakes it early
    }
}

}  // namespace

bool captureActive()
{
    portENTER_CRITICAL(&lock);
    const bool active = capActive;
    portEXIT_CRITICAL(&lock);
    return active;
}

CaptureVerdict reserveCapture(char *file, size_t cap, uint32_t phoneUtc, const char *ext, const char *target)
{
    const int64_t ms   = phoneUtc ? 0 : sntp::utcMs();  // not under the spinlock
    const uint32_t utc = phoneUtc ? phoneUtc : ms > 0 ? static_cast<uint32_t>(ms / 1000) : 0;
    const bool dated   = utc >= nights::kClockFrom;
    uint32_t seq       = 0;
    char tgt[sizeof(capTarget)];  // formatted here: no snprintf with interrupts off
    std::snprintf(tgt, sizeof(tgt), "%s", target ? target : "");
    portENTER_CRITICAL(&lock);
    const CaptureVerdict v = sdCaptureVerdict(shared.present, shared.present && shared.error == nullptr && !layoutPending,
                                              shared.busy,
                                              capActive, nextSession, dated);
    if (v == CaptureVerdict::Start)
    {
        if (!dated)
            seq = nextSession++;
        capActive  = true;
        capState   = CaptureState::Busy;
        capPath[0] = '\0';
        capUtc     = dated ? utc : 0;
        std::memcpy(capTarget, tgt, sizeof(capTarget));
    }
    portEXIT_CRITICAL(&lock);
    if (v != CaptureVerdict::Start)
        return v;
    nights::Stamp st;
    char path[kShotPathMax] = "";
    const nights::Site site = netview::readSite();  // the night of a shot follows the site as a session's does
    if (!nights::stampOf(dated ? utc : 0, seq, site, st) || !capturePath(st, target, path, sizeof(path), ext))
    {
        abortCapture();  // never: the verdict checked the seq
        return CaptureVerdict::Full;
    }
    portENTER_CRITICAL(&lock);
    std::memcpy(capPath, path, sizeof(capPath));
    portEXIT_CRITICAL(&lock);
    std::snprintf(file, cap, "%s", path);
    return v;
}

void submitCapture(uint8_t *jpeg, size_t len, const char *exposure, const char *gain)
{
    portENTER_CRITICAL(&lock);
    capBuf = jpeg;
    capLen = len;
    std::snprintf(capExposure, sizeof(capExposure), "%s", exposure);
    std::snprintf(capGain, sizeof(capGain), "%s", gain);
    portEXIT_CRITICAL(&lock);
    xTaskNotifyGive(task);
}

void abortCapture()
{
    portENTER_CRITICAL(&lock);
    capState  = CaptureState::Failed;
    capActive = false;
    portEXIT_CRITICAL(&lock);
}

CaptureState captureStatus(char *file, size_t cap)
{
    char path[kShotPathMax];
    portENTER_CRITICAL(&lock);
    const CaptureState st = capState;
    std::memcpy(path, capPath, sizeof(path));
    portEXIT_CRITICAL(&lock);
    std::snprintf(file, cap, "%s", st == CaptureState::Idle ? "" : path);
    return st;
}

bool captureWriting(char *dir, size_t cap)
{
    char path[kShotPathMax];
    portENTER_CRITICAL(&lock);
    const bool active = capActive;
    std::memcpy(path, capPath, sizeof(path));
    portEXIT_CRITICAL(&lock);
    const char *slash = std::strrchr(path, '/');
    // Before the name is set (a few lines in reserveCapture): every night's SHOTS folder holds still, "OAFE/NIGHTS".
    std::snprintf(dir, cap, "%.*s", slash ? static_cast<int>(slash - path) : 11, slash ? path : "OAFE/NIGHTS");
    if (!active)
        dir[0] = '\0';
    return active;
}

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
    switch (sdFormatVerdict(body, static_cast<size_t>(got), s.present, s.busy, captureActive() || session::busy() || session::fileBusy() || catalog::busy() ||
                                                                         robinfw::busy()))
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

namespace
{
struct ShotJob
{
    bool (*write)(FILE *f, void *ctx);
    void *ctx;
    const char *exposure;
    const char *gain;
};
}  // namespace

bool writeShot(bool (*write)(FILE *f, void *ctx), void *ctx, const char *exposure, const char *gain)
{
    ShotJob j{write, ctx, exposure, gain};
    const bool ran = job([](void *p) {
        auto *s = static_cast<ShotJob *>(p);
        return saveShot(s->write, s->ctx, s->exposure, s->gain);
    }, &j);
    if (!ran)
    {
        portENTER_CRITICAL(&lock);
        const bool still = capActive;  // no FAT mounted: the job never ran, the reservation ends here
        capActive        = false;
        if (still)
            capState = CaptureState::Failed;
        portEXIT_CRITICAL(&lock);
    }
    return ran;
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

bool begin()
{
    jobMutex = xSemaphoreCreateMutex();
    jobDone  = xSemaphoreCreateBinary();
    postDone = xSemaphoreCreateBinary();
    if (jobMutex == nullptr || jobDone == nullptr || postDone == nullptr)
        return false;
    esp_log_level_set("sdmmc_init", ESP_LOG_NONE);  // a probe with no card fails card init every kSdProbeMs; our own lines say what happened
    return xTaskCreatePinnedToCore(run, "sd", kStack, nullptr, kPrio, &task, kCore) == pdPASS;
}
}  // namespace bridge::sd
