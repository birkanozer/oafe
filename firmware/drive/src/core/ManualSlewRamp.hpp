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

// Manual slew (:XSM1#, then :XSX/:XSY speeds) against positional moves (GoTo, home, park, MoveAngle, :MXr/:MXd).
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
    // (compensating) or a manual slew did (disarming does not forget that, the move starting now needs it), or when an
    // RA/DEC move still running (raDecRunning) would end with tracking (its arrival not set to stay idle, endsIdle false:
    // a GoTo started from idle, L49); a STOP's ramp-down, a jog or a step move from idle end idle and so does this one.
    bool resumesAfterMove(bool trackingOn, bool compensating, bool raDecRunning = false, bool endsIdle = true) const
    {
        return trackingOn || compensating || (raDecRunning && !endsIdle) || _resume;
    }
    // B5: an RA/DEC step or fine move starting now is a step run of its own (:Q# then leaves tracking off) when nothing
    // else moves RA/DEC, or another step run does; one started inside a GoTo or a jog keeps that move's rule.
    static bool stepRunStarts(bool raDecRunning, bool stepRun)
    {
        return !raDecRunning || stepRun;
    }
    // :Q# (Mount::lxStop) while an RA/DEC move still runs: it ends idle, as the LCD's STOP, unless it began while tracking
    // (trackedBefore: tracking on before the STOP, stopped by a move still running, or a manual slew armed from tracking)
    // and is not a step run of its own (B5). So a GoTo started from idle, and a jog or step inside one, end idle too.
    static bool lxStopEndsIdle(bool running, bool stepRun, bool trackedBefore)
    {
        return running && (stepRun || !trackedBefore);
    }
    // A GoTo or home starting now stops tracking for a catch-up on arrival only when tracking is on: from idle there is
    // nothing to catch up, and :Q# during it then ends idle (lxStopEndsIdle).
    static bool moveCatchesUp(bool trackingOn) { return trackingOn; }
    // Mount::slewStatus()'s RA or DEC bit: that axis's slew stepper or its fine move runs. Upstream hides both while a guide
    // pulse runs; a step move still running under one (a DEC step with tracking on takes pulses) stays a move, so the
    // LCD's click is a STOP and :XU#, :GU show it (bench 1B.3b). A fine move never runs with a pulse (each ends the other).
    static bool axisSlewing(bool guiding, bool slewRunning, bool fineRunning)
    {
        return slewRunning || (fineRunning && !guiding);
    }
    bool accepts(bool busy) const { return _armed && !busy; }  // a :XSX/:XSY speed may be applied
    // :XSM0# does something (ends the slews, restarts tracking) only while armed or the manual flag is still up: once a
    // GoTo, home or jog disarmed it, a late :XSM0# (the bridge sends one when the arming client goes) must
    // not stop that move.
    bool leaveNeeded(bool manualFlag) const { return _armed || manualFlag; }

    // busy: a GoTo/home/MoveAngle move (to target), a park (pending or running), a homing, or RA/DEC moving while the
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
