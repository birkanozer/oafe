#include "net/Update.hpp"

#include <LittleFS.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_system.h>
#include <esp_timer.h>

#include <cstdio>
#include <cstring>

#include "BridgeConfig.hpp"
#include "net/Http.hpp"
#include "net/NetView.hpp"

namespace bridge::update
{
namespace
{
constexpr size_t kChunk          = 2048;     // body read size
constexpr size_t kHead           = 16;       // bytes read first: enough to tell an app image from a LittleFS one
constexpr uint8_t kMaxTimeouts   = 3;        // consecutive recv timeouts (recv_wait_timeout 1 s each, ~3 s) before giving up
constexpr uint32_t kRebootMs     = 1000;     // after the success reply
constexpr size_t kDrainMax       = 64u << 10;  // a refused body is read and dropped up to this much, then the socket closes
constexpr uint8_t kAppMagic      = 0xE9;     // ESP image header
constexpr char kFsMagic[]        = "littlefs";  // littlefs superblock name at offset 8 of the image

uint8_t buf[kChunk];  // httpd task only (one request at a time)
bool rebooting = false;
// The server task is the only one reading sessions: a trickling upload must not hold it (WebSocket STOPs wait behind
// it; TCP :4030 STOP keeps working in the loop). Whole-request deadline and minimum average rate.
uint32_t startMs = 0;
size_t received  = 0;

uint32_t nowMs()
{
    return static_cast<uint32_t>(esp_timer_get_time() / 1000);
}

bool tooSlow()
{
    const uint32_t t = nowMs() - startMs;
    return t >= cfg::kUpdateDeadlineMs || (t >= 10000 && static_cast<uint64_t>(received) * 1000 < static_cast<uint64_t>(cfg::kUpdateMinRate) * t);
}

esp_err_t reply(httpd_req_t *req, const char *status, const char *body)
{
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, body);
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

// Refusal: drop up to kDrainMax of the body so the phone can read the reply, send it, then close (returning ESP_FAIL
// keeps the server from purging the rest of a large body itself).
esp_err_t refuse(httpd_req_t *req, size_t consumed, const char *status, const char *body)
{
    size_t left = req->content_len - consumed;
    for (size_t budget = kDrainMax; left > 0 && budget > 0;)
    {
        const size_t want = left < kChunk ? left : kChunk;
        const int r       = recvSome(req, buf, want < budget ? want : budget);
        if (r <= 0)
            break;
        left -= static_cast<size_t>(r);
        budget -= static_cast<size_t>(r) < budget ? static_cast<size_t>(r) : budget;
    }
    reply(req, status, body);
    return ESP_FAIL;
}

esp_timer_handle_t timer = nullptr;

// Reboots only once the mount is quiet (no client command, no motion for cfg::kUpdateQuietMs); checks again each second.
void restartNow(void *)
{
    if (netview::mountQuiet())
        esp_restart();
    esp_timer_start_once(timer, static_cast<uint64_t>(kRebootMs) * 1000);
}

void scheduleReboot()
{
    const esp_timer_create_args_t a = {restartNow, nullptr, ESP_TIMER_TASK, "oae_reboot", true};
    if (!timer && esp_timer_create(&a, &timer) != ESP_OK)
        return;  // no timer: the new image runs from the next power cycle
    rebooting = true;
    esp_timer_start_once(timer, static_cast<uint64_t>(kRebootMs) * 1000);
}
}  // namespace

esp_err_t handle(httpd_req_t *req)
{
    startMs  = nowMs();
    received = 0;
    // Every refusal goes through refuse(): it bounds the body read and closes, so a slow sender cannot hold the task.
    if (!http::requestAllowed(req, true))  // Host and Origin, the same rules as POST /api/wifi
        return refuse(req, 0, "403 Forbidden", "{\"ok\":false,\"error\":\"origin\"}");
    if (rebooting)
        return refuse(req, 0, "503 Service Unavailable", "{\"ok\":false,\"error\":\"busy\"}");
    if (!netview::mountQuiet())  // a mount moving or being driven is not rebooted under its clients
        return refuse(req, 0, "409 Conflict", "{\"ok\":false,\"error\":\"mount busy\"}");

    char query[32], target[8];
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK ||
        httpd_query_key_value(query, "target", target, sizeof(target)) != ESP_OK)
        return refuse(req, 0, "400 Bad Request", "{\"ok\":false,\"error\":\"target\"}");
    const bool fs = std::strcmp(target, "fs") == 0;
    if (!fs && std::strcmp(target, "app") != 0)
        return refuse(req, 0, "400 Bad Request", "{\"ok\":false,\"error\":\"target\"}");

    const esp_partition_t *part = fs ? esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_LITTLEFS, nullptr)
                                     : esp_ota_get_next_update_partition(nullptr);
    if (!part)
        return refuse(req, 0, "500 Internal Server Error", "{\"ok\":false,\"error\":\"partition\"}");
    const size_t total = req->content_len;
    // An app image may be smaller than its slot; a filesystem image must fill the partition exactly (the build's does).
    if (total < kHead || total > part->size || (fs && total != part->size))
        return refuse(req, 0, "400 Bad Request", "{\"ok\":false,\"error\":\"size\"}");

    if (!recvAll(req, buf, kHead))
        return ESP_FAIL;
    const bool typeOk = fs ? std::memcmp(buf + 8, kFsMagic, sizeof(kFsMagic) - 1) == 0 : buf[0] == kAppMagic;
    if (!typeOk)
        return refuse(req, kHead, "400 Bad Request", "{\"ok\":false,\"error\":\"type\"}");

    if (fs)
        LittleFS.end();  // the filesystem is being replaced; static files fall back to the built-in page meanwhile
    bool ok = Update.begin(total, fs ? U_LITTLEFS : U_FLASH) && Update.write(buf, kHead) == kHead;
    const char *err = "write";
    for (size_t done = kHead; ok && done < total;)
    {
        const size_t want = total - done < kChunk ? total - done : kChunk;
        const int r       = recvSome(req, buf, want);
        if (r <= 0)
        {
            err = "recv";
            ok  = false;
        }
        else if (Update.write(buf, static_cast<size_t>(r)) != static_cast<size_t>(r))
            ok = false;
        else
            done += static_cast<size_t>(r);
    }
    if (ok && !Update.end(true))  // true: a short image is fine; end() also verifies the app image and selects its slot
    {
        ok  = false;
        err = "end";
    }
    if (!ok)
    {
        Update.abort();
        if (fs)
            LittleFS.begin(false, "/littlefs", 10, "littlefs");  // best effort: back to the old files if untouched
        if (std::strcmp(err, "recv") == 0)
            return ESP_FAIL;  // the phone is gone or stalled: nobody to reply to
        char body[40];
        std::snprintf(body, sizeof(body), "{\"ok\":false,\"error\":\"%s\"}", err);
        return refuse(req, received, "500 Internal Server Error", body);
    }
    const esp_err_t r = reply(req, "200 OK", "{\"ok\":true}");
    scheduleReboot();
    return r;
}
}  // namespace bridge::update
