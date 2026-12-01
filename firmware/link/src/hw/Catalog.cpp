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
#include <vector>

#include "BridgeConfig.hpp"
#include "core/Catalog.hpp"
#include "core/JsonLite.hpp"
#include "core/Tycho.hpp"
#include "core/UpdateApi.hpp"
#include "hw/Sd.hpp"
#include "hw/Session.hpp"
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

// Shared state, under `lock`: what GET /api/catalog answers, the mount scan and the upload's position.
portMUX_TYPE lock    = portMUX_INITIALIZER_UNLOCKED;
catapi::Status st{};
bool known           = false;  // the mount scan ran on the card now mounted
bool upActive        = false;  // an upload is going (pieces arrive in order)
uint64_t upTotal     = 0;
uint64_t upGot       = 0;
uint32_t lastPieceMs = 0;
std::atomic<bool> building{false};
// httpd task only (one handler at a time): the upload's running hash.
mbedtls_sha256_context upSha;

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
    j->f    = std::fopen(j->path, j->mode);
    return j->f != nullptr;
}
bool writeFile(void *c)
{
    auto *j = static_cast<FileJob *>(c);
    return std::fwrite(j->p, 1, j->n, j->f) == j->n;
}
bool readFile(void *c)
{
    auto *j = static_cast<FileJob *>(c);
    j->n    = std::fread(const_cast<uint8_t *>(j->p), 1, j->n, j->f);
    return !std::ferror(j->f);
}
bool closeFile(void *c)
{
    auto *j       = static_cast<FileJob *>(c);
    const bool ok = std::fclose(j->f) == 0;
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
bool swapJob(void *c)
{
    const uint8_t *sha = static_cast<const uint8_t *>(c);
    struct stat sb {};
    std::remove(kOld);
    const bool had = stat(kPath, &sb) == 0;
    if (had && std::rename(kPath, kOld) != 0)
        return false;
    if (std::rename(kPart, kPath) != 0)
    {
        if (had)
            std::rename(kOld, kPath);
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

// The start rules' inputs. `upload`: a live upload counts as busy (a build); an upload replaces an earlier one.
catapi::Gate gate(bool upload)
{
    portENTER_CRITICAL(&lock);
    const bool live = uploadLive();
    portEXIT_CRITICAL(&lock);
    catapi::Gate g{};
    g.mounted  = sd::mounted();
    g.busy     = sd::formatting() || sd::captureActive() || solve::busy() || update::running() || building ||
             (upload && live);
    g.session  = session::busy();
    g.quiet    = !netview::mountMoving();  // the build only: a client's status polls do not stop it
    g.internet = netview::read().staIp != 0;
    g.freeMB   = sd::freeSpaceMB();
    return g;
}

const char *httpStatus(const char *code)
{
    if (std::strcmp(code, "nocard") == 0 || std::strcmp(code, "memory") == 0)
        return std::strcmp(code, "nocard") == 0 ? "503 Service Unavailable" : "500 Internal Server Error";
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
}

// ---- The build from Tycho-2 (its own task) ----
// Per source file k (tyc2.dat.00..19.gz, suppl_1.dat.gz): download over HTTPS (CDS, the mirror second), gunzip on the
// fly (ROM tinfl), parse each record (core/Tycho, as make_catalog.py), the kept stars as 12-byte records to
// OAFE/CATALOG/tycNN.part, renamed tycNN.bin when the file is complete: the finished files are the progress record, so
// a reboot, a lost link or a busy mount resumes at the first missing one. Then stars.bin.part is assembled tile range
// by tile range (as many stars as the PSRAM buffer holds per pass over the temp files), hashed, checked and swapped in.
std::atomic<bool> cancelReq{false};
std::atomic<bool> buildWanted{false};  // the user asked for a build (or a rebuild) that has not finished yet
std::atomic<uint8_t> doneState{0};     // 0 idle, 1 running, 2 done (doneErr) for the loop's tick
const char *doneErr = nullptr;
uint32_t userRetryAt = 0;  // loop task: a user build that stopped for now starts again from here
int goodBase         = 0;  // build task: the source server that answered last

void tmpName(int k, bool part, char *out, size_t cap)
{
    std::snprintf(out, cap, "/sd/OAFE/CATALOG/tyc%02d.%s", k, part ? "part" : "bin");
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
    {
        tmpName(k, false, p, sizeof(p));
        std::remove(p);
        tmpName(k, true, p, sizeof(p));
        std::remove(p);
    }
    std::remove(kPart);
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
    if (session::busy())
        return "session";
    if (solve::busy() || robinfw::busy() || sd::formatting() || !sd::mounted())
        return sd::mounted() ? "busy" : "nocard";
    if (netview::mountMoving())
        return "mount busy";
    return nullptr;
}

void publishBuild(bool assembling, int file, uint32_t found, uint64_t net, uint32_t etaS)
{
    portENTER_CRITICAL(&lock);
    st.assembling = assembling;
    st.file       = static_cast<uint8_t>(file);
    st.files      = tycho::kSources;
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

// Downloads and converts source file k into tycNN.bin. `kept` its stars; `net` the bytes downloaded.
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
        err = update::fetchUrl(url, buf, cfg::kCatChunk, s);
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
    uint64_t written = 0;
    auto put = [&](const uint8_t *p, size_t n) {
        mbedtls_sha256_update(&sha, p, n);
        FileJob w{nullptr, nullptr, fj.f, p, n};
        written += n;
        return sd::job(writeFile, &w);
    };
    bool ok = sd::job(openFile, &fj);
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
        }
        publishBuild(true, tycho::kSources, stars, 0, 0);
    }
    if (ok && on)
        ok = put(out, on);
    heap_caps_free(recs);
    if (fj.f && !sd::job(closeFile, &fj))
        ok = false;
    uint8_t digest[32];
    mbedtls_sha256_finish(&sha, digest);
    mbedtls_sha256_free(&sha);
    if (!err && !ok)
        err = "card";
    CatFile cf{};
    if (!err && (!catapi::checkHead(head, sizeof(head), written, cf) || cf.stars != stars))
        err = "data";
    if (!err && !sd::job(swapJob, digest))
        err = "card";
    if (err)
        sd::job(dropPart, nullptr);
    return err;
}

void buildTask(void *)
{
    const uint32_t t0  = millis();
    const char *err    = nullptr;
    auto *buf  = static_cast<uint8_t *>(heap_caps_malloc(cfg::kCatChunk, MALLOC_CAP_INTERNAL));
    auto *out  = static_cast<uint8_t *>(heap_caps_malloc(cfg::kCatChunk, MALLOC_CAP_INTERNAL));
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
        if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < cfg::kTlsMinInternal)
        {
            tlsmem::log("catalog: too little for HTTPS");
            err = "memory";
            break;
        }
        // The outbound socket, one file at a time: the planes fetch and firmware checks get it between files.
        bool slot = false;
        for (int tries = 0; tries < 30 && !(slot = outbound::take()); ++tries)
        {
            vTaskDelay(pdMS_TO_TICKS(1000));
            if ((err = stopReason()) != nullptr)
                break;
        }
        if (err)
            break;
        if (!slot)
        {
            err = "busy";
            break;
        }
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
    const bool stopForNow = err && updapi::resultOf(err) != updapi::OnlineTimer::Result::Hard;
    if (!err || std::strcmp(err, "cancelled") == 0 || std::strcmp(err, "count") == 0)
        sd::job(removeTemps, nullptr);  // done, cancelled, or the temp files do not add up: start clean next time
    blog::printf("catalog: build %s: %lu stars, %lu MB downloaded, %lu s\n", err ? err : "done", static_cast<unsigned long>(err ? found : stars),
                  static_cast<unsigned long>(net >> 20), static_cast<unsigned long>((millis() - t0) / 1000));
    setPhase(!err ? catapi::Phase::Done : stopForNow ? catapi::Phase::Waiting : catapi::Phase::Failed, err);
    cancelReq = false;
    doneErr   = err;
    doneState = 2;
    building  = false;
    vTaskDelete(nullptr);
}

// nullptr = the build task runs; else why it cannot start now.
const char *startBuild()
{
    if (const char *e = catapi::startVerdict(gate(true), true, static_cast<uint64_t>(cfg::kCatBuildSpaceMB) << 20))
        return e;
    if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < cfg::kTlsMinInternal)
    {
        tlsmem::log("catalog: too little to start a build");
        return "memory";
    }
    bool expected = false;
    if (!building.compare_exchange_strong(expected, true))
        return "busy";
    cancelReq = false;
    portENTER_CRITICAL(&lock);
    st.phase   = catapi::Phase::Build;
    st.error   = nullptr;
    st.got     = 0;
    st.total   = 0;
    st.etaS    = 0;
    portEXIT_CRITICAL(&lock);
    doneState = 1;
    // 6 KB more than the firmware download: TLS plus the build's frames (sort, lambdas).
    if (xTaskCreatePinnedToCore(buildTask, "oafe_cat", cfg::kGhStackBytes + 6144, nullptr, 1, nullptr, 0) != pdPASS)
    {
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
}

void onUnmount()
{
    portENTER_CRITICAL(&lock);
    st.card    = false;
    st.present = false;
    st.sha[0]  = '\0';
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
    // Only a build the user asked for (~160 MB of their mobile data); a missing catalog is offered by the page (offerBuild).
    if (doneState != 0 || building)
        return;
    if (buildWanted && online && static_cast<int32_t>(nowMs - userRetryAt) >= 0)
    {
        if (const char *e = startBuild())  // the user's build waits for its chance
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

esp_err_t getCatalog(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return http::sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"host\"}");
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
    char out[512];
    if (!catapi::statusJson(s, cfg::kCatPieceBytes, out, sizeof(out)))
        return http::sendJson(req, "500 Internal Server Error", "{\"ok\":false,\"error\":\"internal\"}");
    return http::sendJson(req, "200 OK", out);
}

esp_err_t postCatalog(httpd_req_t *req)
{
    char body[64];
    const int n = http::readPost(req, body, sizeof(body));
    if (n < 0)
        return ESP_FAIL;
    bool build = false, cancel = false, foundB = false, foundC = false;
    if (!jsonFlatBool(body, static_cast<size_t>(n), "build", build, foundB) ||
        !jsonFlatBool(body, static_cast<size_t>(n), "cancel", cancel, foundC) || foundB == foundC || !(build || cancel))
        return replyCode(req, "invalid");
    if (cancel)
    {
        buildWanted = false;
        if (building)
            cancelReq = true;  // the task removes its temp files as it ends
        else
        {
            if (sd::mounted())  // never wait behind a format in the httpd task
                sd::job(removeTemps, nullptr);  // a build that waits: its finished files go too
            setPhase(catapi::Phase::Idle);
        }
        return http::sendJson(req, "200 OK", "{\"ok\":true}");
    }
    if (building)
        return replyCode(req, "busy");
    const char *e = startBuild();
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
    char query[96];
    uint64_t offset = 0, total = 0;
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK || !queryNumber(query, "offset", offset) ||
        !queryNumber(query, "total", total))
        return refuse(req, "invalid");
    const size_t len = req->content_len;
    portENTER_CRITICAL(&lock);
    const bool live      = uploadLive();
    const uint64_t aTot  = upTotal;
    const uint64_t aGot  = upGot;
    portEXIT_CRITICAL(&lock);
    const catapi::Piece pv = catapi::pieceVerdict(offset, len, total, live, aTot, aGot, cfg::kCatPieceBytes, cfg::kCatMaxBytes);
    if (pv == catapi::Piece::Bad)
        return refuse(req, "size");
    if (pv == catapi::Piece::Offset)
        return refuse(req, "offset");
    const bool start = pv == catapi::Piece::Start;
    // The full rules for the first piece only: a release check or a capture that starts mid-upload must not end it.
    if (const char *e = start ? catapi::startVerdict(gate(false), false, total) : sd::mounted() ? nullptr : "nocard")
        return refuse(req, e);
    auto *buf = static_cast<uint8_t *>(heap_caps_malloc(cfg::kCatChunk, MALLOC_CAP_INTERNAL));
    if (!buf)
        return refuse(req, "memory");
    if (start)
    {
        portENTER_CRITICAL(&lock);
        const bool was = upActive;
        portEXIT_CRITICAL(&lock);
        if (was)
            mbedtls_sha256_free(&upSha);  // the earlier upload is dropped
        mbedtls_sha256_init(&upSha);
        mbedtls_sha256_starts(&upSha, 0);
        portENTER_CRITICAL(&lock);
        upActive     = true;
        upTotal      = total;
        upGot        = 0;
        lastPieceMs  = millis();
        st.phase     = catapi::Phase::Upload;
        st.error     = nullptr;
        st.got       = 0;
        st.total     = total;
        portEXIT_CRITICAL(&lock);
    }
    FileJob fj{kPart, start ? "wb" : "ab", nullptr, nullptr, 0};
    const char *err = sd::job(openFile, &fj) ? nullptr : "card";
    uint8_t head[kCatHeaderBytes];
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
            if (done + k >= kCatHeaderBytes && !catapi::checkHead(head, sizeof(head), total, cf))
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
    if (err)
    {
        sd::job(dropPart, nullptr);
        endUpload(std::strcmp(err, "recv") == 0 ? "stopped" : err);
        if (std::strcmp(err, "recv") == 0)
            return ESP_FAIL;  // the phone went away mid-piece: nobody to reply to
        return done < len ? refuse(req, err) : replyCode(req, err);
    }
    portENTER_CRITICAL(&lock);
    upGot += len;
    lastPieceMs   = millis();
    st.got        = upGot;
    const bool last = upGot == upTotal;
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
    if (!sd::job(swapJob, sha))
    {
        sd::job(dropPart, nullptr);
        endUpload("card");
        return replyCode(req, "card");
    }
    endUpload(nullptr);
    portENTER_CRITICAL(&lock);
    const uint32_t stars = st.stars;
    portEXIT_CRITICAL(&lock);
    blog::printf("catalog: upload of %lu bytes in place, %lu stars\n", static_cast<unsigned long>(gotNow),
                  static_cast<unsigned long>(stars));
    std::snprintf(body, sizeof(body), "{\"ok\":true,\"done\":true,\"stars\":%lu}", static_cast<unsigned long>(stars));
    return http::sendJson(req, "200 OK", body);
}
}  // namespace bridge::catalog
