#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "core/Fits.hpp"
#include "core/Optics.hpp"
#include "core/Session.hpp"

using iris::FitsHeader;
using iris::fitsDate;
using iris::fitsHeader;
using iris::fitsPadding;
using iris::fitsRow16;
using iris::fitsRowF32;
using iris::kFitsBlock;
using iris::kFitsCard;

namespace
{
FitsHeader frame()
{
    return FitsHeader{16, 2556, 1920, 2.0, 4, "2026-11-29T21:03:04", "M42", "BGGR", "LIGHT", 0, nullptr, "OAC Iris 0.12.0", nullptr, nullptr, 0};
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
    EXPECT_EQ(card(h, "XBAYROFF"), "");  // 0 is every reader's default: left out to keep one block
    EXPECT_EQ(card(h, "YBAYROFF"), "");
    EXPECT_EQ(card(h, "IMAGETYP").substr(0, 20), "IMAGETYP= 'LIGHT   '");
    EXPECT_EQ(card(h, "INSTRUME").substr(0, 22), "INSTRUME= 'OAC OV5640'");
    EXPECT_EQ(card(h, "SWCREATE").substr(0, 27), "SWCREATE= 'OAC Iris 0.12.0'");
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
    EXPECT_EQ(card(h, "DATAMIN"), "");  // left out on floats (0..1 by convention): header room
    EXPECT_EQ(card(h, "DATAMAX"), "");
    EXPECT_EQ(card(h, "EXPOSURE"), "");  // EXPTIME only
    EXPECT_EQ(card(h, "DATE-OBS"), "");
    EXPECT_EQ(card(h, "OBJECT").substr(0, 20), "OBJECT  = 'FIELD   '");  // a light with no target (m26)
    s.object    = nullptr;
    EXPECT_EQ(card(header(s), "OBJECT").substr(0, 20), "OBJECT  = 'FIELD   '");
    s.imageType = "DARK";  // a dark never carries it
    EXPECT_EQ(card(header(s), "OBJECT"), "");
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
    using iris::fitsCard;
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

// Every FITS with a CFA (frames, stacks, masters) says its row order, so GIMP does not show it upside down (Siril
// and ASTAP read ROWORDER too).
TEST(FitsTest, RowOrderWithEveryBayerPattern)
{
    using iris::fitsCard;
    FitsHeader stack = frame();
    stack.bitpix     = -32;
    stack.stackCount = 20;
    stack.bayer      = "GRBG";
    char v[72];
    for (const FitsHeader &h : {frame(), stack})
    {
        const std::string s = header(h);
        ASSERT_TRUE(fitsCard(s.data(), s.size(), "ROWORDER", v, sizeof(v)));
        EXPECT_STREQ(v, "TOP-DOWN");
    }
    FitsHeader mono = frame();
    mono.bayer      = nullptr;
    const std::string m = header(mono);
    EXPECT_FALSE(fitsCard(m.data(), m.size(), "ROWORDER", v, sizeof(v)));
}

TEST(FitsTest, OpticsCardsAndComment)
{
    iris::FitsOptics o{201.6, 76, 1.4, 1.432, "76/700 mm", "afocal, eyepiece 12.5 mm, no Barlow, camera lens 3.60 mm"};
    FitsHeader f = frame();
    f.optics     = &o;
    const std::string h = header(f);
    EXPECT_EQ(card(h, "FOCALLEN").substr(0, 30), "FOCALLEN=                201.6");
    EXPECT_EQ(card(h, "XPIXSZ").substr(0, 30), "XPIXSZ  =                  1.4");
    EXPECT_EQ(card(h, "YPIXSZ").substr(0, 30), "YPIXSZ  =                  1.4");
    EXPECT_EQ(card(h, "PIXSCALE").substr(0, 30), "PIXSCALE=                1.432");
    EXPECT_EQ(card(h, "APTDIA").substr(0, 30), "APTDIA  =                  76.");
    EXPECT_EQ(card(h, "TELESCOP").substr(0, 21), "TELESCOP= '76/700 mm'");
    char v[80];
    ASSERT_TRUE(iris::fitsComment(h.data(), h.size(), "optics: ", v, sizeof(v)));
    EXPECT_STREQ(v, o.note);
    ASSERT_TRUE(iris::fitsCard(h.data(), h.size(), "FOCALLEN", v, sizeof(v)));
    EXPECT_STREQ(v, "201.6");
    f.optics = nullptr;
    EXPECT_EQ(card(header(f), "FOCALLEN"), "");
    EXPECT_FALSE(iris::fitsComment(header(f).data(), header(f).size(), "optics: ", v, sizeof(v)));
}

// The telescope type lengthens the TELESCOP value only: the longest one still fits its card and the header keeps its size.
TEST(FitsTest, TelescopeValueWithItsTypeFitsTheCard)
{
    iris::FitsOptics o{201.6, 76, 1.4, 1.432, "76/700 mm", "afocal"};
    FitsHeader f = frame();
    f.optics     = &o;
    const size_t size = header(f).size();
    std::snprintf(o.telescope, sizeof(o.telescope), "%g/%g mm %s", 500.5f, 5000.5f, "catadioptric");
    const std::string h = header(f);
    EXPECT_EQ(h.size(), size);
    EXPECT_EQ(card(h, "TELESCOP").substr(0, 41), "TELESCOP= '500.5/5000.5 mm catadioptric' ");
    char v[80];
    ASSERT_TRUE(iris::fitsCard(h.data(), h.size(), "TELESCOP", v, sizeof(v)));
    EXPECT_STREQ(v, o.telescope);
}

TEST(FitsTest, OacVtsCardOnlyWhenSet)
{
    FitsHeader f = frame();
    EXPECT_EQ(card(header(f), "OACVTS"), "");
    f.vts = 32767;
    EXPECT_EQ(card(header(f), "OACVTS").substr(0, 30), "OACVTS  =                32767");
}

TEST(FitsTest, HasEndOnlyForACompleteHeader)
{
    static char buf[kFitsBlock];
    const size_t n = fitsHeader(frame(), buf, sizeof(buf));
    ASSERT_EQ(n, kFitsBlock);
    EXPECT_TRUE(iris::fitsHasEnd(buf, n));
    EXPECT_FALSE(iris::fitsHasEnd(buf, 5 * kFitsCard));  // cut before END
    char junk[kFitsBlock];
    std::memset(junk, 'x', sizeof(junk));
    EXPECT_FALSE(iris::fitsHasEnd(junk, sizeof(junk)));
    EXPECT_FALSE(iris::fitsHasEnd(buf, 0));
}

TEST(FitsTest, ModeTempBiasDieCardsOnlyWhenSet)
{
    FitsHeader f = frame();
    for (const char *k : {"OACMODE", "OACTEMP", "OACBIAS", "OACDIE"})
        EXPECT_EQ(card(header(f), k), "") << k;  // bias -1 and die -1 are "not set"
    f.mode = "b2ispB";
    f.temp = "notemp";
    f.bias = 0;  // a bias of 0 ADU is a real value
    f.die  = 58.5;
    const std::string h = header(f);
    EXPECT_EQ(card(h, "OACMODE").substr(0, 20), "OACMODE = 'b2ispB  '");
    EXPECT_EQ(card(h, "OACTEMP").substr(0, 20), "OACTEMP = 'notemp  '");
    EXPECT_EQ(card(h, "OACBIAS").substr(0, 30), "OACBIAS =                   0.");
    EXPECT_EQ(card(h, "OACDIE").substr(0, 30), "OACDIE  =                 58.5");
    char v[24];
    EXPECT_TRUE(iris::fitsCard(h.data(), h.size(), "OACTEMP", v, sizeof(v)));
    EXPECT_STREQ(v, "notemp");
}

// m14 t03: a frame's camera sensor temperature, the standard CCD-TEMP card, one decimal, below 0 C too; none without a
// reading (NaN).
TEST(FitsTest, CcdTempCardOnAFrameWithAReading)
{
    FitsHeader f = frame();
    EXPECT_EQ(card(header(f), "CCD-TEMP"), "");  // no reading
    f.ccd = -12.34;
    EXPECT_EQ(card(header(f), "CCD-TEMP").substr(0, 30), "CCD-TEMP=                -12.3");
    f.ccd = 7;
    EXPECT_EQ(card(header(f), "CCD-TEMP").substr(0, 30), "CCD-TEMP=                  7.0");
    char v[16];
    const std::string h = header(f);
    ASSERT_TRUE(iris::fitsCard(h.data(), h.size(), "CCD-TEMP", v, sizeof(v)));
    EXPECT_STREQ(v, "7.0");
}

TEST(FitsTest, BinningAndModeCardsOnlyWhenSet)
{
    FitsHeader f = frame();
    f.binning    = 1;
    const std::string plain = header(f);
    EXPECT_EQ(card(plain, "XBINNING"), "");
    EXPECT_EQ(card(plain, "YBINNING"), "");
    EXPECT_EQ(card(plain, "OACMODE"), "");
    f.binning = 2;
    f.mode    = "b2ispB";
    const std::string h = header(f);
    EXPECT_EQ(card(h, "XBINNING").substr(0, 30), "XBINNING=                    2");
    EXPECT_EQ(card(h, "YBINNING").substr(0, 30), "YBINNING=                    2");
    EXPECT_EQ(card(h, "OACMODE").substr(0, 20), "OACMODE = 'b2ispB  '");
    char v[16];
    ASSERT_TRUE(iris::fitsCard(h.data(), h.size(), "OACMODE", v, sizeof(v)));
    EXPECT_STREQ(v, "b2ispB");
}

TEST(FitsTest, FullestHeaderFitsOneBlock)
{
    // Every optional card at once (a stack with date, object, pointing, site, CFA, history and optics) must stay in one
    // 2880-byte block: hw/Session writes the header from a one-block buffer and fails the file when it does not fit.
    iris::FitsOptics o{2016.0, 76, 1.4, 0.1432, "500/5000 mm",
                         "afocal, eyepiece 12.5 mm, reducer 0.333x, camera lens 99.99 mm"};
    FitsHeader f = frame();
    f.bitpix     = -32;
    f.stackCount = 999;
    // The stack's HISTORY at its widest: the two processing cards (core/Session sessionStackHistory; the JPEG's white
    // balance went to the session text in m04 to make room for the pointing and the site).
    char hist[3 * 80];
    const iris::StackHistory sh{false, "12.345s_x8_b2ispB_notemp.fits", 255.0, 5.0f, 5.0f, 5.0f, 12135,
                                  iris::StackComb::Clip, 100.0, 1213440, 1213440};
    ASSERT_TRUE(iris::sessionStackHistory(sh, hist, sizeof(hist)));
    f.history    = hist;
    f.optics     = &o;
    f.vts        = 32767;
    f.mode       = "b2ispB";
    f.temp       = "notemp";
    f.bias       = 16.25;
    f.die        = 58.5;
    f.binning    = 2;
    f.objRa      = "23 59 59.9";
    f.objDec     = "-89 59 59";
    f.hasLat = f.hasLon = true;
    f.siteLat           = -89.999999;
    f.siteLon           = -179.999999;
    char buf[kFitsBlock];
    FitsHeader frame16 = f;  // a binned frame: the 16-bit cards (BZERO, DATAMAX), no count or history
    frame16.bitpix     = 16;
    frame16.stackCount = 0;
    frame16.history    = nullptr;
    frame16.k          = 0.9871;
    frame16.bias       = -1;     // a frame never carries OACBIAS: its card is CCD-TEMP's
    frame16.ccd        = -22.96; // the widest reading
    // The budget at the header writer: END is card 36 of both, nothing free.
    auto endCard = [&]() { return std::string(buf, kFitsBlock).find("END" + std::string(77, ' ')) / kFitsCard + 1; };
    ASSERT_EQ(fitsHeader(frame16, buf, sizeof(buf)), kFitsBlock);
    EXPECT_EQ(endCard(), 36u);
    char kv[16];
    ASSERT_TRUE(iris::fitsCard(buf, sizeof(buf), "OACK", kv, sizeof(kv)));
    EXPECT_STREQ(kv, "0.9871");
    ASSERT_TRUE(iris::fitsCard(buf, sizeof(buf), "SITELONG", kv, sizeof(kv)));
    EXPECT_STREQ(kv, "-180.");  // %.6G of -179.999999
    ASSERT_TRUE(iris::fitsCard(buf, sizeof(buf), "CCD-TEMP", kv, sizeof(kv)));
    EXPECT_STREQ(kv, "-23.0");
    ASSERT_EQ(fitsHeader(f, buf, sizeof(buf)), kFitsBlock);  // a stack with no reading: one block, as before
    EXPECT_EQ(endCard(), 36u);
    EXPECT_FALSE(iris::fitsCard(buf, sizeof(buf), "CCD-TEMP", kv, sizeof(kv)));
    // One HISTORY card per line, none cut.
    const std::string h(buf, kFitsBlock);
    const size_t first = h.find("HISTORY 12.345s_x8_b2ispB_notemp bias 255.0 k 5.00/5.00/5.00 list 12135/frame ");
    ASSERT_NE(first, std::string::npos);
    EXPECT_EQ(h.find("HISTORY sigma-clip kappa 3, 100.00 % rejected; repairs hot 1213440 cold 1213440", first),
              first + kFitsCard);
    // m30 t05: the stack's median CCD-TEMP is card 37 here: the header grows to a second block (readers go through
    // fitsHeaderBytes); a writer with a one-block buffer gets 0, never a cut header.
    f.ccd = 25;
    EXPECT_EQ(fitsHeader(f, buf, sizeof(buf)), 0u);
    char two[iris::kFitsHeaderMax];
    ASSERT_EQ(fitsHeader(f, two, sizeof(two)), iris::kFitsHeaderMax);
    EXPECT_EQ(std::string(two, sizeof(two)).find("END" + std::string(77, ' ')) / kFitsCard + 1, 37u);
    ASSERT_TRUE(iris::fitsCard(two, sizeof(two), "CCD-TEMP", kv, sizeof(kv)));
    EXPECT_STREQ(kv, "25.0");
    EXPECT_EQ(iris::fitsHeaderBytes(two, sizeof(two)), iris::kFitsHeaderMax);
}

// m30 t05 review F1: hw/Session writes a stack's header without HISTORY, then rewrites it in place with it and needs the
// same size. A light stack with optics (no TELFOCAL: a re-stack of a pre-m18 frame), pointing, site, bias and CCD-TEMP
// is 36 cards without HISTORY and 38 with: both two blocks. A master (no optics) stays one block with the card.
TEST(FitsTest, StackWithCcdTempKeepsItsSizeWhenHistoryIsAdded)
{
    iris::FitsOptics o{2016.0, 76, 1.4, 0.1432, "500/5000 mm", "afocal"};
    FitsHeader f = frame();
    f.bitpix     = -32;
    f.stackCount = 20;
    f.optics     = &o;
    f.mode       = "b2ispB";
    f.temp       = "notemp";
    f.bias       = 16.25;
    f.die        = 58.5;
    f.binning    = 2;
    f.ccd        = 12.3;
    f.objRa      = "05 35 17.3";
    f.objDec     = "-05 23 28";
    f.hasLat = f.hasLon = true;
    f.siteLat           = 48.5;
    f.siteLon           = 11.5;
    const size_t first = header(f).size();
    f.history          = "line one\nline two";
    EXPECT_EQ(header(f).size(), first);
    EXPECT_EQ(first, iris::kFitsHeaderMax);
    f.optics  = nullptr;  // a master
    f.history = nullptr;
    EXPECT_EQ(header(f).size(), kFitsBlock);
    f.history = "line one\nline two";
    EXPECT_EQ(header(f).size(), kFitsBlock);
}

// m30 t05: what hw/Session fills per light frame (fh.ccd from the reading, fh.die from the loop) both land in the frame's
// header; a stack of the same readings carries CCD-TEMP (the median) and OACDIE, a stack without a reading only OACDIE,
// a master (no optics, pointing or site) keeps one block with the card.
TEST(FitsTest, FrameAndStackCarryCcdTempAndDie)
{
    FitsHeader f = frame();
    f.ccd        = 12.3;
    f.die        = 58.5;
    for (const int bitpix : {16, -32})
    {
        f.bitpix     = bitpix;
        f.stackCount = bitpix == 16 ? 0 : 20;
        const std::string h = header(f);
        EXPECT_EQ(h.size(), kFitsBlock) << bitpix;
        char v[16];
        ASSERT_TRUE(iris::fitsCard(h.data(), h.size(), "CCD-TEMP", v, sizeof(v))) << bitpix;
        EXPECT_STREQ(v, "12.3");
        ASSERT_TRUE(iris::fitsCard(h.data(), h.size(), "OACDIE", v, sizeof(v))) << bitpix;
        EXPECT_STREQ(v, "58.5");
    }
    f.ccd = NAN;  // no reading: no CCD-TEMP, the die stays
    EXPECT_EQ(card(header(f), "CCD-TEMP"), "");
    EXPECT_NE(card(header(f), "OACDIE"), "");
}

// m04 t04: the pointing (both or neither) and the site parts the location setting let through, as Siril and ASTAP read
// them: OBJCTRA 'HH MM SS', OBJCTDEC '+DD MM SS', SITELAT / SITELONG in degrees (north, east positive).
TEST(FitsTest, PointingAndSiteCards)
{
    FitsHeader f = frame();
    std::string h = header(f);
    for (const char *k : {"OBJCTRA", "OBJCTDEC", "SITELAT", "SITELONG"})
        EXPECT_EQ(card(h, k), "") << k;
    EXPECT_EQ(card(h, "BSCALE"), "");  // the FITS default 1: left out for room
    EXPECT_EQ(card(h, "DATAMIN"), "");
    EXPECT_NE(card(h, "DATAMAX"), "");
    f.objRa = "05 35 17.3";
    h       = header(f);
    EXPECT_EQ(card(h, "OBJCTRA"), "");  // half a pointing: none
    f.objDec  = "-05 23 28";
    f.hasLat  = true;
    f.siteLat = 41.0167;
    h         = header(f);
    EXPECT_EQ(card(h, "OBJCTRA").substr(0, 22), "OBJCTRA = '05 35 17.3'");
    EXPECT_EQ(card(h, "OBJCTDEC").substr(0, 21), "OBJCTDEC= '-05 23 28'");
    EXPECT_EQ(card(h, "SITELAT").substr(0, 30), "SITELAT =              41.0167");
    EXPECT_EQ(card(h, "SITELONG"), "");  // latitude only
    f.hasLon  = true;
    f.siteLon = -3;
    h         = header(f);
    EXPECT_EQ(card(h, "SITELONG").substr(0, 30), "SITELONG=                  -3.");
}

// m01 t05: binned frames from before v0.22.0-beta.1 said BAYERPAT BGGR; Iris rewrites the value to GRBG in place.
TEST(FitsTest, BayerFixBinnedOnly)
{
    using iris::fitsBayerFix;
    auto fix = [](std::string h) {
        h.resize(kFitsBlock);
        const long at = fitsBayerFix(&h[0], h.size());
        return std::make_pair(at, h);
    };
    // A binned frame by its OACMODE: the 4 characters of the value change, nothing else (comment kept).
    FitsHeader b = frame();
    b.width = 1280, b.height = 948, b.mode = iris::kModeKey, b.binning = 2;
    const std::string before = header(b);
    const auto [at, after]   = fix(before);
    ASSERT_GE(at, 0);
    EXPECT_EQ(after.substr(static_cast<size_t>(at), 4), "GRBG");
    std::string expect = before;
    expect.replace(static_cast<size_t>(at), 4, "GRBG");
    EXPECT_EQ(after, expect);
    EXPECT_EQ(card(after, "BAYERPAT").substr(0, 20), "BAYERPAT= 'GRBG    '");
    EXPECT_NE(card(after, "BAYERPAT").find("/ CFA pattern"), std::string::npos);
    EXPECT_EQ(fix(after).first, -1);  // idempotent: GRBG stays
    // A stack or master FITS (BITPIX -32) with the mode: the same.
    FitsHeader st = b;
    st.bitpix = -32, st.stackCount = 20;
    EXPECT_GE(fix(header(st)).first, 0);
    // No OACMODE but 1280 x 948 (the lab frames of 2026-12-08, whose HISTORY runs past the first block: no END in it).
    FitsHeader lab = frame();
    lab.width = 1280, lab.height = 948;
    std::string hist;
    for (int i = 0; i < 40; ++i)
        hist += "3800=00 3801=20 3802=00 3803=10\n";
    lab.history = hist.c_str();
    const std::string labHdr = header(lab);
    ASSERT_GT(labHdr.size(), kFitsBlock);
    EXPECT_GE(fix(labHdr.substr(0, kFitsBlock)).first, 0);
    // Full-resolution frames (v0.21 and earlier) are BGGR for real: untouched.
    FitsHeader full = frame();
    full.width = 2560, full.height = 1920;
    EXPECT_EQ(fix(header(full)).first, -1);
    // Other mode keys, other sizes, no card: untouched.
    FitsHeader other = full;
    other.mode = "fullSNR";
    EXPECT_EQ(fix(header(other)).first, -1);
    FitsHeader noCfa = b;
    noCfa.bayer = nullptr;
    EXPECT_EQ(fix(header(noCfa)).first, -1);
    FitsHeader rggb = b;
    rggb.bayer = "RGGB";
    EXPECT_EQ(fix(header(rggb)).first, -1);
    // Not FITS: untouched.
    EXPECT_EQ(fix(std::string(kFitsBlock, 'x')).first, -1);
}

// The header comes from the user's card: a BAYERPAT card whose only quote is its last byte must not make the fix read or
// write past the card (or past the block for the last card).
TEST(FitsTest, BayerFixQuoteAtCardEnd)
{
    using iris::fitsBayerFix;
    auto pad = [](std::string c) {
        c.resize(kFitsCard, ' ');
        return c;
    };
    std::string badCard = pad("BAYERPAT= BGGR");  // unquoted value: fitsCard reads BGGR
    badCard[kFitsCard - 1] = '\'';
    const std::string head  = pad("NAXIS1  =                 1280") + pad("NAXIS2  =                  948");
    // Last card of the block: the 4 bytes after the quote are past the buffer.
    std::string last = head;
    last.resize(kFitsBlock - kFitsCard, ' ');
    last += badCard;
    ASSERT_EQ(last.size(), kFitsBlock);
    std::vector<char> buf(last.begin(), last.end());
    EXPECT_EQ(fitsBayerFix(buf.data(), buf.size()), -1);
    EXPECT_EQ(std::string(buf.begin(), buf.end()), last);
    // A card in the middle whose next card starts with BGGR: the next card is not rewritten.
    std::string mid = head + badCard + pad("BGGRXXXX= 1");
    mid.resize(kFitsBlock, ' ');
    std::string m = mid;
    EXPECT_EQ(fitsBayerFix(&m[0], m.size()), -1);
    EXPECT_EQ(m, mid);
}

// m14 t03 review: a frame's reading is rounded to 0.1 C once (core/CamTemp ccdRound) and that value goes to the stack and
// the FITS card, so a dark re-stack that reads CCD-TEMP back keys the same step as the run's own stack, also at an edge.
TEST(FitsTest, CcdTempRoundTripKeepsTheMastersStep)
{
    const float raw[] = {7.46f, 7.44f, 7.47f, 7.46f, 7.45f};  // raw median 7.46: t5; printed %.1f it would read 7.5: t10
    float captured[5], fromCard[5];
    for (int i = 0; i < 5; ++i)
    {
        captured[i]  = iris::ccdRound(raw[i]);
        FitsHeader f = frame();
        f.ccd        = captured[i];
        const std::string h = header(f);
        char v[24];
        ASSERT_TRUE(iris::fitsCard(h.data(), h.size(), "CCD-TEMP", v, sizeof(v)));
        ASSERT_EQ(std::sscanf(v, "%f", &fromCard[i]), 1);
    }
    char a[12], b[12];
    const iris::TempStats run = iris::tempStats(captured, 5), restack = iris::tempStats(fromCard, 5);
    iris::tempKey(run.n > 0, run.med, a, sizeof(a));
    iris::tempKey(restack.n > 0, restack.med, b, sizeof(b));
    EXPECT_STREQ(a, b);
    EXPECT_FLOAT_EQ(run.med, restack.med);
    EXPECT_FLOAT_EQ(iris::ccdRound(-2.45f), -2.5f);  // half away from zero, below 0 C too
    EXPECT_FLOAT_EQ(iris::ccdRound(-0.04f), 0.0f);
}

// ---- m18: two-block headers, the optics as separate cards, the sky cards ----
namespace
{
iris::FitsOptics separate()
{
    iris::FitsOptics o{201.6, 76, 1.4, 1.432, "76/700 mm", "afocal, eyepiece 12.5 mm, no Barlow, camera lens 3.60 mm"};
    o.telFocal = 700;
    o.eyepFl   = 12.5;
    o.eyepAfov = 52;
    o.barlow   = 1;
    o.camLens  = 3.6;
    std::snprintf(o.camPos, sizeof(o.camPos), "eyepiece");
    return o;
}
std::string value(const std::string &h, const char *key)
{
    char v[80];
    return iris::fitsCard(h.data(), h.size(), key, v, sizeof(v)) ? v : "<none>";
}
}  // namespace

// test_header_two_blocks: the separate optics or the sky make two blocks with END in the second, whatever the card
// count (blank cards before END), so a stack's HISTORY rewrite keeps the size; without them one block, as before.
TEST(FitsTest, HeaderTwoBlocks)
{
    using iris::fitsHeaderBytes;
    using iris::kFitsHeaderMax;
    const iris::FitsOptics o = separate();
    FitsHeader f               = frame();
    f.dateObs = f.object = nullptr;  // a short header: few cards
    f.optics  = &o;
    std::string h = header(f);
    ASSERT_EQ(h.size(), kFitsHeaderMax);
    EXPECT_EQ(fitsHeaderBytes(h.data(), h.size()), kFitsHeaderMax);
    EXPECT_EQ(h.find("END" + std::string(77, ' ')), kFitsBlock);  // END is the second block's first card
    EXPECT_EQ(fitsHeaderBytes(h.data(), kFitsBlock), 0u);         // block 1 alone has no END
    for (char c : h)
        EXPECT_TRUE(c >= 0x20 && c <= 0x7E);
    EXPECT_EQ(value(h, "TELFOCAL"), "700.");
    EXPECT_EQ(value(h, "SWCREATE"), "OAC Iris 0.12.0");  // cards before the blanks still read
    // A stack: the same size with and without its HISTORY cards (hw/Session rewrites it in place).
    f.bitpix     = -32;
    f.stackCount = 20;
    const size_t before = h.size();
    f.history           = "line one\nline two";
    h                   = header(f);
    EXPECT_EQ(h.size(), before);
    EXPECT_NE(h.find("HISTORY line two"), std::string::npos);
    // The sky alone (a light stack with no optics set up) makes two blocks too.
    iris::SkyCards sky;
    sky.has  = true;
    f.optics = nullptr;
    f.sky    = &sky;
    EXPECT_EQ(header(f).size(), kFitsHeaderMax);
    // Optics from before m18 (no TELFOCAL: an old run re-stacked) and no sky: one block.
    iris::FitsOptics old{201.6, 76, 1.4, 1.432, "76/700 mm", "afocal"};
    f.optics = &old;
    f.sky    = nullptr;
    h        = header(f);
    EXPECT_EQ(h.size(), kFitsBlock);
    EXPECT_EQ(fitsHeaderBytes(h.data(), h.size()), kFitsBlock);
    EXPECT_EQ(value(h, "TELFOCAL"), "<none>");
    sky.has = false;  // a sky that did not run: nothing, one block
    f.sky   = &sky;
    EXPECT_EQ(header(f).size(), kFitsBlock);
    EXPECT_EQ(value(header(f), "SKYMETH"), "<none>");
    // A header cut before END, or junk: 0.
    EXPECT_EQ(fitsHeaderBytes(h.data(), 5 * kFitsCard), 0u);
    EXPECT_EQ(fitsHeaderBytes(std::string(kFitsHeaderMax, 'x').data(), kFitsHeaderMax), 0u);
    // No room for the second block: nothing.
    f.sky = nullptr;
    f.optics = &o;
    char small[kFitsBlock];
    EXPECT_EQ(fitsHeader(f, small, sizeof(small)), 0u);
}

// test_mixed_header_blocks: a re-stack of an old session next to a new one reads one-block and two-block frames; each
// frame's rows start at its own header's size (hw/Session readJob through fitsHeaderBytes), and every card is found.
TEST(FitsTest, MixedHeaderBlocks)
{
    const iris::FitsOptics o = separate(), old{201.6, 76, 1.4, 1.432, "76/700 mm", "afocal"};
    std::vector<std::string> files;
    for (const iris::FitsOptics *opt : {&old, &o})
    {
        FitsHeader f = frame();
        f.width      = 4;
        f.height     = 2;
        f.optics     = opt;
        f.mode       = "b2ispB";
        f.ccd        = 21.5;
        std::string file = header(f);
        const uint8_t adu[8] = {1, 2, 3, 4, 5, 6, 7, 8};
        uint8_t rows[16];
        fitsRow16(adu, 8, rows);
        file.append(reinterpret_cast<const char *>(rows), sizeof(rows));
        file.append(fitsPadding(sizeof(rows)), '\0');
        files.push_back(file);
    }
    EXPECT_EQ(files[0].size(), kFitsBlock * 2);  // one header block + one data block
    EXPECT_EQ(files[1].size(), kFitsBlock * 3);
    for (const std::string &file : files)
    {
        // What readJob does: the first two blocks (or what the file has), the rows at the header's size.
        std::string head = file.substr(0, iris::kFitsHeaderMax);
        head.resize(iris::kFitsHeaderMax, ' ');
        const size_t at = iris::fitsHeaderBytes(head.data(), head.size());
        ASSERT_GT(at, 0u);
        const auto *row = reinterpret_cast<const uint8_t *>(file.data() + at + 2 * 4);  // row 1, pixel 0
        EXPECT_EQ(row[0] ^ 0x80, 5);
        EXPECT_EQ(value(head, "OACMODE"), "b2ispB");
        EXPECT_EQ(value(head, "CCD-TEMP"), "21.5");
        EXPECT_EQ(value(head, "FOCALLEN"), "201.6");
        EXPECT_EQ(value(head, "TELFOCAL"), at == kFitsBlock ? "<none>" : "700.");
        // hw/BayerFix and the master readers look at block 1 only: the CFA and mode cards are there in both.
        EXPECT_NE(std::string(head, 0, kFitsBlock).find("OACMODE = 'b2ispB "), std::string::npos);
        EXPECT_NE(std::string(head, 0, kFitsBlock).find("BAYERPAT= 'BGGR "), std::string::npos);
    }
}

// Every card at once (the fullest stack and frame of FullestHeaderFitsOneBlock, the separate optics, every sky card at
// its widest): it fits two blocks, END last of them at the most, and every card reads back.
// m21 t07: BENCHVER only on a sky test's images; it fits an 8-character key and, like the optics, makes two blocks.
TEST(FitsTest, BenchVersionOnlyWhenGiven)
{
    FitsHeader f = frame();
    EXPECT_EQ(card(header(f), "BENCHVER"), "");
    f.benchVer = "oac-bench 1";
    const std::string h = header(f);
    EXPECT_EQ(value(h, "BENCHVER"), "oac-bench 1");
    EXPECT_EQ(h.size(), iris::kFitsHeaderMax);
    EXPECT_NE(card(h, "BENCHVER"), "");
}

TEST(FitsTest, FullestTwoBlockHeader)
{
    iris::FitsOptics o{2016.0, 76, 1.4, 0.1432, "500/5000 mm", "afocal, eyepiece 12.5 mm, reducer 0.333x, camera lens 99.99 mm"};
    o.telFocal = 5000;
    o.eyepFl   = 12.5;
    o.eyepAfov = 100;
    o.barlow   = 0.333;
    o.camLens  = 99.99;
    std::snprintf(o.camPos, sizeof(o.camPos), "eyepiece");
    iris::SkyCards sky;
    sky.has     = true;
    sky.sqm     = 21.987f;
    sky.zp      = 23.45f;
    sky.rms     = 0.123f;
    sky.nStars  = 999;
    sky.alt     = -89;
    sky.altBand = -90;
    std::snprintf(sky.flags, sizeof(sky.flags), "moon,twilight,floor");
    std::snprintf(sky.err, sizeof(sky.err), "nodark");
    char hist[3 * 80];
    const iris::StackHistory sh{false, "12.345s_x8_b2ispB_notemp.fits", 255.0, 5.0f, 5.0f, 5.0f, 12135,
                                  iris::StackComb::Clip, 100.0, 1213440, 1213440};
    ASSERT_TRUE(iris::sessionStackHistory(sh, hist, sizeof(hist)));
    FitsHeader f = frame();
    f.bitpix     = -32;
    f.stackCount = 999;
    f.history    = hist;
    f.optics     = &o;
    f.sky        = &sky;
    f.vts        = 32767;
    f.mode       = "b2ispB";
    f.temp       = "notemp";
    f.bias       = 16.25;
    f.die        = 58.5;
    f.binning    = 2;
    f.objRa      = "23 59 59.9";
    f.objDec     = "-89 59 59";
    f.hasLat = f.hasLon = true;
    f.siteLat           = -89.999999;
    f.siteLon           = -179.999999;
    std::string h = header(f);
    ASSERT_EQ(h.size(), iris::kFitsHeaderMax);
    const size_t endAt = h.find("END" + std::string(77, ' ')) / kFitsCard + 1;
    EXPECT_LE(endAt, 72u);
    EXPECT_EQ(value(h, "TELFOCAL"), "5000.");
    EXPECT_EQ(value(h, "EYEPFL"), "12.5");
    EXPECT_EQ(value(h, "EYEPAFOV"), "100.");
    EXPECT_EQ(value(h, "BARLOW"), "0.333");
    EXPECT_EQ(value(h, "CAMLENS"), "99.99");
    EXPECT_EQ(value(h, "CAMPOS"), "eyepiece");
    EXPECT_EQ(value(h, "SKYMAG"), "21.99");
    EXPECT_EQ(value(h, "SKYZP"), "23.45");
    EXPECT_EQ(value(h, "SKYNSTAR"), "999");
    EXPECT_EQ(value(h, "SKYRMS"), "0.12");
    EXPECT_EQ(value(h, "SKYALT"), "-89");
    EXPECT_EQ(value(h, "SKYALTB"), "-90");
    EXPECT_EQ(value(h, "SKYFLAG"), "moon,twilight,floor");
    EXPECT_EQ(value(h, "SKYERR"), "nodark");
    EXPECT_EQ(value(h, "SKYMETH"), "oac-sky 1");
    EXPECT_EQ(value(h, "SWCREATE"), "OAC Iris 0.12.0");
    EXPECT_NE(h.find("HISTORY sigma-clip kappa 3"), std::string::npos);
    // The fullest 16-bit frame (CCD-TEMP and OACK, no count, history or sky) fits too.
    f.bitpix     = 16;
    f.stackCount = 0;
    f.history    = nullptr;
    f.sky        = nullptr;
    f.bias       = -1;
    f.ccd        = -22.96;
    f.k          = 0.9871;
    h            = header(f);
    ASSERT_EQ(h.size(), iris::kFitsHeaderMax);
    EXPECT_EQ(value(h, "CCD-TEMP"), "-23.0");
    EXPECT_EQ(value(h, "CAMPOS"), "eyepiece");
}

// The sky cards carry only what is set: no master dark gives SKYZP and SKYERR without SKYMAG; location mode off gives
// the band only; prime focus has no eyepiece or camera lens card. No sky or optics card holds a site value.
TEST(FitsTest, SkyAndOpticsCardsOnlyWhatIsSet)
{
    iris::SkyCards sky;
    sky.has     = true;
    sky.zp      = 22.5f;
    sky.nStars  = 12;
    sky.altBand = 40;
    std::snprintf(sky.err, sizeof(sky.err), "nodark");
    iris::FitsOptics o = separate();
    o.eyepFl = o.eyepAfov = o.camLens = 0;  // prime focus
    std::snprintf(o.camPos, sizeof(o.camPos), "prime");
    FitsHeader f = frame();
    f.bitpix     = -32;
    f.stackCount = 3;
    f.optics     = &o;
    f.sky        = &sky;
    const std::string h = header(f);
    EXPECT_EQ(value(h, "SKYMAG"), "<none>");
    EXPECT_EQ(value(h, "SKYRMS"), "<none>");
    EXPECT_EQ(value(h, "SKYZP"), "22.50");
    EXPECT_EQ(value(h, "SKYNSTAR"), "12");
    EXPECT_EQ(value(h, "SKYERR"), "nodark");
    EXPECT_EQ(value(h, "SKYALT"), "<none>");
    EXPECT_EQ(value(h, "SKYALTB"), "40");
    EXPECT_EQ(value(h, "SKYFLAG"), "");
    EXPECT_EQ(value(h, "SKYMETH"), "oac-sky 1");
    EXPECT_EQ(value(h, "EYEPFL"), "0.");  // none at prime focus is written, not left out (m26)
    EXPECT_EQ(value(h, "EYEPAFOV"), "<none>");
    EXPECT_EQ(value(h, "CAMLENS"), "0.");
    EXPECT_EQ(value(h, "BARLOW"), "1.");
    EXPECT_EQ(value(h, "CAMPOS"), "prime");
    EXPECT_EQ(value(h, "SITELAT"), "<none>");
    EXPECT_EQ(value(h, "SITELONG"), "<none>");
    // A quote in a flag fails the header (never a broken card).
    std::snprintf(sky.flags, sizeof(sky.flags), "it's");
    char buf[iris::kFitsHeaderMax];
    EXPECT_EQ(fitsHeader(f, buf, sizeof(buf)), 0u);
}

// Location Off writes no site at all: the setting's site (core/Optics opticsSite) feeds no latitude or longitude card.
TEST(FitsTest, LocationOffWritesNoLatitude)
{
    const iris::OpticsSite off = iris::opticsSite(iris::kLocOff, true, 41.0, true, 29.0);
    FitsHeader f               = frame();
    f.hasLat                   = off.hasLat;
    f.hasLon                   = off.hasLon;
    f.siteLat                  = off.lat;
    f.siteLon                  = off.lon;
    std::string h              = header(f);
    EXPECT_EQ(value(h, "SITELAT"), "<none>");
    EXPECT_EQ(value(h, "SITELONG"), "<none>");
    const iris::OpticsSite lat = iris::opticsSite(iris::kLocLat, true, 41.0, true, 29.0);  // the contrast
    f.hasLat                   = lat.hasLat;
    f.siteLat                  = lat.lat;
    h                          = header(f);
    EXPECT_EQ(value(h, "SITELAT"), "41.");
    EXPECT_EQ(value(h, "SITELONG"), "<none>");
}
