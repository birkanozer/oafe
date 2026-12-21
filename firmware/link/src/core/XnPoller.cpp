#include "core/XnPoller.hpp"

#include "BridgeConfig.hpp"

#include <cstdio>
#include <cstring>

namespace bridge
{
namespace
{
constexpr uint32_t kSlotMs    = cfg::kXnPollPeriodMs / 4;  // four polls (M, I, N, G) per period
constexpr uint32_t kRefreshMs = cfg::kXnRefreshMs;
constexpr size_t kSsidMax     = 20;

size_t finish(int n, size_t cap)
{
    return (n > 0 && static_cast<size_t>(n) < cap) ? static_cast<size_t>(n) : 0;
}
}  // namespace

size_t buildXnm(const NetState &s, char *out, size_t cap)
{
    const unsigned clients = s.clients > 9 ? 9 : s.clients;
    const int rssi         = s.rssi > 0 ? 0 : (s.rssi < -127 ? -127 : s.rssi);
    return finish(std::snprintf(out, cap, ":XNM%u,%u,%d#", static_cast<unsigned>(s.mode), clients, rssi), cap);
}

size_t buildXni(uint32_t ip, char *out, size_t cap)
{
    return finish(std::snprintf(out, cap, ":XNI%u.%u.%u.%u#", static_cast<unsigned>(ip & 0xFF), static_cast<unsigned>((ip >> 8) & 0xFF),
                                static_cast<unsigned>((ip >> 16) & 0xFF), static_cast<unsigned>(ip >> 24)),
                  cap);
}

// Trust boundary: the Robin's serial reader drops control bytes, treats 0x06 as ACK and ends a command at '#'.
// Writes head, then the name cut to kSsidMax with those bytes as '?', then '#'.
size_t withSsid(const char *head, size_t h, const char *ssid, char *out, size_t cap)
{
    size_t len = 0;
    while (ssid != nullptr && len < kSsidMax && ssid[len] != '\0')
    {
        ++len;
    }
    if (cap < h + len + 2)
    {
        return 0;
    }
    std::memcpy(out, head, h);
    for (size_t i = 0; i < len; ++i)
    {
        const unsigned char c = static_cast<unsigned char>(ssid[i]);
        out[h + i]            = (c >= 0x20 && c <= 0x7E && c != '#') ? static_cast<char>(c) : '?';
    }
    out[h + len]     = '#';
    out[h + len + 1] = '\0';
    return h + len + 1;
}

size_t buildXnn(const char *ssid, char *out, size_t cap)
{
    return withSsid(":XNN", 4, ssid, out, cap);
}

uint32_t netsHash(const NetState &s)
{
    uint32_t h  = 2166136261u;
    auto byte   = [&](uint8_t b) { h = (h ^ b) * 16777619u; };
    const uint8_t n = s.saved < cfg::kMaxSavedNets ? s.saved : cfg::kMaxSavedNets;
    byte(n);
    byte(static_cast<uint8_t>(s.joined));
    for (uint8_t i = 0; i < n; ++i)
        for (const char *c = s.savedSsid[i]; *c; ++c)
            byte(static_cast<uint8_t>(*c)), byte(0);  // a separator after every byte keeps "ab","c" from "a","bc"
    return h;
}

unsigned XnPoller::netsTag(const NetState &s)
{
    const uint32_t h = netsHash(s);
    if (!hashed_ || h != hash_)
    {
        tag_    = hashed_ ? (tag_ + 1) % 1000 : tag_;
        hashed_ = true;
        hash_   = h;
    }
    return tag_;
}

size_t buildXns(const NetState &s, unsigned tag, uint8_t index, char *out, size_t cap)
{
    const uint8_t n = s.saved < cfg::kMaxSavedNets ? s.saved : cfg::kMaxSavedNets;
    tag %= 1000;
    if (n == 0)
        return index == 0 ? finish(std::snprintf(out, cap, ":XNS%03u0#", tag), cap) : 0;
    if (index >= n || n > 9)
        return 0;
    char head[16];
    const int h = std::snprintf(head, sizeof head, ":XNS%03u%u%u%u", tag, static_cast<unsigned>(n), static_cast<unsigned>(index),
                                s.joined == index ? 1u : 0u);
    return withSsid(head, static_cast<size_t>(h), s.savedSsid[index], out, cap);
}

size_t buildXnc(uint8_t channel, char *out, size_t cap)
{
    return finish(std::snprintf(out, cap, ":XNC%u#", channel ? 1u : 0u), cap);
}

bool parseXnc(const char *reply, size_t n, NetOrders &out)
{
    if (reply == nullptr || (n != 2 && n != 7) || reply[n - 1] != '#' || (reply[0] != '0' && reply[0] != '1'))
        return false;
    NetOrders o{static_cast<uint8_t>(reply[0] - '0'), -1, -1};
    if (n == 7)
    {
        for (size_t i = 2; i < 6; ++i)
            if (reply[i] < '0' || reply[i] > '9')
                return false;
        if (reply[1] != 'J')
            return false;
        o.join = static_cast<int8_t>(reply[2] - '0');
        o.tag  = static_cast<int16_t>((reply[3] - '0') * 100 + (reply[4] - '0') * 10 + (reply[5] - '0'));
    }
    out = o;
    return true;
}

bool parseXng(const char *reply, size_t n, OwnWifi &out)
{
    if (reply == nullptr || n != 2 || reply[1] != '#' || reply[0] < '0' || reply[0] > '2')
    {
        return false;
    }
    out = static_cast<OwnWifi>(reply[0] - '0');
    return true;
}

size_t buildXnf(int32_t pos, bool moving, char *out, size_t cap)
{
    const long p = pos > 99999999 ? 99999999L : (pos < -99999999 ? -99999999L : static_cast<long>(pos));
    return finish(std::snprintf(out, cap, ":XNF%ld,%d#", p, moving ? 1 : 0), cap);
}

bool parseXnf(const char *reply, size_t n, FocusOrders &out)
{
    if (reply == nullptr || n < 2 || reply[n - 1] != '#')
    {
        return false;
    }
    size_t i      = 0;
    FocusOrders o{false, false, 0};
    if (reply[i] == 'S')
    {
        o.stop = true;
        ++i;
    }
    if (reply[i] == 'Z')
    {
        o.zero = true;
        ++i;
    }
    const bool neg = reply[i] == '-';
    if (neg)
    {
        ++i;
    }
    const size_t digits = n - 1 - i;
    if (digits == 0 || digits > 8)
    {
        return false;
    }
    int32_t v = 0;
    for (; i < n - 1; ++i)
    {
        if (reply[i] < '0' || reply[i] > '9')
        {
            return false;
        }
        v = v * 10 + (reply[i] - '0');
    }
    o.move = neg ? -v : v;
    out    = o;
    return true;
}

size_t XnPoller::nextFocus(int32_t pos, bool moving, uint32_t nowMs, char *out, size_t cap)
{
    // Fast also while the last report differs (the stop's m=0 goes out at the fast period, the LCD leaves "moving").
    const bool busy     = moving || moving != fMoving_ || (fOrder_ && nowMs - fOrderMs_ < cfg::kXnFocusBusyMs);
    const uint32_t wait = fBackoff_ ? cfg::kXnFocusBackoffMs : busy ? cfg::kXnFocusPollMs : cfg::kXnFocusIdleMs;
    if (fStarted_ && nowMs - fMs_ < wait)
    {
        return 0;
    }
    fStarted_ = true;
    fMs_      = nowMs;
    fBackoff_ = false;
    fMoving_  = moving;
    return buildXnf(pos, moving, out, cap);
}

void XnPoller::focusUnanswered(uint32_t nowMs)
{
    if (++fMisses_ < cfg::kXnFocusMisses)
        return;
    fMisses_  = 0;
    fStarted_ = true;
    fMs_      = nowMs;
    fBackoff_ = true;
}

size_t XnPoller::next(const NetState &s, uint32_t nowMs, char *out, size_t cap)
{
    if (started_ && nowMs - tickMs_ < kSlotMs)
    {
        return 0;
    }
    started_ = true;
    tickMs_  = nowMs;
    const uint8_t slot = slot_;
    slot_              = (slot_ + 1) & 3;  // a skipped or failed slot is not retried before the next cycle

    switch (slot)
    {
        case 0:
            return buildXnm(s, out, cap);
        case 1:
            if (sentI_ && s.ipv4 == lastIp_ && nowMs - lastIpMs_ < kRefreshMs)
            {
                return 0;
            }
            if (const size_t n = buildXni(s.ipv4, out, cap))
            {
                sentI_    = true;
                lastIp_   = s.ipv4;
                lastIpMs_ = nowMs;
                return n;
            }
            return 0;
        case 2:
            if (sentN_ && std::strncmp(s.ssid, lastSsid_, sizeof(lastSsid_) - 1) == 0 && nowMs - lastSsidMs_ < kRefreshMs)
            {
                return 0;
            }
            if (const size_t n = buildXnn(s.ssid, out, cap))
            {
                sentN_ = true;
                std::strncpy(lastSsid_, s.ssid, sizeof(lastSsid_) - 1);
                lastSsid_[sizeof(lastSsid_) - 1] = '\0';
                lastSsidMs_                      = nowMs;
                return n;
            }
            return 0;
        default:
            return finish(std::snprintf(out, cap, ":XNG#"), cap);
    }
}
size_t XnPoller::nextNets(const NetState &s, uint32_t nowMs, char *out, size_t cap)
{
    if (driveTag_ == kNoNetsField)
        return 0;
    if (!cStarted_ || nowMs - cMs_ >= cfg::kXnPollPeriodMs)
    {
        const size_t n = buildXnc(s.channel, out, cap);
        if (n)
        {
            cStarted_ = true;
            cMs_      = nowMs;
            cSent_    = s.channel ? 1 : 0;
        }
        return n;
    }
    const unsigned tag = netsTag(s);
    if (driveTag_ == static_cast<int>(tag) || (sStarted_ && nowMs - sMs_ < kSlotMs))
        return 0;
    sStarted_ = true;
    sMs_      = nowMs;
    if (sIdx_ >= s.saved || sIdx_ >= cfg::kMaxSavedNets)
        sIdx_ = 0;
    return buildXns(s, tag, sIdx_++, out, cap);  // resent in turn until the Drive's :XU# shows the list
}

size_t XnPoller::nextUi(uint32_t nowMs, char *out, size_t cap)
{
    static constexpr char kCmd[] = ":XU#";
    if ((!uNow_ && uStarted_ && nowMs - uMs_ < uWait_) || cap < sizeof(kCmd))
        return 0;
    uNow_     = false;
    uStarted_ = true;
    uMs_      = nowMs;
    uWait_    = cfg::kXuPollMs;
    std::memcpy(out, kCmd, sizeof(kCmd));
    return sizeof(kCmd) - 1;
}

void XnPoller::uiAnswered(bool wantPos, uint32_t nowMs)
{
    uMisses_ = 0;
    if (wantPos && (!pStarted_ || nowMs - pMs_ >= cfg::kXuPollMs / 2))
    {
        pStarted_ = true;
        pMs_      = nowMs;
        pNext_    = 1;
    }
}

size_t XnPoller::nextPos(char *out, size_t cap)
{
    if (pNext_ == 0 || cap < 5)
        return 0;
    std::memcpy(out, pNext_ == 1 ? ":GR#" : ":GD#", 5);
    pNext_ = pNext_ == 1 ? 2 : 0;
    return 4;
}

void XnPoller::uiUnanswered(uint32_t nowMs)
{
    if (++uMisses_ < cfg::kXuMisses)
        return;
    uMisses_  = 0;
    uStarted_ = true;
    uMs_      = nowMs;
    uWait_    = cfg::kXuBackoffMs;
}

bool parseXuState(const char *reply, size_t n, uint8_t &state)
{
    // "<state>,<date>,...#": one digit, a comma, and the reply ends with '#'.
    if (reply == nullptr || n < 3 || reply[n - 1] != '#' || reply[0] < '0' || reply[0] > '9' || reply[1] != ',')
        return false;
    state = static_cast<uint8_t>(reply[0] - '0');
    return true;
}

void DriveStops::onXu(int stops, uint32_t qWritten)
{
    const uint32_t fresh = qWritten - q_;
    q_                   = qWritten;
    if (stops < 0 || stops > 255)
    {
        if (bad_)  // a second one in a row: the baseline is gone (an older Drive, or no field any more)
        {
            last_ = -1;
            prev_ = 0;
        }
        else
            prev_ += fresh;  // one garbled reply: nothing compared, so its :Q# may still show in the next one
        bad_ = true;
        return;
    }
    bad_ = false;
    if (last_ < 0)  // the baseline: what came before is in it
    {
        last_ = stops;
        prev_ = fresh;  // a :Q# written just before may still show in the next reply
        return;
    }
    const uint32_t d     = static_cast<uint32_t>((stops - last_) & 0xFF);
    last_                = stops;
    const uint32_t avail = prev_ + fresh;
    const uint32_t ex    = d < avail ? d : avail;
    count_ += d - ex;
    const uint32_t left = avail - ex;
    prev_               = left < fresh ? left : fresh;  // only this reply's :Q# may carry to the next
}

void RobinMotion::onState(uint8_t state, uint32_t nowMs)
{
    moving_ = state == 2 || state == 3 || state == 4 || state == 5;  // Slewing, Jogging, Parking, Homing
    ms_     = nowMs;
}

bool RobinMotion::moving(uint32_t nowMs) const
{
    return moving_ && nowMs - ms_ < cfg::kXuStaleMs;
}
}  // namespace bridge
