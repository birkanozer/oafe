#include "core/Pointing.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

namespace bridge
{
namespace op = oafe_pointing;

namespace
{
constexpr double kPi = 3.14159265358979323846, D2R = kPi / 180;
constexpr double kOutlierSigma = 3, kOutlierArcsec = 120;
// Term order inside a group: the first 2 are A, the first 4 B, all 6 C.
constexpr int kOrder[op::kTerms] = {op::IH, op::ID, op::MA, op::ME, op::CH, op::NP};

double wrap180(double deg) { return deg - 360 * std::floor((deg + 180) / 360); }

// The point's measured fit rows, arcsec (oafe_pointing.hpp: row 0 = -wrap180(dRA) cos d, row 1 = dD).
void measured(const PmPoint &p, double m[2])
{
    m[0] = -wrap180(p.dRaDeg) * std::cos(p.decDeg * D2R) * 3600;
    m[1] = p.dDecDeg * 3600;
}

double skyDistDeg(const PmPoint &a, const PmPoint &b)
{
    const double c = std::sin(a.decDeg * D2R) * std::sin(b.decDeg * D2R) +
                     std::cos(a.decDeg * D2R) * std::cos(b.decDeg * D2R) * std::cos((a.haDeg - b.haDeg) * D2R);
    return std::acos(c > 1 ? 1 : c < -1 ? -1 : c) / D2R;
}

// The point's residual on the sky, arcsec squared, after terms t (as the Drive applies them: delta, capped).
double resid2(const PmPoint &p, const op::Terms &t)
{
    double m[2];
    measured(p, m);
    const op::Shift<double> s = op::delta<double>(t, p.haDeg, p.decDeg, p.side);
    const double r0 = m[0] - s.dHdeg * std::cos(p.decDeg * D2R) * 3600, r1 = m[1] - s.dDdeg * 3600;
    return r0 * r0 + r1 * r1;
}

// Least squares for the first m terms of kOrder over the used points: normal equations accumulated point by point,
// columns scaled to a unit diagonal, Cholesky. False when a column is empty or a term's variance inflation (diagonal of
// the scaled inverse) passes Pointing::kMaxVif.
bool solve(const PmPoint *p, const bool *use, int n, int m, double x[op::kTerms])
{
    double N[op::kTerms][op::kTerms] = {}, b[op::kTerms] = {};
    for (int i = 0; i < n; ++i)
    {
        if (!use[i])
            continue;
        double y[2];
        measured(p[i], y);
        for (int r = 0; r < 2; ++r)
        {
            double a[op::kTerms];
            for (int k = 0; k < m; ++k)
                a[k] = op::basis<double>(kOrder[k], r, p[i].haDeg, p[i].decDeg, p[i].side);
            for (int j = 0; j < m; ++j)
            {
                b[j] += a[j] * y[r];
                for (int k = 0; k < m; ++k)
                    N[j][k] += a[j] * a[k];
            }
        }
    }
    double sc[op::kTerms];
    for (int k = 0; k < m; ++k)
    {
        if (!(N[k][k] > 0))
            return false;
        sc[k] = std::sqrt(N[k][k]);
    }
    double L[op::kTerms][op::kTerms] = {};  // Cholesky of the scaled matrix
    for (int j = 0; j < m; ++j)
        for (int k = 0; k <= j; ++k)
        {
            double s = N[j][k] / (sc[j] * sc[k]);
            for (int q = 0; q < k; ++q)
                s -= L[j][q] * L[k][q];
            if (j == k)
            {
                if (!(s > 0))
                    return false;
                L[j][j] = std::sqrt(s);
            }
            else
                L[j][k] = s / L[k][k];
        }
    auto cholSolve = [&](double *v) {  // L L^T v = v in place
        for (int j = 0; j < m; ++j)
        {
            for (int q = 0; q < j; ++q)
                v[j] -= L[j][q] * v[q];
            v[j] /= L[j][j];
        }
        for (int j = m - 1; j >= 0; --j)
        {
            for (int q = j + 1; q < m; ++q)
                v[j] -= L[q][j] * v[q];
            v[j] /= L[j][j];
        }
    };
    for (int k = 0; k < m; ++k)
    {
        double e[op::kTerms] = {};
        e[k] = 1;
        cholSolve(e);
        if (!(e[k] <= Pointing::kMaxVif))
            return false;
    }
    double z[op::kTerms];
    for (int k = 0; k < m; ++k)
        z[k] = b[k] / sc[k];
    cholSolve(z);
    for (int k = 0; k < op::kTerms; ++k)
        x[kOrder[k]] = k < m ? z[k] / sc[k] : 0;
    return true;
}

// The largest group whose count, spread and conditioning pass (A always does), fitted on the used points (no accept
// checks).
Pointing::Fit pick(const PmPoint *p, const bool *use, int n)
{
    Pointing::Fit f{};
    int used = 0, sideP = 0, sideM = 0;
    double dMin = 90, dMax = -90, h[Pointing::kRing];
    for (int i = 0; i < n; ++i)
    {
        if (!use[i])
            continue;
        h[used++] = p[i].haDeg - 360 * std::floor(p[i].haDeg / 360);
        (p[i].side < 0 ? sideM : sideP)++;
        dMin = std::fmin(dMin, p[i].decDeg);
        dMax = std::fmax(dMax, p[i].decDeg);
    }
    f.used  = used;
    f.sides = (sideP >= 2 ? 1 : 0) | (sideM >= 2 ? 2 : 0);
    if (used < 3)
    {
        f.why = "few";
        return f;
    }
    // H spread on the circle: 360 minus the largest gap between neighbours (sorted), so 23 h and 1 h are 2 h apart.
    for (int i = 1; i < used; ++i)
        for (int j = i; j > 0 && h[j - 1] > h[j]; --j)
            std::swap(h[j - 1], h[j]);
    double gap = h[0] + 360 - h[used - 1];
    for (int i = 1; i < used; ++i)
        gap = std::fmax(gap, h[i] - h[i - 1]);
    const double hSpread = 360 - gap, dSpread = dMax - dMin;
    const bool needB = used >= 6 && hSpread >= 45 && dSpread >= 20;
    const bool needC = needB && used >= 10 && ((sideP >= 2 && sideM >= 2) || dSpread >= 40);
    double x[op::kTerms] = {};
    if (needC && solve(p, use, n, 6, x))
        f.group = 'C';
    else if (needB && solve(p, use, n, 4, x))
        f.group = 'B';
    else
    {
        // A's columns (cos d, 0) and (0, s) are orthogonal and non-empty at |d| <= 85: 3 points always solve it.
        solve(p, use, n, 2, x);
        f.group = 'A';
    }
    f.ok = true;
    for (int k = 0; k < op::kTerms; ++k)
        f.t.v[k] = static_cast<float>(std::round(x[k]));  // whole arcseconds, as :XPT carries them
    double s0 = 0, s1 = 0;
    for (int i = 0; i < n; ++i)
    {
        if (!use[i])
            continue;
        double y[2];
        measured(p[i], y);
        s0 += y[0] * y[0] + y[1] * y[1];
        s1 += resid2(p[i], f.t);
    }
    f.rms0 = std::sqrt(s0 / used) / 60;
    f.rms1 = std::sqrt(s1 / used) / 60;
    return f;
}
}  // namespace

bool Pointing::add(const PmPoint &p)
{
    if (!std::isfinite(p.haDeg) || !std::isfinite(p.decDeg) || !std::isfinite(p.dRaDeg) ||
        !std::isfinite(p.dDecDeg) || std::fabs(p.decDeg) > kMaxDecDeg)
        return false;
    epochSeen(p.epoch);
    PmPoint q = p;
    q.side    = p.side < 0 ? -1 : 1;
    int drop  = n_ == kRing ? 0 : -1;  // full: the oldest goes
    for (int i = 0; i < n_; ++i)
        if (p_[i].side == q.side && skyDistDeg(p_[i], q) < kReplaceDeg)
            drop = i;
    if (drop >= 0)
    {
        std::memmove(&p_[drop], &p_[drop + 1], sizeof(PmPoint) * static_cast<size_t>(n_ - drop - 1));
        --n_;
    }
    p_[n_++] = q;
    return true;
}

void Pointing::epochSeen(uint16_t e)
{
    if (!haveEpoch_ || e != epoch_)
        n_ = 0;
    haveEpoch_ = true;
    epoch_     = e;
}

void Pointing::clear() { n_ = 0; }

Pointing::Fit Pointing::fit() const
{
    bool use[kRing];
    for (int i = 0; i < n_; ++i)
        use[i] = true;
    Fit f = pick(p_, use, n_);
    if (!f.ok)
        return f;
    // One outlier pass: residual over 3 sigma (the rms of all residuals) and over 2'.
    double r2[kRing], s = 0;
    for (int i = 0; i < n_; ++i)
        s += r2[i] = resid2(p_[i], f.t);
    const double lim2 = std::fmax(kOutlierSigma * kOutlierSigma * s / n_, kOutlierArcsec * kOutlierArcsec);
    bool dropped = false;
    for (int i = 0; i < n_; ++i)
        if (r2[i] > lim2)
            use[i] = false, dropped = true;
    if (dropped)
    {
        f = pick(p_, use, n_);
        if (!f.ok)
            return f;
    }
    for (float v : f.t.v)
        if (std::fabs(v) > op::kMaxTermArcsec)
        {
            f.ok  = false;
            f.why = "cap";
            return f;
        }
    if (!(f.rms1 < f.rms0))
    {
        f.ok  = false;
        f.why = "worse";
    }
    return f;
}

bool pmBody(const PmStatus &s, char *out, size_t cap)
{
    size_t n = 0;
    bool ok  = true;
    auto put = [&](const char *fmt, auto... v) {
        const int k = std::snprintf(out + n, cap - n, fmt, v...);
        ok          = ok && k >= 0 && n + static_cast<size_t>(k) < cap;
        if (ok)
            n += static_cast<size_t>(k);
    };
    const Pointing::Fit &f = s.fit;
    const char *state      = s.off ? "off" : f.ok ? "fit" : f.why && !std::strcmp(f.why, "few") ? "collect" : "nofit";
    put("{\"on\":%s,\"state\":\"%s\",", s.on ? "true" : "false", state);
    if (f.why)
        put("\"why\":\"%s\",", f.why);  // a fixed token (Pointing::Fit)
    else
        put("%s", "\"why\":null,");
    put("\"pos\":\"%s\",\"points\":%d,\"used\":%d,\"sides\":%d,", s.finder ? "finder" : "eyepiece", s.points, f.used,
        f.sides);
    if (f.ok)
    {
        put("\"group\":\"%c\",\"terms\":[", f.group);
        for (int k = 0; k < op::kTerms; ++k)
            put(k ? ",%d" : "%d", static_cast<int>(f.t.v[k]));
        put("],\"rms0\":%.2f,\"rms1\":%.2f,", f.rms0, f.rms1);
    }
    else
        put("%s", "\"group\":null,\"terms\":null,\"rms0\":null,\"rms1\":null,");
    put("\"epoch\":%u}", static_cast<unsigned>(s.epoch));
    return ok;
}
}  // namespace bridge
