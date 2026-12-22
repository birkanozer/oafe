// The OAC loader's shared core (firmware/common/oac_loader): image header and CRC, frames, the loader's state machine
// over a flash array, and whole host <-> loader sessions with lost frames and power cuts at every step.
#include <gtest/gtest.h>

#include <cstring>
#include <deque>
#include <string>
#include <vector>

#include "LoaderDevice.hpp"
#include "LoaderHost.hpp"
#include "LoaderProto.hpp"
#include "OacImage.hpp"
#include "OacReleaseKey.hpp"

using namespace oac;
using namespace oac::ldr;

namespace
{
constexpr uint32_t kBase    = 0x08000000u;
constexpr uint32_t kSize    = 256u * 1024u;
constexpr uint32_t kApp     = 0x08004000u;
constexpr uint32_t kPage    = 2048;
constexpr uint16_t kBoard   = 3001;
// A TEST key and the signatures of the two signed test images, from firmware/iris/tools/make_loader_test_sigs.py
// (never the release key).
const uint8_t kTestPub[32]  = {0x03, 0xa1, 0x07, 0xbf, 0xf3, 0xce, 0x10, 0xbe, 0x1d, 0x70, 0xdd, 0x18, 0xe7, 0x4b, 0xc0, 0x99,
                               0x67, 0xe4, 0xd6, 0x30, 0x9b, 0xa5, 0x0d, 0x5f, 0x1d, 0xdc, 0x86, 0x64, 0x12, 0x55, 0x31, 0xb8};
const uint8_t kSigBig[64]   = {0x94, 0x52, 0x3d, 0xd7, 0xe3, 0x78, 0x21, 0xc3, 0x05, 0x51, 0x5a, 0x24, 0x6e, 0x60, 0x21, 0x04,
                               0xa2, 0x02, 0x91, 0xf0, 0x67, 0x8c, 0x1b, 0x4c, 0x79, 0xd2, 0x3a, 0x3e, 0x3c, 0xf9, 0xd8, 0x42,
                               0xd3, 0xa2, 0x13, 0xed, 0xf0, 0x95, 0x07, 0xe1, 0x1f, 0xb8, 0xf9, 0x74, 0x5a, 0x51, 0xad, 0xfc,
                               0x11, 0x28, 0xc1, 0x2b, 0x0d, 0x18, 0x1f, 0xdf, 0x33, 0x49, 0xa4, 0x35, 0xee, 0xaf, 0x22, 0x06};
const uint8_t kSigSmall[64] = {0xff, 0xd0, 0x77, 0x90, 0x1c, 0xb6, 0xd2, 0x80, 0xe8, 0xe7, 0x55, 0x7a, 0x21, 0xf8, 0xe3, 0x75,
                               0x14, 0xb5, 0xaa, 0xb2, 0x32, 0xda, 0x87, 0x3b, 0x6d, 0x72, 0xff, 0xe9, 0x66, 0xa9, 0x20, 0x11,
                               0x57, 0xc3, 0xcc, 0x7e, 0x91, 0xaa, 0x2c, 0xba, 0x1f, 0xb4, 0xd4, 0xe6, 0x25, 0x2f, 0xcc, 0xb0,
                               0x8a, 0xce, 0x45, 0xf6, 0x4d, 0x13, 0x0e, 0xa2, 0xeb, 0x30, 0xc8, 0xfa, 0xe6, 0xc1, 0x85, 0x03};
// kSigSmall's image signed by the same key under the retired domain (the old release signatures): refused.
const uint8_t kSigSmallOldDomain[64] = {0x59, 0x89, 0x8d, 0x65, 0x87, 0x1c, 0xb9, 0x8a, 0xb5, 0x5a, 0x1e, 0xa4, 0xa5, 0x56, 0xdc, 0x17,
                                        0xdc, 0x74, 0xd3, 0x0b, 0x4a, 0x1c, 0xbd, 0xe7, 0xdd, 0x89, 0x49, 0x02, 0x7a, 0x1c, 0x96, 0x59,
                                        0xb4, 0x1b, 0xea, 0xd6, 0xcc, 0x08, 0x25, 0x4f, 0xab, 0x64, 0xd5, 0x5a, 0x9c, 0xdc, 0x84, 0x92,
                                        0x5a, 0x55, 0xd9, 0xca, 0x6d, 0x2c, 0x3d, 0xa9, 0x35, 0x3b, 0x66, 0x23, 0x30, 0xbd, 0x1f, 0x09};
constexpr size_t kBigLen    = 183640;  // makeImage(kBigLen, "0.16.0", kBoard, 9) is signed by kSigBig
constexpr size_t kSmallLen  = 10752;   // makeImage(kSmallLen, "0.16.0", kBoard, 9) by kSigSmall
constexpr uint32_t kEeprom  = 2048u;    // the last page, STM32duino's EEPROM emulation: never in the app area
constexpr uint32_t kAppMax  = kSize - 0x4000u - kEeprom;
const Layout kLayout{kBase, kSize, kApp, kPage, kBoard, kTestPub, kEeprom};

struct FakeFlash : Flash
{
    std::vector<uint8_t> mem = std::vector<uint8_t>(kSize, 0xFF);
    int erases = 0, programs = 0;
    bool erasePage(uint32_t addr) override
    {
        EXPECT_EQ((addr - kBase) % kPage, 0u);
        EXPECT_GE(addr, kApp) << "the loader area must never be erased";
        std::memset(&mem[addr - kBase], 0xFF, kPage);
        ++erases;
        return true;
    }
    bool program(uint32_t addr, const uint8_t *p, size_t n) override
    {
        EXPECT_GE(addr, kApp);
        for (size_t i = 0; i < n; ++i)
        {
            if (mem[addr - kBase + i] != 0xFF)
                return false;  // F1 flash: only erased halfwords take a value
            mem[addr - kBase + i] = p[i];
        }
        ++programs;
        return true;
    }
    void read(uint32_t addr, uint8_t *out, size_t n) const override { std::memcpy(out, &mem[addr - kBase], n); }
};

// An app image as tools/motus_image.py patches it: vectors, header at 0x200 with length and CRC, commit erased.
std::vector<uint8_t> makeImage(size_t len, const char *version = "0.16.0", uint16_t board = kBoard, uint8_t seed = 1,
                               uint32_t base = kApp)
{
    std::vector<uint8_t> img(len);
    for (size_t i = 0; i < len; ++i)
        img[i] = static_cast<uint8_t>(i * 7 + seed);
    wr32(&img[0], 0x2000C000u);
    wr32(&img[4], base + 0x301u);
    Header h{};
    h.magic         = kHeaderMagic;
    h.headerVersion = kHeaderVersion;
    h.boardId       = board;
    h.flags         = kFlagOfficial;
    std::strncpy(h.version, version, kVersionLen);
    h.length = static_cast<uint32_t>(len);
    h.crc    = 0;
    h.commit = kErasedWord;
    buildHeader(h, &img[kHeaderOffset]);
    ImageCrc c;
    c.add(img.data(), img.size());
    wr32(&img[kCrcAt], c.value());
    return img;
}

void install(FakeFlash &f, const std::vector<uint8_t> &img, bool committed)
{
    std::memcpy(&f.mem[kApp - kBase], img.data(), img.size());
    if (committed)
        wr32(&f.mem[kApp - kBase + kCommitAt], kCommitted);
}

// Frames between a Host and a Device, delivered at once; `drop` loses a host frame by its index (0-based).
struct Link : HostPort
{
    Device *dev = nullptr;
    Host *host  = nullptr;
    std::vector<int> drop;
    int sent      = 0;
    int cutAfter  = -1;  // the device stops after processing this many host frames (power cut)
    bool cut      = false;
    std::deque<std::vector<uint8_t>> toHost;
    void send(const uint8_t *p, size_t n) override
    {
        const int idx = sent++;
        if (cut)
            return;
        for (int d : drop)
            if (d == idx)
                return;
        uint8_t out[Device::kReplyMax];
        for (size_t i = 0; i < n; ++i)
            if (size_t r = dev->feed(p[i], out, sizeof out))
                toHost.emplace_back(out, out + r);
        if (cutAfter >= 0 && idx + 1 >= cutAfter)
            cut = true;
    }
};

Host::Phase run(Host &h, Link &l, uint32_t &now, uint32_t limitMs = 600000)
{
    for (uint32_t end = now + limitMs; !h.finished() && now < end && !l.cut; ++now)
    {
        while (!l.toHost.empty())
        {
            auto f = l.toHost.front();
            l.toHost.pop_front();
            h.feed(f.data(), f.size(), now);
        }
        h.tick(now);
    }
    return h.phase();
}
}  // namespace

TEST(LoaderImage, Crc32MatchesZlib)
{
    const char *s = "123456789";
    EXPECT_EQ(crc32(reinterpret_cast<const uint8_t *>(s), 9), 0xCBF43926u);
    EXPECT_EQ(crc32(reinterpret_cast<const uint8_t *>(s + 4), 5, crc32(reinterpret_cast<const uint8_t *>(s), 4)), 0xCBF43926u);
}

// The same vector as tools/tests/test_motus_image.py: bytes i & 0xFF for 0x300 bytes, the CRC and commit fields count
// as 0xFF. Pins one image CRC rule across the C++ core and the Python patcher.
TEST(LoaderImage, ImageCrcSharedVector)
{
    std::vector<uint8_t> img(0x300);
    for (size_t i = 0; i < img.size(); ++i)
        img[i] = static_cast<uint8_t>(i);
    std::vector<uint8_t> masked = img;
    std::memset(&masked[kCrcAt], 0xFF, 4);
    std::memset(&masked[kCommitAt], 0xFF, 4);
    ImageCrc c;
    c.add(img.data(), 100);
    c.add(img.data() + 100, img.size() - 100);
    EXPECT_EQ(c.value(), crc32(masked.data(), masked.size()));
    EXPECT_EQ(c.value(), 0xA2359668u);
}

TEST(LoaderImage, HeaderRoundTripAndChecks)
{
    auto img = makeImage(4096);
    Header h;
    const Target t{kBoard, kApp, kSize - (kApp - kBase)};
    EXPECT_EQ(checkImage(img.data(), img.size(), t, h), Check::Ok);
    EXPECT_STREQ(h.version, "0.16.0");
    EXPECT_EQ(h.flags, kFlagOfficial);
    EXPECT_EQ(h.variant, kVariantStandard);  // reserved bytes of older images read as the standard image
    EXPECT_EQ(checkImage(img.data(), img.size(), Target{3002, kApp, t.appMax}, h), Check::WrongBoard);
    EXPECT_EQ(checkImage(img.data(), img.size(), Target{kBoard, kApp, 2048}, h), Check::TooBig);
    EXPECT_EQ(checkImage(img.data(), img.size() - 4, t, h), Check::BadLength);
    auto bad = img;
    bad[3000] ^= 1;
    EXPECT_EQ(checkImage(bad.data(), bad.size(), t, h), Check::BadCrc);
    bad = img;
    bad[kHeaderOffset] = 'X';
    EXPECT_EQ(checkImage(bad.data(), bad.size(), t, h), Check::NoHeader);
    bad = img;
    wr32(&bad[kHeaderOffset], 0x4846414Fu);  // the retired magic of an old image
    EXPECT_EQ(checkImage(bad.data(), bad.size(), t, h), Check::NoHeader);
    // Linked for 0x08000000 (no loader): the reset vector is outside the app area.
    auto old = makeImage(4096, "0.15.0", kBoard, 1, kBase);
    EXPECT_EQ(checkImage(old.data(), old.size(), t, h), Check::BadVectors);
    // The commit marker preset (a combined image's app part) does not change the CRC.
    auto pre = img;
    wr32(&pre[kCommitAt], kCommitted);
    EXPECT_EQ(checkImage(pre.data(), pre.size(), t, h), Check::Ok);
}

// The initial stack must lie in the board's own SRAM: 48 KB (up to 0x2000C000) on the Robin E3's F103RC.
TEST(LoaderImage, StackInsideTheBoardsRam)
{
    uint8_t v[8];
    wr32(&v[4], kApp + 0x301u);
    wr32(&v[0], 0x2000C000u);  // the F103RC's RAM end, as the robin_e3 app is linked
    EXPECT_TRUE(vectorsOk(v, kApp, 4096, kBoard));
    wr32(&v[0], 0x2000C004u);
    EXPECT_FALSE(vectorsOk(v, kApp, 4096, kBoard));
    EXPECT_TRUE(vectorsOk(v, kApp, 4096, 3003));  // a 128 KB board
    wr32(&v[0], 0x20020004u);
    EXPECT_FALSE(vectorsOk(v, kApp, 4096, 3003));
    wr32(&v[0], 0x20000000u);
    EXPECT_FALSE(vectorsOk(v, kApp, 4096, kBoard));
    EXPECT_EQ(ramEnd(kBoard), 0x2000C000u);
}

// The loader + app image for the first ST-Link install is never an app image: offset 0x200 is inside the loader and its
// vectors point at the loader.
TEST(LoaderImage, CombinedImageRefused)
{
    auto app = makeImage(8192);
    std::vector<uint8_t> full(kApp - kBase, 0xFF);
    wr32(&full[0], 0x2000BFF0u);
    wr32(&full[4], kBase + 0x101u);
    full.insert(full.end(), app.begin(), app.end());
    Header h;
    EXPECT_NE(checkImage(full.data(), full.size(), Target{kBoard, kApp, kSize - (kApp - kBase)}, h), Check::Ok);
}

TEST(LoaderImage, VariantField)
{
    Header h{};
    h.magic         = kHeaderMagic;
    h.headerVersion = kHeaderVersion;
    h.boardId       = kBoard;
    std::strcpy(h.version, "0.17.0");
    h.variant = 2;  // a language-pack variant
    uint8_t raw[kHeaderSize];
    buildHeader(h, raw);
    EXPECT_EQ(rd16(raw + kOffVariant), 2u);
    for (size_t i = kOffVariant + 2; i < kHeaderSize; ++i)
        EXPECT_EQ(raw[i], 0u) << i;  // the rest stays reserved
    Header back;
    ASSERT_TRUE(parseHeader(raw, back));
    EXPECT_EQ(back.variant, 2u);
    EXPECT_EQ(back.headerVersion, kHeaderVersion);  // no new header version: field loaders keep reading it
}

TEST(LoaderImage, HeaderRejectsBadVersionText)
{
    auto img = makeImage(4096);
    Header h;
    img[kHeaderOffset + kOffVersion + 2] = 0x01;
    EXPECT_FALSE(parseHeader(&img[kHeaderOffset], h));
}

TEST(LoaderFrame, RoundTripAndResync)
{
    uint8_t f[64];
    const uint8_t pl[3] = {1, 2, 3};
    const size_t n      = encodeFrame(kVerify, 9, pl, 3, f, sizeof f);
    ASSERT_EQ(n, 3 + kOverhead);
    FrameDecoder d;
    const std::string junk = ":XU#:XNM2,1,0#\xA5\x5A\x01";  // LX200 text and a cut frame start
    for (char c : junk)
        EXPECT_FALSE(d.feed(static_cast<uint8_t>(c)));
    int got = 0;
    for (int pass = 0; pass < 2; ++pass)  // a cut frame start must not eat the real frame forever
        for (size_t i = 0; i < n; ++i)
            if (d.feed(f[i]))
            {
                ++got;
                EXPECT_EQ(d.cmd(), kVerify);
                EXPECT_EQ(d.seq(), 9);
                ASSERT_EQ(d.length(), 3u);
                EXPECT_EQ(d.payload()[2], 3);
            }
    EXPECT_GE(got, 1);
    f[7] ^= 0x40;  // corrupt: no frame
    FrameDecoder d2;
    for (size_t i = 0; i < n; ++i)
        EXPECT_FALSE(d2.feed(f[i]));
}

namespace
{
std::vector<uint8_t> ask(Device &d, uint8_t cmd, const std::vector<uint8_t> &pl, uint8_t seq = 1)
{
    uint8_t f[kMaxFrame], out[Device::kReplyMax];
    const size_t n = encodeFrame(cmd, seq, pl.data(), pl.size(), f, sizeof f);
    std::vector<uint8_t> reply;
    for (size_t i = 0; i < n; ++i)
        if (size_t r = d.feed(f[i], out, sizeof out))
        {
            FrameDecoder dec;
            for (size_t k = 0; k < r; ++k)
                if (dec.feed(out[k]))
                {
                    EXPECT_EQ(dec.cmd(), cmd | kReplyBit);
                    EXPECT_EQ(dec.seq(), seq);
                    reply.assign(dec.payload(), dec.payload() + dec.length());
                }
        }
    return reply;
}
Status st(const std::vector<uint8_t> &r)
{
    return r.empty() ? Status::UnknownCmd : static_cast<Status>(r[0]);
}
std::vector<uint8_t> addrLen(uint32_t a, uint32_t l)
{
    std::vector<uint8_t> v(8);
    wr32(&v[0], a);
    wr32(&v[4], l);
    return v;
}
std::vector<uint8_t> header(const std::vector<uint8_t> &img)
{
    return std::vector<uint8_t>(img.begin() + kHeaderOffset, img.begin() + kHeaderOffset + kHeaderSize);
}
}  // namespace

TEST(LoaderDevice, HelloNeedsMagicAndReportsLayout)
{
    FakeFlash f;
    install(f, makeImage(4096), true);
    Device d(f, kLayout, "1.0.0", Reason::Requested);
    EXPECT_EQ(st(ask(d, kHello, {'X', 'A', 'C', 'M'})), Status::BadLength);
    EXPECT_EQ(st(ask(d, kHello, {'O', 'A', 'F', 'E'})), Status::BadLength);  // the retired hello
    EXPECT_FALSE(d.talked());
    auto r = ask(d, kHello, {'O', 'A', 'C', 'M'});
    Hello h;
    ASSERT_TRUE(decodeHello(r.data(), r.size(), h));
    EXPECT_TRUE(d.talked());
    EXPECT_EQ(h.boardId, kBoard);
    EXPECT_EQ(h.appBase, kApp);
    EXPECT_EQ(h.appMax, kAppMax);
    EXPECT_EQ(h.pageSize, kPage);
    EXPECT_EQ(h.appValid, 1);
    EXPECT_EQ(h.reason, static_cast<uint8_t>(Reason::Requested));
    EXPECT_STREQ(h.version, "1.0.0");
}

// Iris lets a STOP through while it owns the link (hw/MotusUart): ":Q#" between two frames is skipped.
TEST(LoaderDevice, StopBytesBetweenFramesAreSkipped)
{
    FakeFlash f;
    install(f, makeImage(4096), true);
    Device d(f, kLayout, "1.0.0", Reason::Requested);
    uint8_t out[Device::kReplyMax];
    const std::string stop = ":Q#:Qe#";
    for (char c : stop)
        EXPECT_EQ(d.feed(static_cast<uint8_t>(c), out, sizeof out), 0u);
    EXPECT_FALSE(ask(d, kHello, {'O', 'A', 'C', 'M'}, 1).empty());
    for (char c : stop)
        EXPECT_EQ(d.feed(static_cast<uint8_t>(c), out, sizeof out), 0u);
    EXPECT_EQ(st(ask(d, kHello, {'O', 'A', 'C', 'M'}, 2)), Status::Ok);
}

TEST(LoaderDevice, RefusalsLeaveTheOldAppAlone)
{
    FakeFlash f;
    install(f, makeImage(4096, "0.15.0"), true);
    Device d(f, kLayout, "1.0.0", Reason::Requested);
    EXPECT_EQ(st(ask(d, kWrite, addrLen(kApp, 0))), Status::State);
    EXPECT_EQ(st(ask(d, kStart, header(makeImage(4096, "0.16.0", 3002)))), Status::WrongBoard);
    EXPECT_EQ(st(ask(d, kStart, header(makeImage(kSize - 0x4000u + 4)))), Status::TooBig);
    // An image reaching the settings page (EEPROM emulation) is refused before any erase.
    EXPECT_EQ(st(ask(d, kStart, header(makeImage(kAppMax + 4)))), Status::TooBig);
    auto noMagic = header(makeImage(4096));
    noMagic[0]   = 0;
    EXPECT_EQ(st(ask(d, kStart, noMagic)), Status::BadHeader);
    EXPECT_EQ(f.erases, 0);
    EXPECT_EQ(checkApp(f, kLayout), AppState::Committed);
}

TEST(LoaderDevice, NeverTouchesTheLoaderArea)
{
    FakeFlash f;
    Device d(f, kLayout, "1.0.0", Reason::NoApp);
    auto img = makeImage(8192);
    ASSERT_EQ(st(ask(d, kStart, header(img))), Status::Ok);
    EXPECT_EQ(st(ask(d, 0x03, addrLen(kBase, kPage))), Status::UnknownCmd);  // no erase command of its own
    std::vector<uint8_t> w(8, 0);
    wr32(&w[0], kApp - 4);
    EXPECT_EQ(st(ask(d, kWrite, w)), Status::BadAddress);
    wr32(&w[0], kApp + 2);
    EXPECT_EQ(st(ask(d, kWrite, w)), Status::BadAlign);
    wr32(&w[0], kApp + 8192);
    EXPECT_EQ(st(ask(d, kWrite, w)), Status::BadAddress);
    for (uint32_t i = 0; i < kApp - kBase; ++i)
        ASSERT_EQ(f.mem[i], 0xFF);
}

// VERIFY is no flash read-out oracle: nothing before START, and then only the image CRC of the started image's range.
TEST(LoaderDevice, VerifyOnlyTheStartedImage)
{
    FakeFlash f;
    auto old = makeImage(4096, "0.15.0");
    install(f, old, true);
    Device d(f, kLayout, "1.0.0", Reason::Requested);
    EXPECT_EQ(st(ask(d, kVerify, {})), Status::State);
    auto img = makeImage(8192);
    ASSERT_EQ(st(ask(d, kStart, header(img))), Status::Ok);
    EXPECT_EQ(st(ask(d, kVerify, addrLen(kBase, 16))), Status::BadLength);  // no range can be asked for
    auto r = ask(d, kVerify, {});
    ASSERT_EQ(r.size(), 1u);  // a status, never a CRC value
    EXPECT_EQ(st(r), Status::BadCrc);  // nothing written yet
    // START erased the whole new range: the old app's bytes are gone, not readable through VERIFY.
    for (uint32_t i = 0; i < 8192; ++i)
    {
        if (i < kCommitAt || i >= kCommitAt + 2)  // START's Pending marker: the low halfword 0
        {
            ASSERT_EQ(f.mem[kApp - kBase + i], 0xFF) << i;
        }
    }
    EXPECT_EQ(rd32(&f.mem[kApp - kBase + kCommitAt]), kPending);
}

TEST(LoaderDevice, WritesAreIdempotentAndRefuseOverwrite)
{
    FakeFlash f;
    Device d(f, kLayout, "1.0.0", Reason::NoApp);
    auto img = makeImage(4096);
    ASSERT_EQ(st(ask(d, kStart, header(img))), Status::Ok);
    std::vector<uint8_t> w(4 + 16);
    wr32(&w[0], kApp + kPage);
    std::memcpy(&w[4], &img[kPage], 16);
    EXPECT_EQ(st(ask(d, kWrite, w, 5)), Status::Ok);
    EXPECT_EQ(st(ask(d, kWrite, w, 5)), Status::Ok);  // a retry of the same write
    w[4] ^= 0xFF;
    EXPECT_EQ(st(ask(d, kWrite, w, 6)), Status::NotErased);
    EXPECT_EQ(st(ask(d, kCommit, {})), Status::BadLength);  // COMMIT carries the signature
    EXPECT_EQ(st(ask(d, kCommit, std::vector<uint8_t>(64, 0))), Status::BadHeader);  // the header is not written yet
}

TEST(LoaderDevice, StLinkAppAloneIsCommittedAtBoot)
{
    FakeFlash f;
    install(f, makeImage(6000 & ~3u), false);
    EXPECT_EQ(checkApp(f, kLayout), AppState::Verified);
    EXPECT_TRUE(commitApp(f, kLayout));
    EXPECT_EQ(checkApp(f, kLayout), AppState::Committed);
    FakeFlash g;
    auto bad = makeImage(6000 & ~3u);
    bad[5000] ^= 1;
    install(g, bad, false);
    EXPECT_EQ(checkApp(g, kLayout), AppState::Invalid);
    EXPECT_FALSE(commitApp(g, kLayout));
    Device d(g, kLayout, "1.0.0", Reason::NoApp);
    EXPECT_EQ(st(ask(d, kBoot, {})), Status::NoApp);
    EXPECT_FALSE(d.bootNow());
}

TEST(LoaderSession, WholeUpdateWithLostFrames)
{
    FakeFlash f;
    install(f, makeImage(40000, "0.15.0", kBoard, 3), true);
    auto img = makeImage(kBigLen, "0.16.0", kBoard, 9);
    Device d(f, kLayout, "1.0.0", Reason::Requested);
    Link l;
    Host h(l);
    l.dev  = &d;
    l.host = &h;
    l.drop = {0, 1, 5, 20, 77};  // HELLOs, an erase, writes: each is sent again
    uint32_t now = 0;
    h.begin(img.data(), img.size(), kSigBig, kBoard, now);
    ASSERT_EQ(run(h, l, now), Host::Phase::Done) << (h.error() ? h.error() : "");
    EXPECT_EQ(h.percent(), 100);
    EXPECT_TRUE(d.bootNow());
    EXPECT_EQ(checkApp(f, kLayout), AppState::Committed);
    auto inFlash = std::vector<uint8_t>(f.mem.begin() + (kApp - kBase), f.mem.begin() + (kApp - kBase) + img.size());
    wr32(&inFlash[kCommitAt], kErasedWord);
    EXPECT_EQ(inFlash, img);
}

// A lost BOOT (or every reply to it) after the acknowledged COMMIT is not a failure: the app is committed and the loader
// starts it after its idle timeout; a retry with HELLOs would only meet the new app and report "nosync".
TEST(LoaderSession, LostBootAfterCommitStillEndsDone)
{
    auto img  = makeImage(kSmallLen, "0.16.0", kBoard, 9);
    int total = 0;
    {
        FakeFlash f;
        install(f, makeImage(12288, "0.15.0", kBoard, 3), true);
        Device d(f, kLayout, "1.0.0", Reason::Requested);
        Link l;
        Host h(l);
        l.dev        = &d;
        uint32_t now = 0;
        h.begin(img.data(), img.size(), kSigSmall, kBoard, now);
        ASSERT_EQ(run(h, l, now), Host::Phase::Done);
        total = l.sent;  // the last frame is the BOOT
    }
    FakeFlash f;
    install(f, makeImage(12288, "0.15.0", kBoard, 3), true);
    Device d(f, kLayout, "1.0.0", Reason::Requested);
    Link l;
    Host h(l);
    l.dev = &d;
    for (int i = total - 1; i < total + 20; ++i)
        l.drop.push_back(i);  // the BOOT and every resend of it
    uint32_t now = 0;
    h.begin(img.data(), img.size(), kSigSmall, kBoard, now);
    EXPECT_EQ(run(h, l, now), Host::Phase::Done) << (h.error() ? h.error() : "");
    EXPECT_GT(l.sent, total);  // it did resend the BOOT first
    EXPECT_FALSE(d.bootNow());
    EXPECT_EQ(checkApp(f, kLayout), AppState::Committed);
}

TEST(LoaderSession, HostRefusesWrongBoardBeforeStart)
{
    FakeFlash f;
    install(f, makeImage(4096, "0.15.0"), true);
    Device d(f, Layout{kBase, kSize, kApp, kPage, 3002, kTestPub, kEeprom}, "1.0.0", Reason::Requested);
    Link l;
    Host h(l);
    l.dev        = &d;
    auto img     = makeImage(8192);
    uint32_t now = 0;
    h.begin(img.data(), img.size(), kSigSmall, kBoard, now);
    EXPECT_EQ(run(h, l, now), Host::Phase::Failed);
    EXPECT_STREQ(h.error(), "board");
    EXPECT_EQ(f.erases, 0);
}

TEST(LoaderSession, NoLoaderTimesOut)
{
    struct Silent : HostPort
    {
        int n = 0;
        void send(const uint8_t *, size_t) override { ++n; }
    } s;
    Host h(s);
    auto img     = makeImage(4096);
    uint32_t now = 0;
    Host::Options o;
    o.syncTimeoutMs = 2000;
    h.begin(img.data(), img.size(), kSigSmall, kBoard, now, o);
    for (; now < 3000; ++now)
        h.tick(now);
    EXPECT_EQ(h.phase(), Host::Phase::Failed);
    EXPECT_STREQ(h.error(), "nosync");
    EXPECT_GE(s.n, 19);  // a HELLO every 100 ms
}

// Power off after every single host frame: the controller then boots the old app (before START) or the complete, signed
// new one (after COMMIT); in between it stays in the loader (the new image is Pending, never committed without its
// signature), and a new session always finishes the update.
TEST(LoaderSession, PowerCutAtEveryStepStaysRecoverable)
{
    auto oldImg = makeImage(12288, "0.15.0", kBoard, 3);
    auto img    = makeImage(kSmallLen, "0.16.0", kBoard, 9);
    int total   = 0;
    {
        FakeFlash f;
        install(f, oldImg, true);
        Device d(f, kLayout, "1.0.0", Reason::Requested);
        Link l;
        Host h(l);
        l.dev        = &d;
        uint32_t now = 0;
        h.begin(img.data(), img.size(), kSigSmall, kBoard, now);
        ASSERT_EQ(run(h, l, now), Host::Phase::Done) << (h.error() ? h.error() : "");
        total = l.sent;
    }
    ASSERT_GT(total, 10);
    for (int cut = 1; cut <= total; ++cut)
    {
        FakeFlash f;
        install(f, oldImg, true);
        {
            Device d(f, kLayout, "1.0.0", Reason::Requested);
            Link l;
            Host h(l);
            l.dev        = &d;
            l.cutAfter   = cut;
            uint32_t now = 0;
            h.begin(img.data(), img.size(), kSigSmall, kBoard, now);
            run(h, l, now);
        }
        // Power back on: the boot check, as the loader's main() runs it.
        EXPECT_FALSE(checkApp(f, kLayout) == AppState::Verified) << "cut " << cut << ": nothing over the UART is committed unsigned";
        commitApp(f, kLayout);
        Header hd{};
        const AppState after = checkApp(f, kLayout, &hd);
        if (after == AppState::Committed)
        {
            EXPECT_TRUE(std::string(hd.version) == "0.15.0" || std::string(hd.version) == "0.16.0") << cut;
        }
        if (cut <= 1)
        {
            EXPECT_EQ(after, AppState::Committed) << "a HELLO alone changes nothing";
        }
        Device d2(f, kLayout, "1.0.0", after == AppState::Committed ? Reason::Sync : Reason::NoApp);
        Link l2;
        Host h2(l2);
        l2.dev       = &d2;
        uint32_t now = 0;
        h2.begin(img.data(), img.size(), kSigSmall, kBoard, now);
        ASSERT_EQ(run(h2, l2, now), Host::Phase::Done) << "cut " << cut << ": " << (h2.error() ? h2.error() : "");
        ASSERT_EQ(checkApp(f, kLayout, &hd), AppState::Committed);
        EXPECT_STREQ(hd.version, "0.16.0");
    }
}

// The loader commits only a release-signed image: a wrong signature leaves it Pending, which neither BOOT, the boot
// check nor the idle path ever starts.
TEST(LoaderSession, UnsignedImageIsNeverCommitted)
{
    FakeFlash f;
    install(f, makeImage(12288, "0.15.0", kBoard, 3), true);
    auto img = makeImage(kSmallLen, "0.16.0", kBoard, 9);
    Device d(f, kLayout, "1.0.0", Reason::Requested);
    Link l;
    Host h(l);
    l.dev        = &d;
    uint32_t now = 0;
    h.begin(img.data(), img.size(), kSigBig, kBoard, now);  // another image's signature
    EXPECT_EQ(run(h, l, now), Host::Phase::Failed);
    EXPECT_STREQ(h.error(), "signature");
    EXPECT_EQ(checkApp(f, kLayout), AppState::Pending);
    EXPECT_FALSE(commitApp(f, kLayout));
    EXPECT_EQ(st(ask(d, kBoot, {}, 200)), Status::NoApp);
    EXPECT_FALSE(d.bootNow());
    // The same image signed by a key the loader does not hold: refused the same way.
    FakeFlash g;
    Device e(g, Layout{kBase, kSize, kApp, kPage, kBoard, oac::kReleasePubKey, kEeprom}, "1.0.0", Reason::NoApp);
    Link m;
    Host h2(m);
    m.dev = &e;
    now   = 0;
    h2.begin(img.data(), img.size(), kSigSmall, kBoard, now);
    EXPECT_EQ(run(h2, m, now), Host::Phase::Failed);
    EXPECT_STREQ(h2.error(), "signature");
    EXPECT_EQ(checkApp(g, kLayout), AppState::Pending);
}

// An image signed under the retired "oafe-robin " domain (every release before the rename) is refused by the loader and
// by the host side, whoever holds the key: the domain is part of what is signed.
TEST(LoaderSession, RetiredDomainSignatureIsRefused)
{
    FakeFlash f;
    install(f, makeImage(12288, "0.15.0", kBoard, 3), true);
    auto img = makeImage(kSmallLen, "0.16.0", kBoard, 9);
    Device d(f, kLayout, "1.0.0", Reason::Requested);
    Link l;
    Host h(l);
    l.dev        = &d;
    uint32_t now = 0;
    h.begin(img.data(), img.size(), kSigSmall, kBoard, now);  // the same image with the current domain goes through
    EXPECT_EQ(run(h, l, now), Host::Phase::Done);

    FakeFlash g;
    install(g, makeImage(12288, "0.15.0", kBoard, 3), true);
    Device e(g, kLayout, "1.0.0", Reason::Requested);
    Link m;
    Host h2(m);
    m.dev = &e;
    now   = 0;
    h2.begin(img.data(), img.size(), kSigSmallOldDomain, kBoard, now);
    EXPECT_EQ(run(h2, m, now), Host::Phase::Failed);
    EXPECT_STREQ(h2.error(), "signature");
    EXPECT_EQ(checkApp(g, kLayout), AppState::Pending);
    EXPECT_FALSE(commitApp(g, kLayout));
}
