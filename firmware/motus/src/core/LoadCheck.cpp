#include "core/LoadCheck.hpp"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include "core/ui/SkyMath.hpp"

namespace core {

namespace {

// DRV_STATUS (TMC2209 datasheet)
constexpr uint32_t kHot = 1u << 0, kFault = 0x3E, kStealth = 1u << 30;  // kFault: overtemperature, the four shorts
constexpr uint8_t kReset = 1u << 0;  // GSTAT
constexpr uint8_t kStatusEvery = 16;  // one reading in 16 is DRV_STATUS

bool append(char *out, size_t cap, size_t &len, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    const int n = vsnprintf(out + len, cap - len, fmt, args);
    va_end(args);
    if (n < 0 || static_cast<size_t>(n) >= cap - len)
        return false;
    len += static_cast<size_t>(n);
    return true;
}

int16_t deci(float v)
{
    return static_cast<int16_t>(lroundf(v * 10.0f));
}

}  // namespace

LoadStart loadStart(bool homeSet, float raDeg, float decDeg, float latDeg, bool north)
{
    LoadStart s;
    s.home = homeSet;
    if (!homeSet)
        return s;
    s.pos[0] = deci(raDeg);
    s.pos[1] = deci(decDeg);
    s.atHome = fabsf(raDeg) <= kLoadHomeDeg && fabsf(decDeg) <= kLoadHomeDeg;
    // The OAE's home reference (homeRaOffsetHours, Mount::currentRAHours): with the DEC counter up the tube faces hour
    // angle -6 h at home (+6 h in the south) and RA + takes it further that way; DEC down faces the other side.
    const float tubeDec = (north ? 1.0f : -1.0f) * (90.0f - fabsf(decDeg));
    const float ha = -6.0f - raDeg / 15.0f + (decDeg < 0 ? 12.0f : 0.0f);
    const float alt = equatorialToHorizontal(ha, tubeDec, latDeg).altDeg;
    s.pose[0] = fabsf(raDeg) >= kLoadBalanceRaMin && fabsf(raDeg) <= kLoadBalanceRaMax;
    s.pose[1] = s.pose[0] && fabsf(alt) <= kLoadBalanceTubeAlt;
    return s;
}

LoadReport loadReport(const LoadRun &r, const LoadBase &b)
{
    LoadReport o{};
    for (uint8_t a = 0; a < 2; ++a)
    {
        if (!r.measured(a))
            continue;
        const int f = r.mean[2 * a], m = r.mean[2 * a + 1];
        if (r.at.pose[a])
        {
            const bool even = 200 * (f > m ? f - m : m - f) <= kLoadBalancePct * (f + m);
            o.balance[a] = even ? LoadBalance::Balanced : (f < m ? LoadBalance::HeavyPlus : LoadBalance::HeavyMinus);
        }
        const int bf = b.sg[2 * a], bm = b.sg[2 * a + 1];
        if (f < 10 * kLoadNearStall || m < 10 * kLoadNearStall)
            o.verdict[a] = LoadVerdict::NearStall;
        else if (!r.at.atHome)
            o.verdict[a] = LoadVerdict::ProfileOnly;
        else if (bf <= 0 || bm <= 0)
            o.verdict[a] = LoadVerdict::NoBaseline;
        else if (b.supply != 0 && b.supply != r.at.supply)
            o.verdict[a] = LoadVerdict::OtherSupply;
        else
        {
            const int df = 10 * bf - f, dm = 10 * bm - m;  // more load is positive
            o.pct[2 * a] = static_cast<int16_t>(lroundf(10.0f * df / bf));
            o.pct[2 * a + 1] = static_cast<int16_t>(lroundf(10.0f * dm / bm));
            const int lf = kLoadLimitPct * bf, lm = kLoadLimitPct * bm;  // compared x100 / 10
            o.verdict[a] = 10 * df > lf || 10 * dm > lm     ? LoadVerdict::High
                           : 10 * df < -lf || 10 * dm < -lm ? LoadVerdict::Low
                                                            : LoadVerdict::Normal;
        }
    }
    return o;
}

void LoadCheck::clearLegs()
{
    for (Leg &l : _legs)
    {
        for (uint8_t &b : l.bin)
            b = kEmpty;
        l.slack = 0;
        l.n = 0;
    }
}

bool LoadCheck::start(uint8_t mask, const LoadStart &at)
{
    if (_running || mask < 1 || mask > 3)
        return false;
    clearLegs();
    const uint16_t seq = _run.seq;
    _run = LoadRun();
    _run.seq = seq;
    _run.at = at;
    _mask = mask;
    _running = true;
    beginAxis(mask & 1 ? 0 : 1);
    return true;
}

void LoadCheck::beginAxis(uint8_t axis)
{
    _axis = axis;
    _run.state = axis == 0 ? LoadState::Ra : LoadState::Dec;
    _phase = Phase::Gstat;
    _touched = _bad = false;
    _back = _tries = 0;
}

void LoadCheck::cancel(char why, LoadPort &p, uint32_t nowMs)
{
    if (!_running || _run.why != 0)
        return;
    _run.why = why;
    if (_phase >= Phase::RestoreCount)  // the legs are over: the restore goes on, then the run ends
        return;
    p.stopLeg(_axis);
    _from = nowMs;
    _phase = Phase::RestoreCount;
    if (!_touched)
        end();
}

void LoadCheck::end()
{
    _running = false;
    _run.state = _run.why ? LoadState::Cancelled : LoadState::Done;
    ++_run.seq;
}

void LoadCheck::step(LoadPort &p, uint32_t nowMs)
{
    if (!_running)
        return;
    switch (_phase)
    {
        case Phase::Gstat:
        {
            uint8_t v = 0;
            if (!p.readGstat(_axis, v) || v != 0)  // reset (its setup is gone), driver error or undervoltage: no move on it
                return cancel('f', p, nowMs);
            _phase = Phase::Chopper;
            return;
        }
        case Phase::Chopper:
            _touched = true;
            p.setLoadChopper(_axis, true);
            _phase = Phase::Threshold;
            return;
        case Phase::Threshold:
            p.setLoadThreshold(_axis, true);
            _phase = Phase::Move;
            return;
        case Phase::Move:
            _reads = _bin = _meanBins = 0;
            _binN = 0;
            _binSum = _meanSum = 0;
            _from = nowMs;
            if (!p.startLeg(_axis, _back ? -1 : 1))
                return cancel('l', p, nowMs);
            _phase = Phase::Sample;
            return;
        case Phase::Sample:
        {
            if (!p.moving(_axis))
            {
                closeLeg();
                _from = nowMs;
                _phase = Phase::Settle;
                return;
            }
            if (nowMs - _from >= kLegTimeoutMs)
                return cancel('t', p, nowMs);
            if (++_reads % kStatusEvery == 0)
            {
                uint32_t v = 0;
                if (!p.readDrvStatus(_axis, v))
                    return;
                if (v & kFault)
                    return cancel('f', p, nowMs);
                _bad = _bad || (v & kHot) || !(v & kStealth);  // not in stealthChop: SG_RESULT means nothing. The legs finish.
                return;
            }
            const int32_t at = p.legSteps(_axis);  // before the read, which takes ~7 ms
            uint16_t sg = 0;
            if (p.readLoad(_axis, sg))
                sample(at, sg);
            return;
        }
        case Phase::Settle:
            if (nowMs - _from < kSettleMs)
                return;
            if (_back == 0)
            {
                _back = 1;
                _phase = Phase::Move;
                return;
            }
            if (_bad)
                _run.why = 'f';
            _phase = Phase::RestoreCount;
            return;
        // TMC2209 writes get no answer: the two must raise IFCNT by two, or both are written again.
        case Phase::RestoreCount:
            // at standstill, as the chopper likes it; under someone else's move at once, before it is fast
            if (_run.why != 'm' && p.moving(_axis) && nowMs - _from < kRestoreWaitMs)
                return;
            _counted = p.readIfcnt(_axis, _n0);
            _phase = Phase::RestoreThreshold;
            return;
        case Phase::RestoreThreshold:
            p.setLoadThreshold(_axis, false);
            _phase = Phase::RestoreChopper;
            return;
        case Phase::RestoreChopper:
            p.setLoadChopper(_axis, false);
            _phase = Phase::RestoreProof;
            return;
        case Phase::RestoreProof:
        {
            uint8_t n = 0;
            if (!p.readIfcnt(_axis, n) || !_counted || n != static_cast<uint8_t>(_n0 + 2))
                return retryRestore(p);
            _phase = Phase::EndGstat;
            return;
        }
        case Phase::EndGstat:  // a reset or undervoltage during the legs: their readings mean nothing
        {
            uint8_t v = 0;
            if (!p.readGstat(_axis, v))
                return retryRestore(p);
            if (v & kReset)  // its current and microsteps are gone too
                p.restoreFailed(_axis);
            return v != 0 ? failAxis() : endAxis();
        }
    }
}

void LoadCheck::retryRestore(LoadPort &p)
{
    _phase = Phase::RestoreCount;
    if (++_tries < kRestoreTries)
        return;
    p.restoreFailed(_axis);
    failAxis();
}

void LoadCheck::failAxis()
{
    _run.why = 'f';  // also after a STOP: this one matters more
    _run.legs = static_cast<uint8_t>(_run.legs & ~(3u << (2 * _axis)));
    endAxis();
}

void LoadCheck::endAxis()
{
    if (_run.why == 0 && _axis == 0 && (_mask & 2))
        beginAxis(1);
    else
        end();
}

void LoadCheck::sample(int32_t at, uint16_t sg)
{
    if (at < 0 || at >= kLoadLegSteps)  // past it: a configured backlash take-up lengthens the leg
        return;
    const uint8_t bin = static_cast<uint8_t>(at / kLoadBinSteps);
    if (bin != _bin)
    {
        closeBin();
        _bin = bin;
    }
    _binSum += sg;
    ++_binN;
    ++_legs[2 * _axis + _back].n;
}

void LoadCheck::closeBin()
{
    if (_binN == 0)
        return;
    const uint32_t mean = (10 * _binSum + _binN / 2) / _binN;  // x10
    const uint32_t half = (mean + 10) / 20;
    _legs[2 * _axis + _back].bin[_bin] = static_cast<uint8_t>(half < kEmpty ? half : kEmpty - 1);
    if (_bin >= kLoadMeanFrom && _bin <= kLoadMeanTo)
    {
        _meanSum += mean;
        ++_meanBins;
    }
    _binSum = 0;
    _binN = 0;
}

void LoadCheck::closeLeg()
{
    closeBin();
    const uint8_t i = static_cast<uint8_t>(2 * _axis + _back);
    if (_meanBins < kLoadMeanMinBins)
    {
        _bad = true;
        return;
    }
    const uint32_t mean = (_meanSum + _meanBins / 2) / _meanBins;
    _run.mean[i] = static_cast<uint16_t>(mean);
    // Slack: how far the leg runs lighter than its mean. Bin 0 holds the ramp and counts with the ones after it.
    uint8_t bins = 0;
    for (uint8_t b = 1; b < 7 && _legs[i].bin[b] != kEmpty && 2000u * _legs[i].bin[b] > (100u + kLoadLimitPct) * mean; ++b)
        bins = static_cast<uint8_t>(b + 1);
    _legs[i].slack = static_cast<uint8_t>(bins * kLoadBinSteps);
    if (!_bad)
        _run.legs = static_cast<uint8_t>(_run.legs | (1u << i));
}

size_t formatLoadRun(char *out, size_t cap, const LoadRun &r, const LoadReport &rep)
{
    size_t len = 0;
    bool ok = append(out, cap, len, "%u,%u,", static_cast<unsigned>(r.state), static_cast<unsigned>(r.seq));
    if (r.state == LoadState::Cancelled)  // not yet while the driver is being restored
        ok = ok && append(out, cap, len, "%c", r.why);
    for (uint8_t i = 0; i < 4; ++i)
        ok = ok && (r.legs >> i & 1 ? append(out, cap, len, ",%u", static_cast<unsigned>(r.mean[i])) : append(out, cap, len, ","));
    ok = ok && append(out, cap, len, ",%u,%u,%u,%u", static_cast<unsigned>(rep.verdict[0]), static_cast<unsigned>(rep.verdict[1]),
                      static_cast<unsigned>(rep.balance[0]), static_cast<unsigned>(rep.balance[1]));
    for (uint8_t a = 0; a < 2; ++a)
        ok = ok && (r.at.home ? append(out, cap, len, ",%d", r.at.pos[a]) : append(out, cap, len, ","));
    for (uint8_t a = 0; a < 2; ++a)
        ok = ok && (r.at.fpd[a] ? append(out, cap, len, ",%u", static_cast<unsigned>(r.at.fpd[a])) : append(out, cap, len, ","));
    return ok ? len : 0;
}

size_t formatLoadProfile(char *out, size_t cap, const LoadCheck &c, uint8_t leg)
{
    if (leg > 3)
        return 0;
    const LoadCheck::Leg &l = c.leg(leg);
    size_t len = 0;
    bool ok = append(out, cap, len, "%u,%u,", static_cast<unsigned>(l.n), static_cast<unsigned>(l.slack));
    for (uint8_t b = 0; b < kLoadBins; ++b)
        ok = ok && append(out, cap, len, "%02X", static_cast<unsigned>(l.bin[b]));
    return ok ? len : 0;
}

}  // namespace core
