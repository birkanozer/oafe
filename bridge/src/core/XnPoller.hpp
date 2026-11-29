#pragma once

#include <cstddef>
#include <cstdint>

// The bridge's own `:XN` polls to the Robin (docs/architecture.md section 6). Builders return the command length,
// or 0 when `cap` is too small; nothing partial is promised in that case.
namespace bridge
{
enum class Mode : uint8_t { Off = 0, Hotspot = 1, OwnWifi = 2, Connecting = 3 };
enum class OwnWifi : uint8_t { Auto = 0, On = 1, Off = 2 };

// ipv4 is Arduino's IPAddress as uint32_t: first octet in the lowest byte (192.168.4.1 -> 0x0104A8C0).
struct NetState
{
    Mode mode;
    uint8_t clients;
    int8_t rssi;
    uint32_t ipv4;
    char ssid[33];
};

size_t buildXnm(const NetState &s, char *out, size_t cap);  // ":XNM2,1,0#"
size_t buildXni(uint32_t ip, char *out, size_t cap);        // ":XNI192.168.4.1#"
size_t buildXnn(const char *ssid, char *out, size_t cap);   // ":XNN<ssid>#", at most 20 chars, bytes outside 0x20..0x7E and '#' become '?'
bool parseXng(const char *reply, size_t n, OwnWifi &out);   // "0#" "1#" "2#"

// One command slot every 250 ms, rotating M, I, N, G: M and G every second, I and N only when changed or every 10 s.
class XnPoller
{
  public:
    // Writes the due command to `out` and returns its length, or 0 when nothing is due.
    size_t next(const NetState &s, uint32_t nowMs, char *out, size_t cap);

  private:
    bool started_   = false;
    uint8_t slot_   = 0;  // 0 M, 1 I, 2 N, 3 G
    uint32_t tickMs_ = 0;
    bool sentI_     = false;
    bool sentN_     = false;
    uint32_t lastIpMs_  = 0;
    uint32_t lastSsidMs_ = 0;
    uint32_t lastIp_    = 0;
    char lastSsid_[33]  = {};
};
}  // namespace bridge
