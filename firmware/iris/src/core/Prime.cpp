#include "core/Prime.hpp"

#include <cstdio>
#include <cstring>

#include "core/ReplyShape.hpp"

namespace iris::prime
{
namespace
{
bool starts(const char *cmd, size_t len, const char *lit)
{
    const size_t n = std::strlen(lit);
    return len >= n && std::memcmp(cmd, lit, n) == 0;
}

bool equals(const char *cmd, size_t len, const char *lit)
{
    return len == std::strlen(lit) && std::memcmp(cmd, lit, len) == 0;
}

// The path of a request URI (up to '?') equals p.
bool pathIs(const char *uri, const char *p)
{
    const size_t n = std::strlen(p);
    return std::strncmp(uri, p, n) == 0 && (uri[n] == '\0' || uri[n] == '?');
}

bool idEq(const char *a, const char *b)
{
    return a && b && a[0] && std::strncmp(a, b, kIdLen + 1) == 0;
}

bool sameId(const char *id, const char *stored)
{
    return id && idOk(id, std::strlen(id)) && idEq(id, stored);
}
}  // namespace

bool idOk(const char *s, size_t n)
{
    if (!s || n != kIdLen)
        return false;
    for (size_t i = 0; i < n; ++i)
        if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f')))
            return false;
    return true;
}

void queryId(const char *req, size_t n, char out[kIdLen + 1])
{
    out[0] = '\0';
    size_t i = 0;
    while (i < n && req[i] != ' ' && req[i] != '\r' && req[i] != '\n')  // the method
        ++i;
    ++i;
    while (i < n && req[i] != '?' && req[i] != ' ' && req[i] != '\r' && req[i] != '\n')  // the path
        ++i;
    if (i >= n || req[i] != '?')
        return;
    for (size_t p = i + 1; p < n && req[p] != ' ' && req[p] != '\r' && req[p] != '\n';)
    {
        size_t e = p;
        while (e < n && req[e] != '&' && req[e] != ' ' && req[e] != '\r' && req[e] != '\n')
            ++e;
        if (e - p == 3 + kIdLen && std::memcmp(req + p, "id=", 3) == 0 && idOk(req + p + 3, kIdLen))
        {
            std::memcpy(out, req + p + 3, kIdLen);
            out[kIdLen] = '\0';
            return;
        }
        p = e < n && req[e] == '&' ? e + 1 : n;
    }
}

bool watchCmd(const char *cmd, size_t len)
{
    if (len == 1 && cmd[0] == 0x06)
        return true;  // ACK: the mount type
    if (equals(cmd, len, ":Q#"))
        return true;  // the STOP every client may send
    if (len < 3 || cmd[0] != ':' || cmd[len - 1] != '#')
        return false;
    const char *b = cmd + 1;  // after ':'
    const size_t n = len - 1;
    static const char *const kReads[] = {"G", "XU", "XG", "XCN#", "XCL", "XCG", "XCA", "XCD", "XCI", "XKR#", "XKP", "FB#", "Fp#", "D#"};
    for (const char *r : kReads)
    {
        const size_t k = std::strlen(r);
        if (r[k - 1] == '#' ? equals(b, n, r) : starts(b, n, r))
            return true;
    }
    return false;
}

bool stopOnly(const char *uri, const char *body, size_t n)
{
    if (!uri || !body)
        return false;
    if (!pathIs(uri, "/api/guide") && !pathIs(uri, "/api/cam/solve") && !pathIs(uri, "/api/focus/auto") &&
        !pathIs(uri, "/api/focus"))
        return false;
    static const char kStop[] = "{\"stop\":true}";
    size_t j = 0;
    for (size_t i = 0; i < n; ++i)
    {
        const char c = body[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
            continue;
        if (j >= sizeof(kStop) - 1 || c != kStop[j])
            return false;
        ++j;
    }
    return j == sizeof(kStop) - 1;
}

bool openPost(const char *uri)
{
    if (!uri)
        return false;
    if (pathIs(uri, "/api/prime") || pathIs(uri, "/api/stop"))
        return true;
    // net/Update: a query is the signed file upload, none a JSON command (GitHub install, channel): control.
    return std::strncmp(uri, "/api/update?", 12) == 0 && uri[12] != '\0';
}

Kind stelKind(const char *cmd, size_t len)
{
    if (len < 3 || cmd[0] != ':' || isStop(cmd, len))
        return Kind::None;
    if (equals(cmd, len, ":MS#"))
        return Kind::Goto;
    if (equals(cmd, len, ":CM#") || starts(cmd, len, ":SY"))
        return Kind::Sync;
    if (starts(cmd, len, ":Mg") || starts(cmd, len, ":MG"))
        return Kind::None;  // guide pulses (a guider on :4030): never a prompt per pulse
    if (!isMotion(cmd, len))
        return Kind::None;
    if (equals(cmd, len, ":hF#") || equals(cmd, len, ":hP#") || starts(cmd, len, ":MAA"))
        return Kind::Home;
    if (starts(cmd, len, ":MT"))
        return Kind::Track;
    if (cmd[1] == 'F' || starts(cmd, len, ":MXf") || starts(cmd, len, ":XCM3"))
        return Kind::Focus;
    return Kind::Move;
}

const char *kindName(Kind k)
{
    switch (k)
    {
        case Kind::Goto: return "goto";
        case Kind::Sync: return "sync";
        case Kind::Move: return "move";
        case Kind::Home: return "home";
        case Kind::Track: return "track";
        case Kind::Focus: return "focus";
        default: return "";
    }
}

bool State::load(const uint8_t *b, size_t n)
{
    id_[0] = '\0';
    if (!b || n != kBlob || b[0] != kBlobVersion || !idOk(reinterpret_cast<const char *>(b + 1), kIdLen))
        return false;
    std::memcpy(id_, b + 1, kIdLen);
    id_[kIdLen] = '\0';
    return true;
}

size_t State::save(uint8_t *out, size_t cap) const
{
    if (!has() || cap < kBlob)
        return 0;
    out[0] = kBlobVersion;
    std::memcpy(out + 1, id_, kIdLen);
    return kBlob;
}

bool State::isPrime(const char *id) const
{
    return has() && sameId(id, id_);
}

void State::handTo(const char *id, uint32_t now)
{
    std::memcpy(id_, id, kIdLen);
    id_[kIdLen] = '\0';
    req_[0]     = '\0';
    lease_.end();
    // The old prime's sockets no longer count; the new one's are reported from the next pass. Until then it counts as
    // live (a reconnect gap), so a third phone's take right after cannot hand over at once.
    liveNow_  = false;
    everLive_ = true;
    liveMs_   = now;
    ++gen_;
    ++handovers_;
    ++changes_;
}

bool State::claim(const char *id)
{
    if (has() || !id || !idOk(id, std::strlen(id)))
        return false;
    std::memcpy(id_, id, kIdLen);
    id_[kIdLen] = '\0';
    ++gen_;
    ++handovers_;  // the clients that controlled while none was stored are watchers now
    ++changes_;
    return true;
}

void State::clear()
{
    if (!has() && !pending())
        return;
    id_[0] = req_[0] = '\0';
    lease_.end();
    everLive_ = liveNow_ = false;
    ++gen_;
    ++changes_;
}

void State::primeLive(bool open, uint32_t now)
{
    if (open)
    {
        liveNow_  = true;  // no changes_ bump: the role is the same; the push body carries "live"
        everLive_ = true;
        liveMs_   = now;
    }
    else if (liveNow_)
    {
        liveNow_ = false;
        liveMs_  = now;  // the gap counts from the close
    }
}

bool State::live(uint32_t now) const
{
    return liveNow_ || (everLive_ && static_cast<int32_t>(now - liveMs_) < static_cast<int32_t>(kGapMs));
}

Take State::take(const char *id, uint32_t now)
{
    if (!id || !idOk(id, std::strlen(id)))
        return Take::Bad;
    if (control(id))
        return Take::Control;
    if (pending())
        return idEq(id, req_) ? Take::Pending : Take::Busy;
    if (!live(now))
    {
        handTo(id, now);  // P17: no socket to show the prompt on
        return Take::Handed;
    }
    std::memcpy(req_, id, kIdLen);
    req_[kIdLen] = '\0';
    reqMs_       = now;
    lease_.start(true, now);
    ++changes_;
    return Take::Pending;
}

bool State::keep(const char *id)
{
    if (!pending() || !isPrime(id))
        return false;
    req_[0] = '\0';
    lease_.end();
    ++changes_;
    return true;
}

bool State::give(const char *id, uint32_t now)
{
    if (!pending() || !isPrime(id))
        return false;
    char to[kIdLen + 1];
    std::memcpy(to, req_, sizeof(to));
    handTo(to, now);
    return true;
}

bool State::cancel(const char *id)
{
    if (!pending() || !sameId(id, req_))
        return false;
    req_[0] = '\0';
    lease_.end();
    ++changes_;
    return true;
}

void State::renew(const char *id, uint32_t now)
{
    if (pending() && sameId(id, req_))
        lease_.renew(now);
}

bool State::tick(uint32_t now)
{
    if (!pending())
        return false;
    if (lease_.expired(now, kLeaseMs))
    {
        req_[0] = '\0';  // the requester left: never hand control to a phone that is gone
        lease_.end();
        ++changes_;
        return false;
    }
    if (!live(now) || static_cast<int32_t>(now - reqMs_) >= static_cast<int32_t>(kAskMs))
    {
        char to[kIdLen + 1];
        std::memcpy(to, req_, sizeof(to));
        handTo(to, now);
        return true;
    }
    return false;
}

uint32_t State::left(uint32_t now) const
{
    if (!pending())
        return 0;
    const int32_t gone = static_cast<int32_t>(now - reqMs_);
    if (gone >= static_cast<int32_t>(kAskMs))
        return 0;
    const uint32_t ms = kAskMs - static_cast<uint32_t>(gone < 0 ? 0 : gone);
    return (ms + 999) / 1000;
}

void State::stellarium(Kind k, uint32_t now)
{
    if (k == Kind::None)
        return;
    stel_   = k;
    stelMs_ = now;
    ++stelN_;  // no changes_ bump: nobody's role changed, the push body carries it (no GET refetch per move)
}

size_t State::common(uint32_t now, char *out, size_t cap) const
{
    char stel[48] = "null";
    if (stel_ != Kind::None && static_cast<int32_t>(now - stelMs_) < static_cast<int32_t>(kStelMs))
        std::snprintf(stel, sizeof(stel), "{\"n\":%lu,\"k\":\"%s\"}", static_cast<unsigned long>(stelN_), kindName(stel_));
    const int w = std::snprintf(out, cap, "\"has\":%s,\"live\":%s,\"take\":%lu,\"stel\":%s", has() ? "true" : "false",
                                live(now) ? "true" : "false", static_cast<unsigned long>(left(now)), stel);
    return w > 0 && static_cast<size_t>(w) < cap ? static_cast<size_t>(w) : 0;
}

size_t State::getBody(const char *id, uint32_t now, char *out, size_t cap) const
{
    char mid[128];
    if (!common(now, mid, sizeof(mid)))
        return 0;
    const bool mine = pending() && sameId(id, req_);
    const int w     = std::snprintf(out, cap, "{\"role\":\"%s\",\"mine\":%s,%s}", control(id) ? "prime" : "watch",
                                    mine ? "true" : "false", mid);
    return w > 0 && static_cast<size_t>(w) < cap ? static_cast<size_t>(w) : 0;
}

size_t State::pushBody(uint32_t now, char *out, size_t cap) const
{
    char mid[128];
    if (!common(now, mid, sizeof(mid)))
        return 0;
    const int w = std::snprintf(out, cap, "{\"n\":%lu,%s}", static_cast<unsigned long>(changes_), mid);
    return w > 0 && static_cast<size_t>(w) < cap ? static_cast<size_t>(w) : 0;
}
}  // namespace iris::prime
