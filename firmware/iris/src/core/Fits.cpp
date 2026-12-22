#include "core/Fits.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace iris
{
namespace
{
struct Cards
{
    char *out;
    size_t cap;
    size_t n  = 0;
    bool ok   = true;

    // One 80-char card from `text` (cut at 80, space-padded).
    void raw(const char *text)
    {
        if (n + kFitsCard > cap)
        {
            ok = false;
            return;
        }
        const size_t len = std::strlen(text);
        std::memset(out + n, ' ', kFitsCard);
        std::memcpy(out + n, text, len < kFitsCard ? len : kFitsCard);
        n += kFitsCard;
    }
    // Fixed format: the value right-justified in columns 11-30.
    void value(const char *key, const char *v, const char *comment)
    {
        char card[96];
        std::snprintf(card, sizeof(card), "%-8.8s= %20s / %s", key, v, comment ? comment : "");
        raw(card);
    }
    void integer(const char *key, long v, const char *comment)
    {
        char s[24];
        std::snprintf(s, sizeof(s), "%ld", v);
        value(key, s, comment);
    }
    void real(const char *key, double v, const char *comment)
    {
        char s[24];
        std::snprintf(s, sizeof(s), "%.6G", v);
        if (!std::strpbrk(s, ".E"))  // a FITS real needs a decimal point
            std::strcat(s, ".");
        value(key, s, comment);
    }
    // A string value: quoted from column 11, at least 8 chars inside the quotes, cut at 68.
    void text(const char *key, const char *v, const char *comment)
    {
        for (const char *p = v; *p; ++p)
            if (*p == '\'' || *p < 0x20 || *p > 0x7E)
                ok = false;
        char card[128];
        std::snprintf(card, sizeof(card), "%-8.8s= '%-8.68s' / %s", key, v, comment ? comment : "");
        raw(card);
    }
};
}  // namespace

// Card budget: one 2880-byte block = 36 cards, END included (a master's and a frame's header; a light stack's is one or two blocks, read through fitsHeaderBytes). Fullest
// 16-bit frame (date, object, pointing, site, CFA, VTS, binning, mode, temp, CCD-TEMP, die, k, optics): 36 cards, END
// the last (a frame never has OACBIAS: its card went to CCD-TEMP). Fullest float stack (the same with STACKCNT and the two processing
// HISTORY cards of core/Session sessionStackHistory, without BZERO/DATAMAX or OACK): END is card 36 without CCD-TEMP; a stack's
// median CCD-TEMP (m30) is card 37 and makes the header two blocks, which every stack reader finds through fitsHeaderBytes
// (the light stacks with the separate optics or the sky already are two). A master (no pointing, site or optics) has 1 HISTORY
// and room for it in one block. A new card in the first block needs a card taken out first
// (FitsTest.FullestHeaderFitsOneBlock counts them). m18: the separate optics (TELFOCAL..CAMPOS) and the sky cards come
// after the optics cards and make the header two blocks (light frames and stacks; FitsTest.FullestTwoBlockHeader counts
// them): the cards before them stay in block 1 (BAYERPAT and OACMODE among them: hw/BayerFix reads only it), the ones
// after (INSTRUME, SWCREATE, the HISTORY cards) can move to block 2. Masters keep one block (the master readers).
size_t fitsHeader(const FitsHeader &h, char *out, size_t cap)
{
    if ((h.bitpix != 16 && h.bitpix != -32) || h.width <= 0 || h.height <= 0 || h.exptime < 0 || out == nullptr)
        return 0;
    Cards c{out, cap};
    c.value("SIMPLE", "T", "FITS standard");
    c.integer("BITPIX", h.bitpix, h.bitpix == 16 ? "16-bit integers" : "32-bit floats");
    c.integer("NAXIS", 2, "2D image");
    c.integer("NAXIS1", h.width, "width");
    c.integer("NAXIS2", h.height, "height");
    if (h.bitpix == 16)
    {
        // BSCALE 1 is the FITS default and DATAMIN 0 says nothing: both left out (room for the pointing and site, budget)
        c.real("BZERO", 32768, "unsigned 16-bit");
        c.integer("DATAMAX", 65280, "8-bit sensor ADU << 8");
    }
    else
    {
        // no DATAMIN/DATAMAX on the float stack and master: values 0..1 by Siril's convention (room, see the budget)
    }
    c.real("EXPTIME", h.exptime, h.stackCount > 0 ? "s, one frame" : "s");  // no EXPOSURE: it repeated EXPTIME
    c.integer("GAIN", h.gain, "sensor gain multiplier (x1..x8)");
    if (h.dateObs && *h.dateObs)
        c.text("DATE-OBS", h.dateObs, "UTC, start (phone time)");
    if (h.object && *h.object)
        c.text("OBJECT", h.object, "");
    else if (!h.imageType || std::strcmp(h.imageType, "LIGHT") == 0)
        c.text("OBJECT", "FIELD", "no target");  // m26: a light never lacks the card; readers take FIELD as no target
    if (h.objRa && *h.objRa && h.objDec && *h.objDec)
    {
        c.text("OBJCTRA", h.objRa, "mount RA at the start, J2000");
        c.text("OBJCTDEC", h.objDec, "mount Dec at the start, J2000");
    }
    if (h.hasLat)
        c.real("SITELAT", h.siteLat, "deg north, by the location setting");
    if (h.hasLon)
        c.real("SITELONG", h.siteLon, "deg east, by the location setting");
    if (h.bayer && *h.bayer)
    {
        c.text("BAYERPAT", h.bayer, "CFA pattern, top-left first");  // XBAYROFF/YBAYROFF 0 by default: left out (room)
        c.text("ROWORDER", "TOP-DOWN", "");
    }
    c.text("IMAGETYP", h.imageType ? h.imageType : "LIGHT", "");
    if (h.vts > 0)
        c.integer("OACVTS", h.vts, "frame length, lines");
    if (h.binning > 1)
    {
        c.integer("XBINNING", h.binning, "sensor binning");
        c.integer("YBINNING", h.binning, "");
    }
    if (h.mode && *h.mode)
        c.text("OACMODE", h.mode, "register set, binning");
    if (h.temp && *h.temp)
        c.text("OACTEMP", h.temp, "sensor temperature key, 5 C steps");
    if (h.bias >= 0)
        c.real("OACBIAS", h.bias, "ADU, bias level");
    if (std::isfinite(h.ccd))
    {
        char v[24];
        std::snprintf(v, sizeof(v), "%.1f", h.ccd);
        c.value("CCD-TEMP", v, "C, camera sensor (NTC)");
    }
    if (h.die >= 0)
        c.real("OACDIE", h.die, "C, ESP32 die (information)");
    if (h.k >= 0)
        c.real("OACK", h.k, "dark scale to the master (k fit)");
    if (h.stackCount > 0)
        c.integer("STACKCNT", h.stackCount, "frames in the mean");
    const FitsOptics *o = h.optics;
    if (o && o->focalLen > 0)
    {
        c.text("TELESCOP", o->telescope, "aperture/focal length (mm), type");
        if (o->aperture > 0)  // a finder preset without an aperture set
            c.real("APTDIA", o->aperture, "mm, aperture");
        c.real("FOCALLEN", o->focalLen, "mm, effective (eyepiece, Barlow, lens)");
        c.real("XPIXSZ", o->pixelUm, "um");
        c.real("YPIXSZ", o->pixelUm, "um");
        c.real("PIXSCALE", o->scale, "arcsec/px");
        if (o->note[0])
        {
            char card[96];
            std::snprintf(card, sizeof(card), "COMMENT optics: %.63s", o->note);
            for (const char *p = o->note; *p; ++p)
                if (*p < 0x20 || *p > 0x7E)
                    c.ok = false;
            c.raw(card);
        }
        if (o->telFocal > 0)  // the optics as separate values (m18)
        {
            c.real("TELFOCAL", o->telFocal, "mm, telescope or finder focal length");
            c.real("EYEPFL", o->eyepFl, "mm, eyepiece (0 none)");
            if (o->eyepFl > 0 && o->eyepAfov > 0)
                c.real("EYEPAFOV", o->eyepAfov, "deg, eyepiece apparent field");
            c.real("BARLOW", o->barlow, "Barlow factor (1 none, <1 reducer)");
            c.real("CAMLENS", o->camLens, "mm, camera lens (0 none)");
            c.text("CAMPOS", o->camPos, "camera at eyepiece, finder or prime");
        }
    }
    const SkyCards *sky = h.sky && h.sky->has ? h.sky : nullptr;
    if (sky)
    {
        auto fixed2 = [&](const char *key, float v, const char *comment) {
            char s[24];
            std::snprintf(s, sizeof(s), "%.2f", static_cast<double>(v));
            c.value(key, s, comment);
        };
        if (std::isfinite(sky->sqm))
            fixed2("SKYMAG", sky->sqm, "mag/arcsec2, sky brightness");
        if (std::isfinite(sky->zp))
            fixed2("SKYZP", sky->zp, "mag at 1 ADU/s, zero point");
        if (sky->nStars > 0)
            c.integer("SKYNSTAR", sky->nStars, "stars in the zero point");
        if (std::isfinite(sky->rms))
            fixed2("SKYRMS", sky->rms, "mag, spread over the stars");
        if (sky->alt != kSkyAltNone)
            c.integer("SKYALT", sky->alt, "deg, altitude of the measurement");
        if (sky->altBand != kSkyAltNone)
            c.integer("SKYALTB", sky->altBand, "deg, 10-degree altitude band, lower edge");
        c.text("SKYFLAG", sky->flags, "moon, twilight, floor (lower bound)");
        if (sky->err[0])
            c.text("SKYERR", sky->err, "why no sky value");
        c.text("SKYMETH", kSkyMethod, "sky method and version");
    }
    if (h.benchVer && *h.benchVer)
        c.text("BENCHVER", h.benchVer, "sky test method and version");
    c.text("INSTRUME", h.instrument ? h.instrument : "OAC OV5640", "");
    c.text("SWCREATE", h.software ? h.software : "OAC Iris", "");
    for (const char *p = h.history; p && *p;)
    {
        const char *e = std::strchr(p, '\n');
        const int len = static_cast<int>(e ? e - p : std::strlen(p));
        char card[96];
        std::snprintf(card, sizeof(card), "HISTORY %.*s", len < 72 ? len : 72, p);
        c.raw(card);
        p += len + (e ? 1 : 0);
    }
    // The separate optics or the sky: at least two blocks, blank cards before END, so the HISTORY rewrite keeps the size.
    // A light stack with optics and CCD-TEMP (m30) also takes two: its cards may pass 36 once the HISTORY is added. A master has no optics: one block.
    const bool stackTemp = h.bitpix == -32 && std::isfinite(h.ccd) && o && o->focalLen > 0;
    if ((o && o->focalLen > 0 && o->telFocal > 0) || sky || (h.benchVer && *h.benchVer) || stackTemp)
        while (c.ok && c.n < kFitsBlock)
            c.raw("");
    c.raw("END");
    if (!c.ok)
        return 0;
    const size_t total = c.n + fitsPadding(c.n);
    if (total > cap)
        return 0;
    std::memset(out + c.n, ' ', total - c.n);
    return total;
}

size_t fitsPadding(size_t dataBytes)
{
    return (kFitsBlock - dataBytes % kFitsBlock) % kFitsBlock;
}

void fitsRow16(const uint8_t *adu, size_t n, uint8_t *out)
{
    for (size_t i = 0; i < n; ++i)
    {
        // (adu << 8) - 32768 as a big-endian int16: high byte adu ^ 0x80, low byte 0.
        out[2 * i]     = static_cast<uint8_t>(adu[i] ^ 0x80);
        out[2 * i + 1] = 0;
    }
}

void fitsRowF32(const float *v, size_t n, uint8_t *out)
{
    for (size_t i = 0; i < n; ++i)
    {
        uint32_t b;
        std::memcpy(&b, &v[i], 4);
        out[4 * i]     = static_cast<uint8_t>(b >> 24);
        out[4 * i + 1] = static_cast<uint8_t>(b >> 16);
        out[4 * i + 2] = static_cast<uint8_t>(b >> 8);
        out[4 * i + 3] = static_cast<uint8_t>(b);
    }
}

size_t fitsHeaderBytes(const char *hdr, size_t n)
{
    for (size_t i = 0; i + kFitsCard <= n; i += kFitsCard)
        if (std::strncmp(hdr + i, "END     ", 8) == 0)
            return (i / kFitsBlock + 1) * kFitsBlock;
    return 0;
}

bool fitsHasEnd(const char *hdr, size_t n) { return fitsHeaderBytes(hdr, n) > 0; }

bool fitsCard(const char *hdr, size_t n, const char *key, char *out, size_t cap)
{
    const size_t klen = std::strlen(key);
    if (klen == 0 || klen > 8 || cap == 0)
        return false;
    for (size_t i = 0; i + kFitsCard <= n; i += kFitsCard)
    {
        const char *c = hdr + i;
        if (std::strncmp(c, "END     ", 8) == 0)
            return false;
        if (std::strncmp(c, key, klen) != 0 || (klen < 8 && c[klen] != ' ') || c[8] != '=')
            continue;
        const char *v   = c + 10;
        const char *end = c + kFitsCard;
        while (v < end && *v == ' ')
            ++v;
        const char *stop;
        if (v < end && *v == '\'')
        {
            ++v;
            stop = static_cast<const char *>(std::memchr(v, '\'', static_cast<size_t>(end - v)));
            if (stop == nullptr)
                return false;
            while (stop > v && stop[-1] == ' ')
                --stop;
        }
        else
        {
            stop = v;
            while (stop < end && *stop != ' ' && *stop != '/')
                ++stop;
        }
        const size_t len = static_cast<size_t>(stop - v);
        if (len >= cap)
            return false;
        std::memcpy(out, v, len);
        out[len] = '\0';
        return true;
    }
    return false;
}

bool fitsComment(const char *hdr, size_t n, const char *prefix, char *out, size_t cap)
{
    const size_t plen = std::strlen(prefix);
    if (cap == 0 || plen > kFitsCard - 8)
        return false;
    for (size_t i = 0; i + kFitsCard <= n; i += kFitsCard)
    {
        const char *c = hdr + i;
        if (std::strncmp(c, "END     ", 8) == 0)
            return false;
        if (std::strncmp(c, "COMMENT ", 8) != 0 || std::strncmp(c + 8, prefix, plen) != 0)
            continue;
        const char *v   = c + 8 + plen;
        const char *end = c + kFitsCard;
        while (end > v && end[-1] == ' ')
            --end;
        const size_t len = static_cast<size_t>(end - v);
        if (len >= cap)
            return false;
        std::memcpy(out, v, len);
        out[len] = '\0';
        return true;
    }
    return false;
}

long fitsBayerFix(char *hdr, size_t n)
{
    n = n < kFitsBlock ? n : kFitsBlock;
    char mode[16], w[16], h[16], bayer[16];
    const bool binned = (fitsCard(hdr, n, "OACMODE", mode, sizeof(mode)) && std::strcmp(mode, "b2ispB") == 0) ||
                        (fitsCard(hdr, n, "NAXIS1", w, sizeof(w)) && fitsCard(hdr, n, "NAXIS2", h, sizeof(h)) &&
                         std::strcmp(w, "1280") == 0 && std::strcmp(h, "948") == 0);
    if (!binned || !fitsCard(hdr, n, "BAYERPAT", bayer, sizeof(bayer)) || std::strcmp(bayer, "BGGR") != 0)
        return -1;
    for (size_t i = 0; i + kFitsCard <= n; i += kFitsCard)  // fitsCard found it: the first BAYERPAT card before END
        if (std::strncmp(hdr + i, "BAYERPAT=", 9) == 0)
        {
            char *q = static_cast<char *>(std::memchr(hdr + i + 10, '\'', kFitsCard - 10 - 5));  // quote + 4 chars inside the card
            if (q == nullptr || std::strncmp(q + 1, "BGGR", 4) != 0)
                return -1;
            std::memcpy(q + 1, "GRBG", 4);
            return static_cast<long>(q + 1 - hdr);
        }
    return -1;
}

bool fitsDate(const char *t, char *out, size_t cap)
{
    // YYYYMMDDTHHMMSSZ
    if (t == nullptr || std::strlen(t) != 16 || t[8] != 'T' || t[15] != 'Z')
        return false;
    for (int i = 0; i < 15; ++i)
        if (i != 8 && (t[i] < '0' || t[i] > '9'))
            return false;
    const int n = std::snprintf(out, cap, "%.4s-%.2s-%.2sT%.2s:%.2s:%.2s", t, t + 4, t + 6, t + 9, t + 11, t + 13);
    return n == 19 && static_cast<size_t>(n) < cap;
}
}  // namespace iris
