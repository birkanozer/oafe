#include "net/Log.hpp"
#include "hw/RobinUpdate.hpp"
#include "hw/Catalog.hpp"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/sockets.h>
#include <esp_rom_crc.h>
#include <mbedtls/sha256.h>
#include <miniz.h>

#include <sys/stat.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <type_traits>
#include <vector>

#include "BridgeConfig.hpp"
#include "core/Catalog.hpp"
#include "core/Jobs.hpp"
#include "core/JsonLite.hpp"
#include "core/Objects.hpp"
#include "core/Stars.hpp"
#include "core/Tycho.hpp"
#include "core/UpdateApi.hpp"
#include "hw/Autofocus.hpp"
#include "hw/Mem.hpp"
#include "hw/Sd.hpp"
#include "hw/Session.hpp"
#include "hw/Optics.hpp"
#include "hw/Solve.hpp"
#include "net/Http.hpp"
#include "net/NetView.hpp"
#include "net/Outbound.hpp"
#include "net/TlsMem.hpp"
#include "net/Update.hpp"

namespace bridge::catalog
{
namespace
{
constexpr const char *kPath = cfg::kSolveCatalogPath;  // /sd/OAFE/CATALOG/stars.bin
constexpr const char *kPart = "/sd/OAFE/CATALOG/stars.bin.part";
constexpr const char *kOld  = "/sd/OAFE/CATALOG/stars.bin.old";
constexpr const char *kSide = "/sd/OAFE/CATALOG/stars.bin.sha256";
constexpr const char *kIds     = "/sd/OAFE/CATALOG/stars.ids";  // core/Tycho: the Tycho ID of each stars.bin record
constexpr const char *kIdsPart = "/sd/OAFE/CATALOG/stars.ids.part";
constexpr const char *kObj     = cfg::kObjectsPath;  // /sd/OAFE/CATALOG/objects.bin
constexpr const char *kObjPart = "/sd/OAFE/CATALOG/objects.bin.part";
constexpr const char *kObjSide = "/sd/OAFE/CATALOG/objects.bin.sha256";

// The files a job writes: stars.bin (with stars.ids: the build from Tycho-2; alone: an upload), stars.ids (an upload),
// objects.bin (the build from OpenNGC or an upload).
enum class File : uint8_t
{
    Stars,
    Objects,
    Ids,
};
const char *fileName(File f) { return f == File::Objects ? "objects" : f == File::Ids ? "ids" : "stars"; }

// Shared state, under `lock`: what GET /api/catalog answers, the mount scan and the upload's position.
portMUX_TYPE lock    = portMUX_INITIALIZER_UNLOCKED;
catapi::Status st{};
bool known           = false;  // the mount scan ran on the card now mounted
bool upActive        = false;  // an upload is going (pieces arrive in order)
File upFile          = File::Stars;
uint64_t upTotal     = 0;
uint64_t upGot       = 0;
uint32_t lastPieceMs = 0;
std::atomic<bool> building{false};
// The build task (oafe_cat): its stack is in PSRAM (an idle Link's largest internal block, 11-14 KB on the bench, never
// fits 18 KB), so it suspends itself at its end and the loop deletes it (reapBuildTask, vTaskDeleteWithCaps): its 24 KB
// must not stay a long-lived PSRAM block (the RAW frame buffer's one 4.9 MB block). Only a holder of `building` touches it.
TaskHandle_t buildTaskH = nullptr;
std::atomic<bool> reapDue{false};  // a build task ended (endBuild) and is not deleted yet

// The caller won `building`. True when no finished build task is left (deleted now, or none); false when it has not
// suspended itself yet (endBuild clears `building` just before it suspends): `wait` gives it up to 100 ms (never the loop).
bool reapBuildTask(bool wait)
{
    if (!buildTaskH)
        return true;
    for (int i = 0; wait && i < 50 && eTaskGetState(buildTaskH) != eSuspended; ++i)
        vTaskDelay(2);
    if (eTaskGetState(buildTaskH) != eSuspended)
        return false;
    vTaskDeleteWithCaps(buildTaskH);
    buildTaskH = nullptr;
    reapDue    = false;
    return true;
}
// httpd task only (one handler at a time): the upload's running hash, and an objects.bin upload's record walk (PSRAM,
// ~14 KB: every record checked as it arrives, a card-reader copy is checked again by every query).
mbedtls_sha256_context upSha;
objects::Scan *upScan = nullptr;
static_assert(std::is_trivially_destructible<objects::Scan>::value, "freed without a destructor");
// SD task only: bumped by every objects.bin swap; a query spanning several card jobs stops when it changed.
uint32_t objGen = 0;

bool uploadLive()  // under lock
{
    return upActive && millis() - lastPieceMs < cfg::kCatUploadIdleMs;
}

void setPhase(catapi::Phase p, const char *error = nullptr)
{
    portENTER_CRITICAL(&lock);
    st.phase = p;
    st.error = error;
    portEXIT_CRITICAL(&lock);
}

// ---- SD task only (the mount hook or a job) ----
// stars.ids: a good header and size whose count is stars.bin's (`present`, `stars`); anything else is no IDs.
void scanIds(bool present, uint32_t stars)
{
    bool ok        = false;
    uint32_t count = 0;
    struct stat sb {};
    FILE *f = present && stat(kIds, &sb) == 0 && S_ISREG(sb.st_mode) ? std::fopen(kIds, "rb") : nullptr;
    if (f)
    {
        uint8_t head[tycho::kIdsHeadBytes];
        const size_t n = std::fread(head, 1, sizeof(head), f);
        std::fclose(f);
        ok = tycho::idsCheckHead(head, n, static_cast<uint64_t>(sb.st_size), count) && count == stars;
        if (!ok)
            blog::printf("catalog: %s does not belong to stars.bin (%lu stars)\n", kIds, static_cast<unsigned long>(stars));
    }
    portENTER_CRITICAL(&lock);
    st.idsPresent = ok;
    st.idsStars   = ok ? count : 0;
    portEXIT_CRITICAL(&lock);
}

void scanFile()
{
    bool present      = false;
    uint32_t stars    = 0;
    uint64_t bytes    = 0;
    float mag         = 0;
    char source[33]   = "";
    char sha[65]      = "";
    struct stat sb {};
    FILE *f = stat(kPath, &sb) == 0 && S_ISREG(sb.st_mode) ? std::fopen(kPath, "rb") : nullptr;
    if (f)
    {
        uint8_t head[kCatHeaderBytes];
        const size_t n = std::fread(head, 1, sizeof(head), f);
        std::fclose(f);
        CatFile cf{};
        if (catapi::checkHead(head, n, static_cast<uint64_t>(sb.st_size), cf))
        {
            present = true;
            stars   = cf.stars;
            bytes   = static_cast<uint64_t>(sb.st_size);
            mag     = cf.magMax;
            catapi::headSource(head, n, source, sizeof(source));
            char text[160];
            FILE *g = std::fopen(kSide, "rb");
            const size_t tn = g ? std::fread(text, 1, sizeof(text) - 1, g) : 0;
            if (g)
                std::fclose(g);
            uint8_t h[32];
            uint64_t size   = 0;
            long long mtime = 0;
            if (catapi::parseSidecar(text, tn, h, size, mtime) && size == bytes &&
                mtime == static_cast<long long>(sb.st_mtime))
                catapi::shaHex(h, sha);
        }
        else
            blog::printf("catalog: %s is not a good stars.bin (%ld bytes)\n", kPath, static_cast<long>(sb.st_size));
    }
    portENTER_CRITICAL(&lock);
    st.card    = true;
    st.present = present;
    st.stars   = stars;
    st.bytes   = bytes;
    st.mag     = mag;
    std::memcpy(st.source, source, sizeof(st.source));
    std::memcpy(st.sha, sha, sizeof(st.sha));
    known = true;
    portEXIT_CRITICAL(&lock);
    scanIds(present, stars);
}

// objects.bin's header and sidecar (SD task only).
void scanObjects()
{
    bool present    = false;
    uint32_t count  = 0;
    uint64_t bytes  = 0;
    long long mtime = 0;
    uint32_t ver    = 0;
    char source[21] = "", sha[65] = "";
    struct stat sb {};
    FILE *f = stat(kObj, &sb) == 0 && S_ISREG(sb.st_mode) ? std::fopen(kObj, "rb") : nullptr;
    if (f)
    {
        uint8_t head[objects::kHeadBytes];
        const size_t n = std::fread(head, 1, sizeof(head), f);
        std::fclose(f);
        if (objects::checkHead(head, n, static_cast<uint64_t>(sb.st_size), count, &ver))
        {
            present = true;
            bytes   = static_cast<uint64_t>(sb.st_size);
            mtime   = static_cast<long long>(sb.st_mtime);
            for (size_t i = 0; i < sizeof(source) - 1 && head[20 + i]; ++i)
                source[i] = head[20 + i] >= 0x20 && head[20 + i] < 0x7f && head[20 + i] != '"' && head[20 + i] != '\\'
                                ? static_cast<char>(head[20 + i])
                                : '?';
            char text[160];
            FILE *g = std::fopen(kObjSide, "rb");
            const size_t tn = g ? std::fread(text, 1, sizeof(text) - 1, g) : 0;
            if (g)
                std::fclose(g);
            uint8_t h[32];
            uint64_t size   = 0;
            long long when  = 0;
            if (catapi::parseSidecar(text, tn, h, size, when) && size == bytes && when == mtime)
                catapi::shaHex(h, sha);
        }
        else
            blog::printf("catalog: %s is not a good objects.bin (%ld bytes)\n", kObj, static_cast<long>(sb.st_size));
    }
    portENTER_CRITICAL(&lock);
    st.objPresent = present;
    st.objCount   = count;
    st.objBytes   = bytes;
    st.objTime    = mtime;
    st.objVer     = ver;
    std::memcpy(st.objSource, source, sizeof(st.objSource));
    std::memcpy(st.objSha, sha, sizeof(st.objSha));
    portEXIT_CRITICAL(&lock);
}

// Card jobs (they run in the SD task).
struct FileJob
{
    const char *path;  // openFile
    const char *mode;
    FILE *f;
    const uint8_t *p;  // writeFile: the bytes; readFile: the buffer (n in: its size, out: bytes read)
    size_t n;
};
bool openFile(void *c)
{
    auto *j = static_cast<FileJob *>(c);
    j->f    = sd::open(j->path, j->mode);  // kept across jobs: every job asks sd::live first
    return j->f != nullptr;
}
bool writeFile(void *c)
{
    auto *j = static_cast<FileJob *>(c);
    return sd::live(j->f) && std::fwrite(j->p, 1, j->n, j->f) == j->n;
}
bool readFile(void *c)
{
    auto *j = static_cast<FileJob *>(c);
    if (!sd::live(j->f))
        return false;
    j->n = std::fread(const_cast<uint8_t *>(j->p), 1, j->n, j->f);
    return !std::ferror(j->f);
}
bool closeFile(void *c)
{
    auto *j       = static_cast<FileJob *>(c);
    const bool ok = sd::close(j->f);
    j->f          = nullptr;
    return ok;
}
bool removeFile(void *c)
{
    std::remove(static_cast<const char *>(c));
    return true;
}
bool dropPart(void *)
{
    std::remove(kPart);
    return true;
}
// FatFs refuses a rename onto an existing name: the old file steps aside first; the SD check at mount finishes or
// undoes a swap a power loss cut short.
// ponytail: stars.ids is bound to stars.bin by its count only (ceiling: a different stars.bin with the same count would
// take the wrong IDs; every swap here removes the old one, so only a card-reader copy can do that); upgrade path:
// stars.bin's SHA-256 in the stars.ids header. The old stars.ids goes first (it belongs to the old stars.bin; a power loss
// leaves no IDs, never wrong ones); a build's stars.ids.part comes in after the new stars.bin, in the same job.
struct Swap
{
    const uint8_t *sha;
    bool ids;  // stars.ids.part comes with it (a build)
};
bool swapJob(void *c)
{
    const Swap *a      = static_cast<const Swap *>(c);
    const uint8_t *sha = a->sha;
    struct stat sb {};
    std::remove(kIds);
    std::remove(kOld);
    const bool had = stat(kPath, &sb) == 0;
    if (had && std::rename(kPath, kOld) != 0)
    {
        scanFile();  // stars.ids is gone already: the status must say so
        return false;
    }
    if (std::rename(kPart, kPath) != 0)
    {
        if (had)
            std::rename(kOld, kPath);
        scanFile();
        return false;
    }
    std::remove(kOld);
    std::remove(kSide);
    if (a->ids)
        std::rename(kIdsPart, kIds);  // a failure: no IDs (Settings offers the rebuild); stars.bin is in place
    char text[160];
    size_t n = 0;
    if (stat(kPath, &sb) == 0 &&
        (n = catapi::sidecarText(sha, static_cast<uint64_t>(sb.st_size), static_cast<long long>(sb.st_mtime), text,
                                 sizeof(text))) > 0)
    {
        FILE *g = std::fopen(kSide, "wb");
        if (g)
        {
            std::fwrite(text, 1, n, g);
            std::fclose(g);
        }
    }
    scanFile();
    return true;
}

bool dropIdsPart(void *)
{
    std::remove(kIdsPart);
    return true;
}
bool swapIdsJob(void *)
{
    std::remove(kIds);
    const bool ok = std::rename(kIdsPart, kIds) == 0;
    portENTER_CRITICAL(&lock);
    const bool present   = st.present;
    const uint32_t stars = st.stars;
    portEXIT_CRITICAL(&lock);
    scanIds(present, stars);
    return ok;
}
bool dropObjPart(void *)
{
    std::remove(kObjPart);
    return true;
}
// objects.bin.part in place, with its sidecar. No .old step: a power loss between the remove and the rename leaves no
// objects.bin (a 30 s rebuild), never a mixed one. A query reading the old file stops at its next piece (objGen).
// ponytail: no .old step for objects.bin or stars.ids (ceiling: a power loss mid-swap loses the file, a 30 s objects
// rebuild or a stars.ids upload/rebuild); upgrade path: the stars.bin .old dance plus a core/SdCheck case each.
bool swapObjectsJob(void *c)
{
    const uint8_t *sha = static_cast<const uint8_t *>(c);
    ++objGen;
    std::remove(kObjSide);
    std::remove(kObj);
    if (std::rename(kObjPart, kObj) != 0)
    {
        scanObjects();
        return false;
    }
    struct stat sb {};
    char text[160];
    size_t n = 0;
    if (stat(kObj, &sb) == 0 &&
        (n = catapi::sidecarText(sha, static_cast<uint64_t>(sb.st_size), static_cast<long long>(sb.st_mtime), text,
                                 sizeof(text))) > 0)
    {
        FILE *g = std::fopen(kObjSide, "wb");
        if (g)
        {
            std::fwrite(text, 1, n, g);
            std::fclose(g);
        }
    }
    scanObjects();
    return true;
}

// The start rules' inputs. `upload`: a live upload counts as busy (a build); an upload replaces an earlier one.
catapi::Gate gate(bool upload)
{
    portENTER_CRITICAL(&lock);
    const bool live = uploadLive();
    portEXIT_CRITICAL(&lock);
    catapi::Gate g{};
    g.mounted  = sd::writable();  // the start rules are for writes (builds, uploads)
    g.busy     = sd::formatting() || solve::busy() || update::running() || building ||
             (upload && live);
    g.session  = session::busy();
    g.quiet    = !netview::mountMoving();  // the build only: a client's status polls do not stop it
    g.internet = netview::read().staIp != 0;
    g.freeMB   = sd::freeSpaceMB();
    return g;
}

const char *httpStatus(const char *code)
{
    if (std::strcmp(code, "nocard") == 0 || std::strcmp(code, "layout") == 0)
        return "503 Service Unavailable";
    if (std::strcmp(code, "memory") == 0)
        return "500 Internal Server Error";
    if (std::strcmp(code, "card") == 0)
        return "500 Internal Server Error";
    if (std::strcmp(code, "invalid") == 0 || std::strcmp(code, "size") == 0 || std::strcmp(code, "type") == 0)
        return "400 Bad Request";
    if (std::strcmp(code, "origin") == 0)
        return "403 Forbidden";
    return "409 Conflict";
}

esp_err_t replyCode(httpd_req_t *req, const char *code)
{
    if (std::strcmp(code, "nocard") == 0 || std::strcmp(code, "layout") == 0)
        code = sd::cardError();  // a card whose layout is unknown: "layout" (the page offers Format or Use anyway)
    char body[64];
    std::snprintf(body, sizeof(body), "{\"ok\":false,\"error\":\"%s\"}", code);
    return http::sendJson(req, httpStatus(code), body);
}

// A refusal with the piece unread: reply, FIN so the reply arrives whole, then the server closes (no purge of the rest).
esp_err_t refuse(httpd_req_t *req, const char *code)
{
    httpd_resp_set_hdr(req, "Connection", "close");
    replyCode(req, code);
    shutdown(httpd_req_to_sockfd(req), SHUT_WR);
    return ESP_FAIL;
}

bool queryNumber(const char *query, const char *key, uint64_t &out)
{
    char v[24];
    if (httpd_query_key_value(query, key, v, sizeof(v)) != ESP_OK || !v[0])
        return false;
    uint64_t x = 0;
    for (const char *p = v; *p; ++p)
    {
        if (*p < '0' || *p > '9' || x > (cfg::kCatMaxBytes << 4))
            return false;
        x = x * 10 + static_cast<uint64_t>(*p - '0');
    }
    out = x;
    return true;
}

// Reads up to `want` body bytes: one recv_wait_timeout (1 s) in a row allowed, as http::readPost.
int recvSome(httpd_req_t *req, uint8_t *dst, size_t want)
{
    for (uint8_t timeouts = 0;;)
    {
        const int r = httpd_req_recv(req, reinterpret_cast<char *>(dst), want);
        if (r == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < 2)
            continue;
        return r;
    }
}

void endUpload(const char *error)
{
    portENTER_CRITICAL(&lock);
    upActive = false;
    st.phase = error ? catapi::Phase::Failed : catapi::Phase::Done;
    st.error = error;
    portEXIT_CRITICAL(&lock);
    mbedtls_sha256_free(&upSha);
    heap_caps_free(upScan);  // trivially destructible
    upScan = nullptr;
}

// ---- The build from Tycho-2 (its own task) ----
// Per source file k (tyc2.dat.00..19.gz, suppl_1.dat.gz): download over HTTPS (CDS, the mirror second), gunzip on the
// fly (ROM tinfl), parse each record (core/Tycho, as make_catalog.py), the kept stars as 16-byte records (with the Tycho ID) to
// OAFE/CATALOG/tidNN.part, renamed tidNN.bin when the file is complete: the finished files are the progress record, so
// a reboot, a lost link or a busy mount resumes at the first missing one. Then stars.bin.part is assembled tile range
// by tile range (as many stars as the PSRAM buffer holds per pass over the temp files), hashed, checked and swapped in.
std::atomic<bool> cancelReq{false};
std::atomic<bool> buildWanted{false};  // the user asked for a build (or a rebuild) that has not finished yet
std::atomic<File> buildKind{File::Stars};  // which file the wanted or running build makes (one build at a time)
std::atomic<uint8_t> doneState{0};     // 0 idle, 1 running, 2 done (doneErr) for the loop's tick
const char *doneErr = nullptr;
uint32_t userRetryAt = 0;  // loop task: a user build that stopped for now starts again from here
int goodBase         = 0;  // build task: the source server that answered last

// tidNN: 16-byte records (with the Tycho ID); tycNN were the 12-byte records of builds before stars.ids: never
// resumed (a size check alone takes them for 16-byte files one time in four), only removed.
void tmpName(int k, bool part, char *out, size_t cap, const char *stem = "tid")
{
    std::snprintf(out, cap, "/sd/OAFE/CATALOG/%s%02d.%s", stem, k, part ? "part" : "bin");
}
void sourceName(int k, char *out, size_t cap)
{
    if (k < tycho::kSources - 1)
        std::snprintf(out, cap, "tyc2.dat.%02d.gz", k);
    else
        std::snprintf(out, cap, "suppl_1.dat.gz");
}

// Size of a file (-1 = none). SD job.
struct SizeJob
{
    const char *path;
    long size;
};
bool sizeJob(void *c)
{
    auto *j = static_cast<SizeJob *>(c);
    struct stat sb {};
    j->size = stat(j->path, &sb) == 0 && S_ISREG(sb.st_mode) ? static_cast<long>(sb.st_size) : -1;
    return true;
}
bool removeTemps(void *)
{
    char p[48];
    for (int k = 0; k < tycho::kSources; ++k)
        for (const char *stem : {"tid", "tyc"})
        {
            tmpName(k, false, p, sizeof(p), stem);
            std::remove(p);
            tmpName(k, true, p, sizeof(p), stem);
            std::remove(p);
        }
    std::remove(kPart);
    std::remove(kIdsPart);
    return true;
}
struct RenameJob
{
    const char *from, *to;
};
bool renameJob(void *c)
{
    auto *j = static_cast<RenameJob *>(c);
    std::remove(j->to);
    return std::rename(j->from, j->to) == 0;
}

// Why a build must stop for now: nullptr = go on.
const char *stopReason()
{
    if (cancelReq)
        return "cancelled";
    // Every camera job, the loops included: stepping aside also gives the build's PSRAM and internal blocks back for the
    // RAW init (hw/Mem refusal, core/MemBudget; its task's PSRAM stack within a loop pass, catalog::tick), so a loop must
    // not start beside a build that keeps them.
    if (session::busy())
        return "session";
    if (solve::busy() || robinfw::busy() || autofocus::running() || sd::formatting() || !sd::writable())  // autofocus: its frames are the live view's, down for each file's session
        return sd::writable() ? "busy" : sd::cardError();
    if (netview::mountMoving())
        return "mount busy";
    return nullptr;
}

void publishBuild(bool assembling, int file, uint32_t found, uint64_t net, uint32_t etaS, int files = tycho::kSources)
{
    portENTER_CRITICAL(&lock);
    st.assembling = assembling;
    st.file       = static_cast<uint8_t>(file);
    st.files      = static_cast<uint8_t>(files);
    st.found      = found;
    st.got        = net;
    st.etaS       = etaS;
    portEXIT_CRITICAL(&lock);
}

// One source file: gzip header, raw deflate through tinfl into its 32 KB window (the end of the deflate stream ends
// the file), lines to records, records to the temp file in kCatChunk writes. The gzip trailer (CRC-32, length) is only
// compared and logged: the ROM's tinfl (miniz 1.15) reads ahead into its bit buffer and does not hand those bytes back
// at the end, so the first trailer bytes are taken from the buffer, and the ROM CRC's convention is unchecked.
struct SourceSink : update::Sink
{
    bool suppl          = false;
    tinfl_decompressor *inf = nullptr;
    uint8_t *dict       = nullptr;  // TINFL_LZ_DICT_SIZE, the wrapping output window
    size_t dictPos      = 0;
    uint8_t hdr[512];
    size_t hdrN         = 0;
    enum Stage : uint8_t { Header, Body, Trailer, Finished } stage = Header;
    uint8_t trailer[8];
    size_t trailerN     = 0;
    uint32_t crc        = 0;
    uint32_t outLen     = 0;
    tycho::Lines lines;
    uint8_t *out        = nullptr;  // kCatChunk staging for records
    size_t outN         = 0;
    FileJob fj{nullptr, "wb", nullptr, nullptr, 0};
    uint32_t kept       = 0;
    uint64_t net        = 0;
    uint64_t netBase    = 0;  // bytes of the earlier files this run (progress)
    uint32_t eta        = 0;  // seconds left as of the last finished file
    int file            = 0;  // source index (log)
    int doneN           = 0;  // source files finished before this one (progress)
    uint32_t foundBase  = 0;
    const char *err     = nullptr;

    const char *flushOut()
    {
        if (!outN)
            return nullptr;
        FileJob w{nullptr, nullptr, fj.f, out, outN};
        outN = 0;
        return sd::job(writeFile, &w) ? nullptr : "card";
    }
    static void onLine(void *ctx, const char *l, size_t n)
    {
        auto *s = static_cast<SourceSink *>(ctx);
        tycho::Rec r{};
        if (s->err || !tycho::parseLine(l, n, s->suppl, r))
            return;
        if (s->outN + tycho::kRecBytes > cfg::kCatChunk)
            s->err = s->flushOut();
        tycho::packRec(r, s->out + s->outN);
        s->outN += tycho::kRecBytes;
        ++s->kept;
    }
    const char *inflateIn(const uint8_t *p, size_t n)
    {
        bool more = false;
        while (n || more)
        {
            if (stage == Finished)
                return nullptr;  // anything after the member is ignored
            if (stage == Trailer)
            {
                while (n && trailerN < sizeof(trailer))
                {
                    trailer[trailerN++] = *p++;
                    --n;
                }
                if (trailerN < sizeof(trailer))
                    return nullptr;
                const uint32_t wantCrc = trailer[0] | trailer[1] << 8 | trailer[2] << 16 | uint32_t(trailer[3]) << 24;
                const uint32_t wantLen = trailer[4] | trailer[5] << 8 | trailer[6] << 16 | uint32_t(trailer[7]) << 24;
                blog::printf("catalog: file %d: %lu bytes (gzip says %lu), CRC %08lx (gzip says %08lx)\n", file,
                              static_cast<unsigned long>(outLen), static_cast<unsigned long>(wantLen),
                              static_cast<unsigned long>(crc), static_cast<unsigned long>(wantCrc));
                stage = Finished;
                continue;
            }
            size_t inSz = n, outSz = TINFL_LZ_DICT_SIZE - dictPos;
            const tinfl_status s = tinfl_decompress(inf, p, &inSz, dict, dict + dictPos, &outSz, TINFL_FLAG_HAS_MORE_INPUT);
            p += inSz;
            n -= inSz;
            if (outSz)
            {
                crc = esp_rom_crc32_le(crc, dict + dictPos, static_cast<uint32_t>(outSz));
                outLen += static_cast<uint32_t>(outSz);
                lines.feed(dict + dictPos, outSz, onLine, this);
                if (err)
                    return err;
                dictPos = (dictPos + outSz) & (TINFL_LZ_DICT_SIZE - 1);
            }
            if (s < 0)
                return "data";
            if (s == TINFL_STATUS_DONE)
            {
                lines.flush(onLine, this);
                if (err)
                    return err;
                // The trailer's first bytes may sit in the bit buffer: the rest of the current byte dropped, then LSB first.
                uint32_t bits  = inf->m_num_bits;
                uint64_t buf64 = static_cast<uint64_t>(inf->m_bit_buf) >> (bits & 7);
                bits -= bits & 7;
                for (; bits >= 8 && trailerN < sizeof(trailer); bits -= 8, buf64 >>= 8)
                    trailer[trailerN++] = static_cast<uint8_t>(buf64);
                stage = Trailer;
                more  = false;
                continue;
            }
            more = s == TINFL_STATUS_HAS_MORE_OUTPUT;
        }
        return err;
    }
    const char *size(uint64_t) override
    {
        return sd::job(openFile, &fj) ? nullptr : "card";
    }
    const char *data(const uint8_t *p, size_t n) override
    {
        if (const char *why = stopReason())
            return why;
        net += n;
        if (stage == Header)
        {
            const size_t take = n < sizeof(hdr) - hdrN ? n : sizeof(hdr) - hdrN;
            std::memcpy(hdr + hdrN, p, take);
            hdrN += take;
            p += take;
            n -= take;
            const long h = tycho::gzipHeader(hdr, hdrN);
            if (h < 0 || (h == 0 && hdrN == sizeof(hdr)))
                return "type";
            if (h == 0)
                return nullptr;
            stage = Body;
            if (const char *e = inflateIn(hdr + h, hdrN - static_cast<size_t>(h)))
                return e;
        }
        if (const char *e = inflateIn(p, n))
            return e;
        publishBuild(false, doneN, foundBase + kept, netBase + net, eta);
        return nullptr;
    }
};

// Downloads and converts source file k into tidNN.bin. `kept` its stars; `net` the bytes downloaded.
const char *buildSource(int k, int doneN, uint32_t eta, uint8_t *buf, uint8_t *out, tinfl_decompressor *inf,
                        uint8_t *dict, uint64_t netBase, uint32_t foundBase, uint32_t &kept, uint64_t &net)
{
    char name[24], url[112], part[48], fin[48];
    sourceName(k, name, sizeof(name));
    tmpName(k, true, part, sizeof(part));
    tmpName(k, false, fin, sizeof(fin));
    const char *err = "net";
    constexpr int kBases = sizeof(cfg::kTychoBases) / sizeof(cfg::kTychoBases[0]);
    for (int b = 0; b < kBases; ++b)
    {
        const int bi     = (goodBase + b) % kBases;  // the server that worked last first (CDS did not resolve on 2026-11-30)
        const char *base = cfg::kTychoBases[bi];
        std::snprintf(url, sizeof(url), "%s%s", base, name);
        SourceSink s;
        s.suppl     = k == tycho::kSources - 1;
        s.inf       = inf;
        s.dict      = dict;
        s.out       = out;
        s.fj.path   = part;
        s.netBase   = netBase;
        s.foundBase = foundBase;
        s.file      = k;
        s.doneN     = doneN;
        s.eta       = eta;
        tinfl_init(inf);
        err = update::fetchUrl(url, buf, cfg::kCatChunk, s, "catalog");
        if (err && std::strcmp(err, "github") == 0)
            err = "server";  // another HTTP status from CDS or the mirror
        if (!err)
            err = s.flushOut();
        if (s.fj.f && !sd::job(closeFile, &s.fj) && !err)
            err = "card";
        if (!err && s.stage < SourceSink::Trailer)
            err = "data";  // the deflate stream did not end: cut
        net += s.net;
        if (!err)
        {
            RenameJob rj{part, fin};
            if (!sd::job(renameJob, &rj))
                return "card";
            kept     = s.kept;
            goodBase = bi;
            blog::printf("catalog: %s from %s: %lu stars kept, %lu bytes\n", name, base, static_cast<unsigned long>(kept),
                          static_cast<unsigned long>(s.net));
            return nullptr;
        }
        sd::job(removeFile, part);
        blog::printf("catalog: %s from %s failed: %s\n", name, base, err);
        if (stopReason() || std::strcmp(err, "card") == 0)
            return err;  // stopping, or the card: the other server will not help
    }
    return err;
}

// Reads the temp files in kCatChunk pieces: fn(ctx, rec) for every record. SD jobs only.
template <typename Fn>
const char *forEachRec(uint8_t *buf, Fn fn)
{
    char p[48];
    for (int k = 0; k < tycho::kSources; ++k)
    {
        tmpName(k, false, p, sizeof(p));
        FileJob fj{p, "rb", nullptr, nullptr, 0};
        if (!sd::job(openFile, &fj))
            return "card";
        for (;;)
        {
            FileJob r{nullptr, nullptr, fj.f, buf, cfg::kCatChunk / tycho::kRecBytes * tycho::kRecBytes};
            if (!sd::job(readFile, &r))
            {
                sd::job(closeFile, &fj);
                return "card";
            }
            for (size_t i = 0; i + tycho::kRecBytes <= r.n; i += tycho::kRecBytes)
                fn(tycho::unpackRec(buf + i));
            if (r.n < cfg::kCatChunk / tycho::kRecBytes * tycho::kRecBytes)
                break;
        }
        sd::job(closeFile, &fj);
        if (const char *why = stopReason())
            return why;
    }
    return nullptr;
}

// stars.bin.part from the temp files, then the swap. `stars` the count written.
const char *assemble(uint8_t *buf, uint8_t *out, uint32_t &stars)
{
    const tycho::Layout &L = tycho::layout();
    std::vector<uint32_t> counts(L.tiles, 0);
    uint64_t total = 0;
    const char *err = forEachRec(buf, [&](const tycho::Rec &r) {
        if (r.tile < L.tiles)
        {
            ++counts[r.tile];
            ++total;
        }
    });
    if (err)
        return err;
    if (total < tycho::kMinStars || total > 0xFFFFFFFFu)
        return "count";  // far fewer stars than Tycho-2 to VT 12 holds: a source file was cut
    stars = static_cast<uint32_t>(total);
    size_t cap = cfg::kCatBuildBufBytes;
    tycho::Rec *recs = nullptr;
    while (!recs && cap >= (256u << 10))
    {
        recs = static_cast<tycho::Rec *>(heap_caps_malloc(cap, MALLOC_CAP_SPIRAM));
        if (!recs)
            cap /= 2;
    }
    if (!recs)
        return "memory";
    const auto ranges = tycho::planRanges(counts, static_cast<uint32_t>(cap / sizeof(tycho::Rec)));
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    mbedtls_sha256_starts(&sha, 0);
    FileJob fj{kPart, "wb", nullptr, nullptr, 0};
    FileJob ij{kIdsPart, "wb", nullptr, nullptr, 0};  // stars.ids, the same order
    auto *idsOut = static_cast<uint8_t *>(heap_caps_malloc(cfg::kCatChunk, MALLOC_CAP_SPIRAM));
    size_t ion   = 0;
    uint64_t idsWritten = 0;
    uint64_t written = 0;
    auto put = [&](const uint8_t *p, size_t n) {
        mbedtls_sha256_update(&sha, p, n);
        FileJob w{nullptr, nullptr, fj.f, p, n};
        written += n;
        return sd::job(writeFile, &w);
    };
    bool ok = idsOut && sd::job(openFile, &fj) && sd::job(openFile, &ij);
    auto stageId = [&](const uint8_t *p, size_t n) {
        for (size_t i = 0; i < n && ok; ++i)
        {
            idsOut[ion++] = p[i];
            if (ion == cfg::kCatChunk)
            {
                FileJob w{nullptr, nullptr, ij.f, idsOut, ion};
                ok = sd::job(writeFile, &w);
                idsWritten += ion;
                ion = 0;
            }
        }
    };
    uint8_t ih[tycho::kIdsHeadBytes];
    tycho::idsHeader(stars, ih);
    stageId(ih, sizeof(ih));
    // Header, band table, tile starts (from the counts), in kCatChunk pieces.
    size_t on = 0;
    auto stage = [&](const uint8_t *p, size_t n) {
        for (size_t i = 0; i < n && ok; ++i)
        {
            out[on++] = p[i];
            if (on == cfg::kCatChunk)
            {
                ok = put(out, on);
                on = 0;
            }
        }
    };
    uint8_t head[kCatHeaderBytes], w4[8];
    tycho::header(stars, head);
    stage(head, sizeof(head));
    for (const CatBand &b : L.bands)
    {
        for (int i = 0; i < 4; ++i)
        {
            w4[i]     = static_cast<uint8_t>(b.first >> (8 * i));
            w4[4 + i] = static_cast<uint8_t>(b.cells >> (8 * i));
        }
        stage(w4, 8);
    }
    uint32_t at = 0;
    for (uint32_t t = 0; t <= L.tiles; ++t)
    {
        for (int i = 0; i < 4; ++i)
            w4[i] = static_cast<uint8_t>(at >> (8 * i));
        stage(w4, 4);
        if (t < L.tiles)
            at += counts[t];
    }
    // The stars, range by range: every temp file read once per range, the range sorted as the script sorts.
    for (size_t ri = 0; ok && !err && ri < ranges.size(); ++ri)
    {
        const tycho::Range &rg = ranges[ri];
        size_t n               = 0;
        err = forEachRec(buf, [&](const tycho::Rec &r) {
            if (r.tile >= rg.first && r.tile < rg.end && n < cap / sizeof(tycho::Rec))
                recs[n++] = r;
        });
        if (err)
            break;
        uint32_t calls = 0;  // a sort of ~250k records is seconds of CPU: let the idle task run (watchdog)
        std::sort(recs, recs + n, [&calls](const tycho::Rec &a, const tycho::Rec &b) {
            if ((++calls & 4095) == 0)
                vTaskDelay(1);
            return tycho::recLess(a, b);
        });
        uint8_t s8[kCatStarBytes];
        for (size_t i = 0; i < n && ok; ++i)
        {
            tycho::packStar(recs[i], s8);
            stage(s8, sizeof(s8));
            const uint32_t id = recs[i].tyc;
            const uint8_t i4[4] = {static_cast<uint8_t>(id), static_cast<uint8_t>(id >> 8), static_cast<uint8_t>(id >> 16),
                                   static_cast<uint8_t>(id >> 24)};
            stageId(i4, 4);
        }
        publishBuild(true, tycho::kSources, stars, 0, 0);
    }
    if (ok && on)
        ok = put(out, on);
    if (ok && ion)
    {
        FileJob w{nullptr, nullptr, ij.f, idsOut, ion};
        ok = sd::job(writeFile, &w);
        idsWritten += ion;
    }
    heap_caps_free(recs);
    heap_caps_free(idsOut);
    if (fj.f && !sd::job(closeFile, &fj))
        ok = false;
    if (ij.f && !sd::job(closeFile, &ij))
        ok = false;
    if (!idsOut && !err)
        err = "memory";
    uint8_t digest[32];
    mbedtls_sha256_finish(&sha, digest);
    mbedtls_sha256_free(&sha);
    if (!err && !ok)
        err = "card";
    CatFile cf{};
    if (!err && (!catapi::checkHead(head, sizeof(head), written, cf) || cf.stars != stars ||
                 idsWritten != tycho::kIdsHeadBytes + 4ULL * stars))
        err = "data";
    Swap sw{digest, true};
    if (!err && !sd::job(swapJob, &sw))
        err = "card";
    if (err)
    {
        sd::job(dropPart, nullptr);
        sd::job(dropIdsPart, nullptr);
    }
    return err;
}

// The end of either build (its own task): the status, the loop's tick, then the task goes.
// A build's download and card buffer: internal RAM (card DMA straight from it) when that still leaves each file's HTTPS
// session its cfg::kTlsMinInternal (the per-file check), else PSRAM (the card driver bounces it a sector at a time:
// slower card writes, but the build neither waits on fragmented internal RAM nor starves its own sessions).
void *chunkAlloc()
{
    if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) + mem::reserved() >= cfg::kTlsMinInternal + cfg::kCatChunk)
        if (void *p = heap_caps_malloc(cfg::kCatChunk, MALLOC_CAP_INTERNAL))
            return p;
    return heap_caps_malloc(cfg::kCatChunk, MALLOC_CAP_SPIRAM);
}

void endBuild(const char *err)
{
    const bool stopForNow = err && updapi::resultOf(err) != updapi::OnlineTimer::Result::Hard;
    setPhase(!err ? catapi::Phase::Done : stopForNow ? catapi::Phase::Waiting : catapi::Phase::Failed, err);
    cancelReq = false;
    doneErr   = err;
    doneState = 2;
    reapDue   = true;
    building  = false;
    vTaskSuspend(nullptr);  // a PSRAM stack: the loop's tick (or the next start) deletes it
}

// The outbound socket for one source file (the firmware checks get it between files): nullptr when
// taken (outbound::give() after the file), else why not (a stop reason, or "busy" after 30 s).
const char *takeSlot()
{
    for (int tries = 0; tries < 30; ++tries)
    {
        if (outbound::take())
            return nullptr;
        vTaskDelay(pdMS_TO_TICKS(1000));
        if (const char *why = stopReason())
            return why;
    }
    return "busy";
}

void buildTask(void *)
{
    const uint32_t t0  = millis();
    const char *err    = nullptr;
    auto *buf  = static_cast<uint8_t *>(chunkAlloc());
    auto *out  = static_cast<uint8_t *>(chunkAlloc());
    auto *inf  = static_cast<tinfl_decompressor *>(heap_caps_malloc(sizeof(tinfl_decompressor), MALLOC_CAP_SPIRAM));
    auto *dict = static_cast<uint8_t *>(heap_caps_malloc(TINFL_LZ_DICT_SIZE, MALLOC_CAP_SPIRAM));
    if (!buf || !out || !inf || !dict)
        err = "memory";
    // Resume: the finished temp files from an earlier run count as done.
    bool done[tycho::kSources] = {};
    int doneN                  = 0;
    uint32_t found             = 0;
    for (int k = 0; !err && k < tycho::kSources; ++k)
    {
        char p[48];
        tmpName(k, false, p, sizeof(p));
        SizeJob sj{p, -1};
        sd::job(sizeJob, &sj);
        if (sj.size >= 0 && sj.size % static_cast<long>(tycho::kRecBytes) == 0)
        {
            done[k] = true;
            ++doneN;
            found += static_cast<uint32_t>(sj.size / static_cast<long>(tycho::kRecBytes));
        }
    }
    uint64_t net        = 0;
    uint32_t eta        = 0;
    int thisRun         = 0;
    const uint32_t tRun = millis();
    publishBuild(false, doneN, found, 0, 0);
    for (int k = 0; !err && k < tycho::kSources; ++k)
    {
        if (done[k])
            continue;
        if ((err = stopReason()) != nullptr)
            break;
        if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) + mem::lendable() < cfg::kTlsMinInternal)
        {
            tlsmem::log("catalog: too little for HTTPS");
            err = "memory";
            break;
        }
        if ((err = takeSlot()) != nullptr)
            break;
        uint32_t kept = 0;
        err           = buildSource(k, doneN, eta, buf, out, inf, dict, net, found, kept, net);
        outbound::give();
        if (err)
            break;
        found += kept;
        ++doneN;
        ++thisRun;
        const uint32_t per = (millis() - tRun) / 1000 / static_cast<uint32_t>(thisRun);
        eta                = per * static_cast<uint32_t>(tycho::kSources - doneN) + 120;  // + the assembly
        publishBuild(false, doneN, found, net, eta);
    }
    uint32_t stars = 0;
    if (!err)
    {
        publishBuild(true, tycho::kSources, found, net, 120);
        err = assemble(buf, out, stars);
    }
    heap_caps_free(buf);
    heap_caps_free(out);
    heap_caps_free(inf);
    heap_caps_free(dict);
    if (!err || std::strcmp(err, "cancelled") == 0 || std::strcmp(err, "count") == 0)
        sd::job(removeTemps, nullptr);  // done, cancelled, or the temp files do not add up: start clean next time
    blog::printf("catalog: build %s: %lu stars, %lu MB downloaded, %lu s\n", err ? err : "done", static_cast<unsigned long>(err ? found : stars),
                  static_cast<unsigned long>(net >> 20), static_cast<unsigned long>((millis() - t0) / 1000));
    endBuild(err);
}

// ---- The build from OpenNGC (core/Objects) ----
// Each pinned CSV (cfg::kOpenNgcFiles) over HTTPS, one outbound socket per file; lines to records staged in kCatChunk
// writes to objects.bin.part after a blank header, the header written last; then the whole .part read back, walked
// (objects::Scan, every record checked) and hashed before the swap.
// ponytail: no progress record (ceiling: a stop, e.g. a session start, repeats the ~4 MB download); upgrade path: keep
// a per-file temp as the Tycho build does if mobile data ever matters here.
struct ObjSink : update::Sink
{
    tycho::Lines lines;
    uint8_t *out    = nullptr;  // kCatChunk staging
    size_t outN     = 0;
    FILE *f         = nullptr;
    uint32_t count  = 0;
    uint64_t bytes  = 0;  // records written or staged
    uint64_t net    = 0;
    uint64_t netBase = 0;
    int file        = 0;
    const char *err = nullptr;

    const char *flushOut()
    {
        if (!outN)
            return nullptr;
        FileJob w{nullptr, nullptr, f, out, outN};
        outN = 0;
        return sd::job(writeFile, &w) ? nullptr : "card";
    }
    static void onLine(void *ctx, const char *l, size_t n)
    {
        auto *s = static_cast<ObjSink *>(ctx);
        objects::Obj o;
        uint8_t r[255];
        if (s->err || !objects::parseRow(l, n, o))
            return;
        const size_t k = objects::packRec(o, r);
        if (s->outN + k > cfg::kCatChunk && (s->err = s->flushOut()) != nullptr)
            return;
        std::memcpy(s->out + s->outN, r, k);
        s->outN += k;
        s->bytes += k;
        ++s->count;
    }
    const char *size(uint64_t) override { return nullptr; }
    const char *data(const uint8_t *p, size_t n) override
    {
        if (const char *why = stopReason())
            return why;
        net += n;
        lines.feed(p, n, onLine, this);
        publishBuild(false, file, count, netBase + net, 0, kFiles);
        return err;
    }
    static constexpr int kFiles = sizeof(cfg::kOpenNgcFiles) / sizeof(cfg::kOpenNgcFiles[0]);
};

struct HeadJob
{
    FILE *f;
    const uint8_t *head;
};
bool writeHeadJob(void *c)
{
    auto *j = static_cast<HeadJob *>(c);
    return sd::live(j->f) && std::fseek(j->f, 0, SEEK_SET) == 0 &&
           std::fwrite(j->head, 1, objects::kHeadBytes, j->f) == objects::kHeadBytes;
}

// objects.bin.part read back: its header against `bytes`, every record walked, the SHA-256 of the whole file.
const char *verifyObjects(uint8_t *buf, uint64_t bytes, uint8_t digest[32])
{
    void *m = heap_caps_malloc(sizeof(objects::Scan), MALLOC_CAP_SPIRAM);
    if (!m)
        return "memory";
    auto *scan = new (m) objects::Scan("", 0);
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    mbedtls_sha256_starts(&sha, 0);
    FileJob fj{kObjPart, "rb", nullptr, nullptr, 0};
    const char *err = sd::job(openFile, &fj) ? nullptr : "card";
    uint64_t at     = 0;
    uint32_t count  = 0;
    while (!err)
    {
        FileJob r{nullptr, nullptr, fj.f, buf, cfg::kCatChunk};
        if (!sd::job(readFile, &r))
            err = "card";
        else if (r.n == 0)
            break;
        else
        {
            mbedtls_sha256_update(&sha, buf, r.n);
            const size_t skip = at == 0 ? objects::kHeadBytes : 0;
            if ((at == 0 && !objects::checkHead(buf, r.n, bytes, count)) || !scan->feed(buf + skip, r.n - skip))
                err = "data";
            at += r.n;
        }
    }
    if (fj.f)
        sd::job(closeFile, &fj);
    if (!err && (at != bytes || !scan->finish(count)))
        err = "data";
    mbedtls_sha256_finish(&sha, digest);
    mbedtls_sha256_free(&sha);
    heap_caps_free(m);
    return err;
}

const char *buildObjects(uint8_t *buf, uint8_t *out, uint32_t &count, uint64_t &net)
{
    ObjSink s;
    s.out = out;
    FileJob fj{kObjPart, "wb", nullptr, nullptr, 0};
    if (!sd::job(openFile, &fj))
        return "card";
    s.f = fj.f;
    uint8_t head[objects::kHeadBytes] = {};
    std::memcpy(out, head, sizeof(head));  // a blank header; the real one goes in last
    s.outN          = sizeof(head);
    const char *err = nullptr;
    for (int k = 0; !err && k < ObjSink::kFiles; ++k)
    {
        if ((err = stopReason()) != nullptr)
            break;
        if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) + mem::lendable() < cfg::kTlsMinInternal)
        {
            tlsmem::log("catalog: too little for HTTPS");
            err = "memory";
            break;
        }
        if ((err = takeSlot()) != nullptr)
            break;
        s.file = k;
        s.netBase += s.net;
        s.net = 0;
        err   = update::fetchUrl(cfg::kOpenNgcFiles[k], buf, cfg::kCatChunk, s, "catalog");
        outbound::give();
        if (err && std::strcmp(err, "github") == 0)
            err = "server";  // another HTTP status
        if (!err)
        {
            s.lines.flush(ObjSink::onLine, &s);
            err = s.err;
        }
        blog::printf("catalog: %s: %s, %lu objects so far\n", cfg::kOpenNgcFiles[k], err ? err : "done",
                     static_cast<unsigned long>(s.count));
    }
    if (!err)
        err = s.flushOut();
    if (!err)
    {
        objects::header(s.count, static_cast<uint32_t>(objects::kHeadBytes + s.bytes), head);
        HeadJob hj{fj.f, head};
        if (!sd::job(writeHeadJob, &hj))
            err = "card";
    }
    if (fj.f && !sd::job(closeFile, &fj) && !err)
        err = "card";
    if (!err && s.count < cfg::kObjMinCount)
        err = "count";  // far fewer rows than OpenNGC holds: a file was cut
    uint8_t digest[32];
    if (!err)
        err = verifyObjects(buf, objects::kHeadBytes + s.bytes, digest);
    if (!err && !sd::job(swapObjectsJob, digest))
        err = "card";
    if (err)
        sd::job(dropObjPart, nullptr);
    count = s.count;
    net   = s.netBase + s.net;
    return err;
}

void objectsTask(void *)
{
    const uint32_t t0 = millis();
    auto *buf         = static_cast<uint8_t *>(chunkAlloc());
    auto *out         = static_cast<uint8_t *>(chunkAlloc());
    uint32_t count    = 0;
    uint64_t net      = 0;
    const char *err   = buf && out ? buildObjects(buf, out, count, net) : "memory";
    heap_caps_free(buf);
    heap_caps_free(out);
    blog::printf("catalog: objects build %s: %lu objects, %lu KB downloaded, %lu s\n", err ? err : "done",
                 static_cast<unsigned long>(count), static_cast<unsigned long>(net >> 10),
                 static_cast<unsigned long>((millis() - t0) / 1000));
    endBuild(err);
}

// nullptr = the build task runs; else why it cannot start now.
const char *startBuild(File kind)
{
    const uint32_t spaceMB = kind == File::Objects ? cfg::kObjBuildSpaceMB : cfg::kCatBuildSpaceMB;
    if (const char *e = catapi::startVerdict(gate(true), true, static_cast<uint64_t>(spaceMB) << 20))
        return e;
    if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) + mem::lendable() < cfg::kTlsMinInternal)
    {
        tlsmem::log("catalog: too little to start a build");
        return "memory";
    }
    bool expected = false;
    if (!building.compare_exchange_strong(expected, true))
        return "busy";
    if (!reapBuildTask(true))  // the loop's tick normally deleted it already
    {
        building = false;
        return "busy";
    }
    cancelReq = false;
    buildKind = kind;
    portENTER_CRITICAL(&lock);
    st.what    = fileName(kind);
    st.phase   = catapi::Phase::Build;
    st.error   = nullptr;
    st.got     = 0;
    st.total   = 0;
    st.etaS    = 0;
    st.file    = 0;
    st.found   = 0;
    st.assembling = false;  // a restarted build is not the last build's assembly (the resume scan)
    portEXIT_CRITICAL(&lock);
    doneState = 1;
    // 6 KB more than the firmware download: TLS plus the build's frames (sort, lambdas, the line buffer). PSRAM: the task
    // never touches flash, reads included (no NVS, LittleFS or partition reads; card work goes through the SD task).
    if (xTaskCreatePinnedToCoreWithCaps(kind == File::Objects ? objectsTask : buildTask, "oafe_cat",
                                        cfg::kGhStackBytes + 6144, nullptr, 1, &buildTaskH, 0,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS)
    {
        buildTaskH = nullptr;
        mem::log("catalog: no memory for the build task");
        building  = false;
        doneState = 0;
        setPhase(catapi::Phase::Failed, "memory");
        return "memory";
    }
    return nullptr;
}
}  // namespace

bool busy()
{
    portENTER_CRITICAL(&lock);
    const bool live = uploadLive();
    portEXIT_CRITICAL(&lock);
    return live || building;
}

bool uploading()
{
    portENTER_CRITICAL(&lock);
    const bool live = uploadLive();
    portEXIT_CRITICAL(&lock);
    return live;
}

void onMount()
{
    scanFile();
    scanObjects();
}

void onUnmount()
{
    portENTER_CRITICAL(&lock);
    st.card    = false;
    st.present = false;
    st.sha[0]  = '\0';
    st.objPresent = false;
    st.objSha[0]  = '\0';
    st.idsPresent = false;
    st.idsStars   = 0;
    known      = false;
    portEXIT_CRITICAL(&lock);
}

void tick(uint32_t nowMs, bool online)
{
    using R = updapi::OnlineTimer::Result;
    if (doneState == 2)  // a build ended: success, a stop for now, or for good
    {
        const R r = updapi::resultOf(doneErr);
        if (r == R::Ok || r == R::Hard)
            buildWanted = false;
        else
            userRetryAt = nowMs + (r == R::Busy ? cfg::kCatBusyMs : cfg::kCatRetryMs);
        doneState = 0;
    }
    bool expected = false;  // an ended build's PSRAM stack back now, not at the next build; never beside a start
    if (reapDue && building.compare_exchange_strong(expected, true))
    {
        reapBuildTask(false);  // not suspended yet: the next pass
        building = false;
    }
    // Only a build the user asked for (~160 MB of their mobile data); a missing catalog is offered by the page (offerBuild).
    if (doneState != 0 || building)
        return;
    if (buildWanted && online && static_cast<int32_t>(nowMs - userRetryAt) >= 0)
    {
        if (const char *e = startBuild(buildKind))  // the user's build waits for its chance
        {
            userRetryAt = nowMs + (updapi::resultOf(e) == R::Busy ? cfg::kCatBusyMs : cfg::kCatRetryMs);
            setPhase(catapi::Phase::Waiting, e);
        }
    }
}

bool offerBuild()
{
    portENTER_CRITICAL(&lock);
    const bool missing = known && st.card && !st.present && !upActive;
    portEXIT_CRITICAL(&lock);
    return missing && !building && !buildWanted;
}

bool objectsSha(char sha[65])
{
    portENTER_CRITICAL(&lock);
    const bool present = st.objPresent;
    std::memcpy(sha, st.objSha, 65);
    portEXIT_CRITICAL(&lock);
    return present;
}

const char *statusBody(char *out, size_t cap)
{
    portENTER_CRITICAL(&lock);
    if (upActive && !uploadLive())  // the phone stopped sending
    {
        upActive = false;
        st.phase = catapi::Phase::Failed;
        st.error = "stopped";
    }
    catapi::Status s = st;
    portEXIT_CRITICAL(&lock);
    s.internet = netview::read().staIp != 0;
    return catapi::statusJson(s, cfg::kCatPieceBytes, out, cap) ? "200 OK" : nullptr;
}

namespace
{
// GET /api/objects's card jobs: objects.bin opened and its header checked, then one piece per job; a swap between two
// jobs (objGen) ends the read ("busy") before the old file's clusters are read.
struct ObjRead
{
    FILE *f;
    uint32_t gen;
    uint32_t count;
    uint8_t *buf;
    size_t n;  // in: the buffer's size; out: bytes read
    bool stale;
    uint32_t ver = 2;  // the file's format version (header)
};
bool objOpenJob(void *c)
{
    auto *j = static_cast<ObjRead *>(c);
    struct stat sb {};
    if (stat(kObj, &sb) != 0 || !S_ISREG(sb.st_mode) || (j->f = sd::open(kObj, "rb")) == nullptr)
        return false;
    uint8_t head[objects::kHeadBytes];
    const size_t n = std::fread(head, 1, sizeof(head), j->f);
    if (!objects::checkHead(head, n, static_cast<uint64_t>(sb.st_size), j->count, &j->ver))
    {
        sd::close(j->f);
        j->f = nullptr;
        return false;
    }
    j->gen = objGen;
    return true;
}
bool objReadJob(void *c)
{
    auto *j  = static_cast<ObjRead *>(c);
    j->stale = j->gen != objGen;
    if (j->stale || !sd::live(j->f))
        return false;
    j->n = std::fread(j->buf, 1, j->n, j->f);
    return !std::ferror(j->f);
}
bool objCloseJob(void *c)
{
    sd::close(static_cast<ObjRead *>(c)->f);
    return true;
}
}  // namespace

const char *queryObjects(const char *q, int limit, char *out, size_t cap)
{
    void *m   = heap_caps_malloc(sizeof(objects::Scan), MALLOC_CAP_SPIRAM);
    auto *buf = static_cast<uint8_t *>(heap_caps_malloc(cfg::kCatChunk, MALLOC_CAP_SPIRAM));
    if (!m || !buf)
    {
        heap_caps_free(m);
        heap_caps_free(buf);
        return "lowmem";
    }
    auto *scan      = new (m) objects::Scan(q, limit);
    ObjRead r{nullptr, 0, 0, buf, 0, false};
    const char *err = sd::job(objOpenJob, &r) ? nullptr : "noobjects";
    scan->version(r.ver);
    while (!err)
    {
        r.n = cfg::kCatChunk;
        if (!sd::job(objReadJob, &r))
            err = r.stale ? "busy" : "card";
        else if (r.n == 0)
            break;
        else if (!scan->feed(buf, r.n))
            err = "catalog";
    }
    if (r.f)
        sd::job(objCloseJob, &r);
    if (!err && !scan->finish(r.count))
        err = "catalog";
    if (!err && !scan->json(out, cap))
        err = "size";
    heap_caps_free(m);
    heap_caps_free(buf);
    return err;
}

namespace
{
// GET /api/stars's card work, one SD job: the cone from stars.bin (core/Stars through a FILE port), then the IDs from
// stars.ids when it belongs to that stars.bin. One job, so a swap (also one job) never falls between the two files.
// ponytail: one job (ceiling: r is capped at the active preset's field diagonal, stars::coneCap, about 1.3 deg for an
// eyepiece and a few tiles; with no optics 5 deg, ~70 tiles; a Wide chart (wide=1) reads up to 10 deg, under 400
// tiles of kMaxTiles 512, shrinking near a pole; plus up to 300 four-byte ID reads; the wide read is measured in m22
// t07); upgrade path: a job per tile with a swap generation check, as queryObjects does.
struct FilePort
{
    FILE *f;
};
bool portRead(void *ctx, uint64_t off, uint8_t *buf, size_t n)
{
    FILE *f = static_cast<FilePort *>(ctx)->f;
    return off <= 0x7fffffffULL && std::fseek(f, static_cast<long>(off), SEEK_SET) == 0 && std::fread(buf, 1, n, f) == n;
}
struct StarsJob
{
    stars::Cone *c;
    RaDec centre;
    double r;
    const char *err;
    bool ids;
};
bool starsJob(void *p)
{
    auto *j = static_cast<StarsJob *>(p);
    j->ids  = false;
    struct stat sb {};
    FILE *f = stat(kPath, &sb) == 0 && S_ISREG(sb.st_mode) ? std::fopen(kPath, "rb") : nullptr;
    if (!f)
    {
        j->err = "nocatalog";
        return false;
    }
    FilePort fp{f};
    j->err = stars::searchFit(*j->c, portRead, &fp, static_cast<uint64_t>(sb.st_size), j->centre, j->r);
    std::fclose(f);
    if (j->err)
        return false;
    struct stat si {};
    FILE *g = stat(kIds, &si) == 0 && S_ISREG(si.st_mode) ? std::fopen(kIds, "rb") : nullptr;
    if (g)
    {
        FilePort gp{g};
        j->ids = stars::readIds(*j->c, portRead, &gp, static_cast<uint64_t>(si.st_size), j->c->fileStars);
        std::fclose(g);
    }
    return true;
}
}  // namespace

const char *queryStars(double ra, double dec, double r, bool wide, char *out, size_t cap)
{
    void *m = heap_caps_malloc(sizeof(stars::Cone), MALLOC_CAP_SPIRAM);
    if (!m)
        return "lowmem";
    auto *c = new (m) stars::Cone();
    if (!wide)
        r = std::min(r, stars::coneCap(optics::scale()));  // the active preset's field (finder included): a short SD job
    StarsJob j{c, {ra, dec}, r, nullptr, false};
    const char *err = sd::job(starsJob, &j) ? nullptr : (j.err ? j.err : "card");
    if (!err)
    {
        size_t n                       = 0;
        const stars::ProperName *names = stars::properNames(n);
        stars::matchNames(*c, names, n, {ra, dec}, j.r);  // j.r: the radius used (a shrunk one)
        if (!stars::json(*c, {ra, dec}, j.r, j.ids, names, out, cap))
            err = "size";
    }
    heap_caps_free(m);  // trivially destructible
    return err;
}

esp_err_t getCatalog(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return http::sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"host\"}");
    char body[catapi::kStatusMax];
    return http::sendBody(req, statusBody(body, sizeof(body)), body);
}

// Ends the build that runs or waits (POST {"cancel":true} and the activity banner's cancel): a running one removes its
// temp files as it ends, a waiting one's are removed here (a stars build's finished files go too).
static void stopBuild()
{
    const bool wanted = buildWanted;
    buildWanted       = false;
    if (building)
        cancelReq = true;  // the task removes its temp files as it ends
    else
    {
        if (sd::writable())  // never wait behind a format in the httpd task
            sd::job(wanted && buildKind == File::Objects ? dropObjPart : removeTemps, nullptr);
        setPhase(catapi::Phase::Idle);
    }
}

void jobsFill(jobs::Inputs &in)
{
    portENTER_CRITICAL(&lock);
    in.cat           = st.phase;
    in.catAssembling = st.assembling;
    in.catFile       = st.file;
    in.catFiles      = st.files;
    portEXIT_CRITICAL(&lock);
}

jobs::Verdict cancel()
{
    jobs::Inputs in;
    jobsFill(in);
    const jobs::Verdict v = jobs::cancelVerdict(in, jobs::Kind::Catalog);
    if (v == jobs::Verdict::Ok)
        stopBuild();  // an assembly that began after the check ends on the flag at its next step, as a cancel always did
    return v;
}

esp_err_t postCatalog(httpd_req_t *req)
{
    char body[96];
    const int n = http::readPost(req, body, sizeof(body));
    if (n < 0)
        return ESP_FAIL;
    bool build = false, cancel = false, foundB = false, foundC = false, foundF = false;
    char fname[12] = "stars";
    if (!jsonFlatBool(body, static_cast<size_t>(n), "build", build, foundB) ||
        !jsonFlatBool(body, static_cast<size_t>(n), "cancel", cancel, foundC) || foundB == foundC || !(build || cancel) ||
        !jsonFlatString(body, static_cast<size_t>(n), "file", fname, sizeof(fname), foundF) ||
        (foundF && std::strcmp(fname, "stars") != 0 && std::strcmp(fname, "objects") != 0))
        return replyCode(req, "invalid");
    const File kind = foundF && std::strcmp(fname, "objects") == 0 ? File::Objects : File::Stars;  // no "file": stars
    if (cancel)  // whichever build runs or waits ("file" is not needed)
    {
        stopBuild();
        return http::sendJson(req, "200 OK", "{\"ok\":true}");
    }
    if (building || (buildWanted && buildKind != kind))
        return replyCode(req, "busy");  // one build at a time: cancel the other first
    buildKind = kind;
    portENTER_CRITICAL(&lock);
    st.what = fileName(kind);  // a build that waits reports its own file
    portEXIT_CRITICAL(&lock);
    const char *e = startBuild(kind);
    if (e && updapi::resultOf(e) == updapi::OnlineTimer::Result::Hard)
        return replyCode(req, e);  // no card, no room, no memory: nothing to wait for
    buildWanted = true;            // started, or it starts once the mount is quiet, the session ends, the hotspot is back
    if (e)
    {
        setPhase(catapi::Phase::Waiting, e);
        char out[64];
        std::snprintf(out, sizeof(out), "{\"ok\":true,\"waiting\":\"%s\"}", e);
        return http::sendJson(req, "202 Accepted", out);
    }
    return http::sendJson(req, "202 Accepted", "{\"ok\":true}");
}

esp_err_t postUpload(httpd_req_t *req)
{
    if (!http::requestAllowed(req, true))
        return refuse(req, "origin");
    if (!http::controlAllowed(req, nullptr, 0))  // one controlling phone (net/Prime)
        return refuse(req, "notprime");
    char query[128], fname[12] = "stars";
    uint64_t offset = 0, total = 0;
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK || !queryNumber(query, "offset", offset) ||
        !queryNumber(query, "total", total))
        return refuse(req, "invalid");
    const esp_err_t fq = httpd_query_key_value(query, "file", fname, sizeof(fname));
    if ((fq != ESP_OK && fq != ESP_ERR_NOT_FOUND) ||
        (std::strcmp(fname, "stars") != 0 && std::strcmp(fname, "objects") != 0 && std::strcmp(fname, "ids") != 0))
        return refuse(req, "invalid");
    const File file  = std::strcmp(fname, "objects") == 0 ? File::Objects : std::strcmp(fname, "ids") == 0 ? File::Ids : File::Stars;
    const char *part = file == File::Objects ? kObjPart : file == File::Ids ? kIdsPart : kPart;
    bool (*drop)(void *) = file == File::Objects ? dropObjPart : file == File::Ids ? dropIdsPart : dropPart;
    const size_t len = req->content_len;
    portENTER_CRITICAL(&lock);
    const bool live     = uploadLive() && upFile == file;  // a piece of another file than the one going: start over
    const uint64_t aTot = upTotal;
    const uint64_t aGot = upGot;
    portEXIT_CRITICAL(&lock);
    const catapi::Piece pv = catapi::pieceVerdict(offset, len, total, live, aTot, aGot, cfg::kCatPieceBytes, cfg::kCatMaxBytes);
    if (pv == catapi::Piece::Bad)
        return refuse(req, "size");
    if (pv == catapi::Piece::Offset)
        return refuse(req, "offset");
    const bool start = pv == catapi::Piece::Start;
    // The full rules for the first piece only: a release check that starts mid-upload must not end it.
    if (const char *e = start ? catapi::startVerdict(gate(false), false, total) : sd::writable() ? nullptr : sd::cardError())
        return refuse(req, e);
    auto *buf = static_cast<uint8_t *>(heap_caps_malloc(cfg::kCatChunk, MALLOC_CAP_INTERNAL));
    if (!buf)
        return refuse(req, "memory");
    if (start)
    {
        // Everything the new upload needs first: a refusal here leaves the earlier upload as it was.
        void *m = file == File::Objects ? heap_caps_malloc(sizeof(objects::Scan), MALLOC_CAP_SPIRAM) : nullptr;
        if (file == File::Objects && !m)
        {
            heap_caps_free(buf);
            return refuse(req, "memory");
        }
        portENTER_CRITICAL(&lock);
        const bool was = upActive;
        portEXIT_CRITICAL(&lock);
        if (was)
            mbedtls_sha256_free(&upSha);  // the earlier upload is dropped
        heap_caps_free(upScan);
        upScan = m ? new (m) objects::Scan("", 0) : nullptr;
        mbedtls_sha256_init(&upSha);
        mbedtls_sha256_starts(&upSha, 0);
        portENTER_CRITICAL(&lock);
        upActive     = true;
        upFile       = file;
        upTotal      = total;
        upGot        = 0;
        lastPieceMs  = millis();
        st.what      = fileName(file);
        st.phase     = catapi::Phase::Upload;
        st.error     = nullptr;
        st.got       = 0;
        st.total     = total;
        portEXIT_CRITICAL(&lock);
    }
    portENTER_CRITICAL(&lock);
    const uint64_t before = upGot;  // the file offset this piece starts at
    portEXIT_CRITICAL(&lock);
    static uint32_t upCount = 0;  // objects.bin: the header's object count (httpd task only)
    static uint32_t upVer   = 2;  // and its format version
    FileJob fj{part, start ? "wb" : "ab", nullptr, nullptr, 0};
    const char *err = sd::job(openFile, &fj) ? nullptr : "card";
    uint8_t head[kCatHeaderBytes];
    bool headChecked = !start;  // the first piece must reach the header check (pieceVerdict needs >= 64 bytes)
    size_t done = 0;
    while (!err && done < len)
    {
        const size_t want = len - done < cfg::kCatChunk ? len - done : cfg::kCatChunk;
        const int r       = recvSome(req, buf, want);
        if (r <= 0)
        {
            err = "recv";
            break;
        }
        const size_t k = static_cast<size_t>(r);
        if (start && done < kCatHeaderBytes)
        {
            for (size_t i = 0; i < k && done + i < kCatHeaderBytes; ++i)
                head[done + i] = buf[i];
            CatFile cf{};
            uint32_t idStars = 0;
            if (done + k >= kCatHeaderBytes)
            {
                headChecked = true;
                if (file == File::Ids)
                {
                    portENTER_CRITICAL(&lock);
                    const bool have      = st.present;
                    const uint32_t stars = st.stars;
                    portEXIT_CRITICAL(&lock);
                    if (!tycho::idsCheckHead(head, sizeof(head), total, idStars))
                        err = "type";
                    else if (!have || idStars != stars)
                        err = "count";  // not the stars.ids of the stars.bin on the card (409)
                }
                else if (!(file == File::Objects ? objects::checkHead(head, sizeof(head), total, upCount, &upVer)
                                                 : catapi::checkHead(head, sizeof(head), total, cf)))
                    err = "type";
            }
        }
        if (!err && file == File::Objects)
        {
            // The records start after the 40-byte header, but the walk is fed only once the whole first 64 bytes are
            // in and checked, so it knows v1 or v2 (a short first read must not walk a v1 record as v2); the record
            // bytes that came with the header are fed from head.
            const uint64_t at = before + done;
            if (!upScan)
                err = "offset";  // never: an objects upload always has its walk (start over)
            else if (headChecked && at < kCatHeaderBytes)
            {
                const size_t inBuf = static_cast<size_t>(kCatHeaderBytes - at);  // this read's bytes still in head
                upScan->version(upVer);
                if (!upScan->feed(head + objects::kHeadBytes, kCatHeaderBytes - objects::kHeadBytes) ||
                    (inBuf < k && !upScan->feed(buf + inBuf, k - inBuf)))
                    err = "type";
            }
            else if (headChecked && !upScan->feed(buf, k))
                err = "type";
        }
        FileJob w{nullptr, nullptr, fj.f, buf, k};
        if (!err)
        {
            mbedtls_sha256_update(&upSha, buf, k);
            if (!sd::job(writeFile, &w))
                err = "card";
        }
        done += k;
    }
    if (fj.f && !sd::job(closeFile, &fj) && !err)
        err = "card";
    heap_caps_free(buf);
    if (!err && !headChecked)
        err = "type";  // never with pieceVerdict's 64-byte first piece; a header-only file is refused, not kept
    portENTER_CRITICAL(&lock);
    const bool last = !err && before + len == upTotal;
    portEXIT_CRITICAL(&lock);
    if (last && file == File::Objects && (!upScan || !upScan->finish(upCount)))
        err = "type";  // the records do not add up to the header
    if (err)
    {
        sd::job(drop, nullptr);
        endUpload(std::strcmp(err, "recv") == 0 ? "stopped" : err);
        if (std::strcmp(err, "recv") == 0)
            return ESP_FAIL;  // the phone went away mid-piece: nobody to reply to
        return done < len ? refuse(req, err) : replyCode(req, err);
    }
    portENTER_CRITICAL(&lock);
    upGot += len;
    lastPieceMs   = millis();
    st.got        = upGot;
    const uint64_t gotNow = upGot;
    portEXIT_CRITICAL(&lock);
    char body[80];
    if (!last)
    {
        std::snprintf(body, sizeof(body), "{\"ok\":true,\"got\":%lu}", static_cast<unsigned long>(gotNow));
        return http::sendJson(req, "200 OK", body);
    }
    uint8_t sha[32];
    mbedtls_sha256_finish(&upSha, sha);
    Swap sw{sha, false};  // an uploaded stars.bin: the old stars.ids goes (upload its own after it)
    if (!sd::job(file == File::Objects ? swapObjectsJob : file == File::Ids ? swapIdsJob : swapJob,
                 file == File::Objects ? static_cast<void *>(sha) : static_cast<void *>(&sw)))
    {
        sd::job(drop, nullptr);
        endUpload("card");
        return replyCode(req, "card");
    }
    endUpload(nullptr);
    if (file == File::Ids)
    {
        portENTER_CRITICAL(&lock);
        const bool ok        = st.idsPresent;
        const uint32_t stars = st.idsStars;
        portEXIT_CRITICAL(&lock);
        blog::printf("catalog: stars.ids upload of %lu bytes in place (%s)\n", static_cast<unsigned long>(gotNow),
                     ok ? "matches stars.bin" : "does not match stars.bin");
        std::snprintf(body, sizeof(body), "{\"ok\":true,\"done\":true,\"ids\":%lu}", static_cast<unsigned long>(stars));
        return http::sendJson(req, "200 OK", body);
    }
    if (file == File::Objects)
    {
        blog::printf("catalog: objects.bin upload of %lu bytes in place, %lu objects\n",
                     static_cast<unsigned long>(gotNow), static_cast<unsigned long>(upCount));
        std::snprintf(body, sizeof(body), "{\"ok\":true,\"done\":true,\"objects\":%lu}", static_cast<unsigned long>(upCount));
        return http::sendJson(req, "200 OK", body);
    }
    portENTER_CRITICAL(&lock);
    const uint32_t stars = st.stars;
    portEXIT_CRITICAL(&lock);
    blog::printf("catalog: upload of %lu bytes in place, %lu stars\n", static_cast<unsigned long>(gotNow),
                  static_cast<unsigned long>(stars));
    std::snprintf(body, sizeof(body), "{\"ok\":true,\"done\":true,\"stars\":%lu}", static_cast<unsigned long>(stars));
    return http::sendJson(req, "200 OK", body);
}
}  // namespace bridge::catalog
