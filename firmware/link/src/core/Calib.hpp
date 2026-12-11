#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Stack.hpp"

// The binned frames' calibration (design plans/archive/camera/design.md §5), following the PC reference
// (plans/archive/camera/reference/calib.py, export_stacks.py) and its listed deviations (§5.6). Binned frame 1280x948, GRBG:
// same-colour neighbours at offsets +-2, adjacent photosites at +-1. Units: ADU above black; int16 samples and strip
// values are ADU x 16. Callers own every buffer (sizes below); nothing here allocates.
namespace bridge
{
constexpr int kCalibW = 1280, kCalibH = 948;
// Called by the long loops (calibFrame, the master prep, the stack rule) once per 100 ms of work by calibClockUs, or
// with no clock every 64 rows and after each pass over the samples: the device sets it to a one-tick delay so the idle
// task runs (task watchdog: the camera and stack tasks do seconds of this on core 0 without blocking); null on the host.
extern void (*calibYield)();
// The step timing's clock (µs): the device sets it to esp_timer_get_time; null on the host (every step time 0).
extern int64_t (*calibClockUs)();
constexpr int kCalibStride = 7;                // a sample is every 7th free pixel in raster order (the first one too)
constexpr int16_t kCalibNone = INT16_MIN;      // a dropped sample, or a strip value with no frame behind it
constexpr int kCalibHalo = 17;                 // rows a strip needs on each side for the stack rule
constexpr uint32_t kCalibRefused = UINT32_MAX;  // calibCombine: n outside 1-50, nothing written
constexpr int kStarScale = 4, kStarPed = 1024;  // star image: ADU x 4 above its local background, plus a pedestal

// The sensor's usable area of the 1280x948 frame (calib.py VALID): rows 12 and up, columns 64-1243.
constexpr int kCalibValidX0 = 64, kCalibValidX1 = 1244, kCalibValidY0 = 12;
bool calibValid(int x, int y);
// The star pixels (cell x cell binned pixels each, 2 for a binned run's star image) whose whole cell is valid:
// x in [x0, x1), y in [y0, y1). The star search looks only there (core/Stack stackFindStars' window).
struct CalibWin
{
    int x0, y0, x1, y1;
};
constexpr CalibWin calibStarWin(int cell)
{
    return CalibWin{(kCalibValidX0 + cell - 1) / cell, (kCalibValidY0 + cell - 1) / cell, kCalibValidX1 / cell,
                    kCalibH / cell};
}

// The bias frames of a dark run (hw/Session capture): kCalibBiasFrames frames at kCalibBiasExp s at the run's gain,
// not saved. A frame's median over the valid pixels (8-bit ADU, a 256-bin histogram; `stride` bytes per row of the
// 1280x948 frame), then the run's bias: the median of the n frame medians (an even n: the mean of the middle two),
// -1 for n < 1.
constexpr double kCalibBiasExp = 0.01;
constexpr int kCalibBiasFrames = 10;
int calibFrameMedian(const uint8_t *frame, size_t stride);  // not reentrant (a static histogram)
double calibBias(const int *medians, int n);

inline bool calibBit(const uint8_t *bits, size_t i) { return (bits[i >> 3] >> (i & 7)) & 1; }

// Work buffer of the masked high-pass (int64 words): rolling column sums, pass 1's two histograms (packed).
// The box reflects once at each edge: a frame needs 8 or more pixels per plane each way.
inline size_t calibWorkWords(int w) { return 4u * w > 4096 ? 4u * w : 4096; }
inline size_t calibSampleCap(int w, int h) { return static_cast<size_t>(w) * h / kCalibStride + 1; }

// hp(A) (highpass: per Bayer plane, A minus the mean of the free pixels in the 15x15-plane-pixel box around it,
// reflected at the frame's edges) for rows [y0, y1) into out; a starts at row ya and holds rows [y0-14, y1+14)
// clipped to the frame.
void calibHighpass(const float *a, int w, int h, int ya, int y0, int y1, const uint8_t *free, int64_t *work,
                   float *out);

// Row y of an image streamed from the card (w floats). Asked for in rising order of the largest y asked so far, never
// more than 31 rows below it: a ring of 32 rows is enough.
using CalibRowFn = const float *(*)(void *ctx, int y);

// Master prep (design §5.2) from the excess X = D - bias, in two passes over its rows.
struct CalibPrep
{
    int w, h;
    uint8_t *free;    // w*h bits: valid and X below its 99.9th percentile over the valid pixels
    int16_t *x;       // hp(X) at the samples, ADU x 16; calibSampleCap(w, h)
    size_t nx;
    uint32_t *hot;    // master hot list (pixel indexes, raster order), up to hotCap (w*h/100 + 1 holds the top 1 %)
    size_t hotCap, nHot;
    int16_t *binX;    // X summed per 2x2 cell, (w/2)*(h/2), ADU x 16
    int64_t *work;    // calibWorkWords(w)
    int freeBin, hotBin;  // pass 1's thresholds (1/16 ADU bins)
    uint32_t usMedian = 0, usBox = 0;  // step times of both passes (calibClockUs): the 8-neighbour medians, pass 2's box
};
// Pass 1: the 99.9th percentile of X over the valid pixels and the 99th of its excess over the median of the 8
// same-colour neighbours over the whole frame (4096-bin histograms in `work`).
void calibPrepPass1(CalibPrep &p, CalibRowFn row, void *ctx);
// Pass 2: the free mask, hp(X) at the samples, the hot list (excess above the 99th percentile), the binned X.
void calibPrepPass2(CalibPrep &p, CalibRowFn row, void *ctx);

// Master dark rows as stored (the stack's FITS: big-endian floats, mean ADU / 255) to the excess X = D - bias, ADU; a NaN
// gives 0. n values.
void calibMasterRows(const uint8_t *be32, size_t n, float bias, float *x);

// hp(L) of a frame (ADU, in memory) at the samples of `free` into y (ADU x 16). Returns the sample count.
size_t calibHpSamples(const uint8_t *L, int w, int h, const uint8_t *free, int64_t *work, int16_t *y);

// k = sum(x y) / sum(x x) over the kept samples, three fits, after fits 1 and 2 kept = |y - k x| < 4 max(s, 0.3) with
// s the MAD of the residual over the kept (fit_k). Samples at kCalibNone are skipped. Guard: fewer than 2000 kept, k
// outside 0.2-5, a standard error over 0.05 or no leverage -> prevK and fallback.
struct CalibFit
{
    float k;
    bool fallback;
    size_t kept;
    float se;  // standard error of the slope through the origin
};
CalibFit calibFitK(const int16_t *x, const int16_t *y, size_t n, float prevK);

// max(1.4826 MAD of r = y - k x over the samples left, 0.3), ADU (frame_sigma).
float calibFrameSigma(const int16_t *x, const int16_t *y, size_t n, float k);
// y becomes its residual y - k x in place (dropped samples stay dropped): frame 1's r1 for the temporal sigma.
void calibResidual(const int16_t *x, int16_t *y, size_t n, float k);
// std of (r2 - r1) over the samples present in both, each clipped to +-20 ADU, / sqrt 2, at least 0.3 (ADU).
float calibTemporalSigma(const int16_t *r1, const int16_t *r2, size_t n);

// A frame pixel near a star: its 2x2 cell within 4 star-image px (square) of the star's position.
bool calibNearStar(int x, int y, const Star *s, int n);
// Drops (kCalibNone) the samples of `free` near a star. Returns how many it dropped.
size_t calibDropNearStars(const uint8_t *free, int w, int h, const Star *s, int n, int16_t *y);
// The stack rule's free mask: valid and not near a star.
void calibFreeMask(int w, int h, const Star *s, int n, uint8_t *bits);

// Star image (w/2 x h/2): per 2x2 cell the sum of (L - bias), minus k x binX (when not null), minus the local
// background (medians on a 16-cell grid, interpolated), x kStarScale + kStarPed; cells with an invalid pixel at the
// pedestal. work: calibStarWork(w, h) floats.
inline size_t calibStarWork(int w, int h) { return static_cast<size_t>((w / 2 + 15) / 16) * ((h / 2 + 15) / 16) + 256; }
void calibStarImage(const uint8_t *L, int w, int h, float bias, float k, const int16_t *binX, uint16_t *img,
                    float *work);
// Master check: drops a star where k x the binned X at its cell, above the X level around it (the median of the 5x5
// border), exceeds 30 % of its flux. Returns the stars kept (order kept).
int calibMasterCheck(Star *s, int n, const int16_t *binX, int bw, int bh, float k);

// The camera task's calibration of a run's light frames (design §5.1-§5.4), state from frame to frame. x and binX null:
// no master (k not fitted, 0; the star image without the dark terms; free = the valid pixels, calibFreeMask with no
// stars). starWork null: no star image (a dark run: samples only, for the temporal sigma).
struct CalibRun
{
    int w, h;
    const uint8_t *free;    // the prep's mask
    const int16_t *x;       // the prep's hp(X) samples, or nullptr
    const int16_t *binX;    // the prep's binned X, or nullptr
    float bias;             // ADU, the star image's
    int64_t *work;          // calibWorkWords(w)
    float *starWork;        // calibStarWork(w, h), or nullptr
    int16_t *y;             // calibSampleCap(w, h): the frame's hp(L), then its residual
    int16_t *r1;            // calibSampleCap(w, h): frame 1's residual (frames 1-2), or nullptr (a single frame)
    float k             = 1;  // the last k: the next fit's fallback (1 for frame 1)
    float temporalSigma = 0;  // ADU, set at frame 2; 0 = not measured
};
// calibFrame's step times, µs (calibClockUs): hp(L) at the samples (box mean included), both k fits, the star image,
// the star search with the master check, the samples near the stars dropped, the frame and temporal sigma.
struct CalibSteps
{
    uint32_t hp, fit, starImage, search, drop, sigma;
};
struct CalibFrame
{
    float k;        // the k used (the fallback's on a failed fit; 0 with no master)
    bool fallback;  // the fit guard gave the previous k
    float sigma;    // the frame sigma, ADU
    int stars;      // found in `win` of the star image (stackFindStars, at most max) and kept by the master check
    CalibSteps us{};
};
// One frame L (ADU, w x h in memory; frame counts from 1): hp(L) at the samples, the k fit, the star image (img, w/2 x
// h/2) and its stars, the master check, the samples near the stars dropped and k fitted again, the frame sigma; frames 1
// and 2 the temporal sigma.
CalibFrame calibFrame(CalibRun &r, const uint8_t *L, int frame, uint16_t *img, Star *stars, int max, CalibWin win);

// List repair (repair_frame) on calibrated rows C (ADU) with their raw rows L, both starting at row ya and holding
// rows [y0-4, y1+4) clipped to the frame: the hot-list pixels of rows [y0, y1) whose C is more than 3 sf above the
// median of their 8 same-colour neighbours, or whose L is 255, take the median of their neighbours that are not bad.
// The halo rows must be unrepaired (as calibrated): rows +-2 beyond the strip are judged too.
// flags: nHot bytes. Returns the bad pixels in [y0, y1).
int calibListRepair(float *C, const uint8_t *L, int w, int h, int ya, int y0, int y1, const uint32_t *hot,
                    size_t nHot, float sf, uint8_t *flags);

// Stack rule (prot_rule, T 6, Tc 4) on combined rows S (ADU) starting at row ya, holding rows [y0-17, y1+17)
// clipped to the frame (kCalibHalo); writes rows [y0, y1) repaired to out. free: calibFreeMask. mask: (y1-y0+4)*w
// bits. scratch: max((y1-y0)*w/5 + 1, 3*w) floats. The adjacent-photosite test takes each photosite above its own
// plane's background (the reference's per-colour form since 2026-12-09).
struct CalibRule
{
    int hot, cold;
    float sigma;
};
CalibRule calibStackRule(const float *S, int w, int h, int ya, int y0, int y1, const uint8_t *free, int64_t *work,
                         uint8_t *mask, float *scratch, float *out);

// The stack rule kCalibLag rows behind the combine (design §5.3; kCalibHalo rows rounded up, so every part stays even):
// combined rows go in strip by strip (calibRuleNext, write them, calibRuleAdd), the rule runs on each part whose halo is
// in, at most r rows a call, and emit gets the repaired rows in order. The halo is always the unrepaired combined rows,
// so a strip boundary changes nothing but the per-part sigma.
constexpr int kCalibLag = kCalibHalo + 1;
inline size_t calibRuleCap(int r) { return static_cast<size_t>(r + 2 * kCalibLag); }  // rows of S
using CalibEmit = bool (*)(void *ctx, int y0, float *rows, int n);
struct CalibRuleRun
{
    int w, h, r;     // r: the most rows a push and a rule call take (even)
    float *S;        // calibRuleCap(r) rows
    const uint8_t *free;
    int64_t *work;   // calibWorkWords(w)
    uint8_t *mask;   // (r + 4) * w bits
    float *scratch;  // max(r * w / 5 + 1, 3 * w)
    float *out;      // r rows
    int sa = 0, sb = 0, next = 0;  // S holds rows [sa, sb); the rule's next row
    int hot = 0, cold = 0;
    float sigmaMin = 0, sigmaMax = 0;
};
// Where the next n (<= r, even) combined rows go (rows no part needs any more are dropped first).
float *calibRuleNext(CalibRuleRun &q, int n);
// The n rows are written: the rule on every part it can do now. False when emit failed.
bool calibRuleAdd(CalibRuleRun &q, int n, CalibEmit emit, void *ctx);

// One frame's calibrated rows C = L - bias - k (D / 256 - bias) (D: the master's rows, ADU x 256 as core/Stack
// stackDarkFrom32; nullptr: C = L, no master). n values.
void calibApply(const uint8_t *L, const uint16_t *D, size_t n, float bias, float k, float *C);
// One calibrated row into the combine's values: reference row y takes frame row y + dy (C), out[x] = C[x + dx] as
// ADU x 16; kCalibNone where x + dx is outside the row, or where a valid reference pixel would take an invalid frame
// pixel (calibValid: the sensor's border never moves into the valid area). Returns the values written (the
// denominator of the rejected share); with validOnly only those at valid reference pixels (rejected_pct over the
// sensor's valid area, as calibCombine's y0).
int calibShiftRow(const float *C, int w, int y, int dx, int dy, int16_t *out, bool validOnly = false);

// Combine (sigma_clip_mean, kappa 3, 3 rounds) of n frames' values v[(i*m + j)] (ADU x 16, kCalibNone skipped) into
// out[j] (ADU), j < m: 5 values or more are clipped around their median with s = max(MAD, floor), fewer are averaged.
// Returns the values rejected, or kCalibRefused for n outside 1-50 (more frames: the two-pass functions below).
// y0 >= 0: the m values are rows y0... of the kCalibW-wide frame and only rejections at valid pixels count.
uint32_t calibCombine(const int16_t *v, int n, size_t m, float floorAdu, float *out, int y0 = -1);
// More than 50 frames, two passes over each frame's values: Welford mean and M2, then the mean of the values within
// 3 max(std, floor) of the mean; calibClipEnd writes the result and returns the values rejected.
// mean, m2, cnt (pass 1) and sum, kept (pass 2) start at 0: the caller zeroes them.
void calibWelford(const int16_t *v, size_t m, float *mean, float *m2, uint16_t *cnt);
void calibClipAdd(const int16_t *v, size_t m, const float *mean, const float *m2, const uint16_t *cnt, float floorAdu,
                  float *sum, uint16_t *kept);
uint32_t calibClipEnd(size_t m, const float *mean, const uint16_t *cnt, const float *sum, const uint16_t *kept,
                      float *out, int y0 = -1);
}  // namespace bridge
