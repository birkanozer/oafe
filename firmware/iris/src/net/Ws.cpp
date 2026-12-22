#include "net/Ws.hpp"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <lwip/sockets.h>

#include <cstring>

#include "IrisConfig.hpp"
#include "core/HttpWait.hpp"
#include "core/Lx200Framer.hpp"
#include "core/OriginCheck.hpp"
#include "core/Push.hpp"
#include "core/UpgradeGate.hpp"
#include "hw/Mem.hpp"
#include "net/FrontDoor.hpp"
#include "net/Http.hpp"
#include "net/Log.hpp"
#include "net/NetView.hpp"
#include "net/Prime.hpp"
#include "net/Tls.hpp"

namespace iris::ws
{
namespace
{
constexpr ClientId kFirstId    = 1;
constexpr uint32_t kRepostMs   = 100;  // a flush work item not run by then is posted again (the server's ctrl mailbox drops when full)

// ---- shared between the server task and the loop task (under `lock`) ----
struct Out
{
    uint8_t len;
    char data[Arbiter::kReply];
};
struct Slot
{
    bool open   = false;  // granted to a session and not closed yet
    uint8_t gen = 0;      // bumped at every grant: bytes and replies of an earlier session never reach the next one
    int fd      = -1;
    // Replies for the current generation, sent by the server task in order (one flush work item drains them all).
    Out out[cfg::kWsOutbox];
    uint8_t outHead  = 0;
    uint8_t outCount = 0;
    bool closeReq    = false;  // kicked: close the session after what is queued
    bool flushPosted = false;  // a flush work item is (believed to be) in the server's queue
    bool pingReq     = false;  // the loop wants a PING sent (by the flush work item, before the queued replies)
    uint32_t rxMs    = 0;      // millis() of the last frame read from the client (any type) or of the grant
    // Status pushes (core/Push): the topics the page subscribed to (0: none, never anything unasked), what went out.
    uint16_t pushMask = 0;
    push::Sent sent;
    bool pushDue    = false;  // a topic may have changed: the loop posts push work items until one finds nothing
    bool pushPosted = false;  // a push work item is (believed to be) in the server's queue
    // One controlling phone (net/Prime): the phone id of its upgrade ("" none) and whether it came with no Origin (not
    // a browser page: local, always control). Set at the grant, read by the loop every poll.
    char id[prime::kIdLen + 1] = "";
    bool local                 = false;
};
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
Slot slots[cfg::kMaxWsClients];
constexpr uint32_t kRefusedLogEveryMs = 10000;
bool refusedLogged                    = false;  // server task only
uint32_t refusedLogMs                 = 0;
uint32_t kickOutbox = 0, kickSilent = 0, refusedCount = 0;  // under `lock`

struct Chunk  // server task -> loop: client bytes
{
    uint8_t slot;
    uint8_t gen;
    uint8_t len;
    uint8_t data[61];
};
constexpr UBaseType_t kInboxDepth = 32;
QueueHandle_t inbox               = nullptr;

httpd_handle_t server = nullptr;

// ---- server task only ----
enum class Verdict : uint8_t { Pending, NotWs, Forbidden, Busy, Granted };
struct Session
{
    UpgradeGate gate;
    Verdict verdict = Verdict::Pending;
};
Session (&sessions)[CONFIG_LWIP_MAX_SOCKETS] = mem::psramArray<Session, CONFIG_LWIP_MAX_SOCKETS>();  // onOpen resets each
TaskHandle_t serverTask = nullptr;  // net/Files' page tasks use the hooks too: their waits hold nobody
HttpWait httpWait;
int waitFd         = -1;  // the request httpWait counts for (door::requestCount): -1 none, the next read starts one
uint64_t waitCount = 0;
uint8_t frame[512];  // one WebSocket frame; a bigger one closes the client (LX200 commands are <= 31 bytes)
char *pushBuf = nullptr;  // cfg::kWsPushBytes (PSRAM, from begin()): one push frame, header in its first 4 bytes

Session *session(int fd)
{
    const int i = fd - LWIP_SOCKET_OFFSET;
    return i >= 0 && i < CONFIG_LWIP_MAX_SOCKETS ? &sessions[i] : nullptr;
}

Verdict verdictOf(int fd)
{
    const Session *s = session(fd);
    return s ? s->verdict : Verdict::Pending;
}

// The session's first request has ended its header block: judge it once.
void decide(int fd, Session &s)
{
    if (!s.gate.wsPath())
    {
        s.verdict = Verdict::NotWs;
        return;
    }
    const netview::View v       = netview::read();
    const UpgradeGate::Origin o = s.gate.origin();
    if (o == UpgradeGate::Origin::Unreadable ||
        !originAllowed(o == UpgradeGate::Origin::Present ? s.gate.originValue() : nullptr, v.staIp, v.apIp))
    {
        s.verdict = Verdict::Forbidden;
        return;
    }
    // One controlling phone: the first upgrade with an id claims while none is stored; a watcher may hold at most
    // kMaxWsClients - 1 slots, so the last one stays free for the prime (design P6). Slots open and close only in this
    // task, so the copy below stays true until the grant.
    const char *pid  = s.gate.phoneId();
    const bool local = o == UpgradeGate::Origin::Absent;
    const bool ctl   = local || prime::control(pid);  // none stored: control (the claim follows a granted slot)
    char ids[cfg::kMaxWsClients][prime::kIdLen + 1];
    bool opened[cfg::kMaxWsClients], locals[cfg::kMaxWsClients];
    portENTER_CRITICAL(&lock);
    for (uint8_t i = 0; i < cfg::kMaxWsClients; ++i)
    {
        opened[i] = slots[i].open;
        locals[i] = slots[i].local;
        std::memcpy(ids[i], slots[i].id, sizeof(ids[i]));
    }
    portEXIT_CRITICAL(&lock);
    uint8_t watchers = 0;
    for (uint8_t i = 0; i < cfg::kMaxWsClients; ++i)
        watchers += opened[i] && !locals[i] && !prime::control(ids[i]);
    s.verdict = Verdict::Busy;
    portENTER_CRITICAL(&lock);
    for (Slot &slot : slots)
    {
        if (!ctl && watchers >= cfg::kMaxWsClients - 1)
            break;  // 503 as "slots full": the page retries; STOP and take control still work over HTTP
        if (!slot.open)
        {
            std::memcpy(slot.id, pid, sizeof(slot.id));
            slot.local    = local;
            slot.open     = true;
            slot.fd       = fd;
            slot.outHead  = 0;
            slot.outCount = 0;
            slot.closeReq = false;
            slot.pingReq  = false;
            slot.rxMs     = millis();
            slot.pushMask = 0;
            slot.pushDue  = false;
            slot.sent.clear();
            ++slot.gen;
            s.verdict = Verdict::Granted;
            break;
        }
    }
    const bool refused = s.verdict == Verdict::Busy;
    if (refused)
        ++refusedCount;
    portEXIT_CRITICAL(&lock);
    if (!refused && pid[0])
        prime::claim(pid);  // the first phone with an id while none is stored (only with a slot of its own)
    // One line per burst (a stale client reconnecting in a loop would fill the log ring); refusedCount has them all.
    // ponytail: server task only (decide runs there), so no lock for the two throttle fields.
    if (refused && (!refusedLogged || millis() - refusedLogMs >= kRefusedLogEveryMs))
    {
        refusedLogged = true;
        refusedLogMs  = millis();
        blog::printf("ws: refused (slots full)\n");
    }
}

bool slotOf(int fd, uint8_t &index, uint8_t &gen)
{
    bool found = false;
    portENTER_CRITICAL(&lock);
    for (uint8_t i = 0; i < cfg::kMaxWsClients; ++i)
    {
        if (slots[i].open && slots[i].fd == fd)
        {
            index = i;
            gen   = slots[i].gen;
            found = true;
            break;
        }
    }
    portEXIT_CRITICAL(&lock);
    return found;
}

// The first read or send of a request starts its time (a pipelined one may need no read).
void countRequest(int fd)
{
    if (waitFd == fd && waitCount == door::requestCount())
        return;
    waitFd        = fd;
    waitCount     = door::requestCount();
    uint8_t index = 0, gen = 0;
    httpWait.start(millis(), slotOf(fd, index, gen) ? cfg::kBodyMs : cfg::kRequestCrowdedMs);
}

int recvHook(httpd_handle_t, int fd, char *buf, size_t len, int)
{
    if (buf == nullptr)
        return HTTPD_SOCK_ERR_INVALID;
    if (xTaskGetCurrentTaskHandle() != serverTask)
        return tls::recv(fd, buf, len, cfg::kHttpStallMs);
    countRequest(fd);
    const int n = httpWait.read(millis, [&](uint32_t ms) { return tls::recv(fd, buf, len, ms); }, HTTPD_SOCK_ERR_TIMEOUT);
    if (n < 0)
        return n;
    Session *s = session(fd);
    if (s && n > 0 && !s->gate.done())
    {
        s->gate.feed(buf, static_cast<size_t>(n));
        if (s->gate.done())
            decide(fd, *s);
    }
    return n;
}

int sendHook(httpd_handle_t, int fd, const char *buf, size_t len, int)
{
    if (buf == nullptr)
        return HTTPD_SOCK_ERR_INVALID;
    if (xTaskGetCurrentTaskHandle() != serverTask)
        return tls::send(fd, buf, len);
    countRequest(fd);
    return httpWait.send(millis, [&](uint32_t ms) { return tls::send(fd, buf, len, ms); });
}

int pendingHook(httpd_handle_t, int fd) { return static_cast<int>(tls::pending(fd)); }

// Server task work: sends the slot's queued replies in order, then closes it if kicked. Runs where onClose runs, so the
// fd it reads under the lock is still that session's. As a push, a reply waits at most cfg::kWsPushSendMs for a phone that
// takes nothing and is then tried again with the next work item: a stalled link costs the other clients nothing and the
// phone keeps its WebSocket, until its outbox is full or it stays silent (kicks).
void flush(void *arg)
{
    const uint8_t i = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(arg));
    if (i >= cfg::kMaxWsClients)
        return;
    for (;;)
    {
        Out out;
        portENTER_CRITICAL(&lock);
        Slot &s         = slots[i];
        const int fd    = s.fd;
        const bool kick = s.closeReq;
        if (!s.open || (s.outCount == 0 && !s.pingReq))
        {
            const bool closeIt = s.open && kick;
            s.flushPosted      = false;
            portEXIT_CRITICAL(&lock);
            if (closeIt)
                tls::end(fd);  // the server then reads EOF and ends the session (onClose); no mailbox needed
            return;
        }
        const bool ping = s.pingReq;
        if (!ping)
            out = s.out[s.outHead];
        portEXIT_CRITICAL(&lock);
        const size_t len = ping ? 0 : out.len;  // ping: empty payload
        char msg[4 + sizeof(out.data)];
        const size_t hl = push::frameHeader(len, reinterpret_cast<uint8_t *>(msg));
        msg[0]          = static_cast<char>(0x80 | (ping ? HTTPD_WS_TYPE_PING : HTTPD_WS_TYPE_TEXT));
        std::memcpy(msg + hl, out.data, len);
        const int n = tls::push(fd, msg, hl + len, cfg::kWsPushSendMs);
        if (n == HTTPD_SOCK_ERR_TIMEOUT && !kick)
            return;  // flushPosted stays: ensureFlush posts the next try after kRepostMs
        portENTER_CRITICAL(&lock);
        if (n < 0)
        {
            s.outCount    = 0;
            s.flushPosted = false;
        }
        else if (ping)
            s.pingReq = false;
        else
        {
            s.outHead = static_cast<uint8_t>((s.outHead + 1) % cfg::kWsOutbox);
            --s.outCount;
        }
        portEXIT_CRITICAL(&lock);
        if (n < 0)
        {
            tls::end(fd);  // a lost reply (or ping) would shift every later one: end the client
            return;
        }
    }
}

// Server task work: sends the next subscribed topic whose body changed since it last went out, as one binary frame
// `<topic> <json>` (core/Push), and returns: the loop posts the next item while pushDue holds, so WebSocket reads (a
// STOP) and reply flushes run between frames. Never while the slot has replies queued (they go first) or is kicked.
// The send waits at most cfg::kWsPushSendMs, so a phone that is not reading never holds the httpd task (another client's
// STOP) for the server's 1 s: an earlier frame still waiting -> this one skipped, tried again next round; taken in part
// -> net/Tls holds the rest of the record and sends it first next time.
void pushWork(void *arg)
{
    const uint8_t i = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(arg));
    if (i >= cfg::kMaxWsClients)
        return;
    portENTER_CRITICAL(&lock);
    Slot &s              = slots[i];
    const int fd         = s.fd;
    const uint16_t mask  = s.pushMask;
    const uint8_t gen    = s.gen;
    const push::Sent was = s.sent;
    const bool go        = s.open && mask && s.outCount == 0 && !s.closeReq && pushBuf;
    if (!go)
        s.pushPosted = false;
    portEXIT_CRITICAL(&lock);
    if (!go)
        return;
    size_t len             = 0;
    uint32_t h             = 0;
    constexpr size_t kHead = 4;
    const uint32_t now     = millis();
    const uint8_t t        = push::nextChanged(mask, was, now, pushBuf + kHead, cfg::kWsPushBytes - kHead, len, h,
                                               [](push::Topic topic, char *out, size_t cap) { return http::pushBody(topic, out, cap); });
    if (t == push::kTopics)
    {
        portENTER_CRITICAL(&lock);
        if (s.gen == gen)
            s.pushDue = false;
        s.pushPosted = false;
        portEXIT_CRITICAL(&lock);
        return;
    }
    uint8_t head[kHead];
    const size_t hl = push::frameHeader(len, head);
    std::memcpy(pushBuf + kHead - hl, head, hl);
    // Runs where onClose runs, so fd is still this session's.
    const int n              = tls::push(fd, pushBuf + kHead - hl, hl + len, cfg::kWsPushSendMs);
    const push::SendResult r = push::sendResult(n, hl + len);
    portENTER_CRITICAL(&lock);
    if (r == push::SendResult::Sent && s.gen == gen)
    {
        s.sent.hash[t] = h;
        s.sent.at[t]   = now;
    }
    if (r == push::SendResult::Sent)  // a live WebSocket is never the least recently used session (net/Files page tasks)
        httpd_sess_update_lru_counter(server, fd);
    if (r == push::SendResult::Skip && s.gen == gen)
        s.pushDue = false;  // the phone is not reading: next round
    s.pushPosted = false;
    portEXIT_CRITICAL(&lock);
    if (r == push::SendResult::Cut)
        tls::end(fd);
}

// ---- loop task only ----
struct Peer
{
    uint8_t gen     = 0;
    bool live       = false;  // false once closed or kicked: its bytes are dropped until a new generation opens the slot
    uint32_t postMs = 0;      // when the last flush work item was posted
    uint32_t pingMs = 0;      // when the last PING was requested (or the session was adopted)
    uint32_t pushMs = 0;      // when the last push work item was posted
    bool ctl        = true;   // its role as last given to the arbiter (net/Prime): false = a watcher
    Lx200Framer framer;
};
Peer peers[cfg::kMaxWsClients];

ClientId idOf(uint8_t index)
{
    return static_cast<ClientId>(kFirstId + index);
}

// The slot's role now (net/Prime): no Origin (local) or a control id.
bool control(uint8_t index)
{
    char id[prime::kIdLen + 1];
    portENTER_CRITICAL(&lock);
    const bool local = slots[index].local;
    std::memcpy(id, slots[index].id, sizeof(id));
    portEXIT_CRITICAL(&lock);
    return local || prime::control(id);
}

void adopt(uint8_t index, uint8_t gen, Arbiter &arbiter)
{
    Peer &p = peers[index];
    arbiter.disconnect(idOf(index));  // whatever the previous session left
    p.ctl = control(index);
    arbiter.setWatcher(idOf(index), !p.ctl);  // before its first byte reaches the arbiter
    char id[prime::kIdLen + 1];
    portENTER_CRITICAL(&lock);
    std::memcpy(id, slots[index].id, sizeof(id));
    if (slots[index].local)
        id[0] = '\0';  // a tool: only its own slot is itself
    portEXIT_CRITICAL(&lock);
    arbiter.setIdentity(idOf(index), id);  // a reconnecting phone's hold release (Z rule)
    p.gen      = gen;
    p.live     = true;
    p.pingMs   = millis();
    p.framer   = Lx200Framer{};
}

// Posts a flush work item when the slot has something to do and none is pending, or the pending one went stale.
void ensureFlush(uint8_t index)
{
    const uint32_t now = millis();
    Peer &p            = peers[index];
    portENTER_CRITICAL(&lock);
    Slot &s         = slots[index];
    const bool post = s.open && (s.outCount || s.closeReq || s.pingReq) && (!s.flushPosted || now - p.postMs >= kRepostMs);
    if (post)
        s.flushPosted = true;
    portEXIT_CRITICAL(&lock);
    if (!post)
        return;
    p.postMs = now;
    if (httpd_queue_work(server, flush, reinterpret_cast<void *>(static_cast<uintptr_t>(index))) != ESP_OK)
    {
        portENTER_CRITICAL(&lock);
        slots[index].flushPosted = false;  // retried on the next poll
        portEXIT_CRITICAL(&lock);
    }
}
// Posts a push work item when the slot's pushes are due, no replies wait and none is pending (or it went stale).
void ensurePush(uint8_t index)
{
    const uint32_t now = millis();
    Peer &p            = peers[index];
    portENTER_CRITICAL(&lock);
    Slot &s         = slots[index];
    const bool post = s.open && s.pushMask && s.pushDue && s.outCount == 0 && !s.closeReq &&
                      (!s.pushPosted || now - p.pushMs >= cfg::kWsPushMs);
    if (post)
        s.pushPosted = true;
    portEXIT_CRITICAL(&lock);
    if (!post)
        return;
    p.pushMs = now;
    if (httpd_queue_work(server, pushWork, reinterpret_cast<void *>(static_cast<uintptr_t>(index))) != ESP_OK)
    {
        portENTER_CRITICAL(&lock);
        slots[index].pushPosted = false;  // retried on the next poll
        portEXIT_CRITICAL(&lock);
    }
}
uint32_t pushTickMs = 0;  // the last round that marked every subscribed slot due
}  // namespace

void attach(httpd_handle_t hd)
{
    server = hd;
}

esp_err_t onOpen(httpd_handle_t hd, int fd)
{
    Session *s = session(fd);
    if (s == nullptr)
        return ESP_FAIL;
    *s         = Session{};
    serverTask = xTaskGetCurrentTaskHandle();
    waitFd     = -1;  // the counter alone does not tell this session from the last one with this fd
    if (!tls::has(fd))
        return ESP_FAIL;
    httpd_sess_set_send_override(hd, fd, sendHook);
    httpd_sess_set_pending_override(hd, fd, pendingHook);
    return httpd_sess_set_recv_override(hd, fd, recvHook);
}

void keepFresh()
{
    int fds[cfg::kMaxWsClients];
    portENTER_CRITICAL(&lock);
    for (uint8_t i = 0; i < cfg::kMaxWsClients; ++i)
        fds[i] = slots[i].open ? slots[i].fd : -1;
    portEXIT_CRITICAL(&lock);
    for (const int fd : fds)
        if (fd >= 0)
            httpd_sess_update_lru_counter(server, fd);
}

// Every session end passes here: client close, keepalive timeout, LRU purge, a handler's ESP_FAIL, a kick.
void onClose(httpd_handle_t, int fd)
{
    portENTER_CRITICAL(&lock);
    for (Slot &slot : slots)
    {
        if (slot.open && slot.fd == fd)
        {
            slot.open     = false;
            slot.fd       = -1;
            slot.outCount = 0;
            slot.closeReq = false;
            slot.pingReq  = false;
            slot.pushMask = 0;
            slot.pushDue  = false;
        }
    }
    portEXIT_CRITICAL(&lock);
    if (Session *s = session(fd))
        *s = Session{};
    tls::close(fd);  // a custom close_fn must close the socket itself
}

// Also called by httpd_register_uri_handler's duplicate check, outside any request: door::requestFd() is then -1 and the
// verdict Pending, so the answer there is fixed.
bool match(const char *reference, const char *uri, size_t len)
{
    const bool isWs = len == 3 && std::memcmp(uri, "/ws", 3) == 0;
    if (std::strcmp(reference, kUri) == 0)
        return isWs && verdictOf(door::requestFd()) == Verdict::Granted;
    if (std::strcmp(reference, kRefusedUri) == 0)
        return isWs;
    return httpd_uri_match_wildcard(reference, uri, len);
}

esp_err_t handler(httpd_req_t *req)
{
    const int fd = httpd_req_to_sockfd(req);
    door::endOnce(fd);  // every path below that ends the session returns ESP_FAIL
    if (httpd_ws_get_fd_info(req->handle, fd) != HTTPD_WS_CLIENT_WEBSOCKET)
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "WebSocket upgrade expected");  // plain GET /ws
        return ESP_FAIL;  // closes the session, which frees its slot
    }
    uint8_t index = 0;
    uint8_t gen   = 0;
    if (!slotOf(fd, index, gen))
        return ESP_FAIL;  // an upgrade nobody granted never feeds the arbiter
    httpd_ws_frame_t f{};
    if (httpd_ws_recv_frame(req, &f, 0) != ESP_OK || f.len > sizeof(frame))
        return ESP_FAIL;
    f.payload = frame;
    if (f.len > 0 && httpd_ws_recv_frame(req, &f, f.len) != ESP_OK)
        return ESP_FAIL;
    // A second frame in the same TLS record is already decrypted, so the server's select() would not see it: a STOP
    // behind another command would wait for the next traffic. A work item wakes the server, which then asks pendingHook.
    if (tls::pending(fd))
        httpd_queue_work(server, [](void *) {}, nullptr);  // a full queue wakes it as well
    portENTER_CRITICAL(&lock);
    slots[index].rxMs = millis();  // any frame (a browser's automatic PONG included) proves the client is there
    portEXIT_CRITICAL(&lock);
    // Control frames reach this handler (handle_ws_control_frames), so the server no longer answers them: do it here.
    if (f.type == HTTPD_WS_TYPE_PING)
    {
        f.type = HTTPD_WS_TYPE_PONG;  // echoes the payload
        return httpd_ws_send_frame(req, &f);
    }
    if (f.type == HTTPD_WS_TYPE_CLOSE)
    {
        httpd_ws_send_frame(req, &f);  // echo the close, then end the session (frees the slot via onClose)
        return ESP_FAIL;
    }
    if (f.type != HTTPD_WS_TYPE_TEXT && f.type != HTTPD_WS_TYPE_BINARY && f.type != HTTPD_WS_TYPE_CONTINUE)
        return ESP_OK;
    // A push subscription (core/Push: a text frame starting with '{', never LX200): the topics, all sent again at once.
    uint16_t mask = 0;
    if (f.type == HTTPD_WS_TYPE_TEXT && push::parseSubscribe(reinterpret_cast<const char *>(frame), f.len, mask))
    {
        portENTER_CRITICAL(&lock);
        if (slots[index].open && slots[index].gen == gen)
        {
            slots[index].pushMask = pushBuf ? mask : 0;  // no frame buffer (out of memory): no pushes, the page polls
            slots[index].pushDue  = slots[index].pushMask != 0;
            slots[index].sent.clear();
        }
        portEXIT_CRITICAL(&lock);
        return ESP_OK;
    }
    for (size_t off = 0; off < f.len;)
    {
        Chunk c;
        c.slot = index;
        c.gen  = gen;
        c.len  = static_cast<uint8_t>(f.len - off < sizeof(c.data) ? f.len - off : sizeof(c.data));
        std::memcpy(c.data, frame + off, c.len);
        off += c.len;
        if (xQueueSend(inbox, &c, pdMS_TO_TICKS(20)) != pdTRUE)
            return ESP_FAIL;  // loop stalled: a dropped chunk would cut a command in half, so close instead
    }
    return ESP_OK;
}

esp_err_t refusedHandler(httpd_req_t *req)
{
    if (verdictOf(httpd_req_to_sockfd(req)) == Verdict::Busy)
    {
        httpd_resp_set_status(req, "503 Service Unavailable");
        httpd_resp_sendstr(req, "Too many clients");
    }
    else
    {
        httpd_resp_set_status(req, "403 Forbidden");
        httpd_resp_sendstr(req, "Forbidden");
    }
    return ESP_FAIL;  // closed at once
}

void smallBody() { httpWait.body(); }
Upload::Upload(uint32_t ms) { httpWait.upload(millis(), ms); }
Upload::~Upload() { httpWait.uploadEnd(millis()); }

bool begin()
{
    inbox = xQueueCreate(kInboxDepth, sizeof(Chunk));
    // The push frame buffer: PSRAM (internal RAM is what runs out first); without it, no pushes (the page polls).
    pushBuf = static_cast<char *>(heap_caps_malloc(cfg::kWsPushBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!pushBuf)
        pushBuf = static_cast<char *>(heap_caps_malloc(cfg::kWsPushBytes, MALLOC_CAP_8BIT));
    return inbox != nullptr;
}

void poll(Arbiter &arbiter)
{
    // Closes are acted on only as seen before the inbox is drained: a session's bytes are queued before its close, so a
    // :Q# that arrived just ahead of the close frame still goes out (design section 6).
    // Roles first, before any byte of this pass reaches the arbiter: a watcher's commands are refused from now on (its
    // :Q# still passes). A slot that lost control (a handover, a claim) is kicked once after this pass's bytes went in,
    // so a :Q# it sent just before is not lost (its held runs end in Arbiter::drop; the page comes back as a watcher).
    // net/Prime learns whether the prime has a socket open (the take window, design P17).
    bool primeOpen = false;
    uint8_t lost   = 0;  // bit i: slot i lost control this pass (its session: lostGen[i])
    uint8_t lostGen[cfg::kMaxWsClients] = {};
    for (uint8_t i = 0; i < cfg::kMaxWsClients; ++i)
    {
        Peer &p = peers[i];
        char id[prime::kIdLen + 1];
        portENTER_CRITICAL(&lock);
        const bool open   = slots[i].open;
        const uint8_t gen = slots[i].gen;
        const bool local  = slots[i].local;
        std::memcpy(id, slots[i].id, sizeof(id));
        portEXIT_CRITICAL(&lock);
        if (!open)
            continue;
        const bool ctl = local || prime::control(id);
        primeOpen      = primeOpen || (!local && id[0] && prime::has() && ctl);
        if (gen != p.gen)
            continue;  // adopt() sets its role
        arbiter.setWatcher(idOf(i), !ctl);
        if (p.live && p.ctl && !ctl)
        {
            lost       = static_cast<uint8_t>(lost | (1u << i));
            lostGen[i] = p.gen;
        }
        p.ctl = ctl;
    }
    prime::primeLive(primeOpen);
    struct Seen
    {
        bool open;
        uint8_t gen;
    } seen[cfg::kMaxWsClients];
    portENTER_CRITICAL(&lock);
    for (uint8_t i = 0; i < cfg::kMaxWsClients; ++i)
    {
        seen[i].open = slots[i].open;
        seen[i].gen  = slots[i].gen;
    }
    portEXIT_CRITICAL(&lock);

    Chunk c;
    while (inbox && xQueueReceive(inbox, &c, 0) == pdTRUE)
    {
        if (c.slot >= cfg::kMaxWsClients)
            continue;
        Peer &p = peers[c.slot];
        if (c.gen != p.gen)
        {
            portENTER_CRITICAL(&lock);
            // The slot's latest session, open or already closed (one that opened, sent :Q# and closed between two
            // polls): its bytes still go in, then the close below (or on the next poll) disconnects it.
            const bool current = slots[c.slot].gen == c.gen;
            portEXIT_CRITICAL(&lock);
            if (!current)
                continue;  // an older session's bytes: a newer one holds the slot
            adopt(c.slot, c.gen, arbiter);
        }
        if (!p.live)
            continue;
        const ClientId id = idOf(c.slot);
        const uint8_t gen = c.gen;
        // A kick inside submit() ends the client mid-chunk: every command re-checks it is still the same live client.
        p.framer.feed(
            c.data, c.len,
            [&](const char *cmd, size_t len) {
                if (p.live && p.gen == gen)
                    arbiter.submit(id, cmd, len);
            },
            [] {});  // over-long command: dropped (a local '0' would overtake replies still queued in the arbiter)
    }
    for (uint8_t i = 0; lost && i < cfg::kMaxWsClients; ++i)
    {
        if (!(lost & (1u << i)) || !peers[i].live || peers[i].gen != lostGen[i])
            continue;  // a newer session took the slot meanwhile: adopt() gave it its own role
        blog::printf("ws: slot %u lost control\n", static_cast<unsigned>(i));
        arbiter.disconnect(idOf(i));  // its held runs end now
        // Closed, but its bytes still go in until the close (peer stays live): it is a watcher already, so only a :Q#
        // it sends before it sees the close passes, and that one must not be lost. The close is detected as any other.
        portENTER_CRITICAL(&lock);
        if (slots[i].open && slots[i].gen == lostGen[i])
            slots[i].closeReq = true;
        portEXIT_CRITICAL(&lock);
        ensureFlush(i);
    }

    const uint32_t tick = millis();
    if (tick - pushTickMs >= cfg::kWsPushMs)
    {
        pushTickMs = tick;
        portENTER_CRITICAL(&lock);
        for (Slot &slot : slots)
            if (slot.open && slot.pushMask)
                slot.pushDue = true;
        portEXIT_CRITICAL(&lock);
    }
    for (uint8_t i = 0; i < cfg::kMaxWsClients; ++i)
    {
        Peer &p = peers[i];
        portENTER_CRITICAL(&lock);
        const bool open   = slots[i].open;
        const uint8_t gen = slots[i].gen;
        portEXIT_CRITICAL(&lock);
        if (open && gen != p.gen)
            adopt(i, gen, arbiter);  // opened, no bytes yet
        else if (!seen[i].open && p.live && p.gen == seen[i].gen)
        {
            p.live = false;
            arbiter.disconnect(idOf(i));
        }
        if (open && gen == p.gen && p.live)
        {
            const uint32_t now = millis();
            // Signed: the server task may stamp rxMs a moment after `now` was read.
            // ponytail: the 12 s counts httpd-task reads, so a stall over 12 s (upload, slow page download to another
            // phone, POST /api/wifi waiting on the loop) can drop a healthy idle client, which then reconnects with
            // backoff. Ceiling: accepted. Upgrade: stamp from the socket layer, or pause the clock while httpd stalls.
            portENTER_CRITICAL(&lock);
            const bool silent = static_cast<int32_t>(now - slots[i].rxMs) >= static_cast<int32_t>(cfg::kWsPongTimeoutMs);
            if (silent)
                ++kickSilent;
            portEXIT_CRITICAL(&lock);
            if (silent)
            {
                blog::printf("ws: kick slot %u silent\n", static_cast<unsigned>(i));
                arbiter.disconnect(idOf(i));  // once: kick() makes the peer not live, so the close below does not repeat it
                kick(idOf(i));                // the client is gone (locked phone): shutdown frees the slot at once
            }
            else if (static_cast<int32_t>(now - p.pingMs) >= static_cast<int32_t>(cfg::kWsPingMs))
            {
                p.pingMs = now;
                portENTER_CRITICAL(&lock);
                slots[i].pingReq = true;
                portEXIT_CRITICAL(&lock);
            }
        }
        ensureFlush(i);  // also retries a kick's close until it is queued
        ensurePush(i);
    }
}

bool reply(ClientId c, const char *p, size_t n)
{
    if (!owns(c) || n == 0 || n > Arbiter::kReply)
        return true;
    const uint8_t index = static_cast<uint8_t>(c - kFirstId);
    Peer &peer          = peers[index];
    if (!peer.live)
        return true;
    bool full = false;
    portENTER_CRITICAL(&lock);
    Slot &s = slots[index];
    if (s.open && s.gen == peer.gen)
    {
        full = s.outCount == cfg::kWsOutbox;
        if (full)
            ++kickOutbox;
        else
        {
            Out &o = s.out[(s.outHead + s.outCount) % cfg::kWsOutbox];
            o.len  = static_cast<uint8_t>(n);
            std::memcpy(o.data, p, n);
            toPrintable(o.data, n, true);  // text frames must be valid UTF-8
            ++s.outCount;
        }
    }
    portEXIT_CRITICAL(&lock);
    if (full)
    {
        blog::printf("ws: kick slot %u outbox\n", static_cast<unsigned>(index));
        return false;  // it is not reading; a dropped reply would shift every later one: the caller kicks it
    }
    ensureFlush(index);
    return true;
}

void kick(ClientId c)
{
    if (!owns(c))
        return;
    const uint8_t index = static_cast<uint8_t>(c - kFirstId);
    Peer &p             = peers[index];
    p.live              = false;  // from now on its bytes are dropped; the slot frees when the session closes
    portENTER_CRITICAL(&lock);
    if (slots[index].open && slots[index].gen == p.gen)
        slots[index].closeReq = true;
    portEXIT_CRITICAL(&lock);
    ensureFlush(index);
}

bool owns(ClientId c)
{
    return c >= kFirstId && c < kFirstId + cfg::kMaxWsClients;
}

bool subscribed(uint8_t topic)
{
    bool any = false;
    portENTER_CRITICAL(&lock);
    for (const Slot &s : slots)
        any = any || (s.open && (s.pushMask & (1u << topic)));
    portEXIT_CRITICAL(&lock);
    return any;
}

void pushNow(uint8_t topic)
{
    portENTER_CRITICAL(&lock);
    for (Slot &s : slots)
        if (s.open && (s.pushMask & (1u << topic)))
            s.pushDue = true;  // ensurePush (next ws::poll) posts the work item; the keep and the hash allow one frame
    // ponytail: the work items then also look at the slot's other topics (one more body build each a second; sent only
    // when changed). Upgrade: a per-topic due mask if a body gets expensive.
    portEXIT_CRITICAL(&lock);
}

Counts counts()
{
    Counts n{};
    portENTER_CRITICAL(&lock);
    for (const Slot &s : slots)
        n.clients += s.open ? 1 : 0;
    n.kickOutbox = kickOutbox;
    n.kickSilent = kickSilent;
    n.refused    = refusedCount;
    portEXIT_CRITICAL(&lock);
    return n;
}
}  // namespace iris::ws
