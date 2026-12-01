#pragma once

#include <cstdint>

namespace core {

// Stops a manual slew (:XSM1#, :XSX/:XSY) with a deceleration. A manual slew runs AccelStepper::runSpeed(), which ignores
// the target, so stop() never halts it. The step ISR calls advance() instead while a STOP is pending and sets the speed
// it returns, down to zero at the axis acceleration. One ramp per axis; request()/cancel() may come from loop() or an ISR.
class ManualSlewRamp
{
  public:
    static constexpr float kMinSpeed = 1.0f;  // steps/s: below this the axis counts as stopped

    void request()
    {
        _fresh  = true;
        _active = true;
    }
    void cancel() { _active = false; }
    bool active() const { return _active; }

    // One ISR pass. speed: the stepper's signed steps/s now, accel: steps/s^2, nowUs: a free-running microsecond clock.
    // Returns the speed to run at next; 0 ends the ramp (active() is false from then on) and the caller stops the axis.
    float advance(float speed, float accel, uint32_t nowUs);

  private:
    volatile bool _active = false;
    volatile bool _fresh  = false;
    uint32_t _lastUs      = 0;
};

}  // namespace core

namespace core {

// Manual slew (:XSM1#, then :XSX/:XSY speeds) against positional moves (GoTo, home, park, MoveSteps, :MXr/:MXd, level
// runs). While the mount's manual flag is up the step ISR runs RA/DEC with runSpeed(), which ignores the target, so a
// positional move started under it creeps past its target forever. Every positional move start therefore calls
// positionalMove() (and the mount drops its manual flag first): it disarms manual mode and cancels both STOP ramps, so
// speeds need a fresh :XSM1#. A speed is refused while not armed or while a positional move, a park, a homing or a level
// run owns the axes (zero too: a 0 written into a run() move stalls it for good).
class ManualSlewGate
{
  public:
    void arm()  // :XSM1#
    {
        _armed = true;
        ra.cancel();
        dec.cancel();
    }
    void disarm()  // :XSM0#
    {
        _armed = false;
        ra.cancel();
        dec.cancel();
    }
    void positionalMove() { disarm(); }
    bool armed() const { return _armed; }
    bool accepts(bool busy) const { return _armed && !busy; }  // a :XSX/:XSY speed may be applied
    // :XSM0# does something (ends the slews, restarts tracking) only while armed or the manual flag is still up: once a
    // GoTo, home, jog or level run disarmed it, a late :XSM0# (the bridge sends one when the arming client goes) must
    // not stop that move.
    bool leaveNeeded(bool manualFlag) const { return _armed || manualFlag; }

    // busy: a GoTo/home/MoveSteps move (to target), a park (pending or running), a homing, a level run, or RA/DEC
    // moving while the manual flag is down (a directional :Mx slew, a backlash move).
    static bool busy(bool toTarget, bool parking, bool homing, bool levelRun, bool axesRunning, bool manualFlag)
    {
        return toTarget || parking || homing || levelRun || (axesRunning && !manualFlag);
    }

    ManualSlewRamp ra;
    ManualSlewRamp dec;

  private:
    volatile bool _armed = false;
};

}  // namespace core
