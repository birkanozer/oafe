#pragma once

#include <cstddef>
#include <cstdint>

#include "oafe_pointing.hpp"

// The pointing model's points and fit (m25, plans/archive/m25-pointing-model/design.md "Points" and "The fit"): a ring of
// solved points for the active camera position and an unweighted least-squares fit of oafe_pointing's terms on the sky,
// in groups switched on by point count and spread, with one outlier pass. hw/Solve captures, pushes and clears.
namespace bridge
{
// One solve: the Drive's raw position (:XPR#, no model) read before the exposure and the solved centre.
struct PmPoint
{
    double haDeg;    // H_raw = LST - RA_raw, the Drive's LST, degrees
    double decDeg;   // d_raw
    int side;        // +1 home side, -1 flipped (the wire's 1 = flipped converts to -1; never pass the wire's 0/1)
    double dRaDeg;   // RA_solved - RA_raw (any wrap)
    double dDecDeg;  // d_solved - d_raw
    uint16_t epoch;  // the Drive's geometry epoch at the read
    uint32_t ms;
};

class Pointing
{
  public:
    static constexpr int kRing = 64;
    static constexpr double kMaxDecDeg = 85, kReplaceDeg = 2;
    // Conditioning: every term's variance inflation (the diagonal of the inverse of the column-scaled normal matrix)
    // at most this, i.e. its noise amplified at most ~32x over an orthogonal design; else the group does not pass.
    static constexpr double kMaxVif = 1000;

    // False (not stored): |d| > 85 or a non-finite value. A point of another epoch drops every point first (as
    // epochSeen). A point within 2 deg on the sky of a stored point on the same side replaces it; the ring keeps the
    // newest 64.
    bool add(const PmPoint &p);
    void epochSeen(uint16_t e);  // a different epoch than the points' drops every point
    void clear();
    int points() const { return n_; }

    struct Fit
    {
        bool ok;
        char group;       // 'A' IH, ID; 'B' + MA, ME; 'C' + CH, NP; 0 none
        const char *why;  // nullptr when ok; "few" (under 3 points), "worse" (rms after not below rms before), "cap"
                          // (a term over kMaxTermArcsec)
        oafe_pointing::Terms t;  // whole arcseconds (what :XPT carries), terms outside the group 0
        int used;                // points the fit used (after the outlier pass)
        int sides;               // the sides the used points cover, 2 or more each: bit 0 side +1, bit 1 side -1
        double rms0, rms1;       // arcmin over the used points: raw error on the sky, residual after t
    };
    // Groups C, B, A: the largest whose counts, spreads and conditioning pass (A always passes at 3 points). One
    // outlier pass (residual over 3 sigma and over 2'), then the groups are picked again on the points left.
    Fit fit() const;

  private:
    PmPoint p_[kRing];
    int n_ = 0;
    bool haveEpoch_ = false;
    uint16_t epoch_ = 0;
};

// The `pm` object of the /api/cam/solve status body: what the phone's card shows.
struct PmStatus
{
    bool on;      // the Drive applies a model (stays true until a :XPC# is confirmed)
    bool off;     // the user switched the model Off (until the Link reboots)
    bool finder;  // the camera position the points belong to
    int points;
    Pointing::Fit fit;
    uint16_t epoch;
};
// {"on":b,"state":"off|collect|nofit|fit","why":"few|worse|cap"|null,"pos":"eyepiece|finder","points":n,
//  "used":n,"sides":0..3,"group":"A|B|C"|null,"terms":[ih,id,ch,np,ma,me]|null,"rms0":x|null,"rms1":x|null,"epoch":n}
// state: off when the user switched it Off, else fit when a fit exists, collect while under 3 points, else nofit.
// terms in whole arcseconds (oafe_pointing::Term order), rms in arcmin; group, terms and rms are null without a fit.
bool pmBody(const PmStatus &s, char *out, size_t cap);
}  // namespace bridge
