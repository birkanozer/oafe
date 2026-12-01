#pragma once

#include <cstddef>
#include <cstdint>

// Release signatures (tools/sign_release.py): Ed25519 (RFC 8032, pure) over a 64-byte message,
// SHA-512(domain + version + one NUL byte + SHA-512 of the whole file). Domains: "oae-bridge " for the bridge image (kept
// from before the OAFE rename: bridges in the field verify it), "oafe-robin " for controller images. Verify side only,
// after TweetNaCl: small and slow (a few hundred ms on the ESP32-S3, about a second on a 72 MHz Cortex-M3), not
// constant time (it only checks public data).
namespace oafe::sig
{
constexpr size_t kSigLen    = 64;
constexpr size_t kPubLen    = 32;
constexpr size_t kDigestLen = 64;
constexpr const char *kBridgeDomain = "oae-bridge ";
constexpr const char *kRobinDomain  = "oafe-robin ";

// FIPS 180-4 SHA-512, fed in pieces.
class Sha512
{
  public:
    Sha512();
    void add(const uint8_t *p, size_t n);
    void finish(uint8_t out[kDigestLen]);

  private:
    unsigned long long z_[8];
    uint8_t buf_[128];
    size_t fill_ = 0;
    unsigned long long total_ = 0;
};
void sha512(const uint8_t *msg, size_t n, uint8_t out[kDigestLen]);

// The signed message; version as in the .sig file ("0.16.0"), at most 15 characters used.
void signedMessage(const char *domain, const char *version, const uint8_t digest[kDigestLen], uint8_t out[kDigestLen]);

// True when sig is the Ed25519 signature of the 64-byte message `digest` under `pub`.
bool verifyDigest(const uint8_t digest[kDigestLen], const uint8_t sig[kSigLen], const uint8_t pub[kPubLen]);
}  // namespace oafe::sig
