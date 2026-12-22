#pragma once

#include <cstddef>
#include <cstdint>

// The pure half of net/FrontDoor (plans/m32-https/design.md "Connections"): port 80's one answer and how long a TLS
// handshake may take.
namespace iris::door
{
constexpr size_t kHeadMax = 1024;  // port 80: the request head kept; a longer one is answered from its start

// The request head has ended (a blank line).
bool headDone(const char *head, size_t n);

// Port 80's answer to every request, any method: a 302 to https:// on the same host and path when the Host header names
// Iris (core/OriginCheck hostAllowed for port 80), else to `selfIp` (the address the client reached, as IPAddress) at
// "/": the Location is always one of Iris's own names, never an open redirect. A cut or unreadable head gets the second
// form. No Strict-Transport-Security, ever: with it browsers no longer let the user pass the certificate warning.
// Returns the length, 0 when it does not fit.
size_t redirect(const char *head, size_t n, uint32_t staIp, uint32_t apIp, uint32_t selfIp, char *out, size_t cap);

// How long a connection may stay in its handshake. Bytes alone buy no time: only a step of the handshake itself does.
class HandshakeTime
{
  public:
    void start(uint32_t now)
    {
        t0_ = stepMs_ = now;
        state_        = 0;
    }
    // One look at it: `state` the TLS library's own (it only grows, 0 until the ClientHello is taken), `heard` the client
    // has sent something, `crowded` every handshake place is taken (the next client waits in the backlog, so one that
    // stands still goes early). True: too slow, close it.
    bool over(uint32_t now, int state, bool heard, bool crowded);

  private:
    uint32_t t0_ = 0, stepMs_ = 0;
    int state_ = 0;
};
}  // namespace iris::door
