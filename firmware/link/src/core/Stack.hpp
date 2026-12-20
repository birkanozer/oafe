#pragma once

#include <cstddef>
#include <cstdint>

// The pure math of the session stacker (hw/Session): alignment on a binned luminance (one value per 4x4 CFA block),
// translation by star voting, mean accumulation of shifted rows, a superpixel colour preview (the white balance's), and
// the colour JPEG's pipeline (StackLook).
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

// One binned row from `cell` frame rows (ADU, `stride` bytes apart, width w): out[i] = sum of the cell x cell block at
// x = cell * i, w / cell values. cell 4 on a full-resolution frame, 2 on a hardware-binned one (a star-image pixel is
// 4x4 sensor pixels either way).
void stackBinRow(const uint8_t *row0, size_t stride, int w, uint16_t *out, int cell = kStackBin);

// Background and noise of a binned image (median and 1.4826 * MAD over a sample), then local maxima above bg + 8 sigma
// with at least 3 of their 8 neighbours above bg + 3 sigma (a hot pixel lights a single binned pixel), centroided over
// 5x5 (background subtracted), brightest first, at most `max`, none within 3 pixels of the edge. With a window
// [x0, x1) x [y0, y1) (x1, y1 <= 0: the image's width, height) the background, the noise and the search use only that
// part, as if it were the image (3-pixel margin inside it); positions stay in whole-image pixels.
int stackFindStars(const uint16_t *img, int w, int h, Star *out, int max, int x0 = 0, int y0 = 0, int x1 = 0,
                   int y1 = 0);

// The translation from the reference stars to a frame's (frame = ref + d), binned pixels: each pair votes, the offset
// with the most pairs within `tol` wins and is refined to their mean. False when fewer than min(3, nRef, nFrm) pairs
// (at least 1) agree.
bool stackOffset(const Star *ref, int nRef, const Star *frm, int nFrm, float tol, float &dx, float &dy, int &matches);

// A binned offset as a frame shift (`cell` frame pixels per binned pixel: 4 full resolution, 2 hardware-binned),
// rounded to an even number so the Bayer pattern stays in place.
int stackEvenShift(float binned, int cell = kStackBin);

// The alignment the stacker uses: the even full-resolution shift of a frame to the reference, or false (zero offset)
// when it is not confident: fewer than 3 stars on either side, fewer agreeing pairs than half the smaller list, or a
// shift over a tenth of the binned frame (binW x binH). Noise or a lit scene never shifts a frame by mistake.
bool stackAlign(const Star *ref, int nRef, const Star *frm, int nFrm, int binW, int binH, int &dx, int &dy,
                int cell = kStackBin);

// stackAlign's confidence rule on a stackOffset result (tolerance 1.5): `found` and its offset (binned) and matches.
// The session computes the offset once and hands it to the guider too (core/Guide).
bool stackConfident(int nRef, int nFrm, bool found, float fx, float fy, int matches, int binW, int binH);

// The rows [ra, rb) of the reference strip [y0, y0+n) whose frame row (r + dy) lies inside 0..h-1. False when none.
bool stackRowRange(int y0, int n, int dy, int h, int &ra, int &rb);

// Master dark rows as stored (core/Fits fitsRowF32: big-endian floats, mean ADU / 255) to ADU * 256, clamped to
// 0..65535.
void stackDarkFrom32(const uint8_t *be32, size_t n, uint16_t *dark);

// Frame rows as stored (core/Fits fitsRow16, big-endian, BZERO 32768, ADU << 8) back to ADU.
void stackAduFrom16(const uint8_t *be16, size_t n, uint8_t *adu);

// One preview row from `cell` rows of the mean (ADU, GRBG, `stride` floats apart, width w): per cell x cell block (4
// or 2, even) the mean R, G, B as ADU * 256 (a negative mean, after a dark, is 0), w / cell RGB triplets.
void stackPreviewRow(const float *mean0, size_t stride, int w, uint16_t *rgb, int cell = kStackBin);

// The Frame loop's linked stretch (core/Frame): black at the 0.1 % luminance point, white at 99.95 %, then a midtone
// curve that puts the median at 25 % grey. StackLook fills the same struct in ADU.
struct Stretch
{
    float lo;  // ADU * 256
    float hi;
    float m;   // midtone balance, 0..1 (0.5 = linear)
};
// From a 4096-bin histogram of the luminance (ADU * 256) >> 4, over `pixels` values.
Stretch stackStretchHist(const uint32_t *hist, size_t pixels);
void stackApplyStretch(const uint16_t *rgb, size_t pixels, const Stretch &s, uint8_t *rgb8);

// White balance of the stack's colour JPEG only (the FITS keeps the sensor's colours). Per channel a black (the
// median of the binned preview: the black level or what a dark left, plus the sky background) and a gain, measured above
// that black; the JPEG (StackLook) takes the gains and its own full-image medians as the blacks. The median, not a low
// percentile: a 4x4 block averages twice as many G pixels as R or B, so R and B noise is wider, and a low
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
}  // namespace bridge

namespace bridge
{
// The stack's colour JPEG (firmware/link/tools/stack_jpeg_proto.py new_pipeline; the binned frames' GRBG) from the
// stack's mean read back from its FITS: float rows, ADU above black, w x h (even). The numbers are measured on the
// window [x0, x1) x [y0, y1) (even bounds: the sensor's valid area, so its border never moves them); the JPEG covers
// the whole frame. Passes over the rows:
//  - stackLookAdd: every row in rising order (hw/Session reads the FITS back for it: its block does not fit beside the
//    stack's strip loop), then stackLookEnd: the
//    hot-pixel noise per Bayer phase (1.4826 MAD of each window pixel minus the median of its 8 same-colour
//    neighbours) and the background model, per Bayer phase the medians of kLookGrid x kLookGrid plane-pixel cells of the window (the
//    whole cells from its top left; the prototype's bg_model), interpolated bilinearly over the window as PIL's resize
//    (so the cells stretch over the rest), clamped outside it, taken before the hot fix (a cell's median barely moves:
//    0.012 ADU on the test image). Later passes fix the hot pixels, then subtract the model. Without this pass (a
//    master dark): neither.
//  - stackLookStats: per channel the median of the demosaiced image (every 17th window pixel), the luminance's noise
//    (1.4826 MAD on a 7-pixel grid) and its 99.99 % point. The stretch: black at -2.8 sigma, so the background sits at
//    12 % grey, white at the 99.99 % point (at least 3 sigma). Measured on the full image, not a binned preview.
//  - stackLookRows: the JPEG's RGB rows, 16 at a time (core/Jpeg JpegWriter::addRows, 4:2:0): full-size luminance
//    with smoothed colour, stretched. The colour is taken per Bayer cell (2 x 2 pixels: R, the mean of its two G, B),
//    less the cell's luminance, its 5 x 5-cell box mean (10 pixels) added to every pixel of the cell. The prototype
//    took each pixel's demosaiced colour in a 9 x 9 box: about the same smoothing, on a grid small enough to stay in
//    the cache (bench B6: the 9 x 9 box's 10-row ring made the rows pass the slowest part of the JPEG step).
// The hot fix, for what the calibration missed (a 5-row window): a pixel brighter than all but one of its 8 same-colour
// neighbours by kLookHotK x max(noise, 0.05 ADU) (a hot pixel or a pair), unless its left and right photosites are lit
// with it (a star's core), or darker than all but one by as much (a dark's hole or a pair: the prototype fixed neither,
// and the colour smoothing drew each as a coloured square), takes their median. The prototype's rule (brighter than
// all 8, no star guard) also flattened star peaks on binned frames.
// White balance: the channels' medians are subtracted (a neutral background), then the gains (stackWhiteBalance's)
// multiply; set `gain` before stackLookStats.
// Rows come from a StackRowFn (the same shape as core/Calib CalibRowFn): row y, asked for at most 7 rows ahead of and
// 14 below the largest row asked so far (a ring of 32 rows is enough; a row's pointer stays valid until 31 more rows
// came), NaN read as 0 (core/Calib calibMasterRows); nullptr aborts the pass.
using StackRowFn  = const float *(*)(void *ctx, int y);
using StackBandFn = bool (*)(void *ctx, const uint8_t *rgb, int rows);  // RGB bytes, w a row, kLookBand rows (the last: the rest)
constexpr int kLookMedBins = 8192;    // channel medians: 1/16 ADU bins from -256 ADU (raw 0..255 without a model)
constexpr int kLookLumBins = 12288;   // luminance: 1/8 ADU bins from -512 ADU
constexpr int kLookRingA   = 8;       // demosaic input rows held (the reflected top needs 6 at once)
constexpr int kLookGrid    = 48;      // background cells, plane pixels (96 frame pixels) each way
constexpr int kLookRingC   = 5;       // colour cell rows held (the 5-cell box): R and B less the cell's luminance, row-boxed
constexpr int kLookBand    = 16;      // RGB rows a StackBandFn call brings (JPEG 4:2:0 MCU rows)
constexpr int kLookLut     = 16384;   // the stretch as a table over [black, white] (bytes)
constexpr int kLookCellsMax = 32;     // background cells per phase each way (1280 wide: 12)
constexpr int kLookHotBins = 4096;    // hot-pixel noise: 1/64 ADU bins from 0
constexpr float kLookHotK = 4.0f, kLookHotFloor = 0.05f;
constexpr float kLookStar = 0.25f;    // a hot candidate whose left and right photosites hold this share of its excess: a star
constexpr int kLookSample  = 7, kLookMedEvery = 17;
constexpr float kLookBlackSigma = 2.8f, kLookBackground = 0.12f, kLookWhite = 0.9999f;
// The Moon look (StackLook::moon; a bright disc can hold over half the window, so the median is not the sky): the sky
// is the kLookMoonPct point of each channel and of the luminance, its noise the spread from the kLookMoonLow point up
// to that (a Gaussian's 1.04 sigma), the sky level that point + 1.28 sigma; black at the sky level + 3 sigma, white at
// the 99.99 % point, linear (m = 0.5).
constexpr float kLookMoonPct = 0.10f, kLookMoonLow = 0.01f, kLookMoonSky = 1.2816f, kLookMoonSpread = 1.0435f,
                kLookMoonBlackSigma = 3.0f;

// The work block (4-byte words), held from the first pass to the last.
constexpr int stackLookCellsX(int x0, int x1) { return (x1 - x0) / 2 / kLookGrid; }
constexpr size_t stackLookWords(int w, int x0, int y0, int x1, int y1)
{
    const size_t gw = static_cast<size_t>(stackLookCellsX(x0, x1)), gh = static_cast<size_t>(stackLookCellsX(y0, y1));
    const size_t grid = 4 * gw * gh;
    const size_t add  = 2 * gw * kLookGrid * kLookGrid + 5u * w + 4u * kLookHotBins;  // a row of cells (int16), 5 rows
    const size_t samples = static_cast<size_t>((y1 - y0 + kLookSample - 1) / kLookSample) *
                           static_cast<size_t>((x1 - x0 + kLookSample - 1) / kLookSample);
    const size_t stats = static_cast<size_t>(kLookRingA + 3) * w + 3 * kLookMedBins + kLookLumBins + samples;
    // + the colour cells (kLookRingC rows and the box of one), kLookBand RGB byte rows, the stretch table
    const size_t rows = static_cast<size_t>(kLookRingA + 3 + kLookRingC + 1) * w + 3u * kLookBand * w / 4 + kLookLut / 4;
    const size_t most = stats > rows ? stats : rows;
    return grid + (add > most ? add : most);
}

struct StackLook
{
    int w = 0, h = 0, x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    float gain[3] = {1, 1, 1};  // white balance after the medians
    // stackLookAdd / stackLookEnd
    int gw = 0, gh = 0;  // background cells per phase
    bool bg   = false;   // the model is measured
    bool hot  = false;   // the hot fix is on (hotSigma measured)
    float hotSigma[4] = {0, 0, 0, 0};  // per phase ((y & 1) * 2 + (x & 1)), ADU
    float *grid = nullptr;  // 4 phases x gh x gw medians, ADU
    // stackLookStats
    float median[3] = {0, 0, 0};  // per channel, ADU (before the gains)
    float sigma = 0, white = 0;   // the luminance's noise and 99.99 % point (after the medians), ADU
    bool moon = false;  // the Moon's stretch (set after stackLookBegin, before stackLookStats): see kLookMoonPct
    Stretch st{0, 1, 0.5f};       // ADU here
    uint32_t hotFixed = 0;        // pixels the hot fix replaced in the last pass (stackLookRows: the whole frame)
    // internal
    uint32_t *mem = nullptr;  // after the grid
    int fed       = 0;        // rows given to stackLookAdd
    StackRowFn row = nullptr;
    void *ctx      = nullptr;
    int tagA[kLookRingA] = {};
    int tagC[kLookRingC] = {};
};
// False when the frame is under 8 x 8 (the neighbours reach 4 away), the window is not inside it with even bounds, or
// is smaller than 2 x 2. mem: stackLookWords.
bool stackLookBegin(StackLook &l, int w, int h, int x0, int y0, int x1, int y1, uint32_t *mem);
// The next n rows (w floats each, contiguous).
void stackLookAdd(StackLook &l, const float *rows, int n);
// The model and the fix are on when every row came (the model also needs a whole cell each way in the window).
void stackLookEnd(StackLook &l);
bool stackLookStats(StackLook &l, StackRowFn row, void *ctx);
bool stackLookRows(StackLook &l, StackRowFn row, void *ctx, StackBandFn out, void *octx);

// Bilinear demosaic of one GRBG row (floats, any sign; binned set B, hw/Session kBayer): up and down are rows y - 1
// and y + 1 (at the top and bottom edge the other one for both: same Bayer phase); missing columns at the edges mirror
// the same way. Out: w RGB triplets.
void stackDebayerRowF(const float *up, const float *row, const float *down, int w, int y, float *rgb);
}  // namespace bridge
