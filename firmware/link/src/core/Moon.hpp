#pragma once

#include <cstdint>

#include "core/Session.hpp"

// Moon sessions (m23, plans/archive/m23-moon-sessions/design.md): the disc meter's exposure ladder, the disc finder on the
// binned luminance, the refusals and the per-frame drop verdict. hw/Session wires them.
namespace bridge
{
// The meter: up to kMoonProbes probes at x1 in whole sensor lines (powers of two, 1..kMoonLinesMax), the first at
// kMoonFirstLines; the statistic is the kMoonMeterPx-th brightest stored pixel (8-bit RAW), aimed at kMoonTargetAdu
// above the raw black kAutoBlackAdu; kAutoSatAdu or more is clipped. A frame percentile would land on the sky: a 2-day
// crescent at 25 mm lights ~0.3 % of the frame.
constexpr int kMoonProbes = 4, kMoonFirstLines = 16, kMoonLinesMax = 256, kMoonTargetAdu = 200, kMoonMeterPx = 2000;
// The disc needs this many lit binned pixels: the meter's kMoonMeterPx stored pixels fill at most this many 2x2 cells,
// so the metered statistic always lies in an accepted disc. A thinner crescent is refused.
constexpr int kMoonMinPx = kMoonMeterPx / 4;
// The disc's peak (99.9 % point) must stand this far over its background (10 % point), in binned units (stackBinRow
// sums: 4 stored pixels at cell 2, pedestal ~268): cap-on noise spreads ~20, a metered Moon ~500.
constexpr int kMoonPeakFloor = 64;
constexpr int kMoonEdgePx    = 2;   // a lit pixel this close to the window's edge: cut by the frame
constexpr int kMoonBigPct    = 85;  // a disc box over this share of the window's width or height: too big
constexpr int kMoonSkipPct   = 25;  // a frame's lit count outside +-this of the reference's: dropped

// The ADU of the kMoonMeterPx-th brightest pixel of a 256-bin histogram (0 when fewer pixels).
int moonMeterStat(const uint32_t hist[256]);

// The next probe from one at `lines` with statistic `stat`; `probesTaken` counts this one. Clipped
// (stat >= kAutoSatAdu): lines / 4 (at least 1). Else lines x (target - black) / (stat - black), down to the ladder
// (a stat at or below the black: kMoonLinesMax). `locked` when the next equals `lines` (1 line still clipped included) or at
// kMoonProbes; `lines` is then the exposure to lock, always one measured below clipping: this probe's, or when it clipped
// `lastGood` (the last earlier unclipped probe's lines, 0 = none; a locked 0 is refused as nomoon).
struct MoonStep
{
    int lines;
    bool locked;
};
MoonStep moonProbeNext(int lines, int stat, int probesTaken, int lastGood);

// The disc on a binned luminance (stackBinRow output, w x h) inside the window [wx0, wx1) x [wy0, wy1), positions in
// whole-image binned px. Background = the window's 10 % point (at the size limit the disc covers ~45 % of it), peak =
// its 99.9 % point, threshold halfway; lit = over it. `n` lit pixels, centroid (cx, cy) and box [x0..x1] x [y0..y1]
// (inclusive). `found`: n >= kMoonMinPx and peak - background >= kMoonPeakFloor. `edge`: a lit pixel within kMoonEdgePx
// of the window's edge. `big`: the box over kMoonBigPct of the window's width or height. `sharp`: the mean squared
// 4-neighbour Laplacian over the lit pixels (inside the window's border) / (their mean above the background)^2, so
// the exposure barely moves it and blur lowers it; only its order matters.
struct MoonDisc
{
    float cx, cy;
    int n;
    int x0, y0, x1, y1;
    bool found, edge, big;
    float sharp;
};
MoonDisc moonDisc(const uint16_t *lum, int w, int h, int wx0, int wy0, int wx1, int wy1);

// The start's refusal: nullptr (go), "nomoon" (not found), "moonbig" (before edge: it cannot be centred to fit),
// "moonedge".
const char *moonRefusal(const MoonDisc &d);

// A frame's drop against the reference (the first frame that passed): nullptr (keep), "nodisc", "edge", "size" (n
// outside +-kMoonSkipPct of the reference's), "shift" (over a tenth of binW / binH, as stackConfident).
const char *moonFrameSkip(const MoonDisc &ref, const MoonDisc &d, int binW, int binH);
}  // namespace bridge
