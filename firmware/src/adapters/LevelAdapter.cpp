#ifdef ARDUINO
    #include "../../Configuration.hpp"
#endif

#if USE_LCD_UI == 1 && USE_GYRO_LEVEL == 1

    #include "inc/Globals.hpp"
    #include <math.h>
    #include "LevelAdapter.hpp"
    #include "Gyro.hpp"

namespace
{
constexpr float kOneG = 16384.0f;  // counts per g at the MPU-6050's reset range (+-2 g)

// ALT and RA seek limits (core::LevelRun). RA: a 3 deg probe, then up to 30 deg a move. ALT (the OAE lead screw, about
// 59,000 microsteps per degree at 3,200 per second: ~19 s per degree): a 0.5 deg probe, then up to 2 deg a move, 15 deg
// in all.
core::LevelAxis raAxis(const core::MountSnapshot &s)
{
    return {s.stepsPerDeg[0], static_cast<float>(RA_STEPPER_SPEED), 3.0f, 30.0f, core::LevelRun::kMaxRaDeg, 2.0f};
}

core::LevelAxis altAxis(const core::MountSnapshot &s)
{
    #if ALT_STEPPER_TYPE != STEPPER_TYPE_NONE
    const float speed = static_cast<float>(ALT_STEPPER_SPEED);
    #else
    const float speed = 0;
    #endif
    return {s.hasAlt && !s.altFault ? s.stepsPerDeg[4] : 0.0f, speed, 0.5f, 2.0f, 15.0f, 0.4f};
}

bool quiet(const core::MountSnapshot &s)
{
    return s.state == core::MountState::Idle || s.state == core::MountState::Parked;
}
}  // namespace

void LevelAdapter::begin()
{
    Gyro::startup();
    _present     = Gyro::present();
    _lastProbe   = millis();
    _lastSample  = _lastProbe;
}

void LevelAdapter::sample(uint32_t nowMs)
{
    if (!_present)
    {
        if (nowMs - _lastProbe >= kProbeMs)  // plugged in later, or back after a bus error
        {
            _lastProbe = nowMs;
            Gyro::startup();
            _present = Gyro::present();
            _n       = 0;
        }
        return;
    }
    if (nowMs - _lastSample < kSampleMs)
        return;
    _lastSample = nowMs;
    int16_t ax, ay, az, t;
    if (!Gyro::readRaw(ax, ay, az, t))
    {
        // Gone (cable through the RA rotation, bus error): stop reading, so a dead bus costs one timeout per probe only.
        _present   = false;
        _haveAvg   = false;
        _lastProbe = nowMs;
        return;
    }
    _sum[0] += ax, _sum[1] += ay, _sum[2] += az, _sum[3] += t;
    if (++_n < kSamples)
        return;
    for (uint8_t i = 0; i < 3; ++i)
        _avg[i] = static_cast<float>(_sum[i]) / kSamples;
    _tempC = static_cast<int>(lroundf(static_cast<float>(_sum[3]) / kSamples / 340.0f + 36.53f));  // datasheet formula
    _sum[0] = _sum[1] = _sum[2] = _sum[3] = 0;
    _n       = 0;
    _haveAvg = true;
    ++_seq;
}

uint8_t LevelAdapter::sensorState() const
{
    if (!_present)
        return 0;
    return _haveAvg && _reading.valid && _reading.raValid ? 1 : 2;
}

core::LevelInputs LevelAdapter::inputs(uint32_t nowMs, const core::MountSnapshot &snap) const
{
    core::LevelInputs in{};
    in.nowMs   = nowMs;
    in.sensor  = _present && _haveAvg;
    in.seq     = _seq;
    in.reading = _reading;
    in.moving  = !quiet(snap);  // tracking counts: nothing else may move during a run
    in.raPos   = snap.axisPos[0];
    in.altPos  = snap.axisPos[4];
    return in;
}

core::LevelCmd LevelAdapter::update(uint32_t nowMs, const core::MountSnapshot &snap, const core::UiSettings &s)
{
    sample(nowMs);
    const float ofs = s.get(core::SettingId::LevelAltOfs) / 100.0f, zero = s.get(core::SettingId::LevelRaZero) / 10.0f;
    if (_haveAvg)
    {
        _reading = core::levelAngles(_avg[0], _avg[1], _avg[2], kOneG, ofs, zero);
        _rawAlt  = _reading.altDeg - ofs;
    }
    else
        _reading = core::LevelReading{};
    if (!_run.running())
        return {};
    const core::LevelCmd c = _run.tick(inputs(nowMs, snap));
    if (!_run.running())
        outcome(_run.result());
    return c;
}

void LevelAdapter::outcome(core::LevelResult r)
{
    _status = r;
    ++_outcomes;
}

core::LevelResult LevelAdapter::start(core::LevelMode mode, uint32_t nowMs, const core::MountSnapshot &snap, const core::UiSettings &s)
{
    if (_run.running())
        return core::LevelResult::Busy;  // the run going keeps its own status
    if (!s.levelCalibrated())
    {
        outcome(core::LevelResult::NotCalibrated);  // no :XLC / Calibrate stored (hand-edited offsets do not count)
        return core::LevelResult::NotCalibrated;
    }
    const int32_t lat = snap.latArcSec < 0 ? -snap.latArcSec : snap.latArcSec;
    const bool idleOk = quiet(snap) && snap.faultCode == 0;
    const core::LevelResult r = _run.start(mode, inputs(nowMs, snap), idleOk, lat / 3600.0f,
                                           s.get(core::SettingId::LevelTol) / 100.0f, raAxis(snap), altAxis(snap));
    if (r == core::LevelResult::Running)
        _status = r;
    else
        outcome(r);
    return r;
}

core::LevelResult LevelAdapter::calibrate(float knownAltDeg, const core::MountSnapshot &snap, int &altOfs, int &raZero)
{
    core::LevelResult r = core::LevelResult::Done;
    float ofs = 0, zero = 0;
    if (!_present || !_haveAvg)
        r = core::LevelResult::NoSensor;
    else if (_run.running() || !quiet(snap))
        r = core::LevelResult::Busy;
    else if (!core::levelCalibrate(_avg[0], _avg[1], _avg[2], kOneG, knownAltDeg, ofs, zero))
        r = core::LevelResult::Range;
    else
    {
        altOfs = static_cast<int>(lroundf(ofs * 100.0f));
        raZero = static_cast<int>(lroundf(zero * 10.0f));
        if (!core::UiSettings::inRange(core::SettingId::LevelAltOfs, altOfs) || !core::UiSettings::inRange(core::SettingId::LevelRaZero, raZero))
            r = core::LevelResult::Range;  // more than 20 deg off: the sensor is not on the polar axis
    }
    if (!_run.running())
        outcome(r);
    return r;
}

bool LevelAdapter::abort()
{
    if (!_run.running())
        return false;
    _run.abort();
    outcome(_run.result());
    return true;
}

void LevelAdapter::fill(core::MountSnapshot &snap) const
{
    core::LevelStatus &l = snap.level;
    l.built     = true;
    l.sensor    = sensorState();
    l.altDeg    = _reading.altDeg;
    l.raDeg     = _reading.raDeg;
    l.rawAltDeg = _rawAlt;
    l.mode      = _run.running() ? (_run.seekingRa() ? 1 : 2) : 0;  // the axis being sought (a Sequence shows both in turn)
    l.result    = static_cast<uint8_t>(_run.running() ? core::LevelResult::Running : _status);
    l.outcomes  = _outcomes;
    // A run holds Homing through its settle and measure gaps too, so the LCD, :XU and the phone treat it as moving.
    if (_run.running() && snap.state != core::MountState::Fault)
        snap.state = core::MountState::Homing;
}

const char *LevelAdapter::status()
{
    const uint8_t sensor = sensorState();
    if (core::formatLevelStatus(_body, sizeof _body, sensor, _reading.altDeg, _reading.raDeg, _present ? _tempC : 0, _run.mode(),
                                _run.running() ? core::LevelResult::Running : _status)
        == 0)
        _body[0] = '\0';
    return _body;
}

#endif
