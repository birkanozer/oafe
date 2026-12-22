#include "core/FocusLink.hpp"

#include <stdio.h>

namespace core {

void FocusLink::report(int32_t pos, bool moving, uint32_t nowMs)
{
    if (!fresh(nowMs))
        dropOrders();  // queued before a stale gap: they would run much later
    else if (_stop && _stopSent >= 2 && !moving)
        _stop = false;  // at rest after at least two replies with S: delivered
    _seen = true;
    _atMs = nowMs;
    _pos = pos;
    _moving = moving;
}

bool FocusLink::fresh(uint32_t nowMs) const
{
    return _seen && static_cast<int32_t>(nowMs - _atMs) < static_cast<int32_t>(kStaleMs);
}

void FocusLink::pushMove(int32_t steps, uint32_t nowMs)
{
    if (!fresh(nowMs))
        return;
    const int64_t m = static_cast<int64_t>(_move) + steps;
    _move = static_cast<int32_t>(m > kMaxMove ? kMaxMove : (m < -kMaxMove ? -kMaxMove : m));
}

void FocusLink::pushZero(uint32_t nowMs)
{
    if (fresh(nowMs))
        _zero = true;
}

void FocusLink::pushStop(uint32_t nowMs)
{
    if (!fresh(nowMs))
        return;
    _stop = true;
    _stopAtMs = nowMs;
    _stopSent = 0;
    _move = 0;
}

void FocusLink::take(char *out, size_t cap, uint32_t nowMs)
{
    if (cap < 12)
    {
        if (cap)
            out[0] = '\0';
        return;
    }
    if (_stop && static_cast<int32_t>(nowMs - _stopAtMs) >= static_cast<int32_t>(kStopMs))
        dropOrders();  // never confirmed: a late stop, and what waited for it, must not run
    if (_stop)
    {
        snprintf(out, cap, "S0");  // zero and moves wait until the stop is confirmed
        if (_stopSent < 255)
            ++_stopSent;
        return;
    }
    snprintf(out, cap, "%s%ld", _zero ? "Z" : "", static_cast<long>(_move));
    if (_move != 0)
        _moving = true;  // moving from now: an LCD click stops it before the next report confirms it
    _zero = false;
    _move = 0;
}

}  // namespace core
