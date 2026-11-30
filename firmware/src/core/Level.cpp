#include "core/Level.hpp"

#include <cmath>
#include <cstdio>

namespace core {

namespace {
constexpr float kRadToDeg = 57.29577951f;
constexpr float kMinGain = 0.3f, kMaxGain = 3.0f;  // measured / commanded movement a long move must show
}  // namespace

float wrap180(float deg)
{
    float d = std::fmod(deg + 180.0f, 360.0f);
    if (d < 0)
        d += 360.0f;
    return d - 180.0f;
}

LevelReading levelAngles(float ax, float ay, float az, float gUnit, float altOfsDeg, float raZeroDeg)
{
    LevelReading r;
    const float across = std::sqrt(ax * ax + ay * ay), n = std::sqrt(across * across + az * az);
    if (!(gUnit > 0) || !std::isfinite(n) || n < 0.8f * gUnit || n > 1.2f * gUnit)
        return r;
    const float rawAlt = std::atan2(std::fabs(az), across) * kRadToDeg;  // = asin(|g_z| / |g|), better conditioned
    r.valid = true;
    r.raValid = rawAlt <= kLevelMaxAltDeg;
    r.altDeg = rawAlt + altOfsDeg;
    r.raDeg = wrap180(std::atan2(ax, ay) * kRadToDeg + raZeroDeg);
    return r;
}

bool levelCalibrate(float ax, float ay, float az, float gUnit, float knownAltDeg, float &altOfsDeg, float &raZeroDeg)
{
    const LevelReading r = levelAngles(ax, ay, az, gUnit, 0, 0);
    if (!r.valid || !r.raValid || !(knownAltDeg >= kLevelMinAltDeg && knownAltDeg <= kLevelMaxAltDeg))
        return false;
    altOfsDeg = knownAltDeg - r.altDeg;
    raZeroDeg = -r.raDeg;
    return true;
}

LevelResult LevelRun::start(LevelMode mode, const LevelInputs &in, bool idleOk, float targetAltDeg, float tolDeg, const LevelAxis &ra,
                            const LevelAxis &alt, const LevelAxis &dec, bool withDec)
{
    if (running() || mode == LevelMode::Idle)
        return LevelResult::Busy;  // a run is going (its own result stays)
    LevelResult r = LevelResult::Running;
    const LevelReading &v = in.reading;
    const bool seq = mode == LevelMode::Sequence, homeDec = mode == LevelMode::HomeDec;
    const bool needRa = seq || mode == LevelMode::HomeRa, needAlt = seq || mode == LevelMode::Level;
    const bool needDec = homeDec || (seq && withDec);
    const bool decRead = in.decSensor && in.decReading.valid && in.decReading.raValid;
    if (!in.sensor || !v.valid || (homeDec && !decRead))
        r = LevelResult::NoSensor;
    else if (!idleOk || in.moving || (needRa && ra.stepsPerDeg == 0) || (needAlt && alt.stepsPerDeg == 0) ||
             (needDec && dec.stepsPerDeg == 0))
        r = LevelResult::Busy;
    else if (!v.raValid || (needAlt && !(targetAltDeg >= kLevelMinAltDeg && targetAltDeg <= kLevelMaxAltDeg)))
        r = LevelResult::Range;
    else if ((mode == LevelMode::Level && std::fabs(v.raDeg) > kLevelHomeDeg) || (homeDec && std::fabs(v.raDeg) > kDecNeedsRaDeg))
        r = LevelResult::NotHome;
    else if (homeDec ? std::fabs(in.decReading.raDeg) > kMaxRaDeg
                     : (needRa ? std::fabs(v.raDeg) > kMaxRaDeg : std::fabs(targetAltDeg - v.altDeg) > alt.maxTotalDeg))
        r = LevelResult::Range;
    _result = r;
    if (r != LevelResult::Running)
        return r;
    _mode = mode;
    _withDec = seq && needDec;
    _target = targetAltDeg;
    _tol = tolDeg > 0 ? tolDeg : 0.1f;
    _raAxis = ra;
    _altAxis = alt;
    _decAxis = dec;
    _expRa = in.raPos;
    _expAlt = in.altPos;
    _expDec = in.decPos;
    beginAxis(needRa ? Seek::Ra : (homeDec ? Seek::Dec : Seek::Alt), in);
    return r;
}

void LevelRun::beginAxis(Seek s, const LevelInputs &in)
{
    _seek = s;
    _dir = 1;
    _flipped = false;
    _moves = 0;
    _havePrev = false;
    _phase = Phase::Settle;
    _from = in.nowMs;
}

void LevelRun::abort()
{
    if (running())
        fail(LevelResult::Stopped);
}

LevelCmd LevelRun::fail(LevelResult r, bool ownMove)
{
    _mode = LevelMode::Idle;
    _result = r;
    LevelCmd c;
    if (ownMove)
        c.kind = LevelCmd::Stop;
    return c;
}

LevelCmd LevelRun::tick(const LevelInputs &in)
{
    if (!running())
        return {};
    if (!in.sensor || (_seek == Seek::Dec && !in.decSensor))
        return fail(LevelResult::NoSensor, _phase == Phase::Moving);
    const bool atExpected = in.raPos == _expRa && in.altPos == _expAlt && in.decPos == _expDec;
    if (_phase == Phase::Moving)
    {
        if (in.moving)
            return static_cast<uint32_t>(in.nowMs - _from) > _moveMs ? fail(LevelResult::Timeout, true) : LevelCmd{};
        if (!atExpected)  // cut short (STOP that did not reach abort(), a limit) or something else moved
            return fail(LevelResult::Stopped);
        _phase = Phase::Settle;
        _from = in.nowMs;
        return {};
    }
    // Settle and Measure: nothing may move, the run issues no motion here.
    if (in.moving || !atExpected)
        return fail(LevelResult::Stopped);
    if (_phase == Phase::Settle)
    {
        if (static_cast<uint32_t>(in.nowMs - _from) >= kSettleMs)
        {
            _phase = Phase::Measure;
            _from = in.nowMs;
            _needSeq = seqOf(in) + 2;  // the next average may have started before the settle ended: the one after it
        }
        return {};
    }
    if (static_cast<int32_t>(seqOf(in) - _needSeq) >= 0)
        return measured(in);
    return static_cast<uint32_t>(in.nowMs - _from) > kReadTimeoutMs ? fail(LevelResult::NoSensor) : LevelCmd{};
}

LevelCmd LevelRun::measured(const LevelInputs &in)
{
    const LevelReading &r = in.reading;
    const bool dec = _seek == Seek::Dec, angle = _seek != Seek::Alt;  // RA and DEC are angles about their axes: wrapped
    if (!r.valid || !r.raValid || (dec && !(in.decReading.valid && in.decReading.raValid)))
        return fail(LevelResult::NoSensor);
    const float value = _seek == Seek::Ra ? r.raDeg : (dec ? in.decReading.raDeg : r.altDeg);
    const float err = angle ? -value : _target - value;  // the change the sensor must show
    const LevelAxis &a = axis();
    if (_moves == 0)  // first reading of this axis (in a Sequence the DEC and ALT parts start here)
    {
        if (std::fabs(err) > (angle ? kMaxRaDeg : a.maxTotalDeg))
            return fail(LevelResult::Range);
        if ((_seek == Seek::Alt && std::fabs(r.raDeg) > kLevelHomeDeg) || (dec && std::fabs(r.raDeg) > kDecNeedsRaDeg))
            return fail(LevelResult::NotHome);
    }
    if (_havePrev && std::fabs(_prevCmdDeg) >= a.verifyMinDeg)
    {
        const float moved = angle ? wrap180(value - _prevValue) : value - _prevValue;
        const float gain = moved / _prevCmdDeg;
        if (gain < -kMinGain && _moves == 1 && !_flipped)  // the probe went the wrong way: the axis runs the other way round
        {
            _dir = -_dir;
            _flipped = true;
        }
        else if (gain < kMinGain || gain > kMaxGain)
            return fail(LevelResult::NoProgress);
    }
    const float cap = _moves == 0 ? a.probeDeg : a.maxMoveDeg;
    const float cmdDeg = err > cap ? cap : (err < -cap ? -cap : err);
    const int32_t steps = static_cast<int32_t>(std::lround(cmdDeg * _dir * a.stepsPerDeg));
    if (std::fabs(err) <= _tol || steps == 0)
        return axisDone(in);
    if (_moves >= kMaxMoves)
        return fail(LevelResult::Timeout);
    ++_moves;
    _havePrev = true;
    _prevValue = value;
    _prevCmdDeg = cmdDeg;
    (_seek == Seek::Ra ? _expRa : (dec ? _expDec : _expAlt)) += steps;
    const float speed = a.stepsPerSec > 0 ? a.stepsPerSec : 1000.0f;
    _moveMs = static_cast<uint32_t>(std::fabs(static_cast<float>(steps)) / speed * 1500.0f) + 10000u;  // 1.5x the cruise time + ramps
    _phase = Phase::Moving;
    _from = in.nowMs;
    LevelCmd c;
    c.kind = _seek == Seek::Ra ? LevelCmd::MoveRa : (dec ? LevelCmd::MoveDec : LevelCmd::MoveAlt);
    c.steps = steps;
    return c;
}

// The axis is within the tolerance: RA and DEC set their home there (the adapter zeroes that position with it); a Sequence
// goes on RA -> DEC (with the DEC sensor) -> ALT.
LevelCmd LevelRun::axisDone(const LevelInputs &in)
{
    LevelCmd c;
    Seek next = Seek::Alt;
    bool more = false;
    switch (_seek)
    {
        case Seek::Ra:
            c.kind = LevelCmd::SetRaHome;
            _expRa = 0;
            more = _mode == LevelMode::Sequence;
            next = _withDec ? Seek::Dec : Seek::Alt;
            break;
        case Seek::Dec:
            c.kind = LevelCmd::SetDecHome;
            _expDec = 0;
            more = _mode == LevelMode::Sequence;
            break;
        case Seek::Alt:
            break;
    }
    if (more)
        beginAxis(next, in);
    else
    {
        _mode = LevelMode::Idle;
        _result = LevelResult::Done;
    }
    return c;
}

size_t formatLevelStatus(char *out, size_t n, uint8_t sensor, float altDeg, float raDeg, int tempC, LevelMode run, LevelResult result,
                         uint8_t decSensor, float decDeg)
{
    if (n == 0)
        return 0;
    const bool read = sensor == 1 && std::isfinite(altDeg) && std::isfinite(raDeg);
    const bool decRead = decSensor == 1 && std::isfinite(decDeg);
    const long alt = read ? std::lround(altDeg * 100.0f) : 0, ra = read ? std::lround(raDeg * 100.0f) : 0;
    const long dec = decRead ? std::lround(decDeg * 100.0f) : 0;
    const long aa = alt < 0 ? -alt : alt, ar = ra < 0 ? -ra : ra, ad = dec < 0 ? -dec : dec;
    const int w = snprintf(out, n, "%u,%s%ld.%02ld,%s%ld.%02ld,%d,%u,%u,%u,%s%ld.%02ld", static_cast<unsigned>(sensor), alt < 0 ? "-" : "",
                           aa / 100, aa % 100, ra < 0 ? "-" : "", ar / 100, ar % 100, sensor ? tempC : 0, static_cast<unsigned>(run),
                           static_cast<unsigned>(result), static_cast<unsigned>(decSensor), dec < 0 ? "-" : "", ad / 100, ad % 100);
    if (w < 0 || static_cast<size_t>(w) >= n)
    {
        out[0] = '\0';
        return 0;
    }
    return static_cast<size_t>(w);
}

}  // namespace core
