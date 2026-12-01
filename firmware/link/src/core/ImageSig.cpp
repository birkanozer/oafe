#include "core/ImageSig.hpp"

#include <cstring>

#include "OafeSig.hpp"

// The Ed25519 and SHA-512 code lives in the shared core (firmware/common/oafe_loader/src/OafeSig.cpp), which the
// controller's loader uses too.
namespace bridge::imagesig
{
namespace
{
int hexVal(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}
}  // namespace

void sha512(const uint8_t *msg, size_t n, uint8_t out[kDigestLen])
{
    oafe::sig::sha512(msg, n, out);
}

void signedMessage(const char *version, const uint8_t digest[kDigestLen], uint8_t out[kDigestLen])
{
    oafe::sig::signedMessage(oafe::sig::kBridgeDomain, version, digest, out);
}

void robinMessage(const char *version, const uint8_t digest[kDigestLen], uint8_t out[kDigestLen])
{
    oafe::sig::signedMessage(oafe::sig::kRobinDomain, version, digest, out);
}

bool verifyDigest(const uint8_t digest[kDigestLen], const uint8_t sig[kSigLen], const uint8_t pub[kPubLen])
{
    return oafe::sig::verifyDigest(digest, sig, pub);
}

bool parseSigHex(const char *s, size_t n, uint8_t sig[kSigLen])
{
    if (s == nullptr || n < 2 * kSigLen)
        return false;
    for (size_t i = 2 * kSigLen; i < n; ++i)
        if (s[i] != ' ' && s[i] != '\t' && s[i] != '\r' && s[i] != '\n')
            return false;
    uint8_t out[kSigLen];
    for (size_t i = 0; i < kSigLen; ++i)
    {
        const int hi = hexVal(s[2 * i]);
        const int lo = hexVal(s[2 * i + 1]);
        if (hi < 0 || lo < 0)
            return false;
        out[i] = static_cast<uint8_t>(hi * 16 + lo);
    }
    std::memcpy(sig, out, kSigLen);
    return true;
}
}  // namespace bridge::imagesig
