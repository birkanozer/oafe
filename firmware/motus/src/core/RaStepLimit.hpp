#pragma once

#include <cstdint>

namespace core {

// An RA step move (:MXr, the LCD's Adjust page) against the RA limits: the target must lie between the two RA stepper
// positions of the ring ends (Mount::raStepMoveAllowed), or the move must head back inside from beyond one of them, so
// a mount past a limit can always be brought back. base: where the move starts
// (Mount::stepMoveBase), endA/endB: the two ends in either order.
inline bool raStepMoveAllowed(long base, long steps, long endA, long endB)
{
    const int64_t lo = endA < endB ? endA : endB, hi = endA < endB ? endB : endA;
    const int64_t target = static_cast<int64_t>(base) + steps;
    if (target >= lo && target <= hi)
        return true;
    return (target > hi && steps < 0) || (target < lo && steps > 0);
}

// The order for an RA step move: end a manual slew first (:XSM1# + :XSX runs RA with runSpeed(), its target is stale and
// a client's arbiter forgets the slew's owner at :MXr whatever the reply), then read where the move starts, then check.
// So a refused move still ends the manual slew, as an accepted one does. A provides endManual(), base() and
// ends(long &east, long &west) (Mount::raStepMoveAllowed).
template <class A>
bool raStepMoveAllowedNow(A &axis, long steps)
{
    axis.endManual();
    long east = 0, west = 0;
    axis.ends(east, west);
    return raStepMoveAllowed(axis.base(), steps, east, west);
}

}  // namespace core
