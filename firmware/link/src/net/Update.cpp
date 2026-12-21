#include "net/Update.hpp"

#include <Arduino.h>
#include <Preferences.h>
#include <Update.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/sockets.h>
#include <lwip/sys.h>  // sys_thread_sem_get (arch/sys_arch.h)
#include <mbedtls/sha512.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <strings.h>

#include "BridgeConfig.hpp"
#include "core/ImageSig.hpp"
#include "core/Jobs.hpp"
#include "core/UpdateApi.hpp"
#include "core/Version.hpp"
#include "hw/Catalog.hpp"
#include "hw/Mem.hpp"
#include "hw/Session.hpp"
#include "net/Files.hpp"
#include "net/Http.hpp"
#include "net/Log.hpp"
#include "net/NetView.hpp"
#include "net/Outbound.hpp"
#include "net/TlsMem.hpp"

namespace bridge::update
{
namespace
{
constexpr size_t kChunk          = 2048;     // upload body read size
constexpr size_t kHead           = 16;       // bytes read first: enough to check the app image magic
constexpr uint8_t kMaxTimeouts   = 3;        // consecutive recv timeouts (recv_wait_timeout 1 s each, ~3 s) before giving up
constexpr uint32_t kRebootMs     = 1000;     // after the success reply
constexpr size_t kDrainMax       = 64u << 10;  // a refused body is read and dropped up to this much after the reply
constexpr uint8_t kAppMagic      = 0xE9;     // ESP image header
constexpr size_t kBuf            = 4096;     // download read size

// One image at a time: an upload (httpd task) or a GitHub job (its own task) claims `busy`; the buffer and the Update
// library belong to the claimant.
// 0 none; else the job: kInstall (an upload, a GitHub install, Update all) or kCheck (a GitHub check), one atomic so
// installing() never reads a previous job's kind. `busy = false` ends any.
constexpr uint8_t kInstall = 1, kCheck = 2;
std::atomic<uint8_t> busy{0};
std::atomic<bool> rebooting{false};
uint8_t buf[kBuf];

// The image's version marker: tools/sign_release.py finds it in the built .bin and signs this version with the image.
// Used below (GET /api/update), so the linker keeps it.
__attribute__((used)) const char oafe_image_version[] = "OAFE_BRIDGE_VERSION=" OAFE_BRIDGE_VERSION;
const char *const kCurrent = oafe_image_version + sizeof("OAFE_BRIDGE_VERSION=") - 1;

// GET /api/update state, written by the claimant.
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
updapi::Status st{};  // phase, latest, got, total, error; the live flags are filled at read time

void setPhase(updapi::Phase p, const char *error = nullptr)
{
    portENTER_CRITICAL(&lock);
    st.phase = p;
    st.error = error;
    if (p == updapi::Phase::Checking || p == updapi::Phase::Downloading)
        st.got = st.total = 0;
    portEXIT_CRITICAL(&lock);
}

void setProgress(uint32_t got, uint32_t total)
{
    portENTER_CRITICAL(&lock);
    st.got   = got;
    st.total = total;
    portEXIT_CRITICAL(&lock);
}

// The activity banner's cancel (GET /api/jobs, POST /api/jobs/cancel): allowed only before the first OTA write
// (core/Jobs cancelVerdict). The request and the first write meet under `lock`: commitWrite() either sees the request
// or sets got to 1, which the verdict reads as "written".
std::atomic<bool> cancelReq{false};

void fillLink(jobs::Inputs &in)  // under `lock`
{
    in.link      = st.phase;
    in.linkGot   = st.got;
    in.linkTotal = st.total;
}

bool commitWrite()
{
    portENTER_CRITICAL(&lock);
    const bool ok = !cancelReq;
    if (ok)
        st.got = 1;
    portEXIT_CRITICAL(&lock);
    return ok;
}

// The update channel (NVS "oae"/"updch": 0 Stable, 1 Beta), read at begin(), written by setChannel().
std::atomic<uint8_t> channelNow{0};

updapi::Channel chan()
{
    return channelNow.load() == 1 ? updapi::Channel::Beta : updapi::Channel::Stable;
}

void setLatest(const char *tag)
{
    portENTER_CRITICAL(&lock);
    std::strncpy(st.latest, tag, sizeof(st.latest) - 1);
    st.latest[sizeof(st.latest) - 1] = '\0';
    portEXIT_CRITICAL(&lock);
}

uint32_t nowMs()
{
    return static_cast<uint32_t>(esp_timer_get_time() / 1000);
}

esp_timer_handle_t timer = nullptr;

// Reboots only once the mount is quiet (no client command, no motion, the Robin not moving); checks again each second.
void restartNow(void *)
{
    if (netview::mountQuiet())
        esp_restart();
    esp_timer_start_once(timer, static_cast<uint64_t>(kRebootMs) * 1000);
}

void scheduleReboot()
{
    const esp_timer_create_args_t a = {restartNow, nullptr, ESP_TIMER_TASK, "oafe_reboot", true};
    if (!timer && esp_timer_create(&a, &timer) != ESP_OK)
        return;  // no timer: the new image runs from the next power cycle
    rebooting = true;
    esp_timer_start_once(timer, static_cast<uint64_t>(kRebootMs) * 1000);
}

// The one way an image reaches the OTA slot: hashed while written, selected only after its signature checks out. The
// Update library keeps the first 16 bytes back until end(), so an aborted or a staged image is never bootable.
class Writer
{
  public:
    bool begin(size_t total)
    {
        mbedtls_sha512_init(&sha_);
        open_ = true;
        return mbedtls_sha512_starts(&sha_, 0) == 0 && Update.begin(total, U_FLASH);
    }
    bool write(uint8_t *p, size_t n)
    {
        return mbedtls_sha512_update(&sha_, p, n) == 0 && Update.write(p, n) == n;
    }
    // nullptr when the whole image is written and signed (with `version`): it waits, not bootable, for commit() (or
    // abort()). Else "signature" and the image is dropped.
    const char *verify(const uint8_t sig[imagesig::kSigLen], const char *version)
    {
        uint8_t digest[imagesig::kDigestLen], msg[imagesig::kDigestLen];
        const bool hashed = mbedtls_sha512_finish(&sha_, digest) == 0;
        close();
        if (hashed)
            imagesig::signedMessage(version, digest, msg);
        if (!hashed || !imagesig::verifyDigest(msg, sig, cfg::kReleasePubKey))
        {
            Update.abort();
            return "signature";
        }
        return nullptr;
    }
    // A verified image selected for the next boot: nullptr, else "end" (nothing changes then).
    static const char *commit()
    {
        if (!Update.end(true))  // true: a short image is fine; end() also checks the app image and selects its slot
        {
            Update.abort();
            return "end";
        }
        return nullptr;
    }
    // verify(), then commit(): nullptr when the image is signed and selected, else the error code; nothing changes then.
    const char *finish(const uint8_t sig[imagesig::kSigLen], const char *version)
    {
        const char *e = verify(sig, version);
        return e ? e : commit();
    }
    void abort()
    {
        close();
        Update.abort();
    }

  private:
    void close()
    {
        if (open_)
            mbedtls_sha512_free(&sha_);
        open_ = false;
    }
    mbedtls_sha512_context sha_{};
    bool open_ = false;
};

// ---- Upload (httpd task) ----
// The server task is the only one reading sessions: a trickling upload must not hold it (WebSocket STOPs wait behind
// it; TCP :4030 STOP keeps working in the loop). Whole-request deadline and minimum average rate.
uint32_t startMs = 0;
size_t received  = 0;

bool tooSlow()
{
    const uint32_t t = nowMs() - startMs;
    return t >= cfg::kUpdateDeadlineMs || (t >= 10000 && static_cast<uint64_t>(received) * 1000 < static_cast<uint64_t>(cfg::kUpdateMinRate) * t);
}

esp_err_t reply(httpd_req_t *req, const char *status, const char *body)
{
    return http::sendJson(req, status, body);
}

// Reads up to `want` body bytes; <= 0 on error, closed connection or too many timeouts in a row.
int recvSome(httpd_req_t *req, uint8_t *dst, size_t want)
{
    for (uint8_t timeouts = 1;; ++timeouts)
    {
        if (tooSlow())
            return -1;
        const int r = httpd_req_recv(req, reinterpret_cast<char *>(dst), want);
        if (r == HTTPD_SOCK_ERR_TIMEOUT && timeouts < kMaxTimeouts)
            continue;
        if (r > 0)
            received += static_cast<size_t>(r);
        return r > 0 ? r : -1;
    }
}

bool recvAll(httpd_req_t *req, uint8_t *dst, size_t n)
{
    for (size_t got = 0; got < n;)
    {
        const int r = recvSome(req, dst + got, n - got);
        if (r <= 0)
            return false;
        got += static_cast<size_t>(r);
    }
    return true;
}

// Refusal: the reply goes out first, then a FIN (shutdown) so it is complete even if the close below turns into a
// reset, then up to kDrainMax of the body is read and dropped (bounded in time by recvSome) so the phone, still
// sending, reads the reply before the socket closes. A body bigger than that (a whole image refused before it was read:
// mount busy, older) is handed to one of net/Files' page tasks, which reads the rest for at most updapi::kLingerMs off this
// task before it closes: closing on unread data sends a reset, which can discard the reply before the phone reads it.
// ESP_FAIL: the server closes instead of purging the rest itself. `buffer`: the drain may use buf (the caller holds
// `busy`), else a small stack buffer.
esp_err_t refuse(httpd_req_t *req, size_t consumed, const char *status, const char *body, bool buffer = false)
{
    httpd_resp_set_hdr(req, "Connection", "close");
    reply(req, status, body);
    shutdown(httpd_req_to_sockfd(req), SHUT_WR);
    size_t left = req->content_len > consumed ? req->content_len - consumed : 0;
    if (left > kDrainMax && files::lingerClose(req, left))
        return ESP_OK;  // a page task's now (both busy: the short drain below)
    uint8_t small[256];
    uint8_t *dst      = buffer ? buf : small;
    const size_t step = buffer ? kChunk : sizeof(small);
    for (size_t budget = kDrainMax, want; (want = updapi::drainStep(left, budget, step)) > 0;)
    {
        const int r = recvSome(req, dst, want);
        if (r <= 0)
            break;
        left -= static_cast<size_t>(r);
        budget -= static_cast<size_t>(r);
    }
    return ESP_FAIL;
}

bool claim(bool check = false)
{
    uint8_t expected = 0;
    return busy.compare_exchange_strong(expected, check ? kCheck : kInstall);
}

esp_err_t upload(httpd_req_t *req)
{
    // Every refusal goes through refuse(): it bounds the body read and closes, so a slow sender cannot hold the task.
    if (!http::requestAllowed(req, true))  // Host and Origin, the same rules as POST /api/wifi
        return refuse(req, 0, "403 Forbidden", "{\"ok\":false,\"error\":\"origin\"}");
    if (rebooting)
        return refuse(req, 0, "503 Service Unavailable", "{\"ok\":false,\"error\":\"busy\"}");
    if (!kBridgeOfficial)  // a custom build: an official image would replace its configuration; USB only
        return refuse(req, 0, "409 Conflict", "{\"ok\":false,\"error\":\"custom\"}");
    if (!netview::mountQuiet())  // a mount moving or being driven is not rebooted under its clients
        return refuse(req, 0, "409 Conflict", "{\"ok\":false,\"error\":\"mount busy\"}");

    char query[220], target[8], sigText[2 * imagesig::kSigLen + 32], version[updapi::kVersionMax + 1], down[4] = "";
    uint8_t sig[imagesig::kSigLen];
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK ||
        httpd_query_key_value(query, "target", target, sizeof(target)) != ESP_OK)
        return refuse(req, 0, "400 Bad Request", "{\"ok\":false,\"error\":\"target\"}");
    if (std::strcmp(target, "app") != 0)  // the page is built into the firmware: there is no other target
        return refuse(req, 0, "400 Bad Request", "{\"ok\":false,\"error\":\"target\"}");
    // The signature (the release's .sig file, "<version>:<hex>") comes with the request: an unsigned image, or one
    // not newer than this bridge without downgrade=1, is refused before a byte of it is read. The version is signed
    // with the image (finish() checks both), so it cannot be swapped.
    if (httpd_query_key_value(query, "sig", sigText, sizeof(sigText)) != ESP_OK ||
        !updapi::parseSigFile(sigText, std::strlen(sigText), version, sizeof(version), sig))
        return refuse(req, 0, "400 Bad Request", "{\"ok\":false,\"error\":\"nosig\"}");
    httpd_query_key_value(query, "downgrade", down, sizeof(down));
    if (updapi::versionAllowed(version, kCurrent, std::strcmp(down, "1") == 0) != updapi::Allow::Ok)
        return refuse(req, 0, "409 Conflict", "{\"ok\":false,\"error\":\"older\"}");

    const esp_partition_t *part = esp_ota_get_next_update_partition(nullptr);
    if (!part)
        return refuse(req, 0, "500 Internal Server Error", "{\"ok\":false,\"error\":\"partition\"}");
    const size_t total = req->content_len;
    // An app image may be smaller than its slot.
    if (total < kHead || total > part->size)
        return refuse(req, 0, "400 Bad Request", "{\"ok\":false,\"error\":\"size\"}");
    if (catalog::uploading() || !claim())  // a catalog upload (the reboot would cut it) or a GitHub download
        return refuse(req, 0, "409 Conflict", "{\"ok\":false,\"error\":\"busy\"}");

    const char *err = nullptr;
    if (!recvAll(req, buf, kHead))
        err = "recv";
    else if (buf[0] != kAppMagic)
    {
        busy = false;
        return refuse(req, kHead, "400 Bad Request", "{\"ok\":false,\"error\":\"type\"}");
    }
    Writer w;
    if (!err && !(w.begin(total) && w.write(buf, kHead)))
        err = "write";
    for (size_t done = kHead; !err && done < total;)
    {
        const size_t want = total - done < kChunk ? total - done : kChunk;
        const int r       = recvSome(req, buf, want);
        if (r <= 0)
            err = "recv";
        else if (!w.write(buf, static_cast<size_t>(r)))
            err = "write";
        else
            done += static_cast<size_t>(r);
    }
    if (err)
        w.abort();
    else
        err = w.finish(sig, version);  // whole body read: verify, then select the slot
    if (err)
    {
        if (std::strcmp(err, "recv") == 0)
        {
            busy = false;
            return ESP_FAIL;  // the phone is gone or stalled: nobody to reply to
        }
        char body[48];
        std::snprintf(body, sizeof(body), "{\"ok\":false,\"error\":\"%s\"}", err);
        const esp_err_t r = refuse(req, received, std::strcmp(err, "signature") == 0 ? "400 Bad Request" : "500 Internal Server Error",
                                   body, true);
        busy = false;
        return r;
    }
    const esp_err_t r = reply(req, "200 OK", "{\"ok\":true}");
    scheduleReboot();
    busy = false;
    return r;
}

// ---- GitHub releases (own task) ----
// Over the station only (the phone hotspot's internet): github.com answers /releases/latest with a redirect to
// /releases/tag/<tag>, and /releases/download/<tag>/<asset> with a redirect to the file's storage host. No API, no
// JSON: only the release's tag and its two assets (the image and its .sig).
enum class Job : uint8_t { Check, AutoCheck, Install };  // AutoCheck: the loop's background check, silent on the page
Job job;
char jobTag[updapi::kTagCap];  // Install: the tag, "" for the latest
bool jobDown = false;   // Install: an image not newer than this bridge is allowed (the page confirmed)

constexpr int kNoMemory        = -2;  // open(): the session ran out of memory ("tlsmem")
constexpr int kRedirectRefused = -3;  // open(): the client refused a redirect (reported as "net", never retried)

struct Req
{
    esp_http_client_handle_t c = nullptr;
    char location[160]        = "";  // Location of the last response (cut when longer; only the tag redirect is read)
    uint32_t fails0           = 0;   // tlsmem::taskFails() when the session opened (this task's own count)
    const char *step          = "";  // the log label ("link sig", "drive image", ...)
    char host[64]             = "";  // the host being connected: the URL's, then each redirect's
    uint32_t t0               = 0;   // when the hop in flight started
    // A failed connect, handshake or read: kNoMemory when it ran out of memory (an mbedTLS or esp-tls allocation
    // failure, or an allocation the TLS allocator could not serve since the open), else -1. Logs the esp, mbedTLS and
    // socket errors and the time spent, then the heap when it ran out.
    int failure()
    {
        int mbed = 0, flags = 0;
        const int esp = c ? static_cast<int>(esp_http_client_get_and_clear_last_tls_error(c, &mbed, &flags)) : 0;
        blog::printf("update: %s %s failed: esp 0x%x mbed %d errno %d after %lu ms\n", step, host, esp, mbed,
                     c ? esp_http_client_get_errno(c) : 0, static_cast<unsigned long>(nowMs() - t0));
        if (!updapi::tlsNoMemory(esp, mbed) && tlsmem::taskFails() <= fails0)  // grew: ours (a slot reuse only lowers it)
            return -1;
        tlsmem::log("tls out of memory");
        return kNoMemory;
    }
    // A read that failed: "tlsmem" or "net".
    const char *readError()
    {
        return failure() == kNoMemory ? updapi::kTlsNoMemory : "net";
    }
    ~Req()
    {
        if (c)
        {
            esp_http_client_close(c);
            esp_http_client_cleanup(c);
        }
        mem::reserveBack(DmaReserve::Tls);  // the session's memory is back: the RAW DMA reserve again, best effort
    }
};

esp_err_t onEvent(esp_http_client_event_t *e)
{
    if (e->event_id == HTTP_EVENT_ON_HEADER && e->header_key && e->header_value && strcasecmp(e->header_key, "Location") == 0)
    {
        Req *r = static_cast<Req *>(e->user_data);
        std::strncpy(r->location, e->header_value, sizeof(r->location) - 1);
        r->location[sizeof(r->location) - 1] = '\0';
    }
    return ESP_OK;
}

bool isRedirect(int s)
{
    return s == 301 || s == 302 || s == 303 || s == 307 || s == 308;
}

// One connection attempt: opens `url` and reads the response headers, following up to 4 redirects when `follow`.
// Returns the HTTP status, or -1 when the connection or TLS failed, kNoMemory when it ran out of memory,
// kRedirectRefused when the client refused a redirect. `len` gets the
// Content-Length (-1 or 0 when not sent). Logs the heap before the first connection and once the last one is up
// (firmware/link/CLAUDE.md "Internal RAM and TLS"), and each hop: step, host, HTTP status, time.
int openOnce(Req &r, const char *url, bool follow, int64_t &len)
{
    r.fails0 = tlsmem::taskFails();
    if (!updapi::hostOf(url, r.host, sizeof r.host))
        std::strcpy(r.host, "?");
    tlsmem::log("tls open");
    // This task's lwIP semaphore (LWIP_NETCONN_SEM_PER_THREAD: a binary semaphore, a 104 B block, made at the task's
    // first socket call and freed only when the task ends) before the lend: made by the session's getaddrinfo inside
    // the loan it pinned the reserve's hole until the task ended (bench t02c: "heap reserve lost: ... +8760 104 B").
    (void)sys_thread_sem_get();
    mem::reserveLend(DmaReserve::Tls);  // the session gets the RAW DMA reserve's internal RAM; ~Req takes it back
    tlsmem::lowReset();
    esp_http_client_config_t c{};
    c.url                   = url;
    c.crt_bundle_attach     = esp_crt_bundle_attach;  // the IDF's CA bundle; no clock on the bridge, dates unchecked
    c.timeout_ms            = static_cast<int>(cfg::kGhTimeoutMs);
    c.buffer_size           = static_cast<int>(kBuf);
    c.buffer_size_tx        = 2048;  // the storage redirect's URL is long
    c.user_agent            = "oafe-bridge";
    c.disable_auto_redirect = true;
    c.event_handler         = onEvent;
    c.user_data             = &r;
    r.c                     = esp_http_client_init(&c);
    if (!r.c)
    {
        tlsmem::log("tls client: no memory");
        return kNoMemory;  // its config copy and buffers are mallocs
    }
    for (int hop = 0; hop < 5; ++hop)
    {
        r.location[0] = '\0';
        r.t0          = nowMs();
        if (esp_http_client_open(r.c, 0) != ESP_OK)
            return r.failure();
        len          = esp_http_client_fetch_headers(r.c);
        const int st = esp_http_client_get_status_code(r.c);
        if (len < 0 && st <= 0)
            return r.failure();
        blog::printf("update: %s %s status %d after %lu ms\n", r.step, r.host, st, static_cast<unsigned long>(nowMs() - r.t0));
        if (!follow || !isRedirect(st) || hop == 4)
        {
            char where[40];
            std::snprintf(where, sizeof where, "tls up (session low %lu)", static_cast<unsigned long>(tlsmem::low()));
            tlsmem::log(where);
            return st;
        }
        esp_http_client_close(r.c);  // a fresh connection for the next hop (another host as a rule)
        updapi::hostOf(r.location, r.host, sizeof r.host);  // a relative Location keeps the host
        if (esp_http_client_set_redirection(r.c) != ESP_OK)
        {
            blog::printf("update: %s %s: redirect refused\n", r.step, r.host);
            return kRedirectRefused;
        }
    }
    return -1;
}

// A failed connection is tried once more after a pause (a hop that timed out, a handshake that did not finish on a slow
// link); the first client is cleaned up first, so the retry holds no second socket. Not for memory failures or HTTP
// statuses (updapi::retryOpen).
int open(Req &r, const char *url, bool follow, int64_t &len, const char *step)
{
    r.step = step;
    int s  = openOnce(r, url, follow, len);
    if (updapi::retryOpen(s))
    {
        blog::printf("update: %s %s: connection failed, retrying in %lu ms\n", step, r.host, static_cast<unsigned long>(cfg::kGhRetryPauseMs));
        if (r.c)
        {
            esp_http_client_close(r.c);
            esp_http_client_cleanup(r.c);
            r.c = nullptr;
        }
        vTaskDelay(pdMS_TO_TICKS(cfg::kGhRetryPauseMs));
        s = openOnce(r, url, follow, len);
    }
    return s;
}

const char *httpError(int st)
{
    return st == kNoMemory ? updapi::kTlsNoMemory : st < 0 ? "net" : st == 404 ? "notfound" : (st == 403 || st == 429) ? "ratelimit" : "github";
}
}  // namespace

const char *fetchUrl(const char *url, uint8_t *buf, size_t cap, Sink &sink, const char *step)
{
    Req r;
    int64_t len = 0;
    const int s = open(r, url, true, len, step);
    if (s != 200)
        return httpError(s);
    const bool known = len > 0;  // chunked: read to the end
    if (const char *e = sink.size(known ? static_cast<uint64_t>(len) : 0))
        return e;
    for (uint64_t done = 0; !known || done < static_cast<uint64_t>(len);)
    {
        const uint64_t left = known ? static_cast<uint64_t>(len) - done : cap;
        const int n = esp_http_client_read(r.c, reinterpret_cast<char *>(buf), static_cast<int>(left < cap ? left : cap));
        if (n == 0 && !known && esp_http_client_is_complete_data_received(r.c))
            break;
        if (n <= 0)
            return r.readError();
        if (const char *e = sink.data(buf, static_cast<size_t>(n)))
            return e;
        done += static_cast<uint64_t>(n);
    }
    return nullptr;
}

namespace
{

// The newest release of the channel among the releases Atom feed's tag links (core/UpdateApi TagScan; the feed lists
// pre-releases too). nullptr on success.
constexpr size_t kFeedMax = 65536;  // the feed holds the last 10 releases; more is not read
const char *feedTag(char *tag, size_t cap, const char *step)
{
    char url[128];
    if (!updapi::feedUrl(cfg::kReleaseRepo, url, sizeof(url)))
        return "internal";
    Req r;
    int64_t len = 0;
    const int s = open(r, url, true, len, step);
    if (s != 200)
        return httpError(s);
    updapi::TagScan scan(chan());
    char piece[512];
    size_t total = 0;
    for (int n; total < kFeedMax && (n = esp_http_client_read(r.c, piece, sizeof(piece))) > 0; total += static_cast<size_t>(n))
        scan.feed(piece, static_cast<size_t>(n));
    return scan.best(tag, cap) ? nullptr : "notfound";
}

// The latest firmware release's tag, from the redirect. When /releases/latest points at a release that is not a
// firmware version (any other tag; only vX.Y.Z tags are firmware), the newest vX.Y.Z from the feed instead.
// nullptr on success.
const char *latestTag(char *tag, size_t cap, const char *step)
{
    if (chan() == updapi::Channel::Beta)  // /releases/latest never names a pre-release: the feed has both kinds
        return feedTag(tag, cap, step);
    char url[128];
    if (!updapi::latestUrl(cfg::kReleaseRepo, url, sizeof(url)))
        return "internal";
    {
        Req r;  // closed before the feed is opened: one TLS connection at a time
        int64_t len = 0;
        const int s = open(r, url, false, len, step);
        if (!isRedirect(s))
            return httpError(s == 200 ? 404 : s);  // 200 = the release list page: no release yet
        if (updapi::tagFromLocation(r.location, tag, cap))
            return nullptr;
    }
    return feedTag(tag, cap, step);
}

}  // namespace

const char *lookupLatestTag(char *tag, size_t cap, const char *step)
{
    const char *err = latestTag(tag, cap, step);
    if (!err)
        setLatest(tag);
    return err;
}

namespace
{
const char *fetchSig(const char *tag, uint8_t sig[imagesig::kSigLen], char *version, size_t cap)
{
    char url[192], name[48];
    std::snprintf(name, sizeof(name), "%s.sig", cfg::kReleaseAsset);
    if (!updapi::assetUrl(cfg::kReleaseRepo, tag, name, url, sizeof(url)))
        return "internal";
    Req r;
    int64_t len = 0;
    const int s = open(r, url, true, len, "link sig");
    if (s == 404)
        return "nosig";  // a release from before signing (v0.12.0 and older) cannot be installed
    if (s != 200)
        return httpError(s);
    char text[200];
    int got = 0;
    for (int n; got < static_cast<int>(sizeof(text)) - 1 &&
                (n = esp_http_client_read(r.c, text + got, static_cast<int>(sizeof(text)) - 1 - got)) > 0;)
        got += n;
    if (!updapi::parseSigFile(text, static_cast<size_t>(got), version, cap, sig))
        return "nosig";
    if (std::strcmp(version, tag + 1) != 0)  // the signed version must be the release's own
        return "signature";
    return updapi::versionAllowed(version, kCurrent, jobDown) == updapi::Allow::Ok ? nullptr : "older";
}

// `select`: the image becomes the next boot; else it is staged (written and signed, not bootable) for select().
const char *fetchImage(const char *tag, const uint8_t sig[imagesig::kSigLen], const char *version, bool select = true)
{
    char url[192];
    if (!updapi::assetUrl(cfg::kReleaseRepo, tag, cfg::kReleaseAsset, url, sizeof(url)))
        return "internal";
    const esp_partition_t *part = esp_ota_get_next_update_partition(nullptr);
    if (!part)
        return "partition";
    Req r;
    int64_t len = 0;
    const int s = open(r, url, true, len, "link image");
    if (s != 200)
        return httpError(s);
    if (len < static_cast<int64_t>(kHead) || len > static_cast<int64_t>(part->size))
        return "size";
    const size_t total = static_cast<size_t>(len);
    setProgress(0, static_cast<uint32_t>(total));
    if (select && !commitWrite())  // a cancel asked before the first write (Update all's staging is never cancelled here)
        return "cancelled";
    Writer w;
    if (!w.begin(total))
    {
        w.abort();
        return "write";
    }
    for (size_t done = 0; done < total;)
    {
        const size_t want = total - done < kBuf ? total - done : kBuf;
        const int n       = esp_http_client_read(r.c, reinterpret_cast<char *>(buf), static_cast<int>(want));
        if (n <= 0)
        {
            w.abort();
            return r.readError();
        }
        if (done == 0 && buf[0] != kAppMagic)
        {
            w.abort();
            return "type";
        }
        if (!w.write(buf, static_cast<size_t>(n)))
        {
            w.abort();
            return "write";
        }
        done += static_cast<size_t>(n);
        setProgress(static_cast<uint32_t>(done), static_cast<uint32_t>(total));
    }
    if (!select)
        return w.verify(sig, version);
    setPhase(updapi::Phase::Verifying);
    return w.finish(sig, version);
}

bool staged = false;  // Update all: a verified Link image waits in the Update library for select() (its task only)

// Background release check (the loop's tick): its result for the loop's timer.
std::atomic<uint8_t> autoState{0};  // 0 idle, 1 running, 2 done (autoErr holds the result)
const char *autoErr = nullptr;
updapi::OnlineTimer autoTimer(cfg::kUpdateCheckMs, cfg::kUpdateRetryMs, cfg::kUpdateBusyMs);

void ghTask(void *)
{
    char tag[updapi::kTagCap];
    const char *err   = nullptr;
    const bool silent = job == Job::AutoCheck;  // the page's phase and error stay as they were
    cancelReq         = false;
    if (!silent)
        setPhase(job == Job::Install ? updapi::Phase::Downloading : updapi::Phase::Checking);
    if (job == Job::Install && jobTag[0])
        std::strcpy(tag, jobTag);
    else if ((err = latestTag(tag, sizeof(tag), "link lookup")) == nullptr)
        setLatest(tag);
    uint8_t sig[imagesig::kSigLen];
    char version[updapi::kVersionMax + 1];
    if (!err && job == Job::Install && cancelReq)
        err = "cancelled";
    if (!err && job == Job::Install && (err = fetchSig(tag, sig, version, sizeof(version))) == nullptr &&
        (err = fetchImage(tag, sig, version)) == nullptr)
    {
        blog::printf("update: %s signed and selected, reboot once the mount is quiet\n", tag);
        scheduleReboot();
    }
    if (!silent)
    {
        const bool stopped = err && std::strcmp(err, "cancelled") == 0;  // the user's stop: back to idle, no error
        setPhase(stopped ? updapi::Phase::Idle
                         : err ? updapi::Phase::Failed : job == Job::Check ? updapi::Phase::Idle : updapi::Phase::Done,
                 stopped ? nullptr : err);
    }
    if (err)
        blog::printf("update: %s %s failed: %s\n", job == Job::Install ? "install" : "check", jobTag[0] ? jobTag : "latest", err);
    else if (silent)
        blog::printf("update: background check (%s): latest %s\n", updapi::channelName(chan()), tag);
    outbound::give();
    busy = false;
    if (silent)
    {
        autoErr   = err;
        autoState = 2;
    }
    vTaskDelete(nullptr);
}

// Starts a GitHub check or install (the page's POST and the USB console): nullptr when started, else the refusal
// code; *status gets its HTTP status line.
const char *startJob(updapi::Cmd c, const char *tag, bool down, const char **status)
{
    *status = "409 Conflict";
    if (rebooting)
    {
        *status = "503 Service Unavailable";
        return "busy";
    }
    if (c != updapi::Cmd::Check && !kBridgeOfficial)  // a custom build installs nothing over WiFi (USB only)
        return "custom";
    if (netview::read().staIp == 0)  // the access point has no way out: only a joined hotspot reaches GitHub
        return "offline";
    if (session::imagingRun())  // the page says "an imaging session is running": check again after it
        return "session";
    if (c != updapi::Cmd::Check && !netview::mountQuiet())
        return "mount busy";
    if (c != updapi::Cmd::Check && catalog::uploading())  // the reboot would cut it (a build resumes after one)
        return "busy";
    if (!claim(c == updapi::Cmd::Check))
        return "busy";
    if (!outbound::take())  // the catalog download holds the one outbound HTTPS socket
    {
        busy = false;
        return "busy";
    }
    job = c == updapi::Cmd::Check ? Job::Check : Job::Install;
    std::strcpy(jobTag, c == updapi::Cmd::Tag ? tag : "");
    jobDown = down;
    if (xTaskCreatePinnedToCore(ghTask, "oafe_gh", cfg::kGhStackBytes, nullptr, 1, nullptr, 0) != pdPASS)
    {
        outbound::give();
        busy    = false;
        *status = "500 Internal Server Error";
        return "memory";
    }
    *status = "202 Accepted";
    return nullptr;
}

esp_err_t command(httpd_req_t *req)
{
    char body[96], tag[updapi::kTagCap] = "";
    const int n = http::readPost(req, body, sizeof(body));
    if (n < 0)
        return ESP_FAIL;
    bool down           = false;
    updapi::Channel ch  = updapi::Channel::Stable;
    const updapi::Cmd c = updapi::parseCmd(body, static_cast<size_t>(n), tag, sizeof(tag), down, &ch);
    if (c == updapi::Cmd::Invalid)
        return reply(req, "400 Bad Request", "{\"ok\":false,\"error\":\"invalid\"}");
    if (c == updapi::Cmd::SetChannel)
    {
        setChannel(ch);
        return reply(req, "200 OK", "{\"ok\":true}");
    }
    const char *status = nullptr;
    const char *err    = startJob(c, tag, down, &status);
    if (!err)
        return reply(req, status, "{\"ok\":true}");
    char out[48];
    std::snprintf(out, sizeof(out), "{\"ok\":false,\"error\":\"%s\"}", err);
    return reply(req, status, out);
}
}  // namespace

void begin()
{
    Preferences p;
    if (p.begin("oae", true))
    {
        channelNow = p.getUChar("updch", 0) == 1 ? 1 : 0;
        p.end();
    }
}

updapi::Channel channel()
{
    return chan();
}

void setChannel(updapi::Channel c)
{
    const uint8_t v = c == updapi::Channel::Beta ? 1 : 0;
    if (channelNow.exchange(v) == v)
        return;
    Preferences p;
    if (p.begin("oae", false))
    {
        p.putUChar("updch", v);
        p.end();
    }
    setLatest("");  // the other channel's latest is not known yet: the next check finds it
    blog::printf("update: channel %s\n", updapi::channelName(c));
}

const char *consoleStart(bool install, bool down)
{
    const char *status = nullptr;
    startMs            = nowMs();
    return startJob(install ? updapi::Cmd::Latest : updapi::Cmd::Check, "", down, &status);
}

bool hold()
{
    return !rebooting && claim();
}

const char *stage(const char *tag, bool down)
{
    uint8_t sig[imagesig::kSigLen];
    char version[updapi::kVersionMax + 1];
    jobDown   = down;  // fetchSig's rollback rule
    cancelReq = false;
    setProgress(0, 0);
    const char *err = fetchSig(tag, sig, version, sizeof(version));
    if (!err)
        err = fetchImage(tag, sig, version, false);
    staged = err == nullptr;
    blog::printf("update: %s link image %s\n", tag, err ? err : "signed, staged (not selected yet)");
    return err;
}

uint8_t stagePercent()
{
    portENTER_CRITICAL(&lock);
    const uint32_t got = st.got, total = st.total;
    portEXIT_CRITICAL(&lock);
    return total ? static_cast<uint8_t>(static_cast<uint64_t>(got) * 100 / total) : 0;
}

const char *select()
{
    if (!staged)
        return "internal";
    staged          = false;
    const char *err = Writer::commit();
    if (err)
        return err;
    setPhase(updapi::Phase::Done);
    blog::printf("update: staged link image selected, reboot once the mount is quiet\n");
    scheduleReboot();
    return nullptr;
}

void release()
{
    if (staged)
        Update.abort();  // never selected: the old image boots as before
    staged = false;
    busy   = false;
}

void statusText(char *out, size_t cap)
{
    portENTER_CRITICAL(&lock);
    updapi::Status s = st;
    portEXIT_CRITICAL(&lock);
    s.internet  = netview::read().staIp != 0;
    s.quiet     = netview::mountQuiet();
    s.rebooting = rebooting;
    s.channel   = chan();
    s.official  = kBridgeOfficial;
    if (!updapi::statusJson(s, kCurrent, out, cap) && cap)
        out[0] = '\0';
}

esp_err_t handle(httpd_req_t *req)
{
    startMs  = nowMs();
    received = 0;
    // A query (?target=app&sig=...) is a file upload; none is a JSON command for the GitHub releases.
    return httpd_req_get_url_query_len(req) > 0 ? upload(req) : command(req);
}

bool running()
{
    return busy != 0;
}

bool installing()
{
    return busy == kInstall;
}

void latest(char *tag, size_t cap)
{
    char t[sizeof(st.latest)];
    portENTER_CRITICAL(&lock);
    std::memcpy(t, st.latest, sizeof(t));
    portEXIT_CRITICAL(&lock);
    t[sizeof(t) - 1] = '\0';
    std::snprintf(tag, cap, "%s", t);
}

bool newerRelease(char *tag, size_t cap)
{
    portENTER_CRITICAL(&lock);
    char latest[sizeof(st.latest)];
    std::memcpy(latest, st.latest, sizeof(latest));
    if (latest[0] == 'v')
        std::memmove(latest, latest + 1, sizeof(latest) - 1);
    portEXIT_CRITICAL(&lock);
    updapi::Version a{}, b{};
    const bool newer = updapi::parseVersion(latest, std::strlen(latest), a) &&
                       updapi::parseVersion(kCurrent, std::strlen(kCurrent), b) && updapi::compare(a, b) > 0;
    std::snprintf(tag, cap, "%s", newer ? latest : "");
    return newer;
}

void tick(uint32_t now, bool online)
{
    if (autoState == 2)
    {
        autoTimer.ran(updapi::resultOf(autoErr), now);
        autoState = 0;
    }
    if (!autoTimer.due(online, now) || autoState != 0)
        return;
    if (session::imagingRun())  // deferred: tried again every kUpdateBusyMs until the run ends
        return autoTimer.ran(updapi::OnlineTimer::Result::Busy, now);
    if (rebooting || !claim(true))  // an upload or a page-started GitHub job
        return autoTimer.ran(updapi::OnlineTimer::Result::Busy, now);
    if (!outbound::take())  // the catalog download
    {
        busy = false;
        return autoTimer.ran(updapi::OnlineTimer::Result::Busy, now);
    }
    job       = Job::AutoCheck;
    jobTag[0] = '\0';
    jobDown   = false;
    autoState = 1;
    if (xTaskCreatePinnedToCore(ghTask, "oafe_gh", cfg::kGhStackBytes, nullptr, 1, nullptr, 0) != pdPASS)
    {
        outbound::give();
        busy      = false;
        autoState = 0;
        autoTimer.ran(updapi::OnlineTimer::Result::Soft, now);
    }
}

void jobsFill(jobs::Inputs &in)
{
    portENTER_CRITICAL(&lock);
    fillLink(in);
    portEXIT_CRITICAL(&lock);
}

jobs::Verdict cancel()
{
    portENTER_CRITICAL(&lock);
    jobs::Inputs in;
    fillLink(in);
    const jobs::Verdict v = jobs::cancelVerdict(in, jobs::Kind::Link);
    if (v == jobs::Verdict::Ok)
        cancelReq = true;
    portEXIT_CRITICAL(&lock);
    return v;
}

esp_err_t get(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return http::sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"origin\"}");
    portENTER_CRITICAL(&lock);
    updapi::Status s = st;
    portEXIT_CRITICAL(&lock);
    s.internet  = netview::read().staIp != 0;
    s.quiet     = netview::mountQuiet();
    s.rebooting = rebooting;
    s.channel   = chan();
    s.official  = kBridgeOfficial;
    char out[320];
    if (!updapi::statusJson(s, kCurrent, out, sizeof(out)))
        return http::sendJson(req, "500 Internal Server Error", "{\"ok\":false,\"error\":\"internal\"}");
    return http::sendJson(req, "200 OK", out);
}
}  // namespace bridge::update
