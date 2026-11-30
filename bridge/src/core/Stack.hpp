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

// The rows [ra, rb) of the reference strip [y0, y0+n) whose frame row (r + dy) lies inside 0..h-1. False when none.
bool stackRowRange(int y0, int n, int dy, int h, int &ra, int &rb);

// Pass 2: adds one frame row (ADU, width w) into a strip row of the reference: ref x takes frame x + dx where that is
// inside 0..w-1.
void stackAddRow(const uint8_t *adu, int w, int dx, float *sum, uint16_t *count);

// Frame rows as stored (core/Fits fitsRow16, big-endian, BZERO 32768, ADU << 8) back to ADU.
void stackAduFrom16(const uint8_t *be16, size_t n, uint8_t *adu);

// One preview row from 4 rows of the mean (ADU, BGGR, `stride` floats apart, width w): per 4x4 block the mean R, G,
// B as ADU * 256, w / 4 RGB triplets.
void stackPreviewRow(const float *mean0, size_t stride, int w, uint16_t *rgb);

// Linked stretch of the preview: black at the 0.1 % luminance point, white at 99.95 %, then a midtone curve that puts
// the median at 25 % grey.
struct Stretch
{
    float lo;  // ADU * 256
    float hi;
    float m;   // midtone balance, 0..1 (0.5 = linear)
};
Stretch stackStretchFor(const uint16_t *rgb, size_t pixels);
void stackApplyStretch(const uint16_t *rgb, size_t pixels, const Stretch &s, uint8_t *rgb8);
}  // namespace bridge
