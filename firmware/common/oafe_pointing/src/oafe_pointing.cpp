#include "oafe_pointing.hpp"

#include <cmath>

namespace oafe_pointing
{
namespace
{
constexpr double kRad = 3.14159265358979323846 / 180.0;

// The one place the formula lives: per arcsecond of each term, row 0 = dH*cos d, row 1 = dD (arcsec).
template <typename R> void rows(R haDeg, R decDeg, int side, R c[2][kTerms], R &cosD)
{
    const R s  = side < 0 ? R(-1) : R(1);
    const R dc = decDeg > R(kPoleClampDeg) ? R(kPoleClampDeg) : (decDeg < -R(kPoleClampDeg) ? -R(kPoleClampDeg) : decDeg);
    const R sinD = std::sin(dc * R(kRad)), sinH = std::sin(haDeg * R(kRad)), cosH = std::cos(haDeg * R(kRad));
    cosD = std::cos(dc * R(kRad));
    c[0][IH] = cosD;
    c[0][ID] = 0;
    c[0][CH] = s;          // sec d * cos d
    c[0][NP] = s * sinD;   // tan d * cos d
    c[0][MA] = -cosH * sinD;
    c[0][ME] = sinH * sinD;
    c[1][IH] = 0;
    c[1][ID] = s;
    c[1][CH] = 0;
    c[1][NP] = 0;
    c[1][MA] = sinH;
    c[1][ME] = cosH;
}

template <typename R> R wrap360(R deg)
{
    R r = std::fmod(deg, R(360));
    if (r < 0)
        r += R(360);
    return r >= R(360) ? R(0) : r;  // -tiny + 360 rounds to 360
}

template <typename R> R clamp90(R deg)
{
    return deg > R(90) ? R(90) : (deg < R(-90) ? R(-90) : deg);
}

template <typename R> R absr(R x)
{
    return x < 0 ? -x : x;
}
}  // namespace

template <typename R> Shift<R> delta(const Terms &t, R haDeg, R decDeg, int side)
{
    R c[2][kTerms], cosD;
    rows(haDeg, decDeg, side, c, cosD);
    R x = 0, y = 0;  // arcsec on the sky
    for (int k = 0; k < kTerms; ++k)
    {
        x += c[0][k] * R(t.v[k]);
        y += c[1][k] * R(t.v[k]);
    }
    x /= R(3600);
    y /= R(3600);
    const R m = std::sqrt(x * x + y * y);
    if (!(m < R(1e30)))  // NaN or infinite: no shift rather than a wild GoTo
        return {R(0), R(0)};
    if (m > R(kMaxShiftDeg))
    {
        x *= R(kMaxShiftDeg) / m;
        y *= R(kMaxShiftDeg) / m;
    }
    return {x / cosD, y};
}

template <typename R> void skyFromRaw(const Terms &t, R lstDeg, R raRaw, R decRaw, int side, R &ra, R &dec)
{
    const Shift<R> s = delta(t, lstDeg - raRaw, decRaw, side);
    ra               = wrap360(raRaw - s.dHdeg);
    dec              = clamp90(decRaw + s.dDdeg);
}

template <typename R> void rawFromSky(const Terms &t, R lstDeg, R ra, R dec, int side, R &raRaw, R &decRaw)
{
    const R ha = lstDeg - ra;
    R h = ha, d = dec, dH = 0;
    for (int i = 0; i < 20; ++i)
    {
        const Shift<R> s = delta(t, h, d, side);
        const R nh = ha - s.dHdeg, nd = dec - s.dDdeg;
        const bool done = absr(nh - h) + absr(nd - d) < R(1e-5);  // 0.036"
        h  = nh;
        d  = nd;
        dH = s.dHdeg;
        if (done)
            break;
    }
    raRaw  = wrap360(ra + dH);  // ra + 0 stays ra exactly: zero terms are the identity
    decRaw = clamp90(d);
}

template <typename R> R basis(int term, int row, R haDeg, R decDeg, int side)
{
    if (term < 0 || term >= kTerms || row < 0 || row > 1)
        return 0;
    R c[2][kTerms], cosD;
    rows(haDeg, decDeg, side, c, cosD);
    return c[row][term];
}

template Shift<float> delta(const Terms &, float, float, int);
template Shift<double> delta(const Terms &, double, double, int);
template void skyFromRaw(const Terms &, float, float, float, int, float &, float &);
template void skyFromRaw(const Terms &, double, double, double, int, double &, double &);
template void rawFromSky(const Terms &, float, float, float, int, float &, float &);
template void rawFromSky(const Terms &, double, double, double, int, double &, double &);
template float basis(int, int, float, float, int);
template double basis(int, int, double, double, int);
}  // namespace oafe_pointing
