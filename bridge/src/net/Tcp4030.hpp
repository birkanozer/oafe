#pragma once

#include <cstddef>

#include "core/Arbiter.hpp"

// Raw LX200 over TCP (Stellarium and other planetarium apps) on cfg::kLx200TcpPort. Client ids
// 1 + cfg::kMaxWsClients .. cfg::kMaxWsClients + cfg::kMaxTcpClients. Loop task only: nothing here crosses tasks.
namespace bridge::tcp4030
{
bool begin();                                   // opens the listener; false if the socket could not be set up
void poll(Arbiter &arbiter);                    // every pass: accepts, reads into the arbiter, finishes closes
bool reply(ClientId c, const char *p, size_t n);  // from ClientSink::reply; false: send failed, call Arbiter::kicked
void kick(ClientId c);                          // from ClientSink::kick: closed now, never fed again
bool owns(ClientId c);                          // c is one of this transport's ids
}  // namespace bridge::tcp4030
