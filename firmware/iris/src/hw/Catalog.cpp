#include "net/Log.hpp"
#include "hw/Catalog.hpp"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <mbedtls/sha256.h>

#include <sys/stat.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <type_traits>

#include "IrisConfig.hpp"
#include "core/Catalog.hpp"
#include "core/Jobs.hpp"
#include "core/Objects.hpp"
#include "core/Stars.hpp"
#include "core/Tycho.hpp"
#include "hw/Darks.hpp"
#include "hw/Guide.hpp"
#include "hw/Sd.hpp"
#include "hw/Session.hpp"
#include "hw/Optics.hpp"
#include "hw/Solve.hpp"
#include "net/Http.hpp"
#include "net/Tls.hpp"
#include "net/Update.hpp"
#include "net/Ws.hpp"

namespace iris::catalog
{
namespace
{
constexpr const char *kPath = cfg::kSolveCatalogPath;  // /sd/OAC/CATALOG/stars.bin
constexpr const char *kPart = "/sd/OAC/CATALOG/stars.bin.part";
constexpr const char *kOld  = "/sd/OAC/CATALOG/stars.bin.old";
constexpr const char *kSide = "/sd/OAC/CATALOG/stars.bin.sha256";
constexpr const char *kIds     = "/sd/OAC/CATALOG/stars.ids";  // core/Tycho: the Tycho ID of each stars.bin record
constexpr const char *kIdsPart = "/sd/OAC/CATALOG/stars.ids.part";
constexpr const char *kObj     = cfg::kObjectsPath;  // /sd/OAC/CATALOG/objects.bin
constexpr const char *kObjPart = "/sd/OAC/CATALOG/objects.bin.part";
constexpr const char *kObjSide = "/sd/OAC/CATALOG/objects.bin.sha256";

// The files an upload writes.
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
    const uint8_t *p;  // writeFile: the bytes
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
bool closeFile(void *c)
{
    auto *j       = static_cast<FileJob *>(c);
    const bool ok = sd::close(j->f);
    j->f          = nullptr;
    return ok;
}
// First in every swap, before anything is removed: the finished .part has the size the upload announced. A mount removes
// a .part, so one that went on after the card was out holds only its tail.
bool partWhole(const char *part)
{
    portENTER_CRITICAL(&lock);
    const uint64_t total = upTotal;
    portEXIT_CRITICAL(&lock);
    struct stat sb {};
    if (stat(part, &sb) == 0 && static_cast<uint64_t>(sb.st_size) == total)
        return true;
    blog::printf("catalog: %s is not the whole upload, the old file stays\n", part);
    return false;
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
// leaves no IDs, never wrong ones); its own stars.ids is uploaded after it.
bool swapJob(void *c)
{
    const uint8_t *sha = static_cast<const uint8_t *>(c);
    struct stat sb {};
    if (!partWhole(kPart))
        return false;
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
    if (!partWhole(kIdsPart))
        return false;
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
// objects.bin (build it again), never a mixed one. A query reading the old file stops at its next piece (objGen).
// ponytail: no .old step for objects.bin or stars.ids (ceiling: a power loss mid-swap loses the file until
// the phone page builds it again); upgrade path: the stars.bin .old dance plus a core/SdCheck case each.
bool swapObjectsJob(void *c)
{
    const uint8_t *sha = static_cast<const uint8_t *>(c);
    if (!partWhole(kObjPart))
        return false;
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

// The start rules' inputs. A live upload is not busy: a new one replaces it. The finder's automatic guide loop runs beside
// an upload: it never opens the card or stars.bin (the solves and the star chart do). Its flag can outlive its job for a
// frame, so a session or dark run counts first (as session::cameraTaken; autofocus uses no card either).
catapi::Gate gate()
{
    catapi::Gate g{};
    g.mounted = sd::writable();
    g.busy    = sd::formatting() || solve::busy() || update::running();
    g.session = session::imaging() || darks::running() || (session::busy() && !guide::autoLoop());
    g.freeMB  = sd::freeSpaceMB();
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
    tls::end(httpd_req_to_sockfd(req), false);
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
}  // namespace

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
    if (upActive)  // the next mount removes its .part: the next piece gets "offset", the phone starts over
    {
        upActive = false;
        st.phase = catapi::Phase::Failed;
        st.error = "card";
    }
    portEXIT_CRITICAL(&lock);
}

bool missing()
{
    portENTER_CRITICAL(&lock);
    const bool none = known && st.card && !st.present && !uploadLive();
    portEXIT_CRITICAL(&lock);
    return none;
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
    const catapi::Status s = st;
    portEXIT_CRITICAL(&lock);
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

void jobsFill(jobs::Inputs &in)
{
    portENTER_CRITICAL(&lock);
    in.cat = upActive && !uploadLive() ? catapi::Phase::Failed : st.phase;  // a dead upload is no job
    portEXIT_CRITICAL(&lock);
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
    if (const char *e = start ? catapi::startVerdict(gate(), total) : sd::writable() ? nullptr : sd::cardError())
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
    const ws::Upload time(cfg::kCatPieceMs);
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
    if (!sd::job(file == File::Objects ? swapObjectsJob : file == File::Ids ? swapIdsJob : swapJob, sha))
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
}  // namespace iris::catalog
