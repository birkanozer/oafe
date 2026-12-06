#pragma once

#include <cstddef>
#include <cstdint>

// The pure math of the session stacker (hw/Session): alignment on a binned luminance (one value per 4x4 CFA block),
// translation by star voting, mean accumulation of shifted rows, a superpixel colour preview and its stretch.
// The mount is equatorial, so frames differ by a translation only (no field rotation).
namespace bridge
{
constexpr int kStackBin = 4;  // binned pixel = 4x4 frame pixels (2x2 Bayer cells)

struct Star
{
    float x;     // binned pixels
    float y;
    float flux;  // background-subtracted sum
};

// One binned row from 4 frame rows (ADU, `stride` bytes apart, width w): out[i] = sum of the 4x4 block at x = 4i,
// w / 4 values.
void stackBinRow(const uint8_t *row0, size_t stride, int w, uint16_t *out);

// Background and noise of a binned image (median and 1.4826 * MAD over a sample), then local maxima above bg + 8 sigma
// with at least 3 of their 8 neighbours above bg + 3 sigma (a hot pixel lights a single binned pixel), centroided over
// 5x5 (background subtracted), brightest first, at most `max`, none within 3 pixels of the edge.
int stackFindStars(const uint16_t *img, int w, int h, Star *out, int max);

// The translation from the reference stars to a frame's (frame = ref + d), binned pixels: each pair votes, the offset
// with the most pairs within `tol` wins and is refined to their mean. False when fewer than min(3, nRef, nFrm) pairs
// (at least 1) agree.
bool stackOffset(const Star *ref, int nRef, const Star *frm, int nFrm, float tol, float &dx, float &dy, int &matches);

// A binned offset as a full-resolution shift, rounded to an even number so the Bayer pattern stays in place.
int stackEvenShift(float binned);

// The alignment the stacker uses: the even full-resolution shift of a frame to the reference, or false (zero offset)
// when it is not confident: fewer than 3 stars on either side, fewer agreeing pairs than half the smaller list, or a
// shift over a tenth of the binned frame (binW x binH). Noise or a lit scene never shifts a frame by mistake.
bool stackAlign(const Star *ref, int nRef, const Star *frm, int nFrm, int binW, int binH, int &dx, int &dy);

// stackAlign's confidence rule on a stackOffset result (tolerance 1.5): `found` and its offset (binned) and matches.
// The session computes the offset once and hands it to the guider too (core/Guide).
bool stackConfident(int nRef, int nFrm, bool found, float fx, float fy, int matches, int binW, int binH);

// The rows [ra, rb) of the reference strip [y0, y0+n) whose frame row (r + dy) lies inside 0..h-1. False when none.
bool stackRowRange(int y0, int n, int dy, int h, int &ra, int &rb);

// Pass 2: adds one frame row (ADU, width w) into a strip row of the reference: ref x takes frame x + dx where that is
// inside 0..w-1.
void stackAddRow(const uint8_t *adu, int w, int dx, float *sum, uint16_t *count);

// The same with a master dark row (`dark`, ADU * 256, the frame's own sensor columns): ref x takes frame x + dx minus
// the dark at x + dx, so a hot pixel is removed where the sensor has it, before the shift.
void stackAddRowDark(const uint8_t *adu, const uint16_t *dark, int w, int dx, float *sum, uint16_t *count);

// Master dark rows as stored (core/Fits fitsRowF32: big-endian floats, mean ADU / 255) to ADU * 256, clamped to
// 0..65535.
void stackDarkFrom32(const uint8_t *be32, size_t n, uint16_t *dark);

// Frame rows as stored (core/Fits fitsRow16, big-endian, BZERO 32768, ADU << 8) back to ADU.
void stackAduFrom16(const uint8_t *be16, size_t n, uint8_t *adu);

// One preview row from 4 rows of the mean (ADU, BGGR, `stride` floats apart, width w): per 4x4 block the mean R, G,
// B as ADU * 256 (a negative mean, after a dark, is 0), w / 4 RGB triplets.
void stackPreviewRow(const float *mean0, size_t stride, int w, uint16_t *rgb);

// Bilinear demosaic of one row of the mean (BGGR, ADU * 256 as uint16, width w, w even): `up` and `down` are rows
// y - 1 and y + 1 (at the top and bottom edge pass row y + 1 / y - 1 for both: same Bayer phase). Missing columns at
// the edges mirror the same way. Out: w RGB triplets, ADU * 256.
void stackDebayerRow(const uint16_t *up, const uint16_t *row, const uint16_t *down, int w, int y, uint16_t *rgb);

// Linked stretch of the preview: black at the 0.1 % luminance point, white at 99.95 %, then a midtone curve that puts
// the median at 25 % grey.
struct Stretch
{
    float lo;  // ADU * 256
    float hi;
    float m;   // midtone balance, 0..1 (0.5 = linear)
};
Stretch stackStretchFor(const uint16_t *rgb, size_t pixels);
// The same from a 4096-bin histogram of the luminance (ADU * 256) >> 4, over `pixels` values (the Frame loop's preview).
Stretch stackStretchHist(const uint32_t *hist, size_t pixels);
void stackApplyStretch(const uint16_t *rgb, size_t pixels, const Stretch &s, uint8_t *rgb8);
// The same stretch as a table over every ADU * 256 value (65536 entries): lut[v] == stackApplyStretch of v.
void stackStretchLut(const Stretch &s, uint8_t *lut);

// White balance of the stack's colour JPEG only (the FITS keeps the sensor's colours). Per channel a black (the
// median of the binned preview: the black level or what a dark left, plus the sky background) and a gain; a value v
// becomes (v - black[c]) * gain[c] + black[1], so the background turns neutral and the green level stays. The median,
// not a low percentile: a 4x4 block averages twice as many G pixels as R or B, so R and B noise is wider, and a low
// percentile would read that spread as colour; symmetric noise adds nothing above the median.
struct WhiteBal
{
    float black[3];  // ADU * 256
    float gain[3];   // gain[1] == 1
    bool fromStack;  // grey world measured (else no change: too little signal, or a manual or dark case)
};
constexpr WhiteBal kWhiteBalNone = {{0, 0, 0}, {1, 1, 1}, false};
constexpr float kWbGainMin = 0.25f, kWbGainMax = 4.0f;
// Grey world on the binned preview (RGB triplets, ADU * 256): the gains that make the mean above black equal in R, G
// and B over the blocks clearly above the background (stars, nebula: R + 2G + B above the medians over 5 sigma) with no
// channel at `clip` or above, clamped to kWbGainMin..kWbGainMax. manualR/B > 0: those gains instead (still the
// measured blacks). kWhiteBalNone when fewer than 20 blocks qualify or a channel's mean there is under 1/4 ADU above
// its black (and no manual gains).
WhiteBal stackWhiteBalance(const uint16_t *rgb, size_t pixels, uint16_t clip, float manualR = 0, float manualB = 0);
void stackApplyWhiteBal(uint16_t *rgb, size_t pixels, const WhiteBal &wb);  // in place, clamped to 0..65535
// Three 65536-entry tables (R, G, B one after another): lut[c * 65536 + v] == the stretch of v white-balanced.
void stackWhiteBalLut(const Stretch &s, const WhiteBal &wb, uint8_t *lut3);
}  // namespace bridge
