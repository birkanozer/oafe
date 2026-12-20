// core/ builds in every env; oafe_pointing is linked by the OAFE envs and native only (platformio.ini lib_deps).
#if __has_include("oafe_pointing.hpp")

    #include "PointingState.hpp"
    #include "CoordinateMath.hpp"

    #include <math.h>

namespace core
{
bool PointingState::stage(int term, long arcsec)
{
    if (term < 0 || term >= oafe_pointing::kTerms || arcsec > oafe_pointing::kMaxTermArcsec || arcsec < -oafe_pointing::kMaxTermArcsec)
        return false;
    _staged.v[term] = static_cast<float>(arcsec);
    return true;
}

bool PointingState::activate(uint16_t epoch, uint8_t sides)
{
    const bool ok = epoch == _epoch && sides >= 1 && sides <= 3;
    if (ok)
    {
        _terms = _staged;
        _sides = sides;
        _on    = true;
    }
    _staged = {};
    return ok;
}

void PointingState::clear()
{
    _on    = false;
    _sides = 0;
    _terms = _staged = {};
}

void PointingState::geometryChanged()
{
    ++_epoch;
    clear();
}

int PointingState::gotoTarget(
    float lstHours, float homeRaHours, float limL, float limR, float physHours, float &raHours, float &decDeg) const
{
    const int solution = gotoSolution(wrapHours12(raHours - homeRaHours), limL, limR);
    if (!_on)
        return solution;
    // The raw position on a side: the model's on a side the fit covered, the sky target on the other.
    float ra = 0.0f, dec = 0.0f;
    auto raw = [&](bool flip) {
        ra  = raHours * 15.0f;
        dec = decDeg;
        if (covers(flip))
            oafe_pointing::rawFromSky(_terms, lstHours * 15.0f, raHours * 15.0f, decDeg, flip ? -1 : 1, ra, dec);
    };
    // A raw position fits the home side within the flip limits, a flip side within the ring (12 h - delta at most
    // physHours from home, core::gotoFlipLimit).
    auto fits = [&](bool flip) {
        const float d = wrapHours12(ra / 15.0f - homeRaHours);
        return flip ? fabsf(d) >= 12.0f - physHours : (d >= limL && d <= limR);
    };
    bool flipped = solution != 0;
    raw(flipped);
    if (!fits(flipped))
    {
        // Past that side's limit: the other side, once, if it fits there; else this side stays (its limit may be a flip
        // limit short of the ring end; the ring guard has the last word). Never back and forth.
        const float ra0 = ra, dec0 = dec;
        raw(!flipped);
        if (fits(!flipped))
        {
            flipped = !flipped;
        }
        else
        {
            ra  = ra0;
            dec = dec0;
        }
    }
    raHours = ra / 15.0f;
    decDeg  = dec;
    // The flip that matches the raw delta's sign, as the chain in calculateRAandDECSteppers takes it past a limit.
    return !flipped ? 0 : (wrapHours12(raHours - homeRaHours) >= 0.0f ? 1 : 2);
}

void PointingState::reading(float lstHours, bool flipped, float &raHours, float &decDeg) const
{
    if (!_on || !covers(flipped))
        return;
    float ra = 0.0f, dec = 0.0f;
    oafe_pointing::skyFromRaw(_terms, lstHours * 15.0f, raHours * 15.0f, decDeg, flipped ? -1 : 1, ra, dec);
    raHours = ra / 15.0f;
    decDeg  = dec;
}

}  // namespace core

#endif
