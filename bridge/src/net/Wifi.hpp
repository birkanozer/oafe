#pragma once

#include "core/WifiPolicy.hpp"

// Arduino WiFi glue for WifiPolicy: station + access point, credentials in NVS namespace "oae", mDNS name "oae".
namespace bridge::wifi
{
void begin();                                                  // load NVS; call once from setup()
void loop(OwnWifi ownWifi);                                    // call every pass; applies the policy's actions
bool setCreds(const char *ssid, const char *pass);             // false (nothing stored) when validStaCreds fails
bool setApPass(const char *pass);                              // false (nothing stored) when validApPass fails; applies at next AP start
NetState state();                                              // mode, clients, rssi, ipv4 and ssid of whatever link is the current mode
}  // namespace bridge::wifi
