#pragma once

#include "AccelStepper.h"

// An AccelStepper that counts every step it puts out (+1 forward, -1 back). Unlike currentPosition(), setCurrentPosition()
// (home, sync, the backlash settle) never touches the count: the mount's backlash model (core/Backlash) reads the motor's
// real motion from it. step() runs in the stepper ISR; loop() reads the count (a 32-bit read is atomic on the STM32).
class CountingStepper : public AccelStepper
{
  public:
    using AccelStepper::AccelStepper;
    long motorSteps() const
    {
        return _motorSteps;
    }

  protected:
    void step(long s) override
    {
        _motorSteps = _motorSteps + (_direction ? 1 : -1);  // _direction: AccelStepper's DIRECTION_CW (1) = position up
        AccelStepper::step(s);
    }

  private:
    volatile long _motorSteps = 0;
};
