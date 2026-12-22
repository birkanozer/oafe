#pragma once

#include <cstddef>
#include <cstdint>

// The device's one TLS certificate (plans/m32-https/design.md "Certificate", H4): an ECDSA P-256 key and a self-signed
// certificate made at first boot and kept in NVS (net/Cert). This is the pure half: the names, the fixed dates, the
// stored entry and its checks. The entry is ONE NVS blob, so a pair is never half written: a write replaces the whole
// blob or none of it.
//
// Entry: [version][key length u8][cert length u16 BE][key DER][cert DER]. The version is kVersion; anything else (older or
// newer) counts as damaged and the pair is made again.
namespace iris::cert
{
constexpr uint8_t kVersion  = 1;
constexpr size_t kKeyMax    = 160;  // SEC1 ECPrivateKey with the public point, P-256: 121 bytes
constexpr size_t kCertMax   = 640;  // self-signed, P-256, SAN + key usage + SKI: ~420 bytes
constexpr size_t kHeader    = 4;
constexpr size_t kEntryMax  = kHeader + kKeyMax + kCertMax;
constexpr size_t kSerialLen = 16;

// Fixed validity (the clock may be unset at first boot). Far end date: the phone's own clock decides.
constexpr const char *kNotBefore = "20190101000000";  // Apple's 825-day limit is said to apply from 2019-07-01 on
constexpr const char *kNotAfter  = "20991231235959";

// The own access point's fixed address (the Arduino softAP default), the second name.
constexpr uint8_t kApIp[4] = {192, 168, 4, 1};

struct Pair
{
    uint8_t key[kKeyMax];
    uint8_t cert[kCertMax];
    size_t keyLen  = 0;
    size_t certLen = 0;
    void wipe();  // zeroes both buffers (not optimised away) and the lengths
};

// "oac" -> "oac.local". Returns the length, 0 when `host` is empty or does not fit in `cap` (with the NUL).
size_t dnsName(const char *host, char *out, size_t cap);

// A random serial made DER-minimal and positive: top bit clear, first byte not zero.
void fixSerial(uint8_t s[kSerialLen]);

// True when `d` is exactly one DER SEQUENCE (tag 0x30, a one or two byte length that fills `n`): catches a cut or padded
// blob before mbedTLS sees it.
bool derComplete(const uint8_t *d, size_t n);

enum class Entry : uint8_t
{
    Ok,
    Missing,  // nothing stored
    Version,  // another version byte
    Size,     // shorter or longer than its lengths say, or a length over its maximum
    Half,     // a key without a certificate, or the reverse
    Der       // key or certificate is not one complete DER SEQUENCE
};
const char *entryName(Entry e);

// Packs `p` into `out` (cap >= kEntryMax is always enough); returns the length, 0 when `p` is not a whole pair.
size_t pack(const Pair &p, uint8_t *out, size_t cap);
// Checks a stored blob and copies its key and certificate into `out` (wiped again on any failure).
Entry unpack(const uint8_t *blob, size_t n, Pair &out);
}  // namespace iris::cert
