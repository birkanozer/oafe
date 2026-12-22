#include "core/Optics.hpp"

#include <cmath>
#include <cstddef>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "core/JsonLite.hpp"
#include "core/Stack.hpp"

namespace iris
{
namespace
{
constexpr double kPi        = 3.14159265358979;
constexpr double kArcsecRad = 206.264806;  // arcsec per radian / 1000 (um over mm)

bool in(double v, double lo, double hi)
{
    return v >= lo && v <= hi;  // false for NaN
}

double fin(double v)
{
    return std::isfinite(v) ? v : 0;
}

// Bounded appends.
struct Out
{
    char *p;
    size_t cap;
    size_t n = 0;
    bool ok  = true;
    void f(const char *fmt, ...) __attribute__((format(printf, 2, 3)));
    void str(const char *s);  // a JSON string, quoted and escaped
};
void Out::f(const char *fmt, ...)
{
    if (!ok)
        return;
    va_list ap;
    va_start(ap, fmt);
    const int k = std::vsnprintf(p + n, cap - n, fmt, ap);
    va_end(ap);
    if (k < 0 || static_cast<size_t>(k) >= cap - n)
        ok = false;
    else
        n += static_cast<size_t>(k);
}
void Out::str(const char *s)
{
    char e[2 * kOpticsNameLen];  // names hold no control bytes (nameOk): at most every byte escaped
    if (!jsonEscape(s, e, sizeof(e)))
        ok = false;
    else
        f("\"%s\"", e);
}

// A stored name: NUL-terminated inside its buffer, no control bytes.
bool nameOk(const char *s)
{
    const void *end = std::memchr(s, 0, kOpticsNameLen);
    if (!end)
        return false;
    for (const char *c = s; c < static_cast<const char *>(end); ++c)
        if (static_cast<unsigned char>(*c) < 0x20 || *c == 0x7f)
            return false;
    return true;
}

bool primeKind(const OpticsPreset &p)
{
    return p.eyeIdx < 0;
}

int firstOfMode(const Optics &o)
{
    for (int i = 0; i < o.nPresets; ++i)
        if (primeKind(o.presets[i]) == o.primeMode)
            return i;
    return -1;
}

int findPreset(const Optics &o, int eye, int barlow, int pos)
{
    for (int i = 0; i < o.nPresets; ++i)
        if (o.presets[i].eyeIdx == eye && o.presets[i].barlowIdx == barlow && o.presets[i].pos == pos)
            return i;
    return -1;
}

// Removes preset i; the active index follows its preset, or is -2 when that preset was the one removed.
void removePreset(Optics &o, int i, int &active)
{
    for (int k = i; k + 1 < o.nPresets; ++k)
        o.presets[k] = o.presets[k + 1];
    --o.nPresets;
    o.presets[o.nPresets] = OpticsPreset{};
    if (active == i)
        active = -2;
    else if (active > i)
        --active;
}

// Removes eyepiece (eye true) or Barlow idx with its presets; the other presets keep their entries. When the active
// preset goes, the mode's first preset is active, or none.
void removeEntry(Optics &o, bool eye, int idx)
{
    int active = o.activeIdx;
    for (int i = o.nPresets - 1; i >= 0; --i)
        if ((eye ? o.presets[i].eyeIdx : o.presets[i].barlowIdx) == idx)
            removePreset(o, i, active);
    for (int i = 0; i < o.nPresets; ++i)
    {
        int8_t &r = eye ? o.presets[i].eyeIdx : o.presets[i].barlowIdx;
        if (r > idx)
            --r;
    }
    if (eye)
    {
        for (int i = idx; i + 1 < o.nEyes; ++i)
            o.eyes[i] = o.eyes[i + 1];
        o.eyes[--o.nEyes] = Eyepiece{};
    }
    else
    {
        for (int i = idx; i + 1 < o.nBarlows; ++i)
            o.barlows[i] = o.barlows[i + 1];
        o.barlows[--o.nBarlows] = 0;
    }
    o.activeIdx = static_cast<int8_t>(active == -2 ? firstOfMode(o) : active);
}

float barlowOf(const Optics &o, int idx)
{
    return idx >= 0 && idx < o.nBarlows ? o.barlows[idx] : 1;
}

void barlowName(float b, char *out, size_t cap)
{
    if (b == 1)
        std::snprintf(out, cap, "no Barlow");
    else if (b < 1)
        std::snprintf(out, cap, "reducer %gx", b);
    else
        std::snprintf(out, cap, "Barlow %gx", b);
}

void copyName(char *dst, const char *src)
{
    std::snprintf(dst, kOpticsNameLen, "%s", src);
}
}  // namespace

bool opticsFromV2(const OpticsV2 &v, Optics &o)
{
    if (v.nEyes < 1 || v.nEyes > kOpticsMaxEyes || v.eye >= v.nEyes || v.nBarlows < 1 ||
        v.nBarlows > kOpticsMaxBarlows || v.barlow >= v.nBarlows)
        return false;
    Optics c{};
    c.telFl     = v.telFl;
    c.telAp     = v.telAp;
    c.pitch     = v.pitch;
    c.camFl     = v.camFl;
    c.primeMode = v.prime;
    c.wbR       = v.wbR;
    c.wbB       = v.wbB;
    c.nEyes     = v.nEyes;
    for (int i = 0; i < v.nEyes; ++i)
        c.eyes[i] = v.eyes[i];
    int sel = -1;
    for (int i = 0; i < v.nBarlows; ++i)
    {
        if (v.barlows[i] == 1)
            continue;  // "none" is implicit now
        if (i == v.barlow)
            sel = c.nBarlows;
        c.barlows[c.nBarlows++] = v.barlows[i];
    }
    c.presets[0] = {static_cast<int8_t>(v.prime ? -1 : v.eye), static_cast<int8_t>(sel), "", kOpticsEyepiece, 0};
    c.nPresets   = 1;
    c.activeIdx  = 0;
    if (!opticsValid(c))
        return false;
    o = c;
    return true;
}

bool opticsFromV3(const OpticsV3 &v, Optics &o)
{
    if (v.nPresets > kOpticsMaxPresets)
        return false;
    Optics c{};
    std::memcpy(c.telName, v.telName, sizeof(c.telName));
    c.telFl = v.telFl;
    c.telAp = v.telAp;
    std::memcpy(c.eyes, v.eyes, sizeof(c.eyes));
    c.nEyes = v.nEyes;
    std::memcpy(c.barlows, v.barlows, sizeof(c.barlows));
    c.nBarlows = v.nBarlows;
    for (int i = 0; i < v.nPresets; ++i)
    {
        c.presets[i].eyeIdx    = v.presets[i].eyeIdx;
        c.presets[i].barlowIdx = v.presets[i].barlowIdx;
        std::memcpy(c.presets[i].name, v.presets[i].name, sizeof(c.presets[i].name));
        c.presets[i].pos = kOpticsEyepiece;
        c.presets[i].ffl = 0;
    }
    c.nPresets  = v.nPresets;
    c.activeIdx = v.activeIdx;
    c.pitch     = v.pitch;
    c.camFl     = v.camFl;
    c.primeMode = v.primeMode;
    c.wbR       = v.wbR;
    c.wbB       = v.wbB;
    if (!opticsValid(c))
        return false;
    o = c;
    return true;
}

bool opticsFromV6(const Optics &v, Optics &o)
{
    Optics c = v;
    c.finderAp = 0;  // the old bytes were padding
    if (!opticsValid(c))
        return false;
    o = c;
    return true;
}

bool opticsFromV5(const OpticsV5 &v, Optics &o)
{
    static_assert(sizeof(Optics) == sizeof(OpticsV5) && offsetof(Optics, finderAp) == 666, "OPT6 and OPT7 add their fields in the tail padding");
    Optics c{};
    std::memcpy(static_cast<void *>(&c), &v, sizeof(v));  // the old padding byte is not the type
    c.type     = kTelMirror;
    c.finderAp = 0;  // the old padding again
    if (!opticsValid(c))
        return false;
    o = c;
    return true;
}

bool opticsFromV4(const OpticsV4 &v, Optics &o)
{
    static_assert(offsetof(Optics, location) == sizeof(OpticsV4), "Optics is OPT4 plus the location");
    Optics c{};
    std::memcpy(static_cast<void *>(&c), &v, sizeof(v));
    c.location = kLocOff;
    if (!opticsValid(c))
        return false;
    o = c;
    return true;
}

const char *opticsTypeName(uint8_t type)
{
    static const char *const names[] = {"mirror", "refractor", "catadioptric"};
    return type <= kTelCatadioptric ? names[type] : "mirror";
}

const char *opticsLocName(uint8_t mode)
{
    static const char *const names[] = {"off", "fuzzy", "lat", "exact"};
    return mode <= kLocExact ? names[mode] : "off";
}

OpticsSite opticsSite(uint8_t mode, bool latKnown, double lat, bool lonKnown, double lon)
{
    OpticsSite s;
    if (mode == kLocOff || mode > kLocExact)
        return s;
    s.hasLat = latKnown && std::isfinite(lat) && std::fabs(lat) <= 90;
    s.hasLon = mode != kLocLat && lonKnown && std::isfinite(lon) && std::fabs(lon) <= 180;
    s.lat    = s.hasLat ? (mode == kLocFuzzy ? std::trunc(lat) : lat) + 0.0 : 0;  // + 0.0: no "-0"
    s.lon    = s.hasLon ? (mode == kLocFuzzy ? std::trunc(lon) : lon) + 0.0 : 0;
    return s;
}

Optics opticsDefaults()
{
    Optics o{};
    o.activeIdx = -1;
    o.pitch     = 1.4f;  // the OV5640's pixel pitch and the module's own 3.6 mm lens: the camera hardware, not a kit
    o.camFl     = 3.6f;
    return o;
}

Optics opticsLegacyKit()
{
    Optics o{};
    std::snprintf(o.telName, sizeof(o.telName), "76/700 Newtonian");
    o.telFl      = 700;
    o.telAp      = 76;
    o.eyes[0]    = {25, 50};
    o.eyes[1]    = {12.5f, 50};
    o.eyes[2]    = {8, 50};
    o.nEyes      = 3;
    o.barlows[0] = 2;
    o.barlows[1] = 3;
    o.barlows[2] = 0.5f;
    o.nBarlows   = 3;
    o.presets[0] = {0, -1, "", kOpticsEyepiece, 0};
    o.presets[1] = {1, -1, "", kOpticsEyepiece, 0};
    o.presets[2] = {2, -1, "", kOpticsEyepiece, 0};
    o.nPresets   = 3;
    o.activeIdx  = 1;
    o.pitch      = 1.4f;
    o.camFl      = 3.6f;
    return o;
}

OpticsBoot opticsBootChoice(bool stored, bool decided, bool upgraded)
{
    if (stored)
        return OpticsBoot::Stored;
    return !decided && upgraded ? OpticsBoot::LegacyKit : OpticsBoot::Empty;
}

const char *opticsScaleError(double scale)
{
    return scale > 0 ? nullptr : "nooptics";
}

bool opticsValid(const Optics &o)
{
    if (o.location > kLocExact || o.type > kTelCatadioptric || (o.telFl == 0 && o.type != kTelMirror))
        return false;
    if (!nameOk(o.telName) || !in(o.pitch, 0.5, 20) || !in(o.camFl, 1, 100) ||
        !(o.finderAp == 0 || in(o.finderAp, kOpticsFinderApMin, kOpticsFinderApMax)))
        return false;
    if (!(o.wbR == 0 && o.wbB == 0) && !(in(o.wbR, kWbGainMin, kWbGainMax) && in(o.wbB, kWbGainMin, kWbGainMax)))
        return false;
    if (o.telFl == 0)  // no telescope yet: only the finder's presets (and the eyepieces and Barlows they use)
    {
        if (o.telAp != 0 || o.telName[0] != 0)
            return false;
        for (int i = 0; i < o.nPresets; ++i)
            if (o.presets[i].pos != kOpticsFinder)
                return false;
    }
    else if (!in(o.telFl, 100, 5000) || !in(o.telAp, 20, 500) || !(o.telAp < o.telFl))
        return false;
    if (o.nEyes > kOpticsMaxEyes || o.nBarlows > kOpticsMaxBarlows || o.nPresets > kOpticsMaxPresets)
        return false;
    for (int i = 0; i < o.nEyes; ++i)
        if (!in(o.eyes[i].fl, 2, 60) || !(o.eyes[i].afov == 0 || in(o.eyes[i].afov, 20, 120)))
            return false;
    for (int i = 0; i < o.nBarlows; ++i)
        if (!in(o.barlows[i], 0.2, 6) || o.barlows[i] == 1)
            return false;
    for (int i = 0; i < o.nPresets; ++i)
    {
        const OpticsPreset &p = o.presets[i];
        if (p.eyeIdx < -1 || p.eyeIdx >= o.nEyes || p.barlowIdx < -1 || p.barlowIdx >= o.nBarlows || !nameOk(p.name) ||
            p.pos > kOpticsFinder || findPreset(o, p.eyeIdx, p.barlowIdx, p.pos) != i ||
            (p.pos == kOpticsFinder && !in(p.ffl, kOpticsFinderFlMin, kOpticsFinderFlMax)))
            return false;
    }
    return o.activeIdx == -1 ||
           (o.activeIdx >= 0 && o.activeIdx < o.nPresets && primeKind(o.presets[o.activeIdx]) == o.primeMode);
}

bool opticsFinder(const Optics &o)
{
    return o.activeIdx >= 0 && o.activeIdx < o.nPresets && o.presets[o.activeIdx].pos == kOpticsFinder;
}

bool opticsScaleNear(double made, double now)
{
    return made > 0 && now > 0 && std::fabs(now / made - 1) < kOpticsScaleOfferMax;
}

OpticsDerived opticsDerivePreset(const Optics &o, int preset, double opening)
{
    OpticsDerived d{};
    if (preset < 0 || preset >= o.nPresets)
        return d;
    const OpticsPreset &p = o.presets[preset];
    const bool prime      = primeKind(p);
    const bool finder     = p.pos == kOpticsFinder;  // the finder's own focal length; the aperture is not used here
    if ((!finder && o.telFl <= 0) || (!prime && p.eyeIdx >= o.nEyes))
        return d;
    const Eyepiece e  = prime ? Eyepiece{0, 0} : o.eyes[p.eyeIdx];
    const double F    = static_cast<double>(finder ? p.ffl : o.telFl) * barlowOf(o, p.barlowIdx);
    d.efl             = prime ? F : F / e.fl * o.camFl;
    d.scale           = kArcsecRad * o.pitch / d.efl;
    const double half = 0.5e-3 * o.pitch / d.efl;  // half a pixel's width over the focal length
    d.fovW            = 2 * std::atan(kOpticsFrameW * half) * 180 / kPi;
    d.fovH            = 2 * std::atan(kOpticsFrameH * half) * 180 / kPi;
    d.fRatio          = finder ? 0 : d.efl / o.telAp;
    if (!prime)
    {
        d.exitPupil = finder ? 0 : o.telAp * e.fl / F;
        d.mag       = F / e.fl;
        d.trueField = e.afov > 0 ? e.afov / d.mag : 0;
        d.circlePx  = e.afov > 0 ? 2 * o.camFl * std::tan(e.afov * kPi / 360) / (1e-3 * o.pitch) : 0;
        d.pupilWarn = !finder && opening > 0 && d.exitPupil > opening * 1.1;
        d.fieldWarn = d.circlePx > 0 && d.circlePx < kOpticsFrameH;
    }
    return d;
}

double opticsFocusRatio(const Optics &o)
{
    if (o.telFl <= 0 || o.telAp <= 0 || o.activeIdx < 0 || o.activeIdx >= o.nPresets ||
        o.presets[o.activeIdx].pos == kOpticsFinder)
        return 0;  // the finder's light cone is not known
    return static_cast<double>(o.telFl) * barlowOf(o, o.presets[o.activeIdx].barlowIdx) / o.telAp;
}

OpticsDerived opticsDerive(const Optics &o, double opening)
{
    return opticsDerivePreset(o, o.activeIdx, opening);
}

const char *opticsApply(Optics &o, const char *body, size_t n)
{
    double tel = 0, ap = 0, pitch = 0, lens = 0, addEye = 0, afov = 0, fl = 0, addBarlow = 0, factor = 0, measured = 0,
           wbR = 0, wbB = 0, ffl = 0, fap = 0;
    long setEye = 0, delEye = 0, setBarlow = 0, delBarlow = 0, pe = 0, pb = 0, delPreset = 0, preset = 0,
         namePreset = 0, posPreset = 0;
    bool telF = false, apF = false, pitchF = false, lensF = false, addEyeF = false, afovF = false, flF = false,
         addBarlowF = false, factorF = false, measuredF = false, wbRF = false, wbBF = false, setEyeF = false,
         delEyeF = false, setBarlowF = false, delBarlowF = false, peF = false, pbF = false, delPresetF = false,
         presetF = false, namePresetF = false, modeF = false, nameF = false, pnameF = false, clear = false,
         clearF = false, addPreset = false, addPresetF = false, posPresetF = false, posF = false, fflF = false,
         fapF = false;
    char mode[8] = "", name[kOpticsNameLen] = "", pname[kOpticsNameLen] = "", pos[10] = "", loc[8] = "",
         type[16] = "";
    bool locF = false, typeF = false;
    if (!jsonFlatDecimal(body, n, "tel", tel, telF) || !jsonFlatDecimal(body, n, "ap", ap, apF) ||
        !jsonFlatDecimal(body, n, "pitch", pitch, pitchF) || !jsonFlatDecimal(body, n, "lens", lens, lensF) ||
        !jsonFlatDecimal(body, n, "fap", fap, fapF) ||
        !jsonFlatDecimal(body, n, "addEye", addEye, addEyeF) || !jsonFlatDecimal(body, n, "afov", afov, afovF) ||
        !jsonFlatDecimal(body, n, "fl", fl, flF) || !jsonFlatDecimal(body, n, "addBarlow", addBarlow, addBarlowF) ||
        !jsonFlatDecimal(body, n, "factor", factor, factorF) ||
        !jsonFlatDecimal(body, n, "measured", measured, measuredF) || !jsonFlatDecimal(body, n, "wbR", wbR, wbRF) ||
        !jsonFlatDecimal(body, n, "wbB", wbB, wbBF) || !jsonFlatInt(body, n, "setEye", setEye, setEyeF) ||
        !jsonFlatInt(body, n, "delEye", delEye, delEyeF) || !jsonFlatInt(body, n, "setBarlow", setBarlow, setBarlowF) ||
        !jsonFlatInt(body, n, "delBarlow", delBarlow, delBarlowF) || !jsonFlatInt(body, n, "pe", pe, peF) ||
        !jsonFlatInt(body, n, "pb", pb, pbF) || !jsonFlatInt(body, n, "delPreset", delPreset, delPresetF) ||
        !jsonFlatInt(body, n, "preset", preset, presetF) ||
        !jsonFlatInt(body, n, "namePreset", namePreset, namePresetF) ||
        !jsonFlatInt(body, n, "posPreset", posPreset, posPresetF) ||
        !jsonFlatString(body, n, "pos", pos, sizeof(pos), posF) || !jsonFlatDecimal(body, n, "ffl", ffl, fflF) ||
        !jsonFlatString(body, n, "mode", mode, sizeof(mode), modeF) ||
        !jsonFlatString(body, n, "name", name, sizeof(name), nameF) ||
        !jsonFlatString(body, n, "pname", pname, sizeof(pname), pnameF) ||
        !jsonFlatBool(body, n, "clear", clear, clearF) ||
        !jsonFlatBool(body, n, "addPreset", addPreset, addPresetF) ||
        !jsonFlatString(body, n, "location", loc, sizeof(loc), locF) ||
        !jsonFlatString(body, n, "type", type, sizeof(type), typeF))
        return "invalid";
    const int keys = telF + apF + pitchF + lensF + fapF + addEyeF + setEyeF + delEyeF + addBarlowF + setBarlowF +
                     delBarlowF + measuredF + wbRF + wbBF + modeF + nameF + clearF + addPresetF + delPresetF +
                     presetF + namePresetF + posPresetF + locF + typeF;
    const bool finder = std::strcmp(pos, "finder") == 0;
    // "ffl" goes with a finder position only, and a finder position needs it (range: opticsValid)
    if (keys == 0 || (posF && !addPresetF && !posPresetF) || (posPresetF && !posF) || (fflF != (posF && finder)) ||
        (posF && !finder && std::strcmp(pos, "eyepiece") != 0) || (afovF && !addEyeF && !setEyeF) || (flF != setEyeF) || (factorF != setBarlowF) ||
        ((peF || pbF) && !addPresetF) || (addPresetF && (!addPreset || !peF || !pbF)) ||
        (pnameF && !addPresetF && !namePresetF) || (namePresetF && !pnameF) || (clearF && !clear) ||
        (telF && tel == 0) || (fapF && !(fap == 0 || in(fap, kOpticsFinderApMin, kOpticsFinderApMax))) ||
        (modeF && std::strcmp(mode, "afocal") != 0 && std::strcmp(mode, "prime") != 0) || (nameF && !nameOk(name)) ||
        (pnameF && !nameOk(pname)))
        return "invalid";
    int locMode = -1;
    for (uint8_t m = kLocOff; locF && m <= kLocExact; ++m)
        if (std::strcmp(loc, opticsLocName(m)) == 0)
            locMode = m;
    if (locF && locMode < 0)
        return "invalid";
    int typeVal = -1;
    for (uint8_t t = kTelMirror; typeF && t <= kTelCatadioptric; ++t)
        if (std::strcmp(type, opticsTypeName(t)) == 0)
            typeVal = t;
    if (typeF && typeVal < 0)
        return "invalid";
    Optics c = o;
    if (clearF)
    {
        const Optics cam = c;
        c                = Optics{};
        c.activeIdx      = -1;
        c.pitch          = cam.pitch;
        c.camFl          = cam.camFl;
        c.primeMode      = cam.primeMode;
        c.wbR            = cam.wbR;
        c.wbB            = cam.wbB;
        c.location       = cam.location;
        c.finderAp       = cam.finderAp;
    }
    if (locF)
        c.location = static_cast<uint8_t>(locMode);
    if (typeF)
        c.type = static_cast<uint8_t>(typeVal);
    if (nameF)
        copyName(c.telName, name);
    if (telF)
        c.telFl = static_cast<float>(tel);
    if (apF)
        c.telAp = static_cast<float>(ap);
    if (pitchF)
        c.pitch = static_cast<float>(pitch);
    if (lensF)
        c.camFl = static_cast<float>(lens);
    if (fapF)
        c.finderAp = static_cast<uint16_t>(std::lround(fap));
    if (wbRF)
        c.wbR = static_cast<float>(wbR);
    if (wbBF)
        c.wbB = static_cast<float>(wbB);
    if (modeF)
    {
        const bool prime = std::strcmp(mode, "prime") == 0;
        if (prime != c.primeMode)
        {
            c.primeMode = prime;
            c.activeIdx = static_cast<int8_t>(firstOfMode(c));
        }
    }
    // With no telescope only the finder's presets can exist (and the eyepieces and Barlows they use).
    const bool toEyepiecePreset = ((addPresetF || posPresetF) && !finder) ||
                                  (presetF && !(preset >= 0 && preset < c.nPresets && c.presets[preset].pos == kOpticsFinder));
    if (toEyepiecePreset && c.telFl == 0)
        return "notel";
    if (delEyeF)
    {
        if (delEye < 0 || delEye >= c.nEyes)
            return "invalid";
        removeEntry(c, true, static_cast<int>(delEye));
    }
    if (setEyeF)
    {
        if (setEye < 0 || setEye >= c.nEyes)
            return "invalid";
        c.eyes[setEye] = {static_cast<float>(fl), static_cast<float>(afov)};
    }
    if (addEyeF)
    {
        if (c.nEyes >= kOpticsMaxEyes)
            return "full";
        c.eyes[c.nEyes++] = {static_cast<float>(addEye), static_cast<float>(afov)};
    }
    if (delBarlowF)
    {
        if (delBarlow < 0 || delBarlow >= c.nBarlows)
            return "invalid";
        removeEntry(c, false, static_cast<int>(delBarlow));
    }
    if (setBarlowF)
    {
        if (setBarlow < 0 || setBarlow >= c.nBarlows)
            return "invalid";
        c.barlows[setBarlow] = static_cast<float>(factor);
    }
    if (addBarlowF)
    {
        if (c.nBarlows >= kOpticsMaxBarlows)
            return "full";
        c.barlows[c.nBarlows++] = static_cast<float>(addBarlow);
    }
    if (delPresetF)
    {
        if (delPreset < 0 || delPreset >= c.nPresets)
            return "invalid";
        int active = c.activeIdx;
        removePreset(c, static_cast<int>(delPreset), active);
        c.activeIdx = static_cast<int8_t>(active == -2 ? firstOfMode(c) : active);
    }
    if (addPresetF)
    {
        if (pe < -1 || pe >= c.nEyes || pb < -1 || pb >= c.nBarlows)
            return "invalid";
        if (findPreset(c, static_cast<int>(pe), static_cast<int>(pb), finder ? kOpticsFinder : kOpticsEyepiece) >= 0)
            return "dup";
        if (c.nPresets >= kOpticsMaxPresets)
            return "full";
        OpticsPreset &p = c.presets[c.nPresets++];
        p               = {static_cast<int8_t>(pe), static_cast<int8_t>(pb), "", finder ? kOpticsFinder : kOpticsEyepiece,
                           finder ? static_cast<float>(ffl) : 0.0f};
        copyName(p.name, pname);
        if (c.activeIdx < 0 && primeKind(p) == c.primeMode)
            c.activeIdx = static_cast<int8_t>(c.nPresets - 1);  // the mode's first preset is in use at once
    }
    if (namePresetF)
    {
        if (namePreset < 0 || namePreset >= c.nPresets)
            return "invalid";
        copyName(c.presets[namePreset].name, pname);
    }
    if (posPresetF)
    {
        if (posPreset < 0 || posPreset >= c.nPresets)
            return "invalid";
        c.presets[posPreset].pos = finder ? kOpticsFinder : kOpticsEyepiece;
        c.presets[posPreset].ffl = finder ? static_cast<float>(ffl) : 0.0f;
    }
    if (presetF)
    {
        if (preset < 0 || preset >= c.nPresets || primeKind(c.presets[preset]) != c.primeMode)
            return "invalid";
        c.activeIdx = static_cast<int8_t>(preset);
    }
    if (measuredF)
    {
        if (c.primeMode)
            return "prime";
        if (c.activeIdx < 0)
            return "nopreset";
        if (opticsFinder(c))
            return "finder";  // the camera lens is shared by every preset: correct the finder's focal length instead
        if (!(measured > 0) || !opticsValid(c))
            return "invalid";
        // scale = 206.265 * pitch / (F * barlow / eyepiece * lens)  ->  lens
        const OpticsPreset &p = c.presets[c.activeIdx];
        c.camFl               = static_cast<float>(kArcsecRad * c.pitch * c.eyes[p.eyeIdx].fl /
                                                   (measured * c.telFl * barlowOf(c, p.barlowIdx)));
    }
    if (!opticsValid(c))
        return "invalid";
    o = c;
    return nullptr;
}

bool opticsJson(const Optics &o, double opening, bool busy, char *out, size_t cap)
{
    if (cap == 0 || !opticsValid(o))
        return false;
    const OpticsDerived d = opticsDerive(o, opening);
    const char *mode      = o.activeIdx < 0 ? "" : o.primeMode ? "prime" : "afocal";
    Out w{out, cap};
    w.f("{\"name\":");
    w.str(o.telName);
    w.f(",\"tel\":%g,\"ap\":%g,\"type\":\"%s\",\"pitch\":%g,\"lens\":%g,\"fap\":%u,\"mode\":\"%s\",\"camMode\":\"%s\",\"eyes\":[",
        o.telFl, o.telAp, opticsTypeName(o.type), o.pitch, o.camFl, static_cast<unsigned>(o.finderAp), mode, o.primeMode ? "prime" : "afocal");
    for (int i = 0; i < o.nEyes; ++i)
        w.f("%s[%g,%g]", i ? "," : "", o.eyes[i].fl, o.eyes[i].afov);
    w.f("],\"barlows\":[");
    for (int i = 0; i < o.nBarlows; ++i)
        w.f("%s%g", i ? "," : "", o.barlows[i]);
    w.f("],\"presets\":[");
    for (int i = 0; i < o.nPresets; ++i)
    {
        const OpticsDerived p = opticsDerivePreset(o, i, opening);
        w.f("%s{\"e\":%d,\"b\":%d,\"n\":", i ? "," : "", o.presets[i].eyeIdx, o.presets[i].barlowIdx);
        w.str(o.presets[i].name);
        w.f(",\"pos\":\"%s\",\"ffl\":%g", o.presets[i].pos == kOpticsFinder ? "finder" : "eyepiece", o.presets[i].ffl);
        w.f(",\"scale\":%.3f,\"fovW\":%.3f,\"fovH\":%.3f,\"mag\":%.1f,\"warn\":[%s%s%s]}", fin(p.scale), fin(p.fovW),
            fin(p.fovH), fin(p.mag), p.pupilWarn ? "\"pupil\"" : "", p.pupilWarn && p.fieldWarn ? "," : "",
            p.fieldWarn ? "\"field\"" : "");
    }
    w.f("],\"active\":%d,\"position\":\"%s\",\"busy\":%s,\"opening\":%g,\"w\":%d,\"h\":%d,\"efl\":%.1f,\"scale\":%.3f,\"fovW\":%.3f,"
        "\"fovH\":%.3f,\"fRatio\":%.2f,\"exitPupil\":%.2f,\"mag\":%.1f,\"trueField\":%.3f,\"circlePx\":%.0f,"
        "\"location\":\"%s\",\"wbR\":%g,\"wbB\":%g,\"warn\":[",
        o.activeIdx, opticsFinder(o) ? "finder" : "eyepiece", busy ? "true" : "false", opening, kOpticsFrameW, kOpticsFrameH, fin(d.efl), fin(d.scale),
        fin(d.fovW), fin(d.fovH), fin(d.fRatio), fin(d.exitPupil), fin(d.mag), fin(d.trueField), fin(d.circlePx),
        opticsLocName(o.location), o.wbR, o.wbB);
    w.f("%s%s%s]}", d.pupilWarn ? "\"pupil\"" : "", d.pupilWarn && d.fieldWarn ? "," : "", d.fieldWarn ? "\"field\"" : "");
    return w.ok;
}

void opticsFits(const Optics &o, FitsOptics &f)
{
    const OpticsDerived d = opticsDerive(o, 0);
    f                     = FitsOptics{};
    f.focalLen            = d.efl;
    f.aperture            = o.telAp;
    f.pixelUm             = o.pitch;
    f.scale               = d.scale;
    if (o.telFl > 0)
        std::snprintf(f.telescope, sizeof(f.telescope), "%g/%g mm %s", o.telAp, o.telFl,
                      o.type == kTelMirror ? "Newtonian" : opticsTypeName(o.type));
    if (o.activeIdx < 0)
    {
        std::snprintf(f.note, sizeof(f.note), o.telFl > 0 ? "no optics preset chosen" : "no telescope set up");
        return;
    }
    const OpticsPreset &p = o.presets[o.activeIdx];
    char at[40] = "";  // "finder " + the widest %g + ", " (the compiler counts %g's worst case)
    if (p.pos == kOpticsFinder)  // the finder: its own focal length and aperture (0 = not set: no APTDIA card)
    {
        f.aperture = o.finderAp;
        std::snprintf(f.telescope, sizeof(f.telescope), "finder %g mm", p.ffl);
        std::snprintf(at, sizeof(at), "finder %g mm, ", p.ffl);
    }
    char b[24];
    barlowName(barlowOf(o, p.barlowIdx), b, sizeof(b));
    // The separate values (m18): no site in any of them.
    f.telFocal = p.pos == kOpticsFinder ? p.ffl : o.telFl;
    f.barlow   = barlowOf(o, p.barlowIdx);
    if (!o.primeMode)
    {
        f.eyepFl   = o.eyes[p.eyeIdx].fl;
        f.eyepAfov = o.eyes[p.eyeIdx].afov;
        f.camLens  = o.camFl;
    }
    std::snprintf(f.camPos, sizeof(f.camPos), "%s", p.pos == kOpticsFinder ? "finder" : o.primeMode ? "prime" : "eyepiece");
    if (o.primeMode)
        std::snprintf(f.note, sizeof(f.note), "%sprime focus, %s", at, b);
    else
        std::snprintf(f.note, sizeof(f.note), "%safocal, eyepiece %g mm, %s, camera lens %.2f mm", at, o.eyes[p.eyeIdx].fl,
                      b, o.camFl);
}

void opticsText(const Optics &o, char *out, size_t cap)
{
    if (o.activeIdx < 0)
    {
        std::snprintf(out, cap,
                      o.telFl > 0 ? "optics: no preset chosen, pixel scale unknown\n"
                                  : "optics: no telescope set up, pixel scale unknown\n");
        return;
    }
    FitsOptics f;
    opticsFits(o, f);
    const OpticsDerived d = opticsDerive(o, 0);
    std::snprintf(out, cap,
                  "optics: %s, %s, pixels %g um: focal length %.1f mm (f/%.2f), %.3f arcsec/px, field %.3f x %.3f deg\n",
                  f.telescope, f.note, o.pitch, d.efl, d.fRatio, d.scale, d.fovW, d.fovH);
}

SolveWindow opticsSolveWindow(double derived, double nvsScale, double nvsDerived, double fixedLo, double fixedHi)
{
    SolveWindow w{fixedLo, fixedHi, false, fixedLo, fixedHi};
    const bool opt = derived > 0;
    if (opt)
    {
        w.lo = derived / 1.15;
        w.hi = derived * 1.15;
    }
    if (nvsScale > 0)
    {
        const bool match = !opt || (nvsDerived > 0 ? std::fabs(nvsDerived / derived - 1) < 0.002
                                                   : nvsScale >= w.lo && nvsScale <= w.hi);
        if (match)
        {
            w.lo        = nvsScale / 1.08;
            w.hi        = nvsScale * 1.08;
            w.fromSolve = true;
        }
    }
    w.wideLo = std::fmin(fixedLo, w.lo);
    w.wideHi = std::fmax(fixedHi, w.hi);
    return w;
}
}  // namespace iris
