#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "core/Cert.hpp"

using namespace iris::cert;

namespace
{
std::vector<uint8_t> seq(size_t body)  // a complete DER SEQUENCE with `body` content bytes
{
    std::vector<uint8_t> v{0x30};
    if (body < 0x80)
        v.push_back(uint8_t(body));
    else if (body < 0x100)
        v.insert(v.end(), {0x81, uint8_t(body)});
    else
        v.insert(v.end(), {0x82, uint8_t(body >> 8), uint8_t(body)});
    v.resize(v.size() + body, 0x5A);
    return v;
}

Pair goodPair()
{
    Pair p;
    const auto k = seq(119), c = seq(400);  // 121 and 404 bytes: the real sizes' range
    std::memcpy(p.key, k.data(), k.size());
    std::memcpy(p.cert, c.data(), c.size());
    p.keyLen  = k.size();
    p.certLen = c.size();
    return p;
}

std::vector<uint8_t> goodBlob()
{
    const Pair p = goodPair();
    std::vector<uint8_t> b(kEntryMax);
    b.resize(pack(p, b.data(), b.size()));
    return b;
}
}  // namespace

TEST(CertNames, DnsNameAddsLocal)
{
    char b[32];
    EXPECT_EQ(dnsName("oac", b, sizeof(b)), 9u);
    EXPECT_STREQ(b, "oac.local");
}

TEST(CertNames, DnsNameRefusesEmptyAndTooLong)
{
    char b[9];
    EXPECT_EQ(dnsName("", b, sizeof(b)), 0u);
    EXPECT_EQ(dnsName(nullptr, b, sizeof(b)), 0u);
    EXPECT_EQ(dnsName("oac", b, sizeof(b)), 0u);  // "oac.local" + NUL needs 10
}

TEST(CertDates, FixedAndFormedForMbedTls)
{
    // YYYYMMDDhhmmss, digits only, and the end after the start; no clock is read anywhere.
    for (const char *d : {kNotBefore, kNotAfter})
    {
        ASSERT_EQ(std::strlen(d), 14u);
        for (const char *p = d; *p; ++p)
            EXPECT_TRUE(*p >= '0' && *p <= '9');
    }
    EXPECT_LT(std::strcmp(kNotBefore, kNotAfter), 0);
    EXPECT_LT(std::strcmp(kNotBefore, "20190701000000"), 0);  // before Apple's 825-day rule
    EXPECT_GT(std::strcmp(kNotAfter, "20700101000000"), 0);   // far
}

TEST(CertSerial, PositiveAndMinimal)
{
    for (int i = 0; i < 256; ++i)
    {
        uint8_t s[kSerialLen];
        std::memset(s, i, sizeof(s));
        fixSerial(s);
        EXPECT_EQ(s[0] & 0x80, 0);
        EXPECT_NE(s[0], 0);
    }
}

TEST(CertDer, CompleteMeansExactLength)
{
    for (size_t body : {0u, 5u, 127u, 128u, 255u, 256u, 600u})
    {
        auto v = seq(body);
        EXPECT_TRUE(derComplete(v.data(), v.size())) << body;
        EXPECT_FALSE(derComplete(v.data(), v.size() - 1)) << body;
        v.push_back(0);
        EXPECT_FALSE(derComplete(v.data(), v.size())) << body;
    }
    const uint8_t notSeq[] = {0x31, 0x00}, longForm[] = {0x30, 0x83, 0, 0, 0};
    EXPECT_FALSE(derComplete(notSeq, 2));
    EXPECT_FALSE(derComplete(longForm, 5));
    EXPECT_FALSE(derComplete(notSeq, 1));
}

TEST(CertEntry, RoundTrips)
{
    const auto b = goodBlob();
    ASSERT_EQ(b.size(), kHeader + 121 + 404u);
    EXPECT_EQ(b[0], kVersion);
    Pair q;
    ASSERT_EQ(unpack(b.data(), b.size(), q), Entry::Ok);
    const Pair p = goodPair();
    EXPECT_EQ(q.keyLen, p.keyLen);
    EXPECT_EQ(q.certLen, p.certLen);
    EXPECT_EQ(std::memcmp(q.key, p.key, p.keyLen), 0);
    EXPECT_EQ(std::memcmp(q.cert, p.cert, p.certLen), 0);
}

TEST(CertEntry, MissingIsNotDamaged)
{
    Pair q;
    EXPECT_EQ(unpack(nullptr, 0, q), Entry::Missing);
    const uint8_t b[] = {kVersion};
    EXPECT_EQ(unpack(b, 0, q), Entry::Missing);
}

TEST(CertEntry, OtherVersionIsRefused)
{
    for (int v : {0, 2, 255})
    {
        auto b = goodBlob();
        b[0]   = uint8_t(v);
        Pair q;
        EXPECT_EQ(unpack(b.data(), b.size(), q), Entry::Version) << v;
        EXPECT_EQ(q.keyLen, 0u);
    }
}

TEST(CertEntry, CutOrPaddedBlobIsRefused)
{
    const auto b = goodBlob();
    Pair q;
    for (size_t n : {size_t(1), size_t(3), kHeader, kHeader + 120, b.size() - 1})
        EXPECT_EQ(unpack(b.data(), n, q), Entry::Size) << n;
    auto padded = b;
    padded.push_back(0);
    EXPECT_EQ(unpack(padded.data(), padded.size(), q), Entry::Size);
    auto big = b;  // a length over its maximum
    big[1]   = uint8_t(kKeyMax + 1);
    EXPECT_EQ(unpack(big.data(), big.size(), q), Entry::Size);
}

TEST(CertEntry, HalfPairIsRefused)
{
    Pair p = goodPair();
    uint8_t b[kEntryMax];
    p.certLen = 0;
    EXPECT_EQ(pack(p, b, sizeof(b)), 0u);  // never written
    // a stored blob with a key and no certificate, and the reverse
    const auto k = seq(119), c = seq(400);
    std::vector<uint8_t> keyOnly = {kVersion, uint8_t(k.size()), 0, 0};
    keyOnly.insert(keyOnly.end(), k.begin(), k.end());
    std::vector<uint8_t> certOnly = {kVersion, 0, uint8_t(c.size() >> 8), uint8_t(c.size())};
    certOnly.insert(certOnly.end(), c.begin(), c.end());
    Pair q;
    EXPECT_EQ(unpack(keyOnly.data(), keyOnly.size(), q), Entry::Half);
    EXPECT_EQ(unpack(certOnly.data(), certOnly.size(), q), Entry::Half);
    const uint8_t headerOnly[] = {kVersion, 0, 0, 0};
    EXPECT_EQ(unpack(headerOnly, sizeof(headerOnly), q), Entry::Half);
}

TEST(CertEntry, DamagedDerIsRefused)
{
    for (size_t at : {kHeader, kHeader + 121})  // first byte of the key, then of the certificate
    {
        auto b = goodBlob();
        b[at]  = 0x31;
        Pair q;
        EXPECT_EQ(unpack(b.data(), b.size(), q), Entry::Der) << at;
        EXPECT_EQ(q.certLen, 0u);
    }
    auto b = goodBlob();
    b[kHeader + 1] ^= 0x04;  // the key's own length no longer fills it
    Pair q;
    EXPECT_EQ(unpack(b.data(), b.size(), q), Entry::Der);
}

TEST(CertEntry, PackRefusesWhatCannotBeStored)
{
    Pair p = goodPair();
    uint8_t small[10];
    EXPECT_EQ(pack(p, small, sizeof(small)), 0u);
    p.keyLen = kKeyMax + 1;
    uint8_t b[kEntryMax + 8];
    EXPECT_EQ(pack(p, b, sizeof(b)), 0u);
}

TEST(CertPair, WipeZeroesBothBuffers)
{
    Pair p = goodPair();
    p.wipe();
    EXPECT_EQ(p.keyLen, 0u);
    EXPECT_EQ(p.certLen, 0u);
    for (uint8_t b : p.key)
        EXPECT_EQ(b, 0);
    for (uint8_t b : p.cert)
        EXPECT_EQ(b, 0);
}

TEST(CertEntry, FailureWipesTheOutput)
{
    Pair q = goodPair();
    const uint8_t bad[] = {9, 0, 0, 0};
    EXPECT_EQ(unpack(bad, sizeof(bad), q), Entry::Version);
    EXPECT_EQ(q.keyLen, 0u);
    EXPECT_EQ(q.key[0], 0);
}
