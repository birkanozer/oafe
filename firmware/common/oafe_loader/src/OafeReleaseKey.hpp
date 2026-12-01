#pragma once

#include <cstdint>

// The release key's public half: every bridge image and every controller image the loader commits must carry an
// Ed25519 signature by its private half, which never enters the repo (tools/sign_release.py, docs/wiki/Updates.md
// "Releases"; tools/sign_release.py reads this array). Fingerprint (SHA-256 of these 32 bytes):
// 9790389a4a995fd41e522c517e7a659437fa2d636586a0156c01bcc1cafd428d
namespace oafe
{
inline constexpr uint8_t kReleasePubKey[32] = {0x5e, 0xf7, 0x6a, 0xf9, 0x43, 0xd5, 0x1c, 0x30, 0xc5, 0x0e, 0x54, 0xbb, 0x25, 0xb1, 0x10, 0x91,
                                        0x8b, 0x05, 0x06, 0x10, 0xe4, 0xe8, 0xd5, 0x85, 0xe2, 0x7a, 0x36, 0x71, 0xf4, 0xc8, 0x16, 0x26};
}  // namespace oafe
