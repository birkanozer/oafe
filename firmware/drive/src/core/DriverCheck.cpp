#include "core/DriverCheck.hpp"

#include <cstdio>

namespace core {

namespace {

// DRV_STATUS (TMC2209 datasheet)
constexpr uint32_t kOtpw = 1u << 0, kOt = 1u << 1;
constexpr uint32_t kShortA = (1u << 2) | (1u << 4), kShortB = (1u << 3) | (1u << 5);  // s2ga|s2vsa, s2gb|s2vsb
constexpr uint32_t kOla = 1u << 6, kOlb = 1u << 7, kStealth = 1u << 30, kStst = 1u << 31;
// GSTAT
constexpr uint8_t kReset = 1u << 0, kDrvErrOrUv = (1u << 1) | (1u << 2);

void bump(uint16_t &c)
{
    if (c < 65535)
        ++c;
}

bool open(uint16_t flagged, uint16_t n)
{
    return n >= 2 && static_cast<uint32_t>(flagged) * 2 >= n;
}

}  // namespace

void DriverAccum::add(uint32_t s)
{
    orBits |= s;
    if (s & (kStealth | kStst))  // open load only reads right in spreadCycle while moving
        return;
    bump(n);
    if (s & kOla)
        bump(olaN);
    if (s & kOlb)
        bump(olbN);
}

DriverHealth decodeDriver(bool uartOk, uint8_t gstat, const DriverAccum &a)
{
    if (!uartOk)
        return DriverHealth::NoUart;
    if (a.orBits & kShortA)
        return DriverHealth::ShortA;
    if (a.orBits & kShortB)
        return DriverHealth::ShortB;
    if (a.orBits & kOt)
        return DriverHealth::Overtemp;
    if (gstat & kDrvErrOrUv)
        return DriverHealth::DrvErr;
    if (gstat & kReset)
        return DriverHealth::Reset;
    const bool oa = open(a.olaN, a.n), ob = open(a.olbN, a.n);
    if (oa || ob)
        return oa && ob ? DriverHealth::OpenAB : (oa ? DriverHealth::OpenA : DriverHealth::OpenB);
    if (a.orBits & kOtpw)
        return DriverHealth::Hot;
    return a.n < 2 ? DriverHealth::NoSample : DriverHealth::Ok;
}

DriverCheck::DriverCheck()
{
    reset();
}

void DriverCheck::reset()
{
    for (uint8_t i = 0; i < kAxes; ++i)
        _res[i] = DriverHealth::Unknown, _last[i] = DriverAccum(), _gstat[i] = 0;
    _res[3] = DriverHealth::NotFitted;
    _idx = 0;
    _phase = Phase::Begin;
    _chopper = false;
}

void DriverCheck::start()
{
    if (_running)
        return;
    reset();
    _running = true;
}

void DriverCheck::cancel(DriverPort &p)
{
    if (!_running)
        return;
    if (_chopper)
        p.setTestChopper(axis(), false);
    _chopper = false;
    _res[axis()] = DriverHealth::Unknown;
    _running = false;
}

// Each case either makes its one port call and returns, or only moves on (non-UART) and loops.
void DriverCheck::step(DriverPort &p, uint32_t nowMs)
{
    while (_running)
    {
        const uint8_t ax = axis();
        switch (_phase)
        {
            case Phase::Begin:
                _steps = p.testSteps(ax);
                _acc = DriverAccum();
                _leg = 0;
                _noUart = _refused = _noProof = false;
                if (_steps == 0)
                {
                    _res[ax] = DriverHealth::NotFitted;
                    next();  // the new axis' first action in this same step
                    break;
                }
                _res[ax] = DriverHealth::Testing;
                _phase = Phase::Gstat;
                break;
            case Phase::Gstat:  // TMCStepper already retries every read, so one failed read is final
                if (!p.readGstat(ax, _gstat[ax]))
                {
                    _res[ax] = DriverHealth::NoUart;
                    next();
                }
                else  // reset: the driver lost its config; neither rewrite part of it nor move on it
                    _phase = _gstat[ax] & kReset ? Phase::Finish : Phase::Ifcnt0;
                return;
            case Phase::Ifcnt0:
                // Unreadable (TMCStepper rejects IFCNT 174, whose CRC is 0) while GSTAT was fine: skip the write proof
                _noProof = !p.readIfcnt(ax, _n0);
                _phase = Phase::Chopper;
                return;
            case Phase::Chopper:
                p.setTestChopper(ax, true);
                _chopper = true;
                _phase = _noProof ? Phase::Out : Phase::Ifcnt1;
                return;
            case Phase::Ifcnt1:
            {
                uint8_t n1 = 0;
                const bool ok = p.readIfcnt(ax, n1);
                if (ok && n1 != static_cast<uint8_t>(_n0 + 1))  // a real mismatch: the write did not land
                {
                    _noUart = true;
                    _phase = Phase::Finish;
                }
                else  // proven, or unreadable (IFCNT 174): skip the proof
                    _phase = Phase::Out;
                return;
            }
            case Phase::Out:
                if (!p.startMove(ax, _leg ? -_steps : _steps))
                {
                    _refused = true;
                    _phase = Phase::Finish;
                }
                else
                {
                    _legFrom = nowMs;
                    _phase = Phase::Sample;
                }
                return;
            case Phase::Sample:
                if (p.moving(ax) && static_cast<int32_t>(nowMs - _legFrom) < static_cast<int32_t>(kLegTimeoutMs))
                {
                    uint32_t v = 0;
                    if (p.readDrvStatus(ax, v))
                        _acc.add(v);
                    else  // the leg still finishes
                        _noUart = true;
                    return;
                }
                if (_leg == 0)  // the way back
                {
                    _leg = 1;
                    _phase = Phase::Out;
                }
                else
                    _phase = Phase::Finish;
                break;
            case Phase::Finish:
                if (_chopper)
                {
                    p.setTestChopper(ax, false);
                    _chopper = false;
                }
                _last[ax] = _acc;
                _res[ax] = _refused ? DriverHealth::Unknown : decodeDriver(!_noUart, _gstat[ax], _acc);
                next();
                return;
        }
    }
}

unsigned flaggedPercent(uint16_t flagged, uint16_t valid)
{
    if (flagged == 0)
        return 0;
    if (flagged >= valid)
        return 100;
    const unsigned p = (flagged * 100u + valid / 2u) / valid;
    return p < 1 ? 1 : (p > 99 ? 99 : p);
}

size_t formatDriverResult(char *out, size_t cap, const DriverCheck &c, uint8_t axis)
{
    if (axis >= DriverCheck::kAxes)
        return 0;
    const int len = snprintf(out, cap, "%u,%u,%u,%u,%u", static_cast<unsigned>(c.result(axis)),
                             flaggedPercent(c.flaggedA(axis), c.validSamples(axis)),
                             flaggedPercent(c.flaggedB(axis), c.validSamples(axis)), static_cast<unsigned>(c.validSamples(axis)),
                             static_cast<unsigned>(c.rawGstat(axis)));
    return len > 0 && static_cast<size_t>(len) < cap ? static_cast<size_t>(len) : 0;
}

}  // namespace core
