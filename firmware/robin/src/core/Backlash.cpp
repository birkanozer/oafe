#include "core/Backlash.hpp"

namespace core {

void Backlash::setSteps(int32_t n)
{
    if (n < 0)
        n = 0;
    if (_steps == 0)  // off: only the last direction tells the flank
        _slack = _lastDir > 0 ? n : 0;
    else if (_slack == _steps)
        _slack = n;
    else if (_slack > n)
        _slack = n;
    _steps = n;
}

void Backlash::forget()
{
    _known = false;
}

void Backlash::observe(int32_t delta, bool counted)
{
    if (delta == 0)
        return;
    _lastDir = delta > 0 ? 1 : -1;
    if (!_known)
    {
        _known = true;
        _slack = delta > 0 ? _steps : 0;
        return;
    }
    int32_t s = _slack + delta;
    s         = s < 0 ? 0 : (s > _steps ? _steps : s);
    if (counted)
        _debt += s - _slack;
    _slack = s;
}

int32_t Backlash::need(int8_t dir) const
{
    if (!_known)
        return 0;
    return dir > 0 ? _steps - _slack : _slack;
}

int32_t Backlash::aim(int32_t from, int32_t target)
{
    const int32_t axis = from - _debt;  // where the axis really is
    _extra             = _debt;
    if (target != axis)
    {
        const int8_t dir = target > axis ? 1 : -1;
        _extra += dir * need(dir);
    }
    return target + _extra;
}

int32_t Backlash::settle()
{
    const int32_t d = _debt;
    _debt           = 0;
    _extra          = 0;
    return d;
}

}  // namespace core
