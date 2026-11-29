#pragma once

#include <cstdint>

#include "BridgeConfig.hpp"
#include "core/XnPoller.hpp"

// WiFi policy (docs/architecture.md section 6): Off = phone hotspot only, retried forever; On = own access point always;
// Auto = hotspot first, own access point after 20 s without one, then it stays up until the next boot.
namespace bridge
{
struct WifiInputs
{
    bool haveCreds;
    bool staConnected;
    OwnWifi ownWifi;
    uint32_t nowMs;
};

enum class WifiAction : uint8_t { None, StartSta, StartAp, StopAp };

constexpr const char *kDefaultApSsid = cfg::kApSsid;
constexpr const char *kDefaultApPass = cfg::kApPassDefault;
constexpr uint32_t kStaTimeoutMs     = cfg::kStaTimeoutMs;

bool validApPass(const char *pass);                      // WPA2: 8..63 printable ASCII chars (0x20..0x7E)
bool validStaCreds(const char *ssid, const char *pass);  // ssid 1..32 chars; pass empty (open hotspot) or 8..63

class WifiPolicy
{
  public:
    // One action per call; the caller applies it and calls again, so a state change can take two calls.
    WifiAction step(const WifiInputs &in);
    // OwnWifi while the AP is up, else Hotspot when joined, Connecting while trying, Off when nothing runs.
    Mode mode() const;

  private:
    bool started_      = false;
    bool staOn_        = false;
    bool apOn_         = false;
    bool staConnected_ = false;
    OwnWifi own_       = OwnWifi::On;  // the firmware default, assumed until the first :XNG# answer
    uint32_t sinceMs_  = 0;  // STA start, last time connected, or last Own WiFi change: the 20 s count from here
};
}  // namespace bridge
