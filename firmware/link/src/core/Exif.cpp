#include "core/Exif.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace bridge
{
namespace
{
constexpr uint16_t kByte = 1, kAscii = 2, kShort = 3, kLong = 4, kRational = 5, kUndef = 7, kSrational = 10;

void le16(uint8_t *p, uint32_t v)
{
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
}
void le32(uint8_t *p, uint32_t v)
{
    le16(p, v);
    le16(p + 2, v >> 16);
}

// One IFD: entries added in ascending tag order, each value's bytes kept (little-endian, Cap bytes in all) until write().
template <size_t Cap>
class Ifd
{
  public:
    void add(uint16_t tag, uint16_t type, uint32_t count, const uint8_t *v, size_t len)
    {
        if (n_ == kMaxEntries || used_ + len > sizeof(buf_) || (n_ && tag <= e_[n_ - 1].tag))
        {
            ok_ = false;
            return;
        }
        e_[n_++] = E{tag, type, count, static_cast<uint16_t>(used_), static_cast<uint16_t>(len)};
        std::memcpy(buf_ + used_, v, len);
        used_ += len;
    }
    void ascii(uint16_t tag, const char *s)  // the count holds the NUL; non-printable bytes become '?'
    {
        uint8_t t[256];
        size_t n = 0;
        for (; s[n] && n < sizeof(t) - 1; ++n)
            t[n] = s[n] >= 0x20 && s[n] <= 0x7E ? static_cast<uint8_t>(s[n]) : '?';
        t[n++] = 0;
        add(tag, kAscii, static_cast<uint32_t>(n), t, n);
    }
    void u16(uint16_t tag, uint16_t v)
    {
        uint8_t t[2];
        le16(t, v);
        add(tag, kShort, 1, t, 2);
    }
    void u32(uint16_t tag, uint32_t v)
    {
        uint8_t t[4];
        le32(t, v);
        add(tag, kLong, 1, t, 4);
    }
    void rationals(uint16_t tag, const uint32_t *nd, int k)  // k numerator/denominator pairs
    {
        uint8_t t[24];
        for (int i = 0; i < 2 * k; ++i)
            le32(t + 4 * i, nd[i]);
        add(tag, kRational, static_cast<uint32_t>(k), t, static_cast<size_t>(8 * k));
    }
    void srational(uint16_t tag, int32_t num, int32_t den)
    {
        uint8_t t[8];
        le32(t, static_cast<uint32_t>(num));
        le32(t + 4, static_cast<uint32_t>(den));
        add(tag, kSrational, 1, t, 8);
    }
    void raw(uint16_t tag, uint16_t type, const uint8_t *v, size_t len) { add(tag, type, static_cast<uint32_t>(len), v, len); }

    bool ok() const { return ok_; }
    // The IFD and its values (the ones over 4 bytes, each on an even offset).
    size_t size() const
    {
        size_t s = 2 + 12 * static_cast<size_t>(n_) + 4;
        for (int i = 0; i < n_; ++i)
            if (e_[i].len > 4)
                s += (e_[i].len + 1u) & ~1u;
        return s;
    }
    // Writes it at tiff + at (offsets in it relative to tiff), next IFD 0. The caller checked the room (size()).
    void write(uint8_t *tiff, size_t at) const
    {
        uint8_t *p = tiff + at;
        le16(p, static_cast<uint32_t>(n_));
        size_t data = at + 2 + 12 * static_cast<size_t>(n_) + 4;
        for (int i = 0; i < n_; ++i)
        {
            uint8_t *q = p + 2 + 12 * i;
            le16(q, e_[i].tag);
            le16(q + 2, e_[i].type);
            le32(q + 4, e_[i].count);
            std::memset(q + 8, 0, 4);
            if (e_[i].len <= 4)
                std::memcpy(q + 8, buf_ + e_[i].off, e_[i].len);
            else
            {
                le32(q + 8, static_cast<uint32_t>(data));
                std::memcpy(tiff + data, buf_ + e_[i].off, e_[i].len);
                if (e_[i].len & 1)
                    tiff[data + e_[i].len] = 0;
                data += (e_[i].len + 1u) & ~1u;
            }
        }
        le32(p + 2 + 12 * n_, 0);
    }

  private:
    static constexpr int kMaxEntries = 16;
    struct E
    {
        uint16_t tag, type;
        uint32_t count;
        uint16_t off, len;
    };
    E e_[kMaxEntries]{};
    int n_ = 0;
    uint8_t buf_[Cap]{};
    size_t used_ = 0;
    bool ok_     = true;
};

// A positive value as a rational (den 1..1e6, num fits 32 bits).
void rational(double v, uint32_t den, uint32_t *nd)
{
    double n = std::round(v * den);
    if (n > 4294967295.0)
        n = 4294967295.0;
    nd[0] = static_cast<uint32_t>(n < 0 ? 0 : n);
    nd[1] = den;
}

// GPS degrees, minutes, seconds (x100) of |deg|, rounded once to 0.01" (never a "60" field).
void dms(double deg, uint32_t *nd)
{
    const long long c   = std::llround(std::fabs(deg) * 360000.0);
    const uint32_t v[6] = {static_cast<uint32_t>(c / 360000), 1, static_cast<uint32_t>(c / 6000 % 60), 1,
                           static_cast<uint32_t>(c % 6000), 100};
    std::memcpy(nd, v, sizeof(v));
}

void appendf(char *out, size_t cap, const char *fmt, double v, const char *key)
{
    const size_t n = std::strlen(out);
    if (n < cap)
        std::snprintf(out + n, cap - n, fmt, n ? " " : "", key, v);
}
}  // namespace

size_t exifApp1(const FitsHeader &h, uint8_t *out, size_t cap)
{
    if (h.width <= 0 || h.height <= 0 || !out)
        return 0;
    // "2026-11-29T21:03:04" -> "2026:11:29 21:03:04"
    char date[20] = "";
    if (h.dateObs && std::strlen(h.dateObs) >= 19)
    {
        std::memcpy(date, h.dateObs, 19);
        date[4] = date[7] = ':';
        date[10]          = ' ';
    }
    const FitsOptics *o = h.optics && h.optics->focalLen > 0 ? h.optics : nullptr;
    char descr[128];
    std::snprintf(descr, sizeof(descr), "%s", h.object && *h.object ? h.object : "no target");
    if (h.stackCount > 0)
        std::snprintf(descr + std::strlen(descr), sizeof(descr) - std::strlen(descr), ", stack of %d", h.stackCount);
    if (h.objRa && h.objDec)
        std::snprintf(descr + std::strlen(descr), sizeof(descr) - std::strlen(descr), ", RA %s Dec %s (J2000)", h.objRa,
                      h.objDec);
    // The FITS cards that have no EXIF tag of their own, by their FITS names.
    char comment[8 + 512] = "ASCII\0\0\0";  // the fullest, every m18 key included, fits (ExifTest.EveryKeyInTheComment)
    char *c = comment + 8;
    c[0]    = '\0';
    const size_t cc = sizeof(comment) - 8;
    if (h.imageType)
        std::snprintf(c, cc, "IMAGETYP=%s", h.imageType);
    appendf(c, cc, "%s%s=%g", h.exptime, "EXPTIME");
    appendf(c, cc, "%s%s=%g", h.gain, "GAIN");
    if (h.stackCount > 0)
        appendf(c, cc, "%s%s=%g", h.stackCount, "STACKCNT");
    if (o && o->aperture > 0)
        appendf(c, cc, "%s%s=%g", o->aperture, "APTDIA");
    if (o)
    {
        appendf(c, cc, "%s%s=%.6g", o->focalLen, "FOCALLEN");
        appendf(c, cc, "%s%s=%g", o->pixelUm, "XPIXSZ");  // per stored pixel, as the FITS
        appendf(c, cc, "%s%s=%.4g", o->scale, "PIXSCALE");
    }
    if (h.binning > 1)
        appendf(c, cc, "%s%s=%g", h.binning, "XBINNING");
    if (h.bias >= 0)
        appendf(c, cc, "%s%s=%.2f", h.bias, "OAFEBIAS");
    if (h.bayer && *h.bayer)
        std::snprintf(c + std::strlen(c), cc - std::strlen(c), " BAYERPAT=%s", h.bayer);
    if (h.mode && *h.mode)
        std::snprintf(c + std::strlen(c), cc - std::strlen(c), " OAFEMODE=%s", h.mode);
    if (h.objRa && h.objDec)
        std::snprintf(c + std::strlen(c), cc - std::strlen(c), " OBJCTRA=%s OBJCTDEC=%s", h.objRa, h.objDec);
    if (o && o->telFocal > 0)  // the optics as separate values (m18), as the FITS writes them
    {
        appendf(c, cc, "%s%s=%g", o->telFocal, "TELFOCAL");
        if (o->eyepFl > 0)
            appendf(c, cc, "%s%s=%g", o->eyepFl, "EYEPFL");
        if (o->eyepFl > 0 && o->eyepAfov > 0)
            appendf(c, cc, "%s%s=%g", o->eyepAfov, "EYEPAFOV");
        appendf(c, cc, "%s%s=%g", o->barlow, "BARLOW");
        if (o->camLens > 0)
            appendf(c, cc, "%s%s=%g", o->camLens, "CAMLENS");
        std::snprintf(c + std::strlen(c), cc - std::strlen(c), " CAMPOS=%s", o->camPos);
    }
    if (const SkyCards *sky = h.sky && h.sky->has ? h.sky : nullptr)
    {
        if (std::isfinite(sky->sqm))
            appendf(c, cc, "%s%s=%.2f", sky->sqm, "SKYMAG");
        if (std::isfinite(sky->zp))
            appendf(c, cc, "%s%s=%.2f", sky->zp, "SKYZP");
        if (sky->nStars > 0)
            appendf(c, cc, "%s%s=%g", sky->nStars, "SKYNSTAR");
        if (std::isfinite(sky->rms))
            appendf(c, cc, "%s%s=%.2f", sky->rms, "SKYRMS");
        if (sky->alt != kSkyAltNone)
            appendf(c, cc, "%s%s=%g", sky->alt, "SKYALT");
        if (sky->altBand != kSkyAltNone)
            appendf(c, cc, "%s%s=%g", sky->altBand, "SKYALTB");
        std::snprintf(c + std::strlen(c), cc - std::strlen(c), " SKYFLAG=%s", sky->flags);
        if (sky->err[0])
            std::snprintf(c + std::strlen(c), cc - std::strlen(c), " SKYERR=%s", sky->err);
        std::snprintf(c + std::strlen(c), cc - std::strlen(c), " SKYMETH=%s", kSkyMethod);
    }
    if (h.benchVer && *h.benchVer)
        std::snprintf(c + std::strlen(c), cc - std::strlen(c), " BENCHVER=%s", h.benchVer);
    for (char *p = c; *p; ++p)
        if (*p < 0x20 || *p > 0x7E)
            *p = '?';
    const size_t commentLen = 8 + std::strlen(c);

    Ifd<512> ifd0, gps;
    Ifd<768> exif;  // the UserComment's 520 bytes and the other values
    ifd0.ascii(0x010E, descr);                                        // ImageDescription
    ifd0.ascii(0x010F, o && o->telescope[0] ? o->telescope : "OAFE");  // Make: the telescope
    ifd0.ascii(0x0110, o && o->note[0] ? o->note : (h.instrument ? h.instrument : "OAFE OV5640"));  // Model: the optics
    ifd0.u16(0x0112, 1);                                              // Orientation: top-left
    const uint32_t res[2] = {72, 1};
    ifd0.rationals(0x011A, res, 1);  // XResolution
    ifd0.rationals(0x011B, res, 1);  // YResolution
    ifd0.u16(0x0128, 2);             // ResolutionUnit: inch
    ifd0.ascii(0x0131, h.software ? h.software : "OAFE Link");
    if (date[0])
        ifd0.ascii(0x0132, date);  // DateTime
    ifd0.u16(0x0213, 1);           // YCbCrPositioning: centred
    ifd0.u32(0x8769, 0);           // Exif IFD, offset set below
    const bool hasGps = h.hasLat || h.hasLon;
    if (hasGps)
        ifd0.u32(0x8825, 0);  // GPS IFD

    uint32_t nd[6];
    rational(h.exptime, h.exptime >= 1 ? 1000 : 1000000, nd);
    exif.rationals(0x829A, nd, 1);                                                // ExposureTime
    exif.u16(0x8827, static_cast<uint16_t>(100 * (h.gain < 1 ? 1 : h.gain)));     // ISOSpeedRatings
    exif.raw(0x9000, kUndef, reinterpret_cast<const uint8_t *>("0232"), 4);       // ExifVersion
    if (date[0])
    {
        exif.ascii(0x9003, date);       // DateTimeOriginal (UTC)
        exif.ascii(0x9011, "+00:00");   // OffsetTimeOriginal
    }
    const uint8_t comp[4] = {1, 2, 3, 0};
    exif.raw(0x9101, kUndef, comp, 4);  // ComponentsConfiguration: Y Cb Cr
    if (o)
    {
        rational(o->focalLen, 10, nd);
        exif.rationals(0x920A, nd, 1);  // FocalLength (effective)
    }
    exif.raw(0x9286, kUndef, reinterpret_cast<const uint8_t *>(comment), commentLen);  // UserComment
    if (std::isfinite(h.ccd))  // Temperature, C: the stack's median sensor reading (m30); never the chip's
        exif.srational(0x9400, static_cast<int32_t>(std::lround(h.ccd * 10)), 10);
    exif.raw(0xA000, kUndef, reinterpret_cast<const uint8_t *>("0100"), 4);           // FlashpixVersion
    exif.u16(0xA001, 1);                                                              // ColorSpace: sRGB
    exif.u32(0xA002, static_cast<uint32_t>(h.width));                                 // PixelXDimension
    exif.u32(0xA003, static_cast<uint32_t>(h.height));                                // PixelYDimension

    if (hasGps)
    {
        const uint8_t ver[4] = {2, 3, 0, 0};
        gps.raw(0x0000, kByte, ver, 4);  // GPSVersionID
        if (h.hasLat)
        {
            gps.ascii(0x0001, h.siteLat < 0 ? "S" : "N");
            dms(h.siteLat, nd);
            gps.rationals(0x0002, nd, 3);
        }
        if (h.hasLon)
        {
            gps.ascii(0x0003, h.siteLon < 0 ? "W" : "E");
            dms(h.siteLon, nd);
            gps.rationals(0x0004, nd, 3);
        }
    }
    if (!ifd0.ok() || !exif.ok() || !gps.ok())
        return 0;

    // Layout: APP1 marker, length, "Exif\0\0", TIFF header (II, 42, IFD0 at 8), IFD0, Exif IFD, GPS IFD.
    const size_t s0 = ifd0.size(), s1 = exif.size(), s2 = hasGps ? gps.size() : 0;
    const size_t tiffLen = 8 + s0 + s1 + s2;
    const size_t total   = 4 + 6 + tiffLen;
    if (total > cap || total - 2 > 65535)
        return 0;
    uint8_t *tiff = out + 10;
    std::memset(tiff, 0, tiffLen);
    tiff[0] = tiff[1] = 'I';
    le16(tiff + 2, 42);
    le32(tiff + 4, 8);
    ifd0.write(tiff, 8);
    exif.write(tiff, 8 + s0);
    if (hasGps)
        gps.write(tiff, 8 + s0 + s1);
    // Patch the Exif and GPS pointers in IFD0 (LONG values, inline).
    const int n0 = tiff[8] | (tiff[9] << 8);
    for (int i = 0; i < n0; ++i)
    {
        uint8_t *q         = tiff + 8 + 2 + 12 * i;
        const uint16_t tag = static_cast<uint16_t>(q[0] | (q[1] << 8));
        if (tag == 0x8769)
            le32(q + 8, static_cast<uint32_t>(8 + s0));
        else if (tag == 0x8825)
            le32(q + 8, static_cast<uint32_t>(8 + s0 + s1));
    }
    out[0] = 0xFF;
    out[1] = 0xE1;
    out[2] = static_cast<uint8_t>((total - 2) >> 8);
    out[3] = static_cast<uint8_t>(total - 2);
    std::memcpy(out + 4, "Exif\0\0", 6);
    return total;
}
}  // namespace bridge
