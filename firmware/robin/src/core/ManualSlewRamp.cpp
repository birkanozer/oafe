#include "core/ManualSlewRamp.hpp"

namespace core {

float ManualSlewRamp::advance(float speed, float accel, uint32_t nowUs)
{
    if (!_active)
    {
        return speed;
    }
    const float mag = speed < 0 ? -speed : speed;
    if (_fresh)
    {
        _fresh  = false;
        _lastUs = nowUs;
        if (accel <= 0 || mag < kMinSpeed)  // no acceleration to ramp with (or nothing to ramp): stop at once
        {
            _active = false;
            return 0;
        }
        return speed;
    }
    const uint32_t dtUs = nowUs - _lastUs;  // wraps with the clock
    _lastUs             = nowUs;
    const float next    = mag - accel * static_cast<float>(dtUs) * 1e-6f;
    if (next < kMinSpeed)
    {
        _active = false;
        return 0;
    }
    return speed < 0 ? -next : next;
}

}  // namespace core
