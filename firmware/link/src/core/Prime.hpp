#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Lease.hpp"

// One controlling phone (plans/m12-prime-phone/design.md). The first page to open the WebSocket with a valid id becomes
// the prime device (kept in NVS by net/Prime; until then every client controls); other pages watch: they read, send :Q#
// and may ask to take control. A take request waits State::kAskMs (30 s) for the prime's answer only while the prime has
// a live socket (P17), else it hands over at once; the requester keeps it alive by polling GET /api/prime (a RunLease). No body ever carries the stored id (P19).
// Coordination, not access control: any id can be forged; the WiFi password is the lock.
// Pure and single-threaded: net/Prime holds the lock. Times are millis(), compared by signed difference.
namespace bridge::prime
{
constexpr size_t kIdLen = 16;  // lowercase hex characters
constexpr size_t kBlob  = 1 + kIdLen;  // NVS: version byte, then the id
constexpr uint8_t kBlobVersion = 1;

// Exactly kIdLen characters [0-9a-f]; anything else is no id.
bool idOk(const char *s, size_t n);

// The id= parameter of a request line's query ("GET /ws?id=<id> HTTP/1.1", the live view's "GET /stream?id=..."):
// out is "" when there is none or it is not valid. Reads up to the first line end or n.
void queryId(const char *req, size_t n, char out[kIdLen + 1]);

// A watcher's LX200 command that may pass the arbiter: :Q# and reads (design §4). Default deny: a directional
// :Qe#/:Qw#/:Qn#/:Qs# is refused too (a watcher holds no jog of its own, and the STOP class would end the prime's
// guiding and drop its queued moves).
bool watchCmd(const char *cmd, size_t len);

// The docked STOP's fan-out: a POST body that is exactly {"stop":true} (whitespace aside) on one of the routes that
// emit("stop") reaches (/api/guide, /api/cam/solve, /api/focus/auto, /api/focus). `uri` may carry a query.
bool stopOnly(const char *uri, const char *body, size_t n);

// A POST every phone may send: /api/prime, /api/stop, and the signed Link image upload (/api/update with a query: the
// built-in /update page, P18; the JSON commands on /api/update, without a query, stay control). `uri` with its query.
bool openPost(const char *uri);

// What a TCP :4030 (Stellarium) command makes the prime page show (P9); None: no prompt (reads, target sets, clock and
// site sets, STOPs, guide pulses).
enum class Kind : uint8_t { None, Goto, Sync, Move, Home, Track, Focus };
Kind stelKind(const char *cmd, size_t len);
const char *kindName(Kind k);

enum class Take : uint8_t
{
    Control,  // the caller already has control (the prime, or no prime stored): nothing to ask
    Pending,  // asked: the prime has kAskMs to answer
    Handed,   // no live prime socket: handed over at once
    Busy,     // another phone's request is pending
    Bad,      // no valid id
};

class State
{
  public:
    static constexpr uint32_t kAskMs   = 30000;  // the prime's time to refuse (user decision)
    static constexpr uint32_t kGapMs   = 5000;   // a prime socket closed less than this ago still counts as live (a reconnect)
    static constexpr uint32_t kLeaseMs = 15000;  // the requester's polls (as cfg::kRunLeaseMs)
    static constexpr uint32_t kStelMs  = 30000;  // a Stellarium notice is shown this long

    // NVS blob: false (and no prime) for a blob of another size, version or a bad id.
    bool load(const uint8_t *b, size_t n);
    // kBlob bytes, or 0 when no prime is stored (the key is erased then).
    size_t save(uint8_t *out, size_t cap) const;

    bool has() const { return id_[0] != '\0'; }
    bool isPrime(const char *id) const;  // id NUL-terminated
    // The caller may control: it is the prime, or no prime is stored (P16).
    bool control(const char *id) const { return !has() || isPrime(id); }
    // A WebSocket upgrade with id: claims when none is stored. True when it did (save it). Counts as a handover: the
    // clients it demoted lose their leased runs and their live view (handovers()).
    bool claim(const char *id);
    void clear();  // console `prime clear`

    // The loop, every pass: whether a socket holding the prime id is open now.
    void primeLive(bool open, uint32_t now);
    bool live(uint32_t now) const;

    Take take(const char *id, uint32_t now);
    bool keep(const char *id);                // the prime refuses the pending request
    bool give(const char *id, uint32_t now);  // the prime hands over now
    bool cancel(const char *id);              // the requester withdraws
    void renew(const char *id, uint32_t now);  // a GET from the requester keeps its request
    // The loop: the lease lapse, the kAskMs window and the live check (P17). True when a handover happened.
    bool tick(uint32_t now);
    bool pending() const { return req_[0] != '\0'; }
    uint32_t left(uint32_t now) const;  // seconds of the window left (0: none pending)

    void stellarium(Kind k, uint32_t now);

    uint32_t gen() const { return gen_; }              // bumps when the stored id changes (save it)
    uint32_t handovers() const { return handovers_; }  // bumps on each handover (the loop ends leased runs)
    uint32_t changes() const { return changes_; }      // anything a page shows changed

    // GET /api/prime for the phone that sent `id` (may be null): {"role":"prime|watch",...}. Push `prm`: the same
    // without role and mine, with "n" (changes()). Never the stored id. Length, 0 when it does not fit.
    size_t getBody(const char *id, uint32_t now, char *out, size_t cap) const;
    size_t pushBody(uint32_t now, char *out, size_t cap) const;

  private:
    void handTo(const char *id, uint32_t now);
    size_t common(uint32_t now, char *out, size_t cap) const;

    char id_[kIdLen + 1]  = "";
    char req_[kIdLen + 1] = "";  // the pending requester
    uint32_t reqMs_       = 0;
    RunLease lease_;
    bool liveNow_     = false;
    bool everLive_    = false;
    uint32_t liveMs_  = 0;  // last time a prime socket was seen open, or its close
    Kind stel_        = Kind::None;
    uint32_t stelN_   = 0;
    uint32_t stelMs_  = 0;
    uint32_t gen_       = 0;
    uint32_t handovers_ = 0;
    uint32_t changes_   = 0;
};
}  // namespace bridge::prime
