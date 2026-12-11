#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "core/Exif.hpp"
#include "core/Jpeg.hpp"

using bridge::exifApp1;
using bridge::FitsHeader;
using bridge::FitsOptics;

namespace
{
// A parsed IFD entry: type, count and its value bytes (inline or at the offset).
struct Entry
{
    uint16_t type;
    uint32_t count;
    std::vector<uint8_t> v;
};
using Ifd = std::map<uint16_t, Entry>;

uint32_t rd16(const uint8_t *p) { return p[0] | (p[1] << 8); }
uint32_t rd32(const uint8_t *p) { return rd16(p) | (rd16(p + 2) << 16); }

size_t typeSize(uint16_t t)
{
    switch (t)
    {
        case 1: case 2: case 7: return 1;
        case 3: return 2;
        case 4: return 4;
        case 5: return 8;
        default: return 0;
    }
}

// Reads one IFD of the TIFF at `at`, checking what a strict reader checks: inside the block, tags ascending, values
// that do not fit inline on an even offset inside the block, ASCII ending in its NUL, the next-IFD link 0.
Ifd readIfd(const std::vector<uint8_t> &tiff, uint32_t at)
{
    Ifd out;
    EXPECT_EQ(at % 2, 0u);
    EXPECT_LE(at + 2, tiff.size());
    const uint32_t n = rd16(&tiff[at]);
    EXPECT_LE(at + 2 + 12 * n + 4, tiff.size());
    int last = -1;
    for (uint32_t i = 0; i < n; ++i)
    {
        const uint8_t *q   = &tiff[at + 2 + 12 * i];
        const uint16_t tag = static_cast<uint16_t>(rd16(q));
        EXPECT_GT(static_cast<int>(tag), last) << std::hex << tag;
        last = tag;
        Entry e{static_cast<uint16_t>(rd16(q + 2)), rd32(q + 4), {}};
        const size_t len = typeSize(e.type) * e.count;
        EXPECT_GT(len, 0u) << std::hex << tag;
        if (len <= 4)
            e.v.assign(q + 8, q + 8 + len);
        else
        {
            const uint32_t off = rd32(q + 8);
            EXPECT_EQ(off % 2, 0u) << std::hex << tag;
            EXPECT_LE(off + len, tiff.size()) << std::hex << tag;
            if (off + len <= tiff.size())
                e.v.assign(tiff.begin() + off, tiff.begin() + off + len);
        }
        if (e.type == 2)
        {
            EXPECT_EQ(e.v.back(), 0) << std::hex << tag;
        }
        out[tag] = e;
    }
    EXPECT_EQ(rd32(&tiff[at + 2 + 12 * n]), 0u);
    return out;
}

std::string text(const Ifd &d, uint16_t tag)
{
    auto it = d.find(tag);
    return it == d.end() ? "<none>" : std::string(reinterpret_cast<const char *>(it->second.v.data()));
}
double rat(const Ifd &d, uint16_t tag, int i = 0)
{
    const auto &v = d.at(tag).v;
    return static_cast<double>(rd32(&v[8 * i])) / rd32(&v[8 * i + 4]);
}

struct Parsed
{
    Ifd ifd0, exif, gps;
    bool hasGps = false;
};

// The APP1 segment parsed back (marker, length, "Exif\0\0", TIFF header, the IFDs).
Parsed parse(const uint8_t *a, size_t n)
{
    Parsed p;
    EXPECT_GE(n, 18u);
    EXPECT_EQ(a[0], 0xFF);
    EXPECT_EQ(a[1], 0xE1);
    EXPECT_EQ(static_cast<size_t>((a[2] << 8) | a[3]), n - 2);
    EXPECT_EQ(std::memcmp(a + 4, "Exif\0\0", 6), 0);
    const std::vector<uint8_t> tiff(a + 10, a + n);
    EXPECT_EQ(tiff[0], 'I');
    EXPECT_EQ(tiff[1], 'I');
    EXPECT_EQ(rd16(&tiff[2]), 42u);
    p.ifd0 = readIfd(tiff, rd32(&tiff[4]));
    EXPECT_TRUE(p.ifd0.count(0x8769));
    if (p.ifd0.count(0x8769))
        p.exif = readIfd(tiff, rd32(p.ifd0.at(0x8769).v.data()));
    p.hasGps = p.ifd0.count(0x8825) > 0;
    if (p.hasGps)
        p.gps = readIfd(tiff, rd32(p.ifd0.at(0x8825).v.data()));
    return p;
}

FitsOptics optics()
{
    return FitsOptics{2016.0, 76, 2.8, 0.2865, "76/700 mm", "afocal, eyepiece 12.5 mm, 3x Barlow, camera lens 12.00 mm"};
}

FitsHeader stack(const FitsOptics *o)
{
    FitsHeader h{-32, 1280, 948, 10.0, 4, "2026-11-29T21:03:04", "M42", "GRBG", "LIGHT", 20, nullptr,
                 "OAFE Link 0.22.0", nullptr, o, 1234, "b2ispB", "notemp"};
    h.binning = 2;
    h.bias    = 67.25;
    h.objRa   = "05 35 17.3";
    h.objDec  = "-05 23 28";
    return h;
}
}  // namespace

TEST(ExifTest, FieldsFromTheFitsHeader)
{
    const FitsOptics o = optics();
    const FitsHeader h = stack(&o);
    uint8_t buf[bridge::kExifMax];
    const size_t n = exifApp1(h, buf, sizeof(buf));
    ASSERT_GT(n, 0u);
    const Parsed p = parse(buf, n);
    EXPECT_EQ(text(p.ifd0, 0x010E), "M42, stack of 20, RA 05 35 17.3 Dec -05 23 28 (J2000)");
    EXPECT_EQ(text(p.ifd0, 0x010F), "76/700 mm");
    EXPECT_EQ(text(p.ifd0, 0x0110), "afocal, eyepiece 12.5 mm, 3x Barlow, camera lens 12.00 mm");
    EXPECT_EQ(text(p.ifd0, 0x0131), "OAFE Link 0.22.0");
    EXPECT_EQ(text(p.ifd0, 0x0132), "2026:11:29 21:03:04");
    EXPECT_EQ(rd16(p.ifd0.at(0x0112).v.data()), 1u);
    EXPECT_DOUBLE_EQ(rat(p.exif, 0x829A), 10.0);
    EXPECT_EQ(rd16(p.exif.at(0x8827).v.data()), 400u);
    EXPECT_EQ(text(p.exif, 0x9003), "2026:11:29 21:03:04");
    EXPECT_EQ(text(p.exif, 0x9011), "+00:00");
    EXPECT_DOUBLE_EQ(rat(p.exif, 0x920A), 2016.0);
    EXPECT_EQ(rd32(p.exif.at(0xA002).v.data()), 1280u);
    EXPECT_EQ(rd32(p.exif.at(0xA003).v.data()), 948u);
    EXPECT_EQ(std::string(p.exif.at(0x9000).v.begin(), p.exif.at(0x9000).v.end()), "0232");
    const auto &uc = p.exif.at(0x9286).v;
    ASSERT_GT(uc.size(), 8u);
    EXPECT_EQ(std::memcmp(uc.data(), "ASCII\0\0\0", 8), 0);
    EXPECT_EQ(std::string(uc.begin() + 8, uc.end()),
              "IMAGETYP=LIGHT EXPTIME=10 GAIN=4 STACKCNT=20 APTDIA=76 FOCALLEN=2016 XPIXSZ=2.8 PIXSCALE=0.2865 "
              "XBINNING=2 OAFEBIAS=67.25 BAYERPAT=GRBG OAFEMODE=b2ispB OBJCTRA=05 35 17.3 OBJCTDEC=-05 23 28");
    // Location Off: no GPS IFD at all.
    EXPECT_FALSE(p.hasGps);
}

TEST(ExifTest, ShortExposureAndNoOptics)
{
    FitsHeader h = stack(nullptr);
    h.exptime    = 0.01;
    h.objRa = h.objDec = nullptr;
    h.object           = nullptr;
    h.dateObs          = nullptr;
    uint8_t buf[bridge::kExifMax];
    const size_t n = exifApp1(h, buf, sizeof(buf));
    ASSERT_GT(n, 0u);
    const Parsed p = parse(buf, n);
    EXPECT_DOUBLE_EQ(rat(p.exif, 0x829A), 0.01);
    EXPECT_EQ(text(p.ifd0, 0x010E), "no target, stack of 20");
    EXPECT_EQ(text(p.ifd0, 0x010F), "OAFE");
    EXPECT_EQ(text(p.ifd0, 0x0110), "OAFE OV5640");
    EXPECT_EQ(text(p.ifd0, 0x0132), "<none>");
    EXPECT_EQ(p.exif.count(0x9003), 0u);
    EXPECT_EQ(p.exif.count(0x920A), 0u);
}

TEST(ExifTest, GpsOnlyWhatTheHeaderCarries)
{
    const FitsOptics o = optics();
    FitsHeader h       = stack(&o);
    uint8_t buf[bridge::kExifMax];
    // Latitude only: no longitude tags.
    h.hasLat  = true;
    h.siteLat = -33.8569;
    Parsed p  = parse(buf, exifApp1(h, buf, sizeof(buf)));
    ASSERT_TRUE(p.hasGps);
    EXPECT_EQ(text(p.gps, 0x0001), "S");
    EXPECT_DOUBLE_EQ(rat(p.gps, 0x0002, 0), 33);
    EXPECT_DOUBLE_EQ(rat(p.gps, 0x0002, 1), 51);
    EXPECT_NEAR(rat(p.gps, 0x0002, 2), 24.84, 0.006);
    EXPECT_EQ(p.gps.count(0x0003), 0u);
    EXPECT_EQ(p.gps.count(0x0004), 0u);
    EXPECT_EQ(p.gps.at(0x0000).v, (std::vector<uint8_t>{2, 3, 0, 0}));
    // Both (whole degrees as Fuzzy gives them): W for a negative longitude.
    h.siteLat = 52;
    h.hasLon  = true;
    h.siteLon = -1;
    p         = parse(buf, exifApp1(h, buf, sizeof(buf)));
    EXPECT_EQ(text(p.gps, 0x0001), "N");
    EXPECT_EQ(text(p.gps, 0x0003), "W");
    EXPECT_DOUBLE_EQ(rat(p.gps, 0x0004, 0), 1);
    EXPECT_DOUBLE_EQ(rat(p.gps, 0x0004, 1), 0);
    EXPECT_DOUBLE_EQ(rat(p.gps, 0x0004, 2), 0);
    // Whole arcminutes as the Drive gives them (+41*01#): 41 1' 0", never 41 0' 60".
    h.siteLat = 41 + 1 / 60.0;
    p         = parse(buf, exifApp1(h, buf, sizeof(buf)));
    EXPECT_DOUBLE_EQ(rat(p.gps, 0x0002, 0), 41);
    EXPECT_DOUBLE_EQ(rat(p.gps, 0x0002, 1), 1);
    EXPECT_DOUBLE_EQ(rat(p.gps, 0x0002, 2), 0);
}

TEST(ExifTest, FullestFitsAndTextStaysAscii)
{
    FitsOptics o = optics();
    std::memset(o.telescope, 'T', sizeof(o.telescope) - 1);
    o.telescope[sizeof(o.telescope) - 1] = '\0';
    std::memset(o.note, 'N', sizeof(o.note) - 1);
    o.note[sizeof(o.note) - 1] = '\0';
    o.note[3]                  = static_cast<char>(0xC3);  // a non-ASCII byte becomes '?'
    FitsHeader h               = stack(&o);
    h.object                   = "ABCDEFGHIJKLMNOP";
    h.objRa                    = "23 59 59.9";
    h.objDec                   = "-89 59 59";
    h.stackCount               = 999;
    h.hasLat = h.hasLon = true;
    h.siteLat           = -89.999999;
    h.siteLon           = -179.999999;
    uint8_t buf[bridge::kExifMax];
    const size_t n = exifApp1(h, buf, sizeof(buf));
    ASSERT_GT(n, 0u);
    const Parsed p = parse(buf, n);
    EXPECT_EQ(text(p.ifd0, 0x0110)[3], '?');
    EXPECT_EQ(exifApp1(h, buf, n - 1), 0u);  // no room: nothing
}

// m04 t02: the stack JPEG carries the APP1 right after SOI, in place of the JFIF APP0; without one it stays JFIF.
TEST(ExifTest, JpegCarriesTheApp1)
{
    const FitsOptics o = optics();
    FitsHeader h       = stack(&o);
    h.width = h.height = 16;
    uint8_t app1[bridge::kExifMax];
    const size_t an = exifApp1(h, app1, sizeof(app1));
    ASSERT_GT(an, 0u);
    std::vector<uint8_t> img(16 * 16 * 3, 128);
    auto encode = [&](const uint8_t *a, size_t n, std::vector<uint8_t> &out) {
        uint8_t buf[100];
        bridge::JpegWriter j;
        const auto sink = [](void *ctx, const uint8_t *d, size_t k) {
            auto *v = static_cast<std::vector<uint8_t> *>(ctx);
            v->insert(v->end(), d, d + k);
            return true;
        };
        return j.begin(16, 16, 90, buf, sizeof(buf), sink, &out, true, a, n) && j.addRows(img.data(), 48, 16) &&
               j.end();
    };
    std::vector<uint8_t> withExif, plain;
    ASSERT_TRUE(encode(app1, an, withExif));
    ASSERT_TRUE(encode(nullptr, 0, plain));
    ASSERT_GT(withExif.size(), an + 4);
    EXPECT_EQ(withExif[0], 0xFF);
    EXPECT_EQ(withExif[1], 0xD8);
    EXPECT_EQ(std::memcmp(withExif.data() + 2, app1, an), 0);
    EXPECT_EQ(withExif[2 + an], 0xFF);
    EXPECT_EQ(withExif[3 + an], 0xDB);  // DQT next: no JFIF APP0 beside it
    EXPECT_EQ(plain[3], 0xE0);          // JFIF
    // The rest of the file is the same.
    EXPECT_TRUE(std::equal(withExif.begin() + 2 + an, withExif.end(), plain.begin() + 20, plain.end()));
    // A length that does not match the segment's own: refused.
    std::vector<uint8_t> bad;
    EXPECT_FALSE(encode(app1, an - 1, bad));
}
