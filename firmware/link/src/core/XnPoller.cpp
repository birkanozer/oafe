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
size_t buildXnn(const char *ssid, char *out, size_t cap)
{
    size_t len = 0;
    while (ssid != nullptr && len < kSsidMax && ssid[len] != '\0')
    {
        ++len;
    }
    if (cap < 4 + len + 2)
    {
        return 0;
    }
    std::memcpy(out, ":XNN", 4);
    for (size_t i = 0; i < len; ++i)
    {
        const unsigned char c = static_cast<unsigned char>(ssid[i]);
        out[4 + i]            = (c >= 0x20 && c <= 0x7E && c != '#') ? static_cast<char>(c) : '?';
    }
    out[4 + len] = '#';
    out[5 + len] = '\0';
    return 5 + len;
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
