#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "core/ImageSig.hpp"

using namespace iris::imagesig;

namespace
{
// TEST ONLY key pair, never a release key: Ed25519 seed 00 01 02 .. 1f. The signature below was made by
// tools/make_loader_test_sigs.py (as sign_release.py sign_bytes does): Ed25519 over signedMessage("0.13.0", SHA-512).
constexpr uint8_t kTestPub[32] = {0x03, 0xa1, 0x07, 0xbf, 0xf3, 0xce, 0x10, 0xbe, 0x1d, 0x70, 0xdd, 0x18, 0xe7, 0x4b, 0xc0, 0x99,
                                  0x67, 0xe4, 0xd6, 0x30, 0x9b, 0xa5, 0x0d, 0x5f, 0x1d, 0xdc, 0x86, 0x64, 0x12, 0x55, 0x31, 0xb8};
// The same image signed by the same key under the retired domain "oae-bridge " (tools/make_loader_test_sigs.py).
constexpr const char *kOldDomainSigHex =
    "4f8713199a0a5a970b811e99c8fc322f7ea1618e20dacbcc5bcaa7fc70d831f3d8d67315f682483bf7be6b429168377629db2dbed3fad93cb47306898c5fa707";
constexpr const char *kTestSigHex =
    "b57693a5480f4ccd4f48a4ce779af52a652577492ae2848b0d839c37e1c14a7d673d8edab6641e52b8137178d4b9cb6c6ae6a27c434e4b3bebff13843838b806";

std::vector<uint8_t> testImage()  // 0xE9 then (i * 7 + 3) & 0xff for i = 1..299
{
    std::vector<uint8_t> v{0xE9};
    for (int i = 1; i < 300; ++i)
        v.push_back(static_cast<uint8_t>((i * 7 + 3) & 0xff));
    return v;
}

std::string hex(const uint8_t *p, size_t n)
{
    static const char *d = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; ++i)
    {
        s += d[p[i] >> 4];
        s += d[p[i] & 15];
    }
    return s;
}

std::string sha(const std::vector<uint8_t> &m)
{
    uint8_t out[64];
    sha512(m.data(), m.size(), out);
    return hex(out, 64);
}
}  // namespace

TEST(ImageSigTest, Sha512KnownAnswers)
{
    const std::vector<uint8_t> abc{'a', 'b', 'c'};
    EXPECT_EQ(sha(abc), "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f");
    std::vector<uint8_t> k1000;
    for (int i = 0; i < 1000; ++i)
        k1000.push_back(static_cast<uint8_t>(i));
    EXPECT_EQ(sha(k1000), "6cd2eda9bf9c0597129029b0054b81e433f6b8b7b499a75eb705efd74bac194149835b1d1a14c48be696e4d588456d512a22eae7aa1b57be2b56eae7d35e08cb");
    // Padding edges: 111 bytes fit one final block, 112 need two.
    EXPECT_EQ(sha(std::vector<uint8_t>(111, 0)), "77ddd3a542e530fd047b8977c657ba6ce72f1492e360b2b2212cd264e75ec03882e4ff0525517ab4207d14c70c2259ba88d4d335ee0e7e20543d22102ab1788c");
    EXPECT_EQ(sha(std::vector<uint8_t>(112, 0)), "2be2e788c8a8adeaa9c89a7f78904cacea6e39297d75e0573a73c756234534d6627ab4156b48a6657b29ab8beb73334040ad39ead81446bb09c70704ec707952");
    EXPECT_EQ(sha(testImage()), "970c44fa25ce1b578680b5d40630b419c6edabe4d122801ace651534135a0fae00a756f4c250abab3634fb5fe3f1f495dfa9e265f23a4ca7aff1c3abf3b854cd");
}

TEST(ImageSigTest, ToolSignatureVerifies)
{
    uint8_t sig[64], digest[64], msg[64];
    ASSERT_TRUE(parseSigHex(kTestSigHex, std::strlen(kTestSigHex), sig));
    const std::vector<uint8_t> img = testImage();
    sha512(img.data(), img.size(), digest);
    signedMessage("0.13.0", digest, msg);
    EXPECT_EQ(hex(msg, 64), "13e163e6ba716fcdcfc622cfa84559a0296e4bd4c02c8a00c02ee5fadd7d3e07b983db8fb675c9aa85fabcea69b0397b3d5f03aa59ba466de8edb9186ff761a5");
    EXPECT_TRUE(verifyDigest(msg, sig, kTestPub));
    EXPECT_FALSE(verifyDigest(digest, sig, kTestPub));  // the bare digest is not what was signed
}

// Every release signed before the rename carries the domain "oae-bridge ": it must verify as what it is (the fixture
// is genuine) and still never pass for a signature of the current domain.
TEST(ImageSigTest, RetiredDomainSignatureIsRefused)
{
    uint8_t sig[64], digest[64], msg[64], oldMsg[64];
    ASSERT_TRUE(parseSigHex(kOldDomainSigHex, std::strlen(kOldDomainSigHex), sig));
    const std::vector<uint8_t> img = testImage();
    sha512(img.data(), img.size(), digest);
    std::vector<uint8_t> m;
    for (const char *c = "oae-bridge 0.13.0"; *c; ++c)
        m.push_back(static_cast<uint8_t>(*c));
    m.push_back(0);
    m.insert(m.end(), digest, digest + 64);
    sha512(m.data(), m.size(), oldMsg);
    EXPECT_EQ(hex(oldMsg, 64), "a404b194278092996f4fa91ccb7c86ef1a3501ebee99fbb35c18fdca42b09fc5ab631a590845833eae0752626cbbf22dbfeb15fa22cf8566dd5e274e116c811f");
    EXPECT_TRUE(verifyDigest(oldMsg, sig, kTestPub));
    signedMessage("0.13.0", digest, msg);
    EXPECT_FALSE(verifyDigest(msg, sig, kTestPub));
    motusMessage("0.13.0", digest, msg);
    EXPECT_FALSE(verifyDigest(msg, sig, kTestPub));
}

TEST(ImageSigTest, VersionIsSigned)
{
    // The same image and signature under another version fail: an old image cannot be relabelled as new.
    uint8_t sig[64], digest[64], msg[64];
    ASSERT_TRUE(parseSigHex(kTestSigHex, std::strlen(kTestSigHex), sig));
    const std::vector<uint8_t> img = testImage();
    sha512(img.data(), img.size(), digest);
    for (const char *v : {"0.13.1", "0.14.0", "1.13.0", "0.13.00", ""})
    {
        signedMessage(v, digest, msg);
        EXPECT_FALSE(verifyDigest(msg, sig, kTestPub)) << v;
    }
}

TEST(ImageSigTest, AnyFlippedBitFails)
{
    uint8_t sig[64], digest[64], d[64];
    ASSERT_TRUE(parseSigHex(kTestSigHex, std::strlen(kTestSigHex), sig));
    std::vector<uint8_t> img = testImage();
    img[150] ^= 0x01;  // one bit of the image
    sha512(img.data(), img.size(), d);
    signedMessage("0.13.0", d, digest);
    EXPECT_FALSE(verifyDigest(digest, sig, kTestPub));
    img[150] ^= 0x01;
    sha512(img.data(), img.size(), d);
    signedMessage("0.13.0", d, digest);
    ASSERT_TRUE(verifyDigest(digest, sig, kTestPub));
    for (size_t i : {0u, 31u, 32u, 63u})  // R and S halves of the signature
    {
        uint8_t bad[64];
        std::memcpy(bad, sig, 64);
        bad[i] ^= 0x80;
        EXPECT_FALSE(verifyDigest(digest, bad, kTestPub)) << i;
    }
    uint8_t pub[32];
    std::memcpy(pub, kTestPub, 32);
    pub[5] ^= 0x04;  // another key
    EXPECT_FALSE(verifyDigest(digest, sig, pub));
    uint8_t zeros[64] = {0};
    EXPECT_FALSE(verifyDigest(digest, zeros, kTestPub));
}

TEST(ImageSigTest, RfcVectorEmptyMessageIsNotOurs)
{
    // RFC 8032 test 1 signs the empty message, not a 64-byte digest: the same key and signature must not pass here.
    const uint8_t pub[32] = {0xd7, 0x5a, 0x98, 0x01, 0x82, 0xb1, 0x0a, 0xb7, 0xd5, 0x4b, 0xfe, 0xd3, 0xc9, 0x64, 0x07, 0x3a,
                             0x0e, 0xe1, 0x72, 0xf3, 0xda, 0xa6, 0x23, 0x25, 0xaf, 0x02, 0x1a, 0x68, 0xf7, 0x07, 0x51, 0x1a};
    const char *sigHex =
        "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b";
    uint8_t sig[64], digest[64];
    ASSERT_TRUE(parseSigHex(sigHex, 128, sig));
    sha512(nullptr, 0, digest);
    EXPECT_FALSE(verifyDigest(digest, sig, pub));
}

TEST(ImageSigTest, ParseSigHex)
{
    uint8_t sig[64];
    std::string s(kTestSigHex);
    EXPECT_TRUE(parseSigHex((s + "\n").c_str(), s.size() + 1, sig));
    EXPECT_TRUE(parseSigHex((s + " \r\n").c_str(), s.size() + 3, sig));
    std::string upper = s;
    for (char &c : upper)
        c = static_cast<char>(c >= 'a' && c <= 'f' ? c - 32 : c);
    uint8_t sig2[64];
    EXPECT_TRUE(parseSigHex(upper.c_str(), upper.size(), sig2));
    EXPECT_EQ(std::memcmp(sig, sig2, 64), 0);
    EXPECT_FALSE(parseSigHex(s.c_str(), s.size() - 1, sig));            // short
    EXPECT_FALSE(parseSigHex((s + "0").c_str(), s.size() + 1, sig));    // long
    std::string bad = s;
    bad[10]         = 'g';
    EXPECT_FALSE(parseSigHex(bad.c_str(), bad.size(), sig));
    EXPECT_FALSE(parseSigHex(nullptr, 0, sig));
}
