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
// Speeds from the Motors rows (the move timeouts follow a changed speed).
core::LevelAxis raAxis(const core::MountSnapshot &s, const core::UiSettings &set)
{
    return {s.stepsPerDeg[0], static_cast<float>(set.get(core::SettingId::RaSpeed)), 3.0f, 30.0f, core::LevelRun::kMaxRaDeg, 2.0f};
}

// DEC (worm drive, ~2,000 microsteps per degree at 1,300 per second): like RA, a 3 deg probe, then up to 30 deg a move.
core::LevelAxis decAxis(const core::MountSnapshot &s, const core::UiSettings &set)
{
    return {s.stepsPerDeg[1], static_cast<float>(set.get(core::SettingId::DecSpeed)), 3.0f, 30.0f, core::LevelRun::kMaxRaDeg, 2.0f};
}

core::LevelAxis altAxis(const core::MountSnapshot &s, const core::UiSettings &set)
{
    const float speed = static_cast<float>(set.get(core::SettingId::AltSpeed));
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
    _decPresent    = Gyro::wake(Gyro::DEC_I2C_ADDR);
    _decLastProbe  = _lastProbe;
    _decLastSample = _lastProbe;
}

void LevelAdapter::sampleDec(uint32_t nowMs)
{
    if (!_decPresent)
    {
        if (nowMs - _decLastProbe >= kProbeMs)
        {
            _decLastProbe = nowMs;
            _decPresent   = Gyro::wake(Gyro::DEC_I2C_ADDR);
            _decN         = 0;
        }
        return;
    }
    if (nowMs - _decLastSample < kSampleMs)
        return;
    _decLastSample = nowMs;
    int16_t ax, ay, az, t;
    if (!Gyro::readRaw(ax, ay, az, t, Gyro::DEC_I2C_ADDR))
    {
        _decPresent   = false;
        _decHaveAvg   = false;
        _decLastProbe = nowMs;
        return;
    }
    _decSum[0] += ax, _decSum[1] += ay, _decSum[2] += az;
    if (++_decN < kSamples)
        return;
    for (uint8_t i = 0; i < 3; ++i)
        _decAvg[i] = static_cast<float>(_decSum[i]) / kSamples;
    _decSum[0] = _decSum[1] = _decSum[2] = 0;
    _decN       = 0;
    _decHaveAvg = true;
    ++_decSeq;
}

uint8_t LevelAdapter::decState() const
{
    if (!_decPresent)
        return 0;
    return _decHaveAvg && _decReading.valid && _decReading.raValid ? 1 : 2;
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
    in.decSensor  = _decPresent && _decHaveAvg;
    in.decSeq     = _decSeq;
    in.decReading = _decReading;
    in.decPos     = snap.axisPos[1];
    return in;
}

core::LevelCmd LevelAdapter::update(uint32_t nowMs, const core::MountSnapshot &snap, const core::UiSettings &s)
{
    sample(nowMs);
    sampleDec(nowMs);
    const float ofs = s.get(core::SettingId::LevelAltOfs) / 100.0f, zero = s.get(core::SettingId::LevelRaZero) / 10.0f;
    if (_haveAvg)
    {
        _reading = core::levelAngles(_avg[0], _avg[1], _avg[2], kOneG, ofs, zero);
        _rawAlt  = _reading.altDeg - ofs;
    }
    else
        _reading = core::LevelReading{};
    // The DEC angle is the same maths about the DEC axis (raDeg); its ALT part means nothing and is not shown.
    _decReading = _decHaveAvg ? core::levelAngles(_decAvg[0], _decAvg[1], _decAvg[2], kOneG, 0, s.get(core::SettingId::LevelDecZero) / 10.0f)
                              : core::LevelReading{};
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
    if (mode == core::LevelMode::HomeDec && !s.decCalibrated())
    {
        outcome(core::LevelResult::NotCalibrated);  // no :XLCD# / Calibrate DEC stored
        return core::LevelResult::NotCalibrated;
    }
    const int32_t lat = snap.latArcSec < 0 ? -snap.latArcSec : snap.latArcSec;
    const bool idleOk = quiet(snap) && snap.faultCode == 0;
    // The startup sequence homes DEC too when a calibrated DEC sensor reads; without one it is Home RA then Level ALT.
    const bool withDec = s.decCalibrated() && decState() == 1;
    const core::LevelResult r = _run.start(mode, inputs(nowMs, snap), idleOk, lat / 3600.0f, s.get(core::SettingId::LevelTol) / 100.0f,
                                           raAxis(snap, s), altAxis(snap, s), decAxis(snap, s), withDec);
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

core::LevelResult LevelAdapter::calibrateDec(const core::MountSnapshot &snap, const core::UiSettings &s, int &decZero)
{
    core::LevelResult r = core::LevelResult::Done;
    const core::LevelReading raw = _decHaveAvg ? core::levelAngles(_decAvg[0], _decAvg[1], _decAvg[2], kOneG, 0, 0) : core::LevelReading{};
    if (!_present || !_haveAvg || !_reading.valid || !_reading.raValid || !_decPresent || !raw.valid || !raw.raValid)
        r = core::LevelResult::NoSensor;
    else if (_run.running() || !quiet(snap))
        r = core::LevelResult::Busy;
    else if (!s.levelCalibrated() || fabsf(_reading.raDeg) > core::kDecNeedsRaDeg)
        r = core::LevelResult::NotHome;  // the DEC zero holds at RA home only: calibrate the level (and Home RA) first
    else
    {
        decZero = static_cast<int>(lroundf(-raw.raDeg * 10.0f));
        if (!core::UiSettings::inRange(core::SettingId::LevelDecZero, decZero))
            r = core::LevelResult::Range;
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
    l.mode      = _run.running() ? (_run.seekingRa() ? 1 : (_run.seekingDec() ? 4 : 2)) : 0;  // the axis sought (a Sequence shows each in turn)
    l.decSensor = decState();
    l.decDeg    = _decReading.raDeg;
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
                                _run.running() ? core::LevelResult::Running : _status, decState(), _decReading.raDeg)
        == 0)
        _body[0] = '\0';
    return _body;
}

#endif
