#include "core/WifiPolicy.hpp"

#include <cstring>

namespace bridge
{
bool validApPass(const char *pass)
{
    if (!pass) return false;
    size_t n = std::strlen(pass);
    for (size_t i = 0; i < n; ++i)
    {
        const unsigned char b = static_cast<unsigned char>(pass[i]);
        if (b < 0x20 || b > 0x7E) return false;  // WPA2: printable ASCII only
    }
    return n >= 8 && n <= 63;
}

bool validStaCreds(const char *ssid, const char *pass)
{
    if (!ssid || !pass) return false;
    size_t s = std::strlen(ssid);
    return s >= 1 && s <= 32 && (pass[0] == '\0' || validApPass(pass));
}

WifiAction WifiPolicy::step(const WifiInputs &in)
{
    if (!started_)
    {
        started_ = true;
        own_     = in.ownWifi;
        sinceMs_ = in.nowMs;
    }
    staConnected_ = in.staConnected;
    if (in.ownWifi != own_)
    {
        own_     = in.ownWifi;
        sinceMs_ = in.nowMs;
    }
    if (in.staConnected) sinceMs_ = in.nowMs;

    if (own_ == OwnWifi::Off && apOn_)
    {
        apOn_ = false;
        return WifiAction::StopAp;
    }
    if (in.haveCreds && !staOn_)
    {
        staOn_   = true;
        sinceMs_ = in.nowMs;
        return WifiAction::StartSta;
    }
    bool wantAp = own_ == OwnWifi::On || (own_ == OwnWifi::Auto && (!in.haveCreds || in.nowMs - sinceMs_ >= kStaTimeoutMs));
    if (wantAp && !apOn_)
    {
        apOn_ = true;
        return WifiAction::StartAp;
    }
    return WifiAction::None;
}

Mode WifiPolicy::mode() const
{
    if (apOn_) return Mode::OwnWifi;
    if (!staOn_) return Mode::Off;
    return staConnected_ ? Mode::Hotspot : Mode::Connecting;
}
}  // namespace bridge
