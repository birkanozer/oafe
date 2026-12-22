#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Fits.hpp"

// The telescope, its eyepieces and Barlows, the presets (eyepiece x Barlow combinations) and the camera the phone set
// up (GET/POST /api/optics, stored on Iris by hw/Optics), and what follows from the active preset: the effective
// focal length, the pixel scale and field of the 2556x1920 RAW frame, the exit pupil and the visual magnification.
// Plate solving (scale hint), guiding (px -> arcsec) and the FITS headers read the pixel scale from here.
namespace iris
{
constexpr int kOpticsMaxEyes    = 8;
constexpr int kOpticsMaxBarlows = 6;   // real ones: "none" is implicit (index -1)
constexpr int kOpticsMaxPresets = 16;
constexpr int kOpticsNameLen    = 24;  // telescope and preset names, UTF-8 bytes with the NUL
constexpr int kOpticsFrameW     = 2556;  // the RAW frame (hw/Session)
constexpr int kOpticsFrameH     = 1920;

struct Eyepiece
{
    float fl;    // mm
    float afov;  // apparent field, deg; 0 = not known
};

// Where the camera sits with a preset (v0.21): behind the eyepiece in the focuser, or on the finder (guide only). The
// active preset's position is the camera position: it picks the guide calibration (core/Guide GuidePosCal).
constexpr uint8_t kOpticsEyepiece = 0;
constexpr uint8_t kOpticsFinder   = 1;

struct OpticsPreset
{
    int8_t eyeIdx;     // index in eyes, -1 = none (a prime focus preset)
    int8_t barlowIdx;  // index in barlows, -1 = none
    char name[kOpticsNameLen];  // optional, "" = named from its parts
    uint8_t pos;       // kOpticsEyepiece or kOpticsFinder
    float ffl;         // finder: the finder's focal length, mm (kOpticsFinderFlMin..Max), in place of the telescope's;
                       // eyepiece: 0 (not used)
};
constexpr float kOpticsFinderFlMin = 30;
constexpr float kOpticsFinderFlMax = 2000;
constexpr float kOpticsFinderApMin = 20;  // the finder's aperture (one for every finder preset): the shared images' APTDIA range
constexpr float kOpticsFinderApMax = 1000;

// No telescope (telFl 0, after "clear"): telAp 0, every list empty, no active preset.
struct Optics
{
    char telName[kOpticsNameLen];  // optional
    float telFl;  // telescope focal length, mm; 0 = no telescope yet
    float telAp;  // aperture, mm
    Eyepiece eyes[kOpticsMaxEyes];
    uint8_t nEyes;
    float barlows[kOpticsMaxBarlows];  // factor: 2 = 2x Barlow, 0.5 = reducer (never 1: "none" is implicit)
    uint8_t nBarlows;
    OpticsPreset presets[kOpticsMaxPresets];  // afocal presets have an eyepiece, prime focus ones none
    uint8_t nPresets;
    int8_t activeIdx;  // the preset in use, -1 = none; always one of the camera mode's kind
    float pitch;       // camera pixel pitch, um
    float camFl;       // camera lens focal length, mm (afocal)
    bool primeMode;    // camera at the focus, no eyepiece or lens (else afocal behind the eyepiece)
    float wbR;         // manual white balance of the stack JPEG (R and B gains, G = 1): both 0 = grey world from the
    float wbB;         // stack (core/Stack stackWhiteBalance), else both kWbGainMin..kWbGainMax (0.25..4)
    uint8_t location;  // kLocOff.. kLocExact: how much of the site the images carry (opticsSite); new in OPT5
    uint8_t type;      // kTelMirror.. kTelCatadioptric: the telescope's kind (0 with no telescope); new in OPT6
    uint16_t finderAp;  // the finder's aperture, whole mm (kOpticsFinderApMin..Max), 0 = not set: no APTDIA at the finder; new in OPT7
};

// The telescope's kind ("type" in /api/optics): the phone's reach estimate counts a refractor's full aperture, and the
// frames name it in TELESCOP.
constexpr uint8_t kTelMirror       = 0;  // "mirror": a Newtonian (the default)
constexpr uint8_t kTelRefractor    = 1;  // "refractor": a lens
constexpr uint8_t kTelCatadioptric = 2;  // "catadioptric": a mirror with a corrector (SCT, Maksutov)
const char *opticsTypeName(uint8_t type);  // "mirror", "refractor", "catadioptric"

// The location setting (camera settings, "location" in /api/optics): what the FITS SITELAT/SITELONG cards, the stack
// JPEG's GPS tags and the session text's site lines may carry. Off by default: a shared image would otherwise give away
// where the user observes, often at home.
constexpr uint8_t kLocOff   = 0;  // no site
constexpr uint8_t kLocFuzzy = 1;  // latitude and longitude in whole degrees (decimals dropped: about 100 km)
constexpr uint8_t kLocLat   = 2;  // the latitude only
constexpr uint8_t kLocExact = 3;  // both as Motus stores them
// A test session's own location left unset: the global setting (core/Bench benchLoc). Out of range on purpose:
// opticsSite takes it as off.
constexpr uint8_t kLocUnset = 0xFF;
const char *opticsLocName(uint8_t mode);  // "off", "fuzzy", "lat", "exact"
struct OpticsSite
{
    bool hasLat = false;
    bool hasLon = false;
    double lat  = 0;  // deg north
    double lon  = 0;  // deg east
};
// What the mode lets out of a known site (each part only when known). A value already cut to whole degrees stays so,
// so filtering a frame's own cards again with today's mode (a re-stack) can only narrow them.
OpticsSite opticsSite(uint8_t mode, bool latKnown, double lat, bool lonKnown, double lon);

// "OPT6" in NVS (up to v0.24.0-beta.2) has Optics' layout, but its finderAp bytes were padding (any value): opticsFromV6
// reads such a copy with finderAp 0 (not set).
bool opticsFromV6(const Optics &v, Optics &o);

// The stored layout before the telescope type ("OPT5" in NVS, up to v0.24.0-beta.1): Optics without its last field,
// frozen, read once by opticsFromV5 (type mirror). The type sits in the old tail padding, so the blob size is the same.
struct OpticsV5
{
    char telName[kOpticsNameLen];
    float telFl;
    float telAp;
    Eyepiece eyes[kOpticsMaxEyes];
    uint8_t nEyes;
    float barlows[kOpticsMaxBarlows];
    uint8_t nBarlows;
    OpticsPreset presets[kOpticsMaxPresets];
    uint8_t nPresets;
    int8_t activeIdx;
    float pitch;
    float camFl;
    bool primeMode;
    float wbR;
    float wbB;
    uint8_t location;
};
static_assert(sizeof(OpticsV5) == 668, "OPT5 layout changed");
bool opticsFromV5(const OpticsV5 &v, Optics &o);

// The stored layout before the location setting ("OPT4" in NVS, v0.21 and v0.22 betas): Optics without its last field,
// frozen, read once by opticsFromV4 (location Off).
struct OpticsV4
{
    char telName[kOpticsNameLen];
    float telFl;
    float telAp;
    Eyepiece eyes[kOpticsMaxEyes];
    uint8_t nEyes;
    float barlows[kOpticsMaxBarlows];
    uint8_t nBarlows;
    OpticsPreset presets[kOpticsMaxPresets];
    uint8_t nPresets;
    int8_t activeIdx;
    float pitch;
    float camFl;
    bool primeMode;
    float wbR;
    float wbB;
};
static_assert(sizeof(OpticsV4) == 664, "OPT4 layout changed");
bool opticsFromV4(const OpticsV4 &v, Optics &o);

// The stored layout before the presets ("OPT2" in NVS): frozen, read once by opticsFromV2.
struct OpticsV2
{
    float telFl;
    float telAp;
    Eyepiece eyes[kOpticsMaxEyes];
    uint8_t nEyes;
    uint8_t eye;
    float barlows[kOpticsMaxBarlows];  // 1 = none was a list entry
    uint8_t nBarlows;
    uint8_t barlow;
    float pitch;
    float camFl;
    bool prime;
    float wbR;
    float wbB;
};
static_assert(sizeof(OpticsV2) == 124, "OPT2 layout changed");

// The stored layout before the camera position ("OPT3" in NVS, v0.20 and earlier): frozen, read once by opticsFromV3.
struct OpticsPresetV3
{
    int8_t eyeIdx;
    int8_t barlowIdx;
    char name[kOpticsNameLen];
};
struct OpticsV3
{
    char telName[kOpticsNameLen];
    float telFl;
    float telAp;
    Eyepiece eyes[kOpticsMaxEyes];
    uint8_t nEyes;
    float barlows[kOpticsMaxBarlows];
    uint8_t nBarlows;
    OpticsPresetV3 presets[kOpticsMaxPresets];
    uint8_t nPresets;
    int8_t activeIdx;
    float pitch;
    float camFl;
    bool primeMode;
    float wbR;
    float wbB;
};
static_assert(sizeof(OpticsV3) == 564, "OPT3 layout changed");

// The OPT3 settings with every preset on the eyepiece. False when the old copy is not valid (the caller keeps its own).
bool opticsFromV3(const OpticsV3 &v, Optics &o);

// The OPT2 settings in the preset layout: the Barlow list without its 1x entries, the eyepiece / Barlow selected then
// as the only preset, active. False when the old copy is not valid (the caller keeps the defaults).
bool opticsFromV2(const OpticsV2 &v, Optics &o);

// What a fresh Iris starts with: no telescope, eyepieces, Barlows or presets (nothing is shipped; the phone sets them
// up), only the camera hardware's own values (OV5640 1.4 um behind its 3.6 mm module lens, afocal).
Optics opticsDefaults();

// The kit v0.16.0 and older shipped (76/700 Newtonian, 25 / 12.5 / 8 mm eyepieces, 2x / 3x Barlows, 0.5x reducer, three
// presets, 12.5 mm active). Used only by the boot migration below: an Iris that ran such a version and never edited its
// optics keeps what it had, because those versions did not store the optics until the first edit.
Optics opticsLegacyKit();

// What Iris loads at boot (hw/Optics begin).
enum class OpticsBoot : uint8_t
{
    Stored,     // a valid OPT7 / OPT6 / OPT5 / OPT4 / OPT3 / OPT2 copy is in NVS: use it
    LegacyKit,  // upgraded Iris, no stored optics, not decided before: opticsLegacyKit(), saved once
    Empty,      // opticsDefaults(): a fresh Iris, or the question was settled on an earlier boot
};
// stored: a valid optics copy was read. decided: the one-time marker (written by the first boot of this firmware, either
// way) is present. upgraded: NVS held keys of earlier firmware (saved hotspot list, AP password, ...) before this
// firmware wrote anything. A fresh Iris stays empty; an upgraded one without stored optics gets the legacy kit once.
OpticsBoot opticsBootChoice(bool stored, bool decided, bool upgraded);
// Plate solving needs a pixel scale: nullptr when `scale` (optics::scale(), 0 with no telescope or no active preset) is
// known, else "nooptics" (the POST answer; set up the telescope and a preset in Settings > Optics).
const char *opticsScaleError(double scale);
bool opticsValid(const Optics &o);  // every field in its POST range, indices inside their lists, presets unique
// The camera position: true when the active preset is a finder one (no preset: the eyepiece).
bool opticsFinder(const Optics &o);
// The solve's scale offer rule (app/solve.js: a measured scale 1-30 % off the optics' is offered as a correction; more is
// likely other optics; keep the two in step). Its upper bound decides here whether a guide calibration made at one pixel
// scale still holds at another (rescaled) or needs a new one: opticsScaleNear(made, now) is
// |now / made - 1| < kOpticsScaleOfferMax, false when either is not positive.
constexpr double kOpticsScaleOfferMax = 0.30;
bool opticsScaleNear(double made, double now);

struct OpticsDerived
{
    double efl;        // effective focal length, mm (afocal: telFl * barlow / eyepiece * camFl; prime: telFl * barlow)
    double scale;      // arcsec per pixel: 206.265 * pitch / efl
    double fovW;       // field of the RAW frame, deg
    double fovH;
    double fRatio;     // efl / aperture
    double exitPupil;  // mm: aperture * eyepiece / (telFl * barlow)
    double mag;        // visual magnification: telFl * barlow / eyepiece
    double trueField;  // deg through the eyepiece (afov / mag); 0 when the afov is not known
    double circlePx;   // afocal: the eyepiece's field circle across the frame, px; 0 when not known or prime
    bool pupilWarn;    // afocal: the exit pupil is larger than the camera lens opening (light lost, vignetting likely)
    bool fieldWarn;    // afocal: the field circle is narrower than the frame height (edges dark)
};
// The active preset's values; all 0 with no telescope or no active preset (solve: refused, see opticsScaleError;
// guiding: the calibration's own scale; FITS: no optics cards).
OpticsDerived opticsDerive(const Optics &o, double lensOpeningMm);
OpticsDerived opticsDerivePreset(const Optics &o, int preset, double lensOpeningMm);  // any preset, by its own kind
// The focal ratio of the light cone at the focuser: telescope focal length x the active preset's Barlow / aperture (the
// depth of focus the drawtube sees, afocal or prime; fRatio above is the camera's, afocal behind the eyepiece). 0 with no
// telescope, aperture or active preset.
double opticsFocusRatio(const Optics &o);

// POST /api/optics, one change per body (a flat object):
// - telescope: "name" (string), "tel" and "ap" (mm), "type":"mirror"|"refractor"|"catadioptric", "clear":true (no telescope, no lists or presets; the camera
//   settings and the finder's aperture stay);
// - camera: "pitch" (um), "lens" (mm), "fap" (the finder's aperture, mm, 0 = not set: every finder preset's APTDIA), "mode":"afocal"|"prime" (the active preset becomes the mode's first one, or
//   none), "wbR" / "wbB" (manual white balance gains, 0 = automatic; both 0 or both set), "measured" ("/px from a plate
//   solve: afocal sets the camera lens focal length that gives it), "location":"off"|"fuzzy"|"lat"|"exact";
// - lists: "addEye" (mm) with optional "afov" (deg, 0 = unknown), "setEye" (index) with "fl" and optional "afov",
//   "delEye" (index), "addBarlow" (factor), "setBarlow" (index) with "factor", "delBarlow" (index). Removing an entry
//   removes its presets; when the active one goes, the first preset of the mode is active, or none;
// - presets: "addPreset":true with "pe" (eyepiece index, -1 = none: prime focus), "pb" (Barlow index, -1 = none) and
//   optional "pname" and "pos" ("eyepiece", the default, or "finder", which needs "ffl": the finder's focal length in mm);
//   "delPreset" (index); "preset" (index: the active one); "namePreset" (index) with "pname"; "posPreset" (index) with
//   "pos" (and "ffl" for "finder"; back on the eyepiece the focal length is dropped). Presets are unique by eyepiece,
//   Barlow and position. A finder preset's derived values use its focal length in place of the telescope's; its focal
//   ratio, exit pupil and its warning are 0 / off (the finder's aperture only goes into the FITS).
// Applied to a copy, all or nothing: nullptr on success, else "invalid" (body, range, index), "full" (list full),
// "notel" (an eyepiece preset with no telescope yet: only finder presets and the lists they use exist without one),
// "dup" (that preset exists), "prime" ("measured" in prime focus), "nopreset" ("measured" with no active preset),
// "finder" ("measured" with a finder preset active: the camera lens is shared, correct the finder's "ffl" instead).
const char *opticsApply(Optics &o, const char *body, size_t n);

// GET /api/optics: {"name","tel","ap","type","pitch","lens","fap","mode","eyes":[[fl,afov],..],"barlows":[..],
// "presets":[{"e","b","n","pos","ffl","scale","fovW","fovH","mag","warn":[..]},..],"active","position","busy","opening","w","h","efl","scale",
// "fovW","fovH","fRatio","exitPupil","mag","trueField","circlePx","wbR","wbB","location","warn":["pupil","field"]} (the derived
// values of the active preset, 0 with none; position: opticsFinder as "finder" / "eyepiece"). busy: an imaging session,
// a solve or a guide calibration runs (hw/Optics refuses a change of the scale or the camera position).
// False when it does not fit cap.
bool opticsJson(const Optics &o, double lensOpeningMm, bool busy, char *out, size_t cap);

// The FITS cards of a frame taken with these optics (FOCALLEN is the effective focal length; 0 with no active preset),
// and the optics as separate values (m18): TELFOCAL (the finder's own with a finder preset), EYEPFL and EYEPAFOV (afocal only) and
// CAMLENS (both 0 at prime focus), BARLOW, CAMPOS ("eyepiece", "finder", "prime").
void opticsFits(const Optics &o, FitsOptics &f);
// One session.txt line (with '\n').
void opticsText(const Optics &o, char *out, size_t cap);

// The plate solver's first scale window. The last good solve's scale (nvsScale) is used, +-8 %, while the optics
// derived then (nvsDerived) still match today's (an untagged one from before, nvsDerived 0, while it lies within the
// optics window); else the optics-derived scale +-15 %. wideLo/wideHi: the fallback search, the fixed range stretched
// to hold the window.
struct SolveWindow
{
    double lo, hi;
    bool fromSolve;
    double wideLo, wideHi;
};
SolveWindow opticsSolveWindow(double derived, double nvsScale, double nvsDerived, double fixedLo, double fixedHi);
}  // namespace iris
