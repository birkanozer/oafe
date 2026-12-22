#pragma once

#include <cstdint>

// When a TLS operation on a socket (net/Tls) gives up waiting, and when it stops even though the socket has bytes or
// room: mbedTLS drops warning alerts, refused renegotiations and empty records inside one call without counting them, so
// a client that never lets the socket run empty would keep that call from ever returning.
namespace iris
{
struct IoLimit
{
    uint32_t until   = 0;  // the operation's deadline, for all its reads and writes together
    uint32_t stallMs = 0;  // the longest wait for any progress
    uint32_t graceMs = 0;  // past the deadline what is there (or fits) without waiting is still taken for this long

    // Asked before every read and write: false ends the call, as a wait that ran out does.
    bool open(uint32_t now) const { return static_cast<int32_t>(now - until) <= static_cast<int32_t>(graceMs); }
    // How long to wait for a socket that has stalled since t0; 0: time is up.
    uint32_t waitMs(uint32_t now, uint32_t t0) const
    {
        const int32_t total = static_cast<int32_t>(until - now);
        const int32_t stall = static_cast<int32_t>(stallMs - (now - t0));
        const int32_t left  = total < stall ? total : stall;
        return left > 0 ? static_cast<uint32_t>(left) : 0;
    }
};
}  // namespace iris
