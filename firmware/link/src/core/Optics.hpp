#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Fits.hpp"

// The telescope, its eyepieces and Barlows, the presets (eyepiece x Barlow combinations) and the camera the phone set
// up (GET/POST /api/optics, stored on the bridge by hw/Optics), and what follows from the active preset: the effective
// focal length, the pixel scale and field of the 2556x1920 RAW frame, the exit pupil and the visual magnification.
// Plate solving (scale hint), guiding (px -> arcsec) and the FITS headers read the pixel scale from here.
namespace bridge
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

struct OpticsPreset
{
    int8_t eyeIdx;     // index in eyes, -1 = none (a prime focus preset)
    int8_t barlowIdx;  // index in barlows, -1 = none
    char name[kOpticsNameLen];  // optional, "" = named from its parts
};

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
};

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

// The OPT2 settings in the preset layout: the Barlow list without its 1x entries, the eyepiece / Barlow selected then
// as the only preset, active. False when the old copy is not valid (the caller keeps the defaults).
bool opticsFromV2(const OpticsV2 &v, Optics &o);

// What a fresh Link starts with: no telescope, eyepieces, Barlows or presets (nothing is shipped; the phone sets them
// up), only the camera hardware's own values (OV5640 1.4 um behind its 3.6 mm module lens, afocal).
Optics opticsDefaults();

// The kit v0.16.0 and older shipped (76/700 Newtonian, 25 / 12.5 / 8 mm eyepieces, 2x / 3x Barlows, 0.5x reducer, three
// presets, 12.5 mm active). Used only by the boot migration below: a Link that ran such a version and never edited its
// optics keeps what it had, because those versions did not store the optics until the first edit.
Optics opticsLegacyKit();

// What the Link loads at boot (hw/Optics begin).
enum class OpticsBoot : uint8_t
{
    Stored,     // a valid OPT3 / OPT2 copy is in NVS: use it
    LegacyKit,  // upgraded Link, no stored optics, not decided before: opticsLegacyKit(), saved once
    Empty,      // opticsDefaults(): a fresh Link, or the question was settled on an earlier boot
};
// stored: a valid optics copy was read. decided: the one-time marker (written by the first boot of this firmware, either
// way) is present. upgraded: NVS held keys of earlier firmware (saved hotspot list, AP password, ...) before this
// firmware wrote anything. A fresh Link stays empty; an upgraded one without stored optics gets the legacy kit once.
OpticsBoot opticsBootChoice(bool stored, bool decided, bool upgraded);
// Plate solving needs a pixel scale: nullptr when `scale` (optics::scale(), 0 with no telescope or no active preset) is
// known, else "nooptics" (the POST answer; set up the telescope and a preset in Settings > Optics).
const char *opticsScaleError(double scale);
bool opticsValid(const Optics &o);  // every field in its POST range, indices inside their lists, presets unique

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
// - telescope: "name" (string), "tel" and "ap" (mm), "clear":true (no telescope, no lists or presets; the camera
//   settings stay);
// - camera: "pitch" (um), "lens" (mm), "mode":"afocal"|"prime" (the active preset becomes the mode's first one, or
//   none), "wbR" / "wbB" (manual white balance gains, 0 = automatic; both 0 or both set), "measured" ("/px from a plate
//   solve: afocal sets the camera lens focal length that gives it);
// - lists: "addEye" (mm) with optional "afov" (deg, 0 = unknown), "setEye" (index) with "fl" and optional "afov",
//   "delEye" (index), "addBarlow" (factor), "setBarlow" (index) with "factor", "delBarlow" (index). Removing an entry
//   removes its presets; when the active one goes, the first preset of the mode is active, or none;
// - presets: "addPreset":true with "pe" (eyepiece index, -1 = none: prime focus), "pb" (Barlow index, -1 = none) and
//   optional "pname"; "delPreset" (index); "preset" (index: the active one); "namePreset" (index) with "pname".
// Applied to a copy, all or nothing: nullptr on success, else "invalid" (body, range, index), "full" (list full),
// "notel" (no telescope yet), "dup" (that preset exists), "prime" ("measured" in prime focus), "nopreset" ("measured"
// with no active preset).
const char *opticsApply(Optics &o, const char *body, size_t n);

// GET /api/optics: {"name","tel","ap","pitch","lens","mode","eyes":[[fl,afov],..],"barlows":[..],
// "presets":[{"e","b","n","scale","fovW","fovH","mag","warn":[..]},..],"active","busy","opening","w","h","efl","scale",
// "fovW","fovH","fRatio","exitPupil","mag","trueField","circlePx","wbR","wbB","warn":["pupil","field"]} (the derived
// values of the active preset, 0 with none). busy: a session, solve or guiding runs (hw/Optics refuses a scale change).
// False when it does not fit cap.
bool opticsJson(const Optics &o, double lensOpeningMm, bool busy, char *out, size_t cap);

// The FITS cards of a frame taken with these optics (FOCALLEN is the effective focal length; 0 with no active preset).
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
}  // namespace bridge
