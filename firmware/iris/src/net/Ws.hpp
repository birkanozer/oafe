#pragma once

#include <esp_http_server.h>

#include <cstddef>

#include "core/Arbiter.hpp"

// LX200 over WebSocket at /ws on the HTTP server. Client ids 1..cfg::kMaxWsClients.
// esp_http_server here cannot refuse an upgrade (its pre-handshake hook is compiled out and the handler is not called at
// the upgrade), so every session's first request is watched as the server reads it (UpgradeGate) and judged when its
// header block ends: Origin (originAllowed) first, then a free slot. The matcher sends a /ws request without a granted
// slot to a plain handler that answers 403 (bad Origin, or not the session's first request) or 503 (no free slot) and
// closes. Bytes reach the arbiter only from a session holding a slot.
// Threads: the server-task functions (onOpen, onClose, match, handlers) hand bytes to the loop through a queue tagged
// with the slot's generation; poll/reply/kick run in the loop task only.
// Status pushes (core/Push): a text frame starting with '{' is a subscription, never LX200; the subscribed topics' GET
// bodies (http::pushBody) go out as binary frames, built and sent by server work items (one frame each) that the loop
// posts every cfg::kWsPushMs and after a subscription, only while the slot has no reply queued. LX200 replies stay text.
namespace iris::ws
{
constexpr const char *kUri        = "/ws";
constexpr const char *kRefusedUri = "/ws (refused)";  // never a real path: the matcher maps a refused /ws to it

// Server task
void attach(httpd_handle_t server);  // call once after httpd_start, before any session opens
esp_err_t onOpen(httpd_handle_t hd, int fd);  // refuses a socket that is no net/Tls session: only the front door's come in
void keepFresh();  // before a full pool closes its least recently used session: never a WebSocket
void onClose(httpd_handle_t hd, int fd);
bool match(const char *reference, const char *uri, size_t len);
esp_err_t handler(httpd_req_t *req);
esp_err_t refusedHandler(httpd_req_t *req);
void smallBody();  // a handler is about to read a body of a few hundred bytes (core/HttpWait)
// While it lives this request's body may take `ms` in all to come in, instead of core/HttpWait's few seconds (which hold
// again after it): around an upload's reads only, since every other client waits meanwhile.
struct Upload
{
    explicit Upload(uint32_t ms);
    ~Upload();
    Upload(const Upload &)            = delete;
    Upload &operator=(const Upload &) = delete;
};

// Loop task
bool begin();  // creates the handoff queue; false when out of memory
void poll(Arbiter &arbiter);
bool reply(ClientId c, const char *p, size_t n);  // false: could not be queued; kick c (Arbiter::kicked + kick)
void kick(ClientId c);
bool owns(ClientId c);
// Some open socket subscribes to push topic `topic` (core/Push): the loop sends the polls only it needs (mnt's :GR#/:GD#).
bool subscribed(uint8_t topic);
// Loop task: the slots subscribed to `topic` push it at once (not at the next round): the mnt state after a fresh reply.
void pushNow(uint8_t topic);

// Network diagnosis (console `status`): the open slots now and, since boot, the clients ended for each reason. Any task.
struct Counts
{
    uint8_t clients;
    uint32_t kickOutbox;   // the 8-reply outbox was full (the phone was not reading)
    uint32_t kickSilent;   // no frame for cfg::kWsPongTimeoutMs
    uint32_t refused;      // an upgrade with every slot taken (503)
};
Counts counts();
}  // namespace iris::ws
