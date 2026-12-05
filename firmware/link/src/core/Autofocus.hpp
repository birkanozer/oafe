#pragma once

#include <cstddef>
#include <cstdint>

#include "BridgeConfig.hpp"

// Autofocus, the pure half (hw/Autofocus runs it): the star's half-flux diameter in a grayscale crop, the sweep plan,
// the V-curve fit and the /api/focus/auto bodies.
namespace bridge
{
constexpr uint8_t kAfSaturated = 250;  // a star pixel this bright counts as clipped (JPEG rarely gives exactly 255)

struct StarMeasure
{
    bool found;      // a star stands out of the background and its aperture closes inside the crop
    bool saturated;  // its brightest pixel >= kAfSaturated
    float hfd;       // half-flux diameter, pixels: 2 * flux-weighted mean radius (2.507 sigma for a Gaussian)
    float x, y;      // flux centroid, pixels from the crop's top left (pixel centres at integers)
    float flux;      // background-subtracted sum inside the aperture
    float radius;    // aperture radius used
    float bg;        // local background (median of a ring outside the aperture)
    float noise;     // the crop's noise sigma (MAD), at least 1
};

// The brightest star in `gray` (w*h bytes, rows packed): hot pixels (a pixel over 3x its brightest neighbour's height
// above the background) are flattened in place, the star is the brightest 3x3 box, its aperture grows (re-centring on
// the centroid) until it holds that box and the ring around it is flat, then the background is the median of a ring
// just outside (local, so a sky gradient does not count as flux).
// Not found: no box 4 noise sigmas over the median, an aperture reaching the crop's edge, or no positive flux.
StarMeasure measureStar(uint8_t *gray, int w, int h);

// ---- Sweep ----
struct AfPlan
{
    int32_t first;  // lowest position
    int32_t step;
    int count;  // positions first, first + step, ...
};
// pos-range/2 .. pos+range/2 clamped to 0..max, every `step`. False when range or step < 1, or the clamped sweep holds
// fewer than kAfMinSamples or more than kAfMaxSamples positions.
bool afPlan(int32_t pos, int32_t range, int32_t step, int32_t max, AfPlan &out);
// Where an upward approach to `target` starts: kAfBacklash or the focus backlash setting below it, whichever is larger,
// not under 0. With the backlash set the motor also takes the slack up itself; the one-sided approach stays as the
// safety margin for a setting that is a little short.
int32_t afApproach(int32_t target, int32_t backlash = 0);

struct AfSample
{
    int32_t pos;
    float hfd;
    bool saturated;
};

enum class AfFit : uint8_t
{
    Ok,
    NoStar,     // fewer than 3 samples with a star
    Saturated,  // a sample the fit uses is clipped
    NoMinimum,  // smallest HFD at an end, a flat curve (ends within 10 % of it), or a fit without a vertex inside
};
struct AfResult
{
    AfFit fit;
    int32_t best;  // Ok: the fitted best position
};
// `s`: the samples with a star, in increasing pos. Fits HFD^2 = a u^2 + b u + c (a hyperbola in HFD, the V-curve's
// shape) by least squares weighted by 1/HFD^4 on the run of samples around the smallest HFD within 2.5x of it (at least
// one each side); best = the vertex, which must lie inside that run.
AfResult afFit(const AfSample *s, int n);
const char *afFitError(AfFit f);  // "nostar", "saturated", "nominimum" ("" for Ok)

// ---- API ----
enum class AfOp : uint8_t
{
    Bad,
    Start,
    Stop
};
struct AfRequest
{
    AfOp op;
    int32_t range;  // 0 = Auto (afAutoFill)
    int32_t step;   // 0 = Auto
    bool lease;     // the run ends when its status is not read for cfg::kRunLeaseMs (core/Lease)
};
// POST /api/focus/auto: {"start":true,"range":n,"step":n} (1 <= step <= range <= cfg::kFocusMaxSteps, integers; either
// or both may be left out: Auto) or {"stop":true}; exactly one of start/stop; "lease":true optional with start. Other
// keys are ignored.
AfRequest parseAfPost(const char *body, size_t n);
// Fills an Auto (0) range and/or step: step = two critical focus zones (4.88 x 0.55 um x fRatio^2) in half steps
// (perMm half steps per mm of drawtube), at least cfg::kAfAutoMinStep; range = (cfg::kAfAutoSamples - 1) steps, at most
// maxSteps. A typed step gives the range from it and a typed range the step. No focal ratio or scale (<= 0): the fixed
// cfg::kAfAutoRange / kAfAutoStep. afPlan still checks the result.
void afAutoFill(double fRatio, double perMm, int32_t maxSteps, int32_t &range, int32_t &step);

enum class AfState : uint8_t
{
    Idle,
    Running,
    Done,
    Failed
};
struct AfStatus
{
    AfState state;
    const AfSample *samples;  // the samples with a star so far
    int count;
    bool hasBest;
    int32_t best;
    const char *error;  // Failed: a fixed token (no escaping)
};
// GET /api/focus/auto: {"state":"idle|running|done|failed","samples":[[pos,hfd],...],"best":n|null[,"error":"..."]}
// (hfd with 2 decimals; error only when failed). False when it does not fit cap (with NUL).
bool afStatusJson(const AfStatus &s, char *out, size_t cap);
}  // namespace bridge
