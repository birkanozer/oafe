#pragma once

#include <cstdint>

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
    uint32_t staIp;    // 0 = station not joined
    uint32_t apIp;     // 0 = access point not up
};

void publish(const View &v);  // loop task
View read();                  // any task

// Arbiter::quiet() as last seen by the loop (no client command, no recent motion): gates updates and their reboot.
void setMountQuiet(bool quiet);  // loop task, every pass
bool mountQuiet();               // any task
}  // namespace bridge::netview
