#include "net/Http.hpp"

#include <esp_http_server.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <cstdio>
#include <cstring>

#include "BridgeConfig.hpp"
#include "core/JsonLite.hpp"
#include "core/OriginCheck.hpp"
#include "core/Version.hpp"
#include "core/WifiPolicy.hpp"
#include "net/NetView.hpp"
#include "net/Update.hpp"
#include "net/Wifi.hpp"
#include "net/Ws.hpp"

namespace bridge::http
{
namespace
{
constexpr const char *kFsRoot = "/littlefs";
constexpr size_t kMaxBody     = 256;  // POST /api/wifi body limit

httpd_handle_t server = nullptr;
bool fsOk             = false;
char fileBuf[1024];  // server task only

// POST /api/wifi -> loop task (wifi::setCreds/setApPass are loop-only), result back through `done`.
struct WifiRequest
{
    uint32_t seq;  // echoed back with the result, so a late result never answers a later request
    bool sta;
    char ssid[33];
    char pass[64];
    bool ap;
    char apPass[64];
};
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
WifiRequest pending{};
bool hasPending        = false;    // waiting for the loop
bool taken             = false;    // the loop is storing it: past the point where it can be withdrawn
uint32_t doneSeq       = 0;
bool doneOk            = false;
SemaphoreHandle_t done = nullptr;  // given after each result
uint32_t nextSeq       = 0;        // server task only
// The loop picks a request up within a pass; the NVS write follows. Short, because the server task (and with it every
// WebSocket STOP) waits meanwhile.
constexpr uint32_t kWaitMs = 1000;

// Waits up to ms for the result of request seq.
bool waitResult(uint32_t seq, uint32_t ms, bool &ok)
{
    const TickType_t end = xTaskGetTickCount() + pdMS_TO_TICKS(ms);
    for (;;)
    {
        portENTER_CRITICAL(&lock);
        const bool have = doneSeq == seq;
        ok              = doneOk;
        portEXIT_CRITICAL(&lock);
        if (have)
            return true;
        const TickType_t now = xTaskGetTickCount();
        if (static_cast<int32_t>(end - now) <= 0 || xSemaphoreTake(done, end - now) != pdTRUE)
        {
            portENTER_CRITICAL(&lock);
            const bool late = doneSeq == seq;
            ok              = doneOk;
            portEXIT_CRITICAL(&lock);
            return late;
        }
    }
}

bool readHeader(httpd_req_t *req, const char *name, char *out, size_t cap, bool &present)
{
    const esp_err_t e = httpd_req_get_hdr_value_str(req, name, out, cap);
    present           = e != ESP_ERR_NOT_FOUND;
    return e == ESP_OK || e == ESP_ERR_NOT_FOUND;  // anything else (truncated): unreadable
}

void dotted(uint32_t ip, char *out, size_t cap)
{
    std::snprintf(out, cap, "%u.%u.%u.%u", static_cast<unsigned>(ip & 0xFF), static_cast<unsigned>((ip >> 8) & 0xFF),
                  static_cast<unsigned>((ip >> 16) & 0xFF), static_cast<unsigned>(ip >> 24));
}

esp_err_t sendJson(httpd_req_t *req, const char *status, const char *body)
{
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, body);
}

esp_err_t getInfo(httpd_req_t *req)
{
    if (!requestAllowed(req, false))
        return sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"host\"}");
    const netview::View v = netview::read();
    char raw[sizeof(v.ssid)];
    std::memcpy(raw, v.ssid, sizeof(raw));
    raw[sizeof(raw) - 1] = '\0';
    toPrintable(raw, std::strlen(raw), false);  // a hotspot name is any bytes; the app gets printable ASCII
    char ssid[sizeof(raw) * 2];                  // printable ASCII: at worst every byte escaped with one backslash
    if (!jsonEscape(raw, ssid, sizeof(ssid)))
        ssid[0] = '\0';
    char ip[16];
    dotted(v.ip, ip, sizeof(ip));
    char body[320];
    std::snprintf(body, sizeof(body), "{\"version\":\"%s\",\"mode\":%u,\"ip\":\"%s\",\"ssid\":\"%s\",\"defaultPass\":%s}", kBridgeVersion,
                  static_cast<unsigned>(v.mode), ip, ssid, v.defaultPass ? "true" : "false");
    return sendJson(req, "200 OK", body);
}

// {"ssid":"...","pass":"..."} stores the hotspot, {"apPass":"..."} the access point password (both in one body is fine).
// Changes apply cfg::kWifiApplyDelayMs after they are stored, so this reply reaches the phone first.
esp_err_t postWifi(httpd_req_t *req)
{
    // Refused before the body is read: reply, then close (ESP_FAIL), so the server does not purge a large body itself.
    if (!requestAllowed(req, true))
    {
        sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"origin\"}");
        return ESP_FAIL;
    }
    if (req->content_len == 0 || req->content_len > kMaxBody)
    {
        sendJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"size\"}");
        return ESP_FAIL;
    }

    char body[kMaxBody];
    size_t got       = 0;
    uint8_t timeouts = 0;
    while (got < req->content_len)
    {
        const int r = httpd_req_recv(req, body + got, req->content_len - got);
        if (r == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < 2)  // one recv_wait_timeout (1 s) allowed: the server task waits
            continue;
        if (r <= 0)
            return ESP_FAIL;
        got += static_cast<size_t>(r);
    }

    WifiRequest w{};
    bool hasPass = false;
    const bool parsed = jsonFlatString(body, got, "ssid", w.ssid, sizeof(w.ssid), w.sta) &&
                        jsonFlatString(body, got, "pass", w.pass, sizeof(w.pass), hasPass) &&
                        jsonFlatString(body, got, "apPass", w.apPass, sizeof(w.apPass), w.ap);
    if (!parsed || w.sta != hasPass || !(w.sta || w.ap) || (w.sta && !validStaCreds(w.ssid, w.pass)) ||
        (w.ap && !validApPass(w.apPass)))
        return sendJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"invalid\"}");

    w.seq = ++nextSeq;
    portENTER_CRITICAL(&lock);
    const bool busy = hasPending;
    if (!busy)
    {
        pending    = w;
        hasPending = true;
        taken      = false;
    }
    portEXIT_CRITICAL(&lock);
    if (busy)
        return sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"busy\"}");
    bool ok = false;
    if (!waitResult(w.seq, kWaitMs, ok))
    {
        // Not picked up in time: withdrawn, so a "timeout" reply always means not applied. Already picked up: the store
        // is under way and bounded, so wait once more; only if that fails too is the outcome unknown ("pending").
        portENTER_CRITICAL(&lock);
        const bool withdrawn = hasPending && !taken && pending.seq == w.seq;
        if (withdrawn)
            hasPending = false;
        portEXIT_CRITICAL(&lock);
        if (withdrawn)
            return sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"timeout\"}");
        if (!waitResult(w.seq, kWaitMs, ok))
            return sendJson(req, "500 Internal Server Error", "{\"ok\":false,\"error\":\"pending\"}");
    }
    return ok ? sendJson(req, "200 OK", "{\"ok\":true}") : sendJson(req, "500 Internal Server Error", "{\"ok\":false,\"error\":\"store\"}");
}

const char *mimeOf(const char *path)
{
    static const struct
    {
        const char *ext;
        const char *type;
    } kTypes[] = {
        {".html", "text/html; charset=utf-8"},
        {".js", "text/javascript; charset=utf-8"},
        {".css", "text/css; charset=utf-8"},
        {".json", "application/json"},
        {".webmanifest", "application/manifest+json"},
        {".svg", "image/svg+xml"},
        {".png", "image/png"},
        {".ico", "image/x-icon"},
        {".txt", "text/plain; charset=utf-8"},
    };
    const char *dot = std::strrchr(path, '.');
    if (dot)
        for (const auto &t : kTypes)
            if (std::strcmp(dot, t.ext) == 0)
                return t.type;
    return "application/octet-stream";
}

// Built-in page when LittleFS has no app (first flash, or a failed filesystem upload): version, /api/info and a bare
// uploader for both images, so a broken app is always fixed from the phone, never over USB.
esp_err_t sendBuiltInPage(httpd_req_t *req)
{
    static const char kHead[] =
        "<!doctype html><html lang=\"en\"><meta charset=\"utf-8\">"
        "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\"><title>OAE bridge</title>"
        "<body style=\"font:16px system-ui,sans-serif;margin:16px\"><h1>OAE bridge</h1><p>Version ";
    static const char kTail[] =
        ". The app is not installed.</p><p><a href=\"/api/info\">/api/info</a></p>"
        "<h2>Update</h2>"
        "<p>Bridge firmware (.bin): <input type=\"file\" id=\"app\"> <button onclick=\"up('app')\">Upload</button></p>"
        "<p>App image (littlefs .bin): <input type=\"file\" id=\"fs\"> <button onclick=\"up('fs')\">Upload</button></p>"
        "<p id=\"st\"></p><script>"
        "function up(t){var f=document.getElementById(t).files[0],s=document.getElementById('st');"
        "if(!f){s.textContent='Pick a file first.';return}s.textContent='Uploading...';"
        "fetch('/api/update?target='+t,{method:'POST',body:f}).then(function(r){return r.json()})"
        ".then(function(j){s.textContent=j.ok?'Done. The bridge restarts.':'Failed: '+j.error})"
        ".catch(function(e){s.textContent='Failed: '+e})}"
        "</script></body></html>";
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    if (httpd_resp_send_chunk(req, kHead, sizeof(kHead) - 1) != ESP_OK ||
        httpd_resp_send_chunk(req, kBridgeVersion, std::strlen(kBridgeVersion)) != ESP_OK ||
        httpd_resp_send_chunk(req, kTail, sizeof(kTail) - 1) != ESP_OK)
        return ESP_FAIL;
    return httpd_resp_send_chunk(req, nullptr, 0);
}

// Static app files from LittleFS: <path>.gz with Content-Encoding gzip when present, else <path>; "/" is index.html.
esp_err_t getStatic(httpd_req_t *req)
{
    char path[112];
    const size_t n = std::strcspn(req->uri, "?#");
    if (n == 0 || n > sizeof(path) - sizeof("index.html"))
        return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Not found");
    std::memcpy(path, req->uri, n);
    path[n] = '\0';
    if (path[n - 1] == '/')
        std::strcat(path, "index.html");
    if (std::strstr(path, "..") || std::strchr(path, '\\'))
        return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Not found");

    FILE *f   = nullptr;
    bool gzip = false;
    if (fsOk)
    {
        char full[sizeof(path) + 16];
        std::snprintf(full, sizeof(full), "%s%s.gz", kFsRoot, path);
        f    = std::fopen(full, "rb");
        gzip = f != nullptr;
        if (!f)
        {
            std::snprintf(full, sizeof(full), "%s%s", kFsRoot, path);
            f = std::fopen(full, "rb");
        }
    }
    if (!f)
    {
        if (std::strcmp(path, "/index.html") == 0)
            return sendBuiltInPage(req);  // no app on LittleFS yet (or it did not mount): B7 installs it
        return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Not found");
    }
    httpd_resp_set_type(req, mimeOf(path));
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    if (gzip)
        httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
    esp_err_t r = ESP_OK;
    size_t got;
    while (r == ESP_OK && (got = std::fread(fileBuf, 1, sizeof(fileBuf), f)) > 0)
        r = httpd_resp_send_chunk(req, fileBuf, got);
    std::fclose(f);
    if (r != ESP_OK)
        return ESP_FAIL;
    return httpd_resp_send_chunk(req, nullptr, 0);
}

bool add(const char *uri, httpd_method_t method, esp_err_t (*fn)(httpd_req_t *), bool websocket = false)
{
    httpd_uri_t u{};
    u.uri          = uri;
    u.method       = method;
    u.handler      = fn;
    u.is_websocket = websocket;  // control frames (ping, pong, close) are answered by the server itself
    return httpd_register_uri_handler(server, &u) == ESP_OK;
}
}  // namespace

bool begin(bool fsMounted)
{
    fsOk = fsMounted;
    done = xSemaphoreCreateBinary();
    if (!done || !ws::begin())
        return false;
    httpd_config_t c     = HTTPD_DEFAULT_CONFIG();
    c.server_port        = cfg::kHttpPort;
    c.max_open_sockets   = cfg::kHttpMaxSockets;
    c.stack_size         = 8192;  // /api/update (Update library) needs more than the default
    // One server task reads every session: while it waits on a slow peer, an upload or the loop (POST /api/wifi),
    // WebSocket frames are not read, so a WebSocket STOP waits too (TCP :4030 STOP does not). Hence short timeouts.
    c.recv_wait_timeout  = 1;
    c.send_wait_timeout  = 1;
    c.lru_purge_enable   = true;  // a full pool closes its least recently used session; WebSocket ones reach ws::onClose too
    c.keep_alive_enable  = true;
    c.keep_alive_idle    = cfg::kKeepIdleS;
    c.keep_alive_interval = cfg::kKeepIntervalS;
    c.keep_alive_count   = cfg::kKeepCount;
    c.open_fn            = ws::onOpen;
    c.close_fn           = ws::onClose;
    c.uri_match_fn       = ws::match;
    if (httpd_start(&server, &c) != ESP_OK)
        return false;
    ws::attach(server);
    // Order matters: the first match wins. A /ws request matches kUri only with a granted slot, else kRefusedUri.
    return add(ws::kUri, HTTP_GET, ws::handler, true) && add(ws::kRefusedUri, HTTP_GET, ws::refusedHandler) &&
           add("/api/info", HTTP_GET, getInfo) && add("/api/wifi", HTTP_POST, postWifi) &&
           add("/api/update", HTTP_POST, update::handle) && add("/*", HTTP_GET, getStatic);
}

void poll()
{
    WifiRequest w;
    portENTER_CRITICAL(&lock);
    const bool have = hasPending && !taken;
    if (have)
    {
        w     = pending;
        taken = true;
    }
    portEXIT_CRITICAL(&lock);
    if (!have)
        return;
    const bool ok = (!w.sta || wifi::setCreds(w.ssid, w.pass)) && (!w.ap || wifi::setApPass(w.apPass));
    portENTER_CRITICAL(&lock);
    doneSeq    = w.seq;
    doneOk     = ok;
    hasPending = false;
    taken      = false;
    portEXIT_CRITICAL(&lock);
    xSemaphoreGive(done);
}

bool requestAllowed(httpd_req_t *req, bool stateChange)
{
    const netview::View v = netview::read();
    char value[96];
    bool present = false;
    if (!readHeader(req, "Host", value, sizeof(value), present) || !hostAllowed(present ? value : nullptr, v.staIp, v.apIp))
        return false;
    if (!stateChange)
        return true;
    // A page from another site open on the phone must not change anything (no Origin = not a browser page).
    return readHeader(req, "Origin", value, sizeof(value), present) && originAllowed(present ? value : nullptr, v.staIp, v.apIp);
}
}  // namespace bridge::http
