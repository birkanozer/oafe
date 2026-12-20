#pragma once

// OAFE (m25, plans/archive/m25-pointing-model/design.md "The Drive"). The pointing model the Link fitted: its terms are staged
// one by one (:XPT) and become the model only by :XPA carrying the current geometry epoch; every geometry change
// (Sync, Set home, an AZ/ALT move, ...) bumps the epoch and drops the model. RAM only, no model at boot. The two uses of
// oafe_pointing on the Drive: a GoTo's raw target (gotoTarget) and a reading's sky position (reading).
// Angles: RA and LST in hours, DEC celestial degrees; side from the DEC counter's sign (home side >= 0, both hemispheres).

#include <stdint.h>

// The STM32 core's pinmap.h defines NP (no peripheral) as 0U, which would rename oafe_pointing's Term NP here.
#pragma push_macro("NP")
#undef NP
#include "oafe_pointing.hpp"
#pragma pop_macro("NP")

namespace core
{
class PointingState
{
  public:
    bool stage(int term, long arcsec);  // :XPT: false (nothing staged) for no such term or |arcsec| over kMaxTermArcsec
    // :XPA: the staged terms become the model if epoch is current; staging clears either way. sides: the pier sides the
    // fit's points cover, bit 0 the home side (+1), bit 1 flipped (-1), 1..3: on the other side the model is the identity
    // (CH, NP and ID change sign there, so one side's fit can be tens of arcminutes off on the other).
    bool activate(uint16_t epoch, uint8_t sides);
    void clear();            // :XPC: no model, no staging; the epoch stays
    void geometryChanged();  // epoch + 1 (wraps), no model, no staging
    bool on() const
    {
        return _on;
    }
    uint16_t epoch() const
    {
        return _epoch;
    }
    const oafe_pointing::Terms &terms() const
    {
        return _terms;
    }
    uint8_t sides() const
    {
        return _sides;
    }
    bool covers(bool flipped) const  // the model applies on this side
    {
        return _on && (_sides & (flipped ? 2u : 1u));
    }

    // GoTo: replaces a sky target (raHours 0..24, decDeg) with the raw one for the side the GoTo takes and returns that
    // side's flip solution (core::gotoSolution's values), homeRaHours = the tracked home (zero RA + tracked hours), limL/R
    // the flip limits, physHours the RA ring end. The side is picked from the target, then switched once if the raw
    // position passes that side's limit (the home side: limL/limR; a flip side: the ring end) and fits the other side's,
    // never back. Off, or a side the model does not cover: the target is the raw position on it.
    int gotoTarget(float lstHours, float homeRaHours, float limL, float limR, float physHours, float &raHours, float &decDeg) const;
    // Reading: a raw position (the mount's counters) becomes the sky position it points at. Off or not covered: unchanged.
    void reading(float lstHours, bool flipped, float &raHours, float &decDeg) const;

  private:
    oafe_pointing::Terms _terms {}, _staged {};
    uint16_t _epoch = 0;
    uint8_t _sides  = 0;
    bool _on        = false;
};

}  // namespace core
