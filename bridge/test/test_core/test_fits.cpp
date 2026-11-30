#include <gtest/gtest.h>

#include <cstring>
#include <string>

#include "core/Fits.hpp"

using bridge::FitsHeader;
using bridge::fitsDate;
using bridge::fitsHeader;
using bridge::fitsPadding;
using bridge::fitsRow16;
using bridge::fitsRowF32;
using bridge::kFitsBlock;
using bridge::kFitsCard;

namespace
{
FitsHeader frame()
{
    return FitsHeader{16, 2556, 1920, 2.0, 4, "2026-11-29T21:03:04", "M42", "BGGR", "LIGHT", 0, nullptr, "OAE bridge 0.12.0", nullptr};
}

std::string header(const FitsHeader &h)
{
    static char buf[kFitsBlock * 2];
    const size_t n = fitsHeader(h, buf, sizeof(buf));
    return std::string(buf, n);
}

// The card whose keyword is `key` ("" when there is none).
std::string card(const std::string &hdr, const char *key)
{
    for (size_t i = 0; i + kFitsCard <= hdr.size(); i += kFitsCard)
    {
        std::string k = hdr.substr(i, 8);
        k.erase(k.find_last_not_of(' ') + 1);
        if (k == key)
            return hdr.substr(i, kFitsCard);
    }
    return "";
}
}  // namespace

TEST(FitsTest, HeaderIsWholeBlocksOfCardsEndingInEnd)
{
    const std::string h = header(frame());
    ASSERT_EQ(h.size(), kFitsBlock);
    EXPECT_EQ(h.substr(0, 30), "SIMPLE  =                    T");
    EXPECT_EQ(h.substr(80, 30), "BITPIX  =                   16");
    EXPECT_EQ(h.substr(160, 30), "NAXIS   =                    2");
    EXPECT_EQ(h.substr(240, 30), "NAXIS1  =                 2556");
    EXPECT_EQ(h.substr(320, 30), "NAXIS2  =                 1920");
    const std::string end = card(h, "END");
    ASSERT_FALSE(end.empty());
    EXPECT_EQ(end, "END" + std::string(77, ' '));
    for (char c : h)  // printable ASCII only
        EXPECT_TRUE(c >= 0x20 && c <= 0x7E);
}

TEST(FitsTest, FrameKeysAndValues)
{
    const std::string h = header(frame());
    EXPECT_EQ(card(h, "BZERO").substr(0, 30), "BZERO   =               32768.");
    EXPECT_EQ(card(h, "EXPTIME").substr(0, 30), "EXPTIME =                   2.");
    EXPECT_EQ(card(h, "GAIN").substr(0, 30), "GAIN    =                    4");
    EXPECT_EQ(card(h, "DATE-OBS").substr(0, 31), "DATE-OBS= '2026-11-29T21:03:04'");
    EXPECT_EQ(card(h, "OBJECT").substr(0, 20), "OBJECT  = 'M42     '");
    EXPECT_EQ(card(h, "BAYERPAT").substr(0, 20), "BAYERPAT= 'BGGR    '");
    EXPECT_EQ(card(h, "XBAYROFF").substr(0, 30), "XBAYROFF=                    0");
    EXPECT_EQ(card(h, "YBAYROFF").substr(0, 30), "YBAYROFF=                    0");
    EXPECT_EQ(card(h, "IMAGETYP").substr(0, 20), "IMAGETYP= 'LIGHT   '");
    EXPECT_EQ(card(h, "INSTRUME").substr(0, 22), "INSTRUME= 'OAE OV5640'");
    EXPECT_EQ(card(h, "SWCREATE").substr(0, 29), "SWCREATE= 'OAE bridge 0.12.0'");
    EXPECT_EQ(card(h, "STACKCNT"), "");
}

TEST(FitsTest, StackHeaderIsFloatWithCount)
{
    FitsHeader s = frame();
    s.bitpix     = -32;
    s.stackCount = 20;
    s.dateObs    = nullptr;
    s.object     = "";
    const std::string h = header(s);
    EXPECT_EQ(card(h, "BITPIX").substr(0, 30), "BITPIX  =                  -32");
    EXPECT_EQ(card(h, "STACKCNT").substr(0, 30), "STACKCNT=                   20");
    EXPECT_EQ(card(h, "BZERO"), "");
    EXPECT_EQ(card(h, "DATAMAX").substr(0, 30), "DATAMAX =                   1.");
    EXPECT_EQ(card(h, "DATE-OBS"), "");
    EXPECT_EQ(card(h, "OBJECT"), "");
}

TEST(FitsTest, ShortExposureKeepsADecimalPoint)
{
    FitsHeader f = frame();
    f.exptime    = 0.5;
    EXPECT_EQ(card(header(f), "EXPTIME").substr(0, 30), "EXPTIME =                  0.5");
    f.exptime = 0.0099953;
    EXPECT_EQ(card(header(f), "EXPTIME").substr(0, 30), "EXPTIME =            0.0099953");
}

TEST(FitsTest, RefusesBadInput)
{
    char buf[kFitsBlock];
    FitsHeader f = frame();
    f.bitpix     = 8;
    EXPECT_EQ(fitsHeader(f, buf, sizeof(buf)), 0u);
    f = frame();
    f.object = "M'42";  // a quote would end the string early
    EXPECT_EQ(fitsHeader(f, buf, sizeof(buf)), 0u);
    f = frame();
    EXPECT_EQ(fitsHeader(f, buf, kFitsBlock - 1), 0u);  // no room for the padded block
    f.width = 0;
    EXPECT_EQ(fitsHeader(f, buf, sizeof(buf)), 0u);
}

TEST(FitsTest, Padding)
{
    EXPECT_EQ(fitsPadding(0), 0u);
    EXPECT_EQ(fitsPadding(1), kFitsBlock - 1);
    EXPECT_EQ(fitsPadding(kFitsBlock), 0u);
    EXPECT_EQ(fitsPadding(2556u * 1920 * 2) + 2556u * 1920 * 2, ((2556u * 1920 * 2 + kFitsBlock - 1) / kFitsBlock) * kFitsBlock);
}

TEST(FitsTest, Row16IsLeftJustifiedBigEndianWithBzero)
{
    const uint8_t adu[] = {0, 1, 128, 255};
    uint8_t out[8];
    fitsRow16(adu, 4, out);
    // stored = (adu << 8) - 32768; physical = stored + 32768 = adu << 8
    const uint8_t want[] = {0x80, 0x00, 0x81, 0x00, 0x00, 0x00, 0x7F, 0x00};
    EXPECT_EQ(std::memcmp(out, want, 8), 0);
    for (int i = 0; i < 4; ++i)
    {
        const int16_t stored = static_cast<int16_t>((out[2 * i] << 8) | out[2 * i + 1]);
        EXPECT_EQ(stored + 32768, adu[i] << 8);
    }
}

TEST(FitsTest, RowF32IsBigEndianIeee)
{
    const float v[] = {1.0f, -2.5f};
    uint8_t out[8];
    fitsRowF32(v, 2, out);
    const uint8_t want[] = {0x3F, 0x80, 0x00, 0x00, 0xC0, 0x20, 0x00, 0x00};
    EXPECT_EQ(std::memcmp(out, want, 8), 0);
}

TEST(FitsTest, DateFromPhoneTime)
{
    char out[24];
    ASSERT_TRUE(fitsDate("20261129T210304Z", out, sizeof(out)));
    EXPECT_STREQ(out, "2026-11-29T21:03:04");
    EXPECT_FALSE(fitsDate("20261129T210304", out, sizeof(out)));
    EXPECT_FALSE(fitsDate("2026112xT210304Z", out, sizeof(out)));
    EXPECT_FALSE(fitsDate("20261129-210304Z", out, sizeof(out)));
    EXPECT_FALSE(fitsDate(nullptr, out, sizeof(out)));
    EXPECT_FALSE(fitsDate("20261129T210304Z", out, 19));
}

TEST(FitsTest, CardReadsBackValues)
{
    using bridge::fitsCard;
    const std::string h = header(frame());
    char v[72];
    ASSERT_TRUE(fitsCard(h.data(), h.size(), "EXPTIME", v, sizeof(v)));
    EXPECT_STREQ(v, "2.");
    ASSERT_TRUE(fitsCard(h.data(), h.size(), "GAIN", v, sizeof(v)));
    EXPECT_STREQ(v, "4");
    ASSERT_TRUE(fitsCard(h.data(), h.size(), "OBJECT", v, sizeof(v)));
    EXPECT_STREQ(v, "M42");
    ASSERT_TRUE(fitsCard(h.data(), h.size(), "DATE-OBS", v, sizeof(v)));
    EXPECT_STREQ(v, "2026-11-29T21:03:04");
    EXPECT_FALSE(fitsCard(h.data(), h.size(), "STACKCNT", v, sizeof(v)));
    EXPECT_FALSE(fitsCard(h.data(), h.size(), "EXPTIM", v, sizeof(v)));  // a prefix is not the key
    EXPECT_FALSE(fitsCard(h.data(), h.size(), "OBJECT", v, 3));
}
