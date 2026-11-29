#pragma once

#include "core/WifiPolicy.hpp"

// Arduino WiFi glue for WifiPolicy: station + access point, credentials in NVS namespace cfg::kNvsNamespace, mDNS name
// cfg::kMdnsHost (BridgeConfig.hpp).
namespace bridge::wifi
{
// All of these run in the Arduino loop task only (they share state with loop()); other tasks hand requests over.
void begin();                                       // load NVS; call once from setup()
void loop(OwnWifi ownWifi);                         // call every pass; applies the policy's actions and stored changes
bool setCreds(const char *ssid, const char *pass);  // stores to NVS, applies cfg::kWifiApplyDelayMs later; false (nothing stored) when invalid
bool setApPass(const char *pass);                   // same; a running access point restarts with it (joined phones rejoin)
bool defaultApPass();                               // the stored access point password is still the public default
uint32_t staIp();                                   // station IP while joined, else 0
uint32_t apIp();                                    // access point IP while it runs, else 0
NetState state();                                   // mode, clients, rssi, ipv4 and ssid of whatever link is the current mode
}  // namespace bridge::wifi
