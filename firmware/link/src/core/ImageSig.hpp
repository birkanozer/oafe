#pragma once

#include <cstddef>
#include <cstdint>

// Signed bridge images (docs/architecture.md section 6 "Phone updates"). A release image is accepted only with an
// Ed25519 signature (RFC 8032, pure Ed25519) over signedMessage(version, SHA-512 of the whole image file), made by
// tools/sign_release.py with the release key that never enters the repo; the public half is cfg::kReleasePubKey.
// The version is signed with the image, so an old image cannot be passed off as a new one (rollback check, UpdateApi).
// The signature travels as `bridge-firmware.bin.sig`: "<version>:<128 hex digits>" and a newline (updapi::parseSigFile).
// The field and group code follows TweetNaCl (Bernstein et al., public domain), verify side only: small and slow
// (a verify is a few hundred ms on the ESP32-S3, once per update). Not constant time: it only checks public data.
namespace bridge::imagesig
{
constexpr size_t kSigLen    = 64;
constexpr size_t kPubLen    = 32;
constexpr size_t kDigestLen = 64;

void sha512(const uint8_t *msg, size_t n, uint8_t out[kDigestLen]);

// The 64-byte message that is signed: SHA-512("oae-bridge " + version + one NUL byte + image digest). `version` as in the
// .sig file ("0.13.0"), at most 15 characters.
void signedMessage(const char *version, const uint8_t digest[kDigestLen], uint8_t out[kDigestLen]);

// The same for a controller image (domain "oafe-robin "): the bridge checks a Robin image before it sends it, and the
// loader checks it again before it commits (docs/loader-protocol.md).
void robinMessage(const char *version, const uint8_t digest[kDigestLen], uint8_t out[kDigestLen]);

// True when `sig` is the Ed25519 signature of the 64-byte message `digest` under `pub`.
bool verifyDigest(const uint8_t digest[kDigestLen], const uint8_t sig[kSigLen], const uint8_t pub[kPubLen]);

// The signature part of a .sig file: exactly 128 hex digits (either case), then only optional whitespace.
bool parseSigHex(const char *s, size_t n, uint8_t sig[kSigLen]);
}  // namespace bridge::imagesig
