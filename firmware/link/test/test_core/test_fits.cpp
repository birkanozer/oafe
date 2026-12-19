#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "core/Fits.hpp"
#include "core/Session.hpp"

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
    return FitsHeader{16, 2556, 1920, 2.0, 4, "2026-11-29T21:03:04", "M42", "BGGR", "LIGHT", 0, nullptr, "OAFE Link 0.12.0", nullptr, nullptr, 0};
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
    EXPECT_EQ(card(h, "INSTRUME").substr(0, 23), "INSTRUME= 'OAFE OV5640'");
    EXPECT_EQ(card(h, "SWCREATE").substr(0, 28), "SWCREATE= 'OAFE Link 0.12.0'");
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

// Every FITS with a CFA (frames, stacks, masters) says its row order, so GIMP does not show it upside down (Siril
// and ASTAP read ROWORDER too).
TEST(FitsTest, RowOrderWithEveryBayerPattern)
{
    using bridge::fitsCard;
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
    bridge::FitsOptics o{201.6, 76, 1.4, 1.432, "76/700 mm", "afocal, eyepiece 12.5 mm, no Barlow, camera lens 3.60 mm"};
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
    ASSERT_TRUE(bridge::fitsComment(h.data(), h.size(), "optics: ", v, sizeof(v)));
    EXPECT_STREQ(v, o.note);
    ASSERT_TRUE(bridge::fitsCard(h.data(), h.size(), "FOCALLEN", v, sizeof(v)));
    EXPECT_STREQ(v, "201.6");
    f.optics = nullptr;
    EXPECT_EQ(card(header(f), "FOCALLEN"), "");
    EXPECT_FALSE(bridge::fitsComment(header(f).data(), header(f).size(), "optics: ", v, sizeof(v)));
}

TEST(FitsTest, OafeVtsCardOnlyWhenSet)
{
    FitsHeader f = frame();
    EXPECT_EQ(card(header(f), "OAFEVTS"), "");
    f.vts = 32767;
    EXPECT_EQ(card(header(f), "OAFEVTS").substr(0, 30), "OAFEVTS =                32767");
}

TEST(FitsTest, HasEndOnlyForACompleteHeader)
{
    static char buf[kFitsBlock];
    const size_t n = fitsHeader(frame(), buf, sizeof(buf));
    ASSERT_EQ(n, kFitsBlock);
    EXPECT_TRUE(bridge::fitsHasEnd(buf, n));
    EXPECT_FALSE(bridge::fitsHasEnd(buf, 5 * kFitsCard));  // cut before END
    char junk[kFitsBlock];
    std::memset(junk, 'x', sizeof(junk));
    EXPECT_FALSE(bridge::fitsHasEnd(junk, sizeof(junk)));
    EXPECT_FALSE(bridge::fitsHasEnd(buf, 0));
}

TEST(FitsTest, ModeTempBiasDieCardsOnlyWhenSet)
{
    FitsHeader f = frame();
    for (const char *k : {"OAFEMODE", "OAFETEMP", "OAFEBIAS", "OAFEDIE"})
        EXPECT_EQ(card(header(f), k), "") << k;  // bias -1 and die -1 are "not set"
    f.mode = "b2ispB";
    f.temp = "notemp";
    f.bias = 0;  // a bias of 0 ADU is a real value
    f.die  = 58.5;
    const std::string h = header(f);
    EXPECT_EQ(card(h, "OAFEMODE").substr(0, 20), "OAFEMODE= 'b2ispB  '");
    EXPECT_EQ(card(h, "OAFETEMP").substr(0, 20), "OAFETEMP= 'notemp  '");
    EXPECT_EQ(card(h, "OAFEBIAS").substr(0, 30), "OAFEBIAS=                   0.");
    EXPECT_EQ(card(h, "OAFEDIE").substr(0, 30), "OAFEDIE =                 58.5");
    char v[24];
    EXPECT_TRUE(bridge::fitsCard(h.data(), h.size(), "OAFETEMP", v, sizeof(v)));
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
    ASSERT_TRUE(bridge::fitsCard(h.data(), h.size(), "CCD-TEMP", v, sizeof(v)));
    EXPECT_STREQ(v, "7.0");
}

TEST(FitsTest, BinningAndModeCardsOnlyWhenSet)
{
    FitsHeader f = frame();
    f.binning    = 1;
    const std::string plain = header(f);
    EXPECT_EQ(card(plain, "XBINNING"), "");
    EXPECT_EQ(card(plain, "YBINNING"), "");
    EXPECT_EQ(card(plain, "OAFEMODE"), "");
    f.binning = 2;
    f.mode    = "b2ispB";
    const std::string h = header(f);
    EXPECT_EQ(card(h, "XBINNING").substr(0, 30), "XBINNING=                    2");
    EXPECT_EQ(card(h, "YBINNING").substr(0, 30), "YBINNING=                    2");
    EXPECT_EQ(card(h, "OAFEMODE").substr(0, 20), "OAFEMODE= 'b2ispB  '");
    char v[16];
    ASSERT_TRUE(bridge::fitsCard(h.data(), h.size(), "OAFEMODE", v, sizeof(v)));
    EXPECT_STREQ(v, "b2ispB");
}

TEST(FitsTest, FullestHeaderFitsOneBlock)
{
    // Every optional card at once (a stack with date, object, pointing, site, CFA, history and optics) must stay in one
    // 2880-byte block: hw/Session writes the header from a one-block buffer and fails the file when it does not fit.
    bridge::FitsOptics o{2016.0, 76, 1.4, 0.1432, "500/5000 mm",
                         "afocal, eyepiece 12.5 mm, reducer 0.333x, camera lens 99.99 mm"};
    FitsHeader f = frame();
    f.bitpix     = -32;
    f.stackCount = 999;
    // The stack's HISTORY at its widest: the two processing cards (core/Session sessionStackHistory; the JPEG's white
    // balance went to the session text in m04 to make room for the pointing and the site).
    char hist[3 * 80];
    const bridge::StackHistory sh{false, "12.345s_x8_b2ispB_notemp.fits", 255.0, 5.0f, 5.0f, 5.0f, 12135,
                                  bridge::StackComb::Clip, 100.0, 1213440, 1213440};
    ASSERT_TRUE(bridge::sessionStackHistory(sh, hist, sizeof(hist)));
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
    frame16.bias       = -1;     // a frame never carries OAFEBIAS: its card is CCD-TEMP's
    frame16.ccd        = -22.96; // the widest reading
    f.ccd              = 25;     // a stack never writes CCD-TEMP (no card free)
    // The budget at the header writer: END is card 36 of both, nothing free.
    auto endCard = [&]() { return std::string(buf, kFitsBlock).find("END" + std::string(77, ' ')) / kFitsCard + 1; };
    ASSERT_EQ(fitsHeader(frame16, buf, sizeof(buf)), kFitsBlock);
    EXPECT_EQ(endCard(), 36u);
    char kv[16];
    ASSERT_TRUE(bridge::fitsCard(buf, sizeof(buf), "OAFEK", kv, sizeof(kv)));
    EXPECT_STREQ(kv, "0.9871");
    ASSERT_TRUE(bridge::fitsCard(buf, sizeof(buf), "SITELONG", kv, sizeof(kv)));
    EXPECT_STREQ(kv, "-180.");  // %.6G of -179.999999
    ASSERT_TRUE(bridge::fitsCard(buf, sizeof(buf), "CCD-TEMP", kv, sizeof(kv)));
    EXPECT_STREQ(kv, "-23.0");
    ASSERT_EQ(fitsHeader(f, buf, sizeof(buf)), kFitsBlock);
    EXPECT_EQ(endCard(), 36u);
    EXPECT_FALSE(bridge::fitsCard(buf, sizeof(buf), "CCD-TEMP", kv, sizeof(kv)));
    // One HISTORY card per line, none cut.
    const std::string h(buf, kFitsBlock);
    const size_t first = h.find("HISTORY 12.345s_x8_b2ispB_notemp bias 255.0 k 5.00/5.00/5.00 list 12135/frame ");
    ASSERT_NE(first, std::string::npos);
    EXPECT_EQ(h.find("HISTORY sigma-clip kappa 3, 100.00 % rejected; repairs hot 1213440 cold 1213440", first),
              first + kFitsCard);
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

// m01 t05: binned frames from before v0.22.0-beta.1 said BAYERPAT BGGR; the Link rewrites the value to GRBG in place.
TEST(FitsTest, BayerFixBinnedOnly)
{
    using bridge::fitsBayerFix;
    auto fix = [](std::string h) {
        h.resize(kFitsBlock);
        const long at = fitsBayerFix(&h[0], h.size());
        return std::make_pair(at, h);
    };
    // A binned frame by its OAFEMODE: the 4 characters of the value change, nothing else (comment kept).
    FitsHeader b = frame();
    b.width = 1280, b.height = 948, b.mode = bridge::kModeKey, b.binning = 2;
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
    // No OAFEMODE but 1280 x 948 (the lab frames of 2026-12-08, whose HISTORY runs past the first block: no END in it).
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
    using bridge::fitsBayerFix;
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
        captured[i]  = bridge::ccdRound(raw[i]);
        FitsHeader f = frame();
        f.ccd        = captured[i];
        const std::string h = header(f);
        char v[24];
        ASSERT_TRUE(bridge::fitsCard(h.data(), h.size(), "CCD-TEMP", v, sizeof(v)));
        ASSERT_EQ(std::sscanf(v, "%f", &fromCard[i]), 1);
    }
    char a[12], b[12];
    const bridge::TempStats run = bridge::tempStats(captured, 5), restack = bridge::tempStats(fromCard, 5);
    bridge::tempKey(run.n > 0, run.med, a, sizeof(a));
    bridge::tempKey(restack.n > 0, restack.med, b, sizeof(b));
    EXPECT_STREQ(a, b);
    EXPECT_FLOAT_EQ(run.med, restack.med);
    EXPECT_FLOAT_EQ(bridge::ccdRound(-2.45f), -2.5f);  // half away from zero, below 0 C too
    EXPECT_FLOAT_EQ(bridge::ccdRound(-0.04f), 0.0f);
}
