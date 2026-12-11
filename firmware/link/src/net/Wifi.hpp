#pragma once

#include "core/SavedNets.hpp"
#include "core/WifiPolicy.hpp"

// Arduino WiFi glue for WifiPolicy and JoinCycle: station + access point, the saved hotspots (one NVS blob) and the
// access point password in NVS namespace cfg::kNvsNamespace, mDNS name cfg::kMdnsHost (BridgeConfig.hpp).
namespace bridge::wifi
{
// All of these run in the Arduino loop task only (they share state with loop()); other tasks hand requests over.
void begin();  // load NVS (migrating the single hotspot of earlier versions); call once from setup()
// Call every pass; applies the policy's and the join cycle's actions and stored changes. quiet: no client command, no
// motion (the Drive's :XU# state too), no Link run or focus move (scans and joins wait for it); moving: the mount (the
// Drive's state, the Link's runs) or the focus moves (aborts a running scan); apClients: phones on the own access point
// (while it runs, nothing scans or joins then and a running scan or join is aborted: JoinCycle auto-join; not so for Own
// WiFi Auto's fallback access point, see JoinCycle). work: an imaging session, file download, controller update, catalog
// build or Link update runs: under Auto's access point with phones on it a scan or join starts only without it and one
// running ends when it starts; Auto drops its access point only while quiet and without it.
void loop(OwnWifi ownWifi, bool ownKnown, bool quiet, bool moving, bool apClients, bool work);
// Saved hotspot list edits (SavedNets rules): stored to NVS first (Store when that fails, nothing changed), the list
// and netview::readNets() change at once, the radio follows cfg::kWifiApplyDelayMs later.
NetEdit putNet(const char *ssid, const char *pass);
NetEdit removeNet(const char *ssid);
NetEdit upNet(const char *ssid);
bool setApPass(const char *pass);  // stores to NVS, applies cfg::kWifiApplyDelayMs later; a running access point restarts with it
bool defaultApPass();              // the stored access point password is still the public default
bool ignoreDefaultPass();          // dismiss the banner for it (NVS, so every phone): setApPass() clears it
bool defaultPassIgnored();         // the banner was dismissed and the password was not set since
uint32_t staIp();                  // station IP while joined, else 0
const char *staSsid();             // the joined hotspot's SSID (also in On mode beside the access point), else ""
int8_t staRssi();                  // station signal (dBm) while joined, else 0
uint8_t channel();                 // the radio's primary channel (the access point follows the station), 0 when it cannot say
const char *powerSave();           // the driver's power-save mode now: "none", "min", "max" (esp_wifi_get_ps), "?" when it cannot say
JoinPhase joinPhase();             // what the join cycle does now (Idle while the station is off)
uint32_t apIp();                   // access point IP while it runs, else 0
NetState state();                  // mode, clients, rssi, ipv4 and ssid of whatever link is the current mode
}  // namespace bridge::wifi
