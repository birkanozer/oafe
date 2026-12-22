#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>

// FITS files for the camera's imaging sessions (hw/Session): 8-bit RAW CFA frames from the OV5640 stored as BITPIX 16
// (BZERO 32768, the ADU left-justified: value << 8, as 12/14-bit astro cameras do) and stacks as BITPIX -32 (mean ADU
// scaled to 0..1, Siril's float convention). One primary HDU: the header in 2880-byte blocks of 80-char cards, the
// big-endian data, zero padding to a whole block. Read by Siril and DeepSkyStacker.
namespace iris
{
constexpr size_t kFitsBlock = 2880;
constexpr size_t kFitsCard  = 80;
// The longest header Iris writes: a light frame's or a light stack's with the optics and sky cards (m18), two blocks.
// Masters and dark runs stay one block. Every reader finds the data through fitsHeaderBytes.
constexpr size_t kFitsHeaderMax = 2 * kFitsBlock;

// The optics cards (core/Optics opticsFits). focalLen 0 = none written.
struct FitsOptics
{
    double focalLen;     // FOCALLEN, mm: the effective focal length, so it agrees with XPIXSZ and PIXSCALE
    double aperture;     // APTDIA, mm; 0 = not known (a finder preset with no aperture set): no card
    double pixelUm;      // XPIXSZ, YPIXSZ, um
    double scale;        // PIXSCALE, arcsec/px
    char telescope[48];  // TELESCOP, e.g. "76/700 mm Newtonian" (room for two %g of any size and "catadioptric")
    char note[128];      // one COMMENT card "optics: <note>", cut to 63 characters in the card (eyepiece, Barlow, camera lens)
    // The optics as separate values (m18), written only when telFocal > 0 (a re-stack of a frame from before has none):
    double telFocal = 0;   // TELFOCAL, mm: the telescope's own focal length, or the finder's
    double eyepFl   = 0;   // EYEPFL, mm; 0 = no eyepiece (prime focus), written as 0 (m26: "none", not a missing card)
    double eyepAfov = 0;   // EYEPAFOV, deg; 0 = not known: no card
    double barlow   = 1;   // BARLOW, factor (1 = none, 0.5 = a reducer)
    double camLens  = 0;   // CAMLENS, mm: the camera lens, afocal only; 0 = none (prime focus), written as 0
    char camPos[12] = "";  // CAMPOS: "eyepiece", "finder" or "prime"
};

// The sky brightness cards of a light stack (m18; core/Photometry's result, filled by hw/Session). Each value has its own
// "absent" value and is written only when present; `has` = a measurement ran: SKYMETH and SKYFLAG are written, and the
// header takes two blocks. No master dark: no SKYMAG, SKYZP still there, SKYERR 'nodark'.
constexpr int kSkyAltNone = -999;  // alt / altBand not written
struct SkyCards
{
    bool has    = false;
    float sqm   = NAN;           // SKYMAG, mag/arcsec^2; NaN = none
    float zp    = NAN;           // SKYZP, mag at 1 ADU/s; NaN = none
    float rms   = NAN;           // SKYRMS, mag: the spread over the stars; NaN = none
    int nStars  = 0;             // SKYNSTAR, written when > 0
    int alt     = kSkyAltNone;   // SKYALT, whole deg: only with location mode exact (core/Sky skyWholeAlt)
    int altBand = kSkyAltNone;   // SKYALTB, deg: the 10-degree band's lower edge
    char flags[32] = "";         // SKYFLAG, comma-separated ("moon,twilight,floor"), may be empty
    char err[12]   = "";         // SKYERR, why not measured ("nodark", "fewstars", ...); "" = none
};
constexpr const char *kSkyMethod = "oac-sky 1";  // SKYMETH: the method and its version (m26 compares like with like)

struct FitsHeader
{
    int bitpix;               // 16 (RAW frame) or -32 (stack)
    int width;                // NAXIS1
    int height;               // NAXIS2
    double exptime;           // s (a stack: one frame's exposure)
    int gain;                 // the session gain multiplier, 1..8
    const char *dateObs;      // "2026-11-29T21:03:04" (UTC), or nullptr when the phone sent no time
    const char *object;       // target name, or nullptr / ""
    const char *bayer;        // "RGGB", "BGGR", "GRBG", "GBRG", or nullptr (no CFA keys)
    const char *imageType;    // IMAGETYP, e.g. "LIGHT"
    int stackCount;           // STACKCNT, written when > 0
    const char *instrument;   // INSTRUME
    const char *software;     // SWCREATE
    const char *history;      // HISTORY cards, one per '\n'-separated line (each cut at 72 chars), or nullptr
    const FitsOptics *optics; // TELESCOP, APTDIA, FOCALLEN, XPIXSZ, YPIXSZ, PIXSCALE and the optics COMMENT, or nullptr
    int vts;                  // OACVTS, the VTS written (lines), written when > 0
    const char *mode = nullptr;  // OACMODE (core/Session kModeKey), written when set
    const char *temp = nullptr;  // OACTEMP (kTempKeyNone or "t<C>"), written when set
    double bias      = -1;       // OACBIAS, ADU: a master's bias frames median, a stack's bias used; written when >= 0
    double ccd       = NAN;      // CCD-TEMP, the camera sensor C (core/CamTemp), one decimal: a frame's, or a stack's median (m30), when finite
    double die       = -1;       // OACDIE, ESP32 die C (information only), written when >= 0 (shortcut: a die below 0 C is not recorded; it never runs that cold)
    int binning      = 0;        // XBINNING, YBINNING (sensor pixels per stored pixel, each way), written when > 1
    double k         = -1;       // OACK, a light frame's dark scale to its master (core/Calib calibFrame), written when >= 0
    const char *objRa  = nullptr;  // OBJCTRA "05 35 17.3" (the mount's pointing, J2000; core/Session sessionPointing), when set
    const char *objDec = nullptr;  // OBJCTDEC "-05 23 28"
    // SITELAT / SITELONG (deg, north / east positive): only what the location setting allows (core/Optics opticsSite).
    bool hasLat    = false;
    bool hasLon    = false;
    double siteLat = 0;
    double siteLon = 0;
    const SkyCards *sky = nullptr;  // the SKY* cards when sky->has (a light stack, m18)
    const char *benchVer = nullptr;  // BENCHVER (core/Bench kBenchVer): a sky test run's frames and stacks only (m21); two blocks
};

// The whole header (cards then END, space-padded to a 2880 multiple; with the separate optics or the sky cards at least
// two blocks, END in the second, so the size never changes with the HISTORY cards). Returns its length, 0 when it does not fit
// `cap`, a field is out of range or a string holds a quote or a non-printable byte. Strings are cut at 68 chars.
size_t fitsHeader(const FitsHeader &h, char *out, size_t cap);

// Zero bytes after `dataBytes` of data to reach a whole block.
size_t fitsPadding(size_t dataBytes);

// n 8-bit ADU -> n big-endian int16 (2n bytes): (adu << 8) - 32768, read back with BZERO 32768.
void fitsRow16(const uint8_t *adu, size_t n, uint8_t *out);
// n floats -> n big-endian IEEE-754 singles (4n bytes).
void fitsRowF32(const float *v, size_t n, uint8_t *out);

// The value of `key` in a header (as written above): a string without its quotes and trailing blanks, a number as
// text. False when the key is not among the cards before END or the value does not fit `cap`.
bool fitsCard(const char *hdr, size_t n, const char *key, char *out, size_t cap);

// Whether an END card is among the first n bytes' cards (a header that was cut or is not FITS has none).
bool fitsHasEnd(const char *hdr, size_t n);

// The header's bytes (whole 2880-byte blocks, the data starts there) when an END card is among hdr[0..n)'s cards, else 0.
size_t fitsHeaderBytes(const char *hdr, size_t n);

// The text after `prefix` of the first COMMENT card that starts with it (trailing blanks cut). False when none or it
// does not fit `cap`.
bool fitsComment(const char *hdr, size_t n, const char *prefix, char *out, size_t cap);

// The Bayer phase fix for binned frames written before v0.22.0-beta.1 (their BAYERPAT said BGGR; binned set B is GRBG,
// firmware/iris/CLAUDE.md "Bayer phase"): in a file's first block (hdr, n bytes, at most kFitsBlock looked at), a
// BAYERPAT 'BGGR' becomes 'GRBG' in place (the value only, the card's comment kept) when OACMODE is b2ispB or NAXIS1 x
// NAXIS2 is 1280 x 948. Full-resolution frames (legitimately BGGR), GRBG and files without the card stay as they are.
// Returns the byte offset of the 4 changed characters in hdr, or -1 when nothing changed.
long fitsBayerFix(char *hdr, size_t n);

// "2026-11-29T21:03:04" from the phone's "20261129T210304Z" (core/Session time form). False when it is not that form.
bool fitsDate(const char *compact, char *out, size_t cap);
}  // namespace iris
