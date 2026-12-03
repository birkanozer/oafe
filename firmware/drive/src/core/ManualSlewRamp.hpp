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

// Manual slew (:XSM1#, then :XSX/:XSY speeds) against positional moves (GoTo, home, park, MoveSteps, :MXr/:MXd).
// While the mount's manual flag is up the step ISR runs RA/DEC with runSpeed(), which ignores the target, so a
// positional move started under it creeps past its target forever. Every positional move start therefore calls
// positionalMove() (and the mount drops its manual flag first): it disarms manual mode and cancels both STOP ramps, so
// speeds need a fresh :XSM1#. A speed is refused while not armed or while a positional move, a park or a homing owns
// the axes (zero too: a 0 written into a run() move stalls it for good).
class ManualSlewGate
{
  public:
    // :XSM1#. trackingOn: tracking is on (or a move stopped it and is still running), which this stops. Arming again
    // keeps the first answer: tracking is already off then.
    void arm(bool trackingOn)
    {
        if (!_armed)
        {
            _resume = trackingOn;
        }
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
    // Tracking that a manual slew stopped, to be resumed when the slews or the move that ended them is over. A move that
    // starts from idle stays idle: a manual slew from idle never turns tracking on (nor does :XSM0#).
    void trackingStopped() { _resume = true; }  // a speed found tracking on and stopped it
    void resumed() { _resume = false; }         // tracking is back (arrival of a move, :XSM0#)
    bool resumeTracking() const { return _resume; }
    // A positional move (step move, jog) starting now ends with tracking if it is on, a move still running stopped it
    // (compensating) or a manual slew did (disarming does not forget that, the move starting now needs it).
    bool resumesAfterMove(bool trackingOn, bool compensating) const { return trackingOn || compensating || _resume; }
    bool accepts(bool busy) const { return _armed && !busy; }  // a :XSX/:XSY speed may be applied
    // :XSM0# does something (ends the slews, restarts tracking) only while armed or the manual flag is still up: once a
    // GoTo, home or jog disarmed it, a late :XSM0# (the bridge sends one when the arming client goes) must
    // not stop that move.
    bool leaveNeeded(bool manualFlag) const { return _armed || manualFlag; }

    // busy: a GoTo/home/MoveSteps move (to target), a park (pending or running), a homing, or RA/DEC moving while the
    // manual flag is down (a directional :Mx slew, a backlash move).
    static bool busy(bool toTarget, bool parking, bool homing, bool axesRunning, bool manualFlag)
    {
        return toTarget || parking || homing || (axesRunning && !manualFlag);
    }

    ManualSlewRamp ra;
    ManualSlewRamp dec;

  private:
    volatile bool _armed  = false;
    volatile bool _resume = false;
};

}  // namespace core
