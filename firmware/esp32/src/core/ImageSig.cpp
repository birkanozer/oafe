#include "core/ImageSig.hpp"

#include <cstring>

// Verify-only Ed25519 after TweetNaCl (public domain): field elements are 16 limbs of 16 bits in int64.
namespace bridge::imagesig
{
namespace
{
using i64 = long long;
using u64 = unsigned long long;
using gf  = i64[16];

// ---- SHA-512 ----
constexpr u64 kK[80] = {
    0x428a2f98d728ae22ULL, 0x7137449123ef65cdULL, 0xb5c0fbcfec4d3b2fULL, 0xe9b5dba58189dbbcULL, 0x3956c25bf348b538ULL,
    0x59f111f1b605d019ULL, 0x923f82a4af194f9bULL, 0xab1c5ed5da6d8118ULL, 0xd807aa98a3030242ULL, 0x12835b0145706fbeULL,
    0x243185be4ee4b28cULL, 0x550c7dc3d5ffb4e2ULL, 0x72be5d74f27b896fULL, 0x80deb1fe3b1696b1ULL, 0x9bdc06a725c71235ULL,
    0xc19bf174cf692694ULL, 0xe49b69c19ef14ad2ULL, 0xefbe4786384f25e3ULL, 0x0fc19dc68b8cd5b5ULL, 0x240ca1cc77ac9c65ULL,
    0x2de92c6f592b0275ULL, 0x4a7484aa6ea6e483ULL, 0x5cb0a9dcbd41fbd4ULL, 0x76f988da831153b5ULL, 0x983e5152ee66dfabULL,
    0xa831c66d2db43210ULL, 0xb00327c898fb213fULL, 0xbf597fc7beef0ee4ULL, 0xc6e00bf33da88fc2ULL, 0xd5a79147930aa725ULL,
    0x06ca6351e003826fULL, 0x142929670a0e6e70ULL, 0x27b70a8546d22ffcULL, 0x2e1b21385c26c926ULL, 0x4d2c6dfc5ac42aedULL,
    0x53380d139d95b3dfULL, 0x650a73548baf63deULL, 0x766a0abb3c77b2a8ULL, 0x81c2c92e47edaee6ULL, 0x92722c851482353bULL,
    0xa2bfe8a14cf10364ULL, 0xa81a664bbc423001ULL, 0xc24b8b70d0f89791ULL, 0xc76c51a30654be30ULL, 0xd192e819d6ef5218ULL,
    0xd69906245565a910ULL, 0xf40e35855771202aULL, 0x106aa07032bbd1b8ULL, 0x19a4c116b8d2d0c8ULL, 0x1e376c085141ab53ULL,
    0x2748774cdf8eeb99ULL, 0x34b0bcb5e19b48a8ULL, 0x391c0cb3c5c95a63ULL, 0x4ed8aa4ae3418acbULL, 0x5b9cca4f7763e373ULL,
    0x682e6ff3d6b2b8a3ULL, 0x748f82ee5defb2fcULL, 0x78a5636f43172f60ULL, 0x84c87814a1f0ab72ULL, 0x8cc702081a6439ecULL,
    0x90befffa23631e28ULL, 0xa4506cebde82bde9ULL, 0xbef9a3f7b2c67915ULL, 0xc67178f2e372532bULL, 0xca273eceea26619cULL,
    0xd186b8c721c0c207ULL, 0xeada7dd6cde0eb1eULL, 0xf57d4f7fee6ed178ULL, 0x06f067aa72176fbaULL, 0x0a637dc5a2c898a6ULL,
    0x113f9804bef90daeULL, 0x1b710b35131c471bULL, 0x28db77f523047d84ULL, 0x32caab7b40c72493ULL, 0x3c9ebe0a15c9bebcULL,
    0x431d67c49c100d4cULL, 0x4cc5d4becb3e42b6ULL, 0x597f299cfc657e2aULL, 0x5fcb6fab3ad6faecULL, 0x6c44198c4a475817ULL};
constexpr u64 kIv[8] = {0x6a09e667f3bcc908ULL, 0xbb67ae8584caa73bULL, 0x3c6ef372fe94f82bULL, 0xa54ff53a5f1d36f1ULL,
                        0x510e527fade682d1ULL, 0x9b05688c2b3e6c1fULL, 0x1f83d9abfb41bd6bULL, 0x5be0cd19137e2179ULL};

u64 load64(const uint8_t *x)
{
    u64 u = 0;
    for (int i = 0; i < 8; ++i)
        u = (u << 8) | x[i];
    return u;
}

void store64(uint8_t *x, u64 u)
{
    for (int i = 7; i >= 0; --i)
    {
        x[i] = static_cast<uint8_t>(u);
        u >>= 8;
    }
}

u64 rotr(u64 x, int c)
{
    return (x >> c) | (x << (64 - c));
}

// One 128-byte block into the state z.
void block(u64 z[8], const uint8_t *m)
{
    u64 w[80];
    for (int i = 0; i < 16; ++i)
        w[i] = load64(m + 8 * i);
    for (int i = 16; i < 80; ++i)
    {
        const u64 s0 = rotr(w[i - 15], 1) ^ rotr(w[i - 15], 8) ^ (w[i - 15] >> 7);
        const u64 s1 = rotr(w[i - 2], 19) ^ rotr(w[i - 2], 61) ^ (w[i - 2] >> 6);
        w[i]         = w[i - 16] + s0 + w[i - 7] + s1;
    }
    u64 a = z[0], b = z[1], c = z[2], d = z[3], e = z[4], f = z[5], g = z[6], h = z[7];
    for (int i = 0; i < 80; ++i)
    {
        const u64 t1 = h + (rotr(e, 14) ^ rotr(e, 18) ^ rotr(e, 41)) + ((e & f) ^ (~e & g)) + kK[i] + w[i];
        const u64 t2 = (rotr(a, 28) ^ rotr(a, 34) ^ rotr(a, 39)) + ((a & b) ^ (a & c) ^ (b & c));
        h            = g;
        g            = f;
        f            = e;
        e            = d + t1;
        d            = c;
        c            = b;
        b            = a;
        a            = t1 + t2;
    }
    z[0] += a;
    z[1] += b;
    z[2] += c;
    z[3] += d;
    z[4] += e;
    z[5] += f;
    z[6] += g;
    z[7] += h;
}

// ---- GF(2^255 - 19) ----
constexpr gf kGf0 = {0};
constexpr gf kGf1 = {1};
constexpr gf kD   = {0x78a3, 0x1359, 0x4dca, 0x75eb, 0xd8ab, 0x4141, 0x0a4d, 0x0070,
                     0xe898, 0x7779, 0x4079, 0x8cc7, 0xfe73, 0x2b6f, 0x6cee, 0x5203};
constexpr gf kD2  = {0xf159, 0x26b2, 0x9b94, 0xebd6, 0xb156, 0x8283, 0x149a, 0x00e0,
                     0xd130, 0xeef3, 0x80f2, 0x198e, 0xfce7, 0x56df, 0xd9dc, 0x2406};
constexpr gf kX   = {0xd51a, 0x8f25, 0x2d60, 0xc956, 0xa7b2, 0x9525, 0xc760, 0x692c,
                     0xdc5c, 0xfdd6, 0xe231, 0xc0a4, 0x53fe, 0xcd6e, 0x36d3, 0x2169};
constexpr gf kY   = {0x6658, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666,
                     0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666};
constexpr gf kI   = {0xa0b0, 0x4a0e, 0x1b27, 0xc4ee, 0xe478, 0xad2f, 0x1806, 0x2f43,
                     0xd7a7, 0x3dfb, 0x0099, 0x2b4d, 0xdf0b, 0x4fc1, 0x2480, 0x2b83};

void set(gf r, const gf a)
{
    for (int i = 0; i < 16; ++i)
        r[i] = a[i];
}

void carry(gf o)
{
    for (int i = 0; i < 16; ++i)
    {
        o[i] += 1LL << 16;
        const i64 c = o[i] >> 16;  // arithmetic shift (GCC)
        if (i < 15)
            o[i + 1] += c - 1;
        else
            o[0] += 38 * (c - 1);
        o[i] -= c * 65536;
    }
}

void cselect(gf p, gf q, int b)  // swaps p and q when b is 1
{
    const i64 c = ~static_cast<i64>(b - 1);
    for (int i = 0; i < 16; ++i)
    {
        const i64 t = c & (p[i] ^ q[i]);
        p[i] ^= t;
        q[i] ^= t;
    }
}

void pack(uint8_t *o, const gf n)
{
    gf m, t;
    set(t, n);
    carry(t);
    carry(t);
    carry(t);
    for (int j = 0; j < 2; ++j)
    {
        m[0] = t[0] - 0xffed;
        for (int i = 1; i < 15; ++i)
        {
            m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1);
            m[i - 1] &= 0xffff;
        }
        m[15]       = t[15] - 0x7fff - ((m[14] >> 16) & 1);
        const int b = static_cast<int>((m[15] >> 16) & 1);
        m[14] &= 0xffff;
        cselect(t, m, 1 - b);
    }
    for (int i = 0; i < 16; ++i)
    {
        o[2 * i]     = static_cast<uint8_t>(t[i] & 0xff);
        o[2 * i + 1] = static_cast<uint8_t>(t[i] >> 8);
    }
}

bool equal32(const uint8_t *x, const uint8_t *y)
{
    return std::memcmp(x, y, 32) == 0;
}

bool neq(const gf a, const gf b)
{
    uint8_t c[32], d[32];
    pack(c, a);
    pack(d, b);
    return !equal32(c, d);
}

uint8_t parity(const gf a)
{
    uint8_t d[32];
    pack(d, a);
    return d[0] & 1;
}

void unpack(gf o, const uint8_t *n)
{
    for (int i = 0; i < 16; ++i)
        o[i] = n[2 * i] + (static_cast<i64>(n[2 * i + 1]) << 8);
    o[15] &= 0x7fff;
}

void add(gf o, const gf a, const gf b)
{
    for (int i = 0; i < 16; ++i)
        o[i] = a[i] + b[i];
}

void sub(gf o, const gf a, const gf b)
{
    for (int i = 0; i < 16; ++i)
        o[i] = a[i] - b[i];
}

void mul(gf o, const gf a, const gf b)
{
    i64 t[31] = {0};
    for (int i = 0; i < 16; ++i)
        for (int j = 0; j < 16; ++j)
            t[i + j] += a[i] * b[j];
    for (int i = 0; i < 15; ++i)
        t[i] += 38 * t[i + 16];
    for (int i = 0; i < 16; ++i)
        o[i] = t[i];
    carry(o);
    carry(o);
}

void sq(gf o, const gf a)
{
    mul(o, a, a);
}

void pow2523(gf o, const gf i)  // i^((p-5)/8)
{
    gf c;
    set(c, i);
    for (int a = 250; a >= 0; --a)
    {
        sq(c, c);
        if (a != 1)
            mul(c, c, i);
    }
    set(o, c);
}

void inv(gf o, const gf i)  // i^(p-2)
{
    gf c;
    set(c, i);
    for (int a = 253; a >= 0; --a)
    {
        sq(c, c);
        if (a != 2 && a != 4)
            mul(c, c, i);
    }
    set(o, c);
}

// ---- Edwards points (X, Y, Z, T) ----
void padd(gf p[4], gf q[4])  // p += q
{
    gf a, b, c, d, t, e, f, g, h;
    sub(a, p[1], p[0]);
    sub(t, q[1], q[0]);
    mul(a, a, t);
    add(b, p[0], p[1]);
    add(t, q[0], q[1]);
    mul(b, b, t);
    mul(c, p[3], q[3]);
    mul(c, c, kD2);
    mul(d, p[2], q[2]);
    add(d, d, d);
    sub(e, b, a);
    sub(f, d, c);
    add(g, d, c);
    add(h, b, a);
    mul(p[0], e, f);
    mul(p[1], h, g);
    mul(p[2], g, f);
    mul(p[3], e, h);
}

void cswap(gf p[4], gf q[4], int b)
{
    for (int i = 0; i < 4; ++i)
        cselect(p[i], q[i], b);
}

void packPoint(uint8_t *r, gf p[4])
{
    gf tx, ty, zi;
    inv(zi, p[2]);
    mul(tx, p[0], zi);
    mul(ty, p[1], zi);
    pack(r, ty);
    r[31] ^= static_cast<uint8_t>(parity(tx) << 7);
}

void scalarmult(gf p[4], gf q[4], const uint8_t *s)
{
    set(p[0], kGf0);
    set(p[1], kGf1);
    set(p[2], kGf1);
    set(p[3], kGf0);
    for (int i = 255; i >= 0; --i)
    {
        const int b = (s[i / 8] >> (i & 7)) & 1;
        cswap(p, q, b);
        padd(q, p);
        padd(p, p);
        cswap(p, q, b);
    }
}

void scalarbase(gf p[4], const uint8_t *s)
{
    gf q[4];
    set(q[0], kX);
    set(q[1], kY);
    set(q[2], kGf1);
    mul(q[3], kX, kY);
    scalarmult(p, q, s);
}

// The group order L, little endian.
constexpr i64 kL[32] = {0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14,
                        0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0x10};

void modL(uint8_t *r, i64 x[64])
{
    i64 c;
    for (int i = 63; i >= 32; --i)
    {
        c     = 0;
        int j = i - 32;
        for (; j < i - 12; ++j)
        {
            x[j] += c - 16 * x[i] * kL[j - (i - 32)];
            c = (x[j] + 128) >> 8;
            x[j] -= c * 256;
        }
        x[j] += c;
        x[i] = 0;
    }
    c = 0;
    for (int j = 0; j < 32; ++j)
    {
        x[j] += c - (x[31] >> 4) * kL[j];
        c = x[j] >> 8;
        x[j] &= 255;
    }
    for (int j = 0; j < 32; ++j)
        x[j] -= c * kL[j];
    for (int i = 0; i < 32; ++i)
    {
        x[i + 1] += x[i] >> 8;
        r[i] = static_cast<uint8_t>(x[i] & 255);
    }
}

void reduce(uint8_t *r)  // 64 bytes in, r[0..31] = value mod L
{
    i64 x[64];
    for (int i = 0; i < 64; ++i)
        x[i] = r[i];
    std::memset(r, 0, 64);
    modL(r, x);
}

// -A from its 32-byte encoding; false when it is not a curve point.
bool unpackNeg(gf r[4], const uint8_t p[32])
{
    gf t, chk, num, den, den2, den4, den6;
    set(r[2], kGf1);
    unpack(r[1], p);
    sq(num, r[1]);
    mul(den, num, kD);
    sub(num, num, r[2]);
    add(den, r[2], den);
    sq(den2, den);
    sq(den4, den2);
    mul(den6, den4, den2);
    mul(t, den6, num);
    mul(t, t, den);
    pow2523(t, t);
    mul(t, t, num);
    mul(t, t, den);
    mul(t, t, den);
    mul(r[0], t, den);
    sq(chk, r[0]);
    mul(chk, chk, den);
    if (neq(chk, num))
        mul(r[0], r[0], kI);
    sq(chk, r[0]);
    mul(chk, chk, den);
    if (neq(chk, num))
        return false;
    if (parity(r[0]) == (p[31] >> 7))
        sub(r[0], kGf0, r[0]);
    mul(r[3], r[0], r[1]);
    return true;
}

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
    u64 z[8];
    for (int i = 0; i < 8; ++i)
        z[i] = kIv[i];
    const size_t whole = n - n % 128;
    for (size_t off = 0; off < whole; off += 128)
        block(z, msg + off);
    uint8_t last[256] = {0};
    const size_t rest = n - whole;
    if (rest)
        std::memcpy(last, msg + whole, rest);
    last[rest]       = 0x80;
    const size_t len = rest < 112 ? 128 : 256;
    const u64 bits   = static_cast<u64>(n) << 3;
    last[len - 9]    = static_cast<uint8_t>(static_cast<u64>(n) >> 61);
    store64(last + len - 8, bits);
    block(z, last);
    if (len == 256)
        block(z, last + 128);
    for (int i = 0; i < 8; ++i)
        store64(out + 8 * i, z[i]);
}

void signedMessage(const char *version, const uint8_t digest[kDigestLen], uint8_t out[kDigestLen])
{
    // Kept from before the OAFE rename: bridges in the field verify exactly this prefix, a new one would refuse every
    // new image (tools/sign_release.py signs the same).
    static constexpr char kPrefix[] = "oae-bridge ";
    uint8_t m[sizeof(kPrefix) - 1 + 15 + 1 + kDigestLen];
    size_t n = sizeof(kPrefix) - 1;
    std::memcpy(m, kPrefix, n);
    const size_t v = std::strlen(version) < 15 ? std::strlen(version) : 15;
    std::memcpy(m + n, version, v);
    n += v;
    m[n++] = 0;
    std::memcpy(m + n, digest, kDigestLen);
    sha512(m, n + kDigestLen, out);
}

bool verifyDigest(const uint8_t digest[kDigestLen], const uint8_t sig[kSigLen], const uint8_t pub[kPubLen])
{
    // Ed25519: [S]B == R + [H(R || A || M)]A, checked as encode([H](-A) + [S]B) == R.
    gf p[4], q[4];
    if (!unpackNeg(q, pub))
        return false;
    uint8_t m[32 + 32 + kDigestLen];
    std::memcpy(m, sig, 32);
    std::memcpy(m + 32, pub, 32);
    std::memcpy(m + 64, digest, kDigestLen);
    uint8_t h[64];
    sha512(m, sizeof(m), h);
    reduce(h);
    scalarmult(p, q, h);
    scalarbase(q, sig + 32);
    padd(p, q);
    uint8_t t[32];
    packPoint(t, p);
    return equal32(sig, t);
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
