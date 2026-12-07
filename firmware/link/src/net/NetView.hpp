#pragma once

#include <cstddef>
#include <cstdint>

#include "BridgeConfig.hpp"
#include "core/Nights.hpp"
#include "core/Push.hpp"
#include "core/WifiPolicy.hpp"
#include "core/XnPoller.hpp"

// What the HTTP server task may know about the network: a copy the loop task publishes, so the server never touches
// the WiFi glue or its policy (loop-only state).
namespace bridge::netview
{
struct View
{
    Mode mode;
    uint32_t ip;       // address of the current mode's link (NetState::ipv4)
    char ssid[33];
    bool defaultPass;  // the access point password is still the public default
    bool defaultPassIgnored;  // its banner was dismissed (the page keeps the hint on Settings > Network)
    uint32_t staIp;    // 0 = station not joined
    char sta[33];      // joined hotspot SSID, "" when not joined (ssid above is OAFE-Link in On mode)
    uint32_t apIp;     // 0 = access point not up
    int8_t staRssi;    // station signal (dBm) while joined, else 0
    JoinPhase join;    // station join cycle: idle, scanning, joining
};

// An IPv4 address as lwIP keeps it (first octet in the low byte) in dotted text, "0.0.0.0" for 0; cap >= 16.
void dotted(uint32_t ip, char *out, size_t cap);

void publish(const View &v);  // loop task
View read();                  // any task

// The saved hotspot names, in list order (GET /api/wifi); never the passwords.
struct Nets
{
    uint8_t count;
    char ssid[cfg::kMaxSavedNets][33];
};
void publishNets(const Nets &n);  // loop task, whenever the list changes
Nets readNets();                  // any task

// Arbiter::quiet() as last seen by the loop (no client command, no recent motion): gates updates and their reboot.
void setMountQuiet(bool quiet);  // loop task, every pass
bool mountQuiet();               // any task
// The mount moves (a motion command in the last 5 s, the Robin's :XU moving state, or one of the bridge's own runs);
// unlike mountQuiet() a client's status polls do not count. Gates the catalog build.
void setMountMoving(bool moving);  // loop task, every pass
bool mountMoving();                // any task

// The Link's own last :XU#, :GR#, :GD# replies as they came ('#' included), for the mnt push (core/Push mntBody).
// xuMs: millis() of that :XU# reply, 0 while there is none.
struct Mount
{
    char xu[push::kMntXu + 1];
    char ra[push::kMntPos + 1];
    char dec[push::kMntPos + 1];
    uint32_t xuMs;
};
void publishMount(const Mount &m);  // loop task, at each of those replies
Mount readMount();                  // any task

// The site longitude from the Drive's :Gg# (core/Nights Site), for the night a session or shot is filed under.
void publishSite(const nights::Site &s);  // loop task, at each :Gg# answer
nights::Site readSite();                  // any task
}  // namespace bridge::netview
