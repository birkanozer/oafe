// The device builds with -Os, which leaves the DCT's and colour conversion's inner loops slow; at O2 they unroll and
// inline (as core/Calib). Host builds keep their flags.
#if defined(__XTENSA__)
#pragma GCC optimize("O2")
#endif
#include "core/Jpeg.hpp"

#include <cmath>
#include <cstring>

namespace bridge
{
namespace
{
// Zigzag position k -> natural (row-major) index.
const uint8_t kZigzag[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
                             41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
                             30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

// ITU-T T.81 Annex K.1 quantisation tables (natural order).
const uint8_t kQLum[64] = {16, 11, 10, 16, 24,  40,  51,  61,  12, 12, 14, 19, 26,  58,  60,  55,
                           14, 13, 16, 24, 40,  57,  69,  56,  14, 17, 22, 29, 51,  87,  80,  62,
                           18, 22, 37, 56, 68,  109, 103, 77,  24, 35, 55, 64, 81,  104, 113, 92,
                           49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99};
const uint8_t kQChr[64] = {17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99, 24, 26, 56, 99, 99, 99,
                           99, 99, 47, 66, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99,
                           99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99};

// Annex K.3 Huffman tables: code counts per length 1..16, then the values.
const uint8_t kDcLumBits[16] = {0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0};
const uint8_t kDcChrBits[16] = {0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0};
const uint8_t kDcVals[12]    = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
const uint8_t kAcLumBits[16] = {0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7d};
const uint8_t kAcLumVals[162] = {
    0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07, 0x22, 0x71, 0x14,
    0x32, 0x81, 0x91, 0xa1, 0x08, 0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0, 0x24, 0x33, 0x62, 0x72, 0x82, 0x09,
    0x0a, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a,
    0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65,
    0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88,
    0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9,
    0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca,
    0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea,
    0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa};
const uint8_t kAcChrBits[16] = {0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77};
const uint8_t kAcChrVals[162] = {
    0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71, 0x13, 0x22, 0x32,
    0x81, 0x08, 0x14, 0x42, 0x91, 0xa1, 0xb1, 0xc1, 0x09, 0x23, 0x33, 0x52, 0xf0, 0x15, 0x62, 0x72, 0xd1, 0x0a, 0x16,
    0x24, 0x34, 0xe1, 0x25, 0xf1, 0x17, 0x18, 0x19, 0x1a, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x35, 0x36, 0x37, 0x38, 0x39,
    0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64,
    0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x82, 0x83, 0x84, 0x85, 0x86,
    0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7,
    0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8,
    0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9,
    0xea, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa};

struct Code
{
    uint16_t code;
    uint8_t len;
};
struct Tables
{
    Code dc[2][12];
    Code ac[2][256];
    float cosT[8][8];  // c(u)/2 * cos((2x+1) u pi / 16): the orthonormal 8-point DCT-II
    Tables()
    {
        build(kDcLumBits, kDcVals, dc[0]);
        build(kDcChrBits, kDcVals, dc[1]);
        build(kAcLumBits, kAcLumVals, ac[0]);
        build(kAcChrBits, kAcChrVals, ac[1]);
        for (int u = 0; u < 8; ++u)
            for (int x = 0; x < 8; ++x)
                cosT[u][x] = static_cast<float>((u == 0 ? std::sqrt(0.5) : 1.0) * 0.5 *
                                                std::cos((2 * x + 1) * u * 3.14159265358979323846 / 16));
    }
    // Annex C: canonical codes from the counts per length.
    static void build(const uint8_t *bits, const uint8_t *vals, Code *out)
    {
        uint16_t code = 0;
        int k         = 0;
        for (int len = 1; len <= 16; ++len)
        {
            for (int i = 0; i < bits[len - 1]; ++i)
                out[vals[k++]] = Code{code++, static_cast<uint8_t>(len)};
            code = static_cast<uint16_t>(code << 1);
        }
    }
};
const Tables &tables()
{
    static const Tables t;
    return t;
}

int category(int v)
{
    int a = v < 0 ? -v : v, n = 0;
    while (a)
    {
        ++n;
        a >>= 1;
    }
    return n;
}
}  // namespace

bool JpegWriter::put(uint8_t b)
{
    out_[outLen_++] = b;
    if (outLen_ == outCap_)
    {
        ok_     = ok_ && sink_(ctx_, out_, outLen_);
        outLen_ = 0;
    }
    return ok_;
}

bool JpegWriter::putBits(uint32_t bits, int n)
{
    bitBuf_ = (bitBuf_ << n) | (bits & ((1u << n) - 1));
    bitCnt_ += n;
    while (bitCnt_ >= 8)
    {
        const uint8_t b = static_cast<uint8_t>(bitBuf_ >> (bitCnt_ - 8));
        bitCnt_ -= 8;
        put(b);
        if (b == 0xFF)
            put(0);  // byte stuffing
    }
    bitBuf_ &= (1u << bitCnt_) - 1;
    return ok_;
}

bool JpegWriter::marker(const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; ++i)
        put(p[i]);
    return ok_;
}

bool JpegWriter::begin(int w, int h, int quality, uint8_t *out, size_t outCap, Sink sink, void *ctx, bool chroma420,
                       const uint8_t *app1, size_t app1Len)
{
    ok_ = w >= 1 && w <= 65535 && h >= 1 && h <= 65535 && out && outCap >= 64 && sink &&
          (!app1 || (app1Len >= 4 && app1[0] == 0xFF && app1[1] == 0xE1 && ((app1[2] << 8) | app1[3]) + 2u == app1Len));
    if (!ok_)
        return false;
    w_ = w, h_ = h, rowsDone_ = 0, bitBuf_ = 0, bitCnt_ = 0, out_ = out, outCap_ = outCap, outLen_ = 0, sink_ = sink;
    mcu_ = chroma420 ? 16 : 8;
    ctx_ = ctx;
    dc_[0] = dc_[1] = dc_[2] = 0;
    const int q     = quality < 1 ? 1 : quality > 100 ? 100 : quality;
    const int scale = q < 50 ? 5000 / q : 200 - 2 * q;  // IJG
    for (int i = 0; i < 64; ++i)
    {
        const int y = (kQLum[i] * scale + 50) / 100, c = (kQChr[i] * scale + 50) / 100;
        qY_[i]      = static_cast<uint8_t>(y < 1 ? 1 : y > 255 ? 255 : y);
        qC_[i]      = static_cast<uint8_t>(c < 1 ? 1 : c > 255 ? 255 : c);
        fY_[i]      = 1.0f / qY_[i];
        fC_[i]      = 1.0f / qC_[i];
    }
    static const uint8_t soi[] = {0xFF, 0xD8, 0xFF, 0xE0, 0, 16, 'J', 'F', 'I', 'F', 0, 1, 1, 0, 0, 1, 0, 1, 0, 0};
    if (app1)
    {
        marker(soi, 2);
        marker(app1, app1Len);
    }
    else
        marker(soi, sizeof(soi));
    // DQT: both tables, zigzag order.
    static const uint8_t dqt[] = {0xFF, 0xDB, 0, 132};
    marker(dqt, sizeof(dqt));
    put(0);
    for (int k = 0; k < 64; ++k)
        put(qY_[kZigzag[k]]);
    put(1);
    for (int k = 0; k < 64; ++k)
        put(qC_[kZigzag[k]]);
    // SOF0: 8 bits, h, w, three components, Y 1x1 (2x2 with chroma420) table 0, Cb and Cr 1x1 table 1.
    const uint8_t sof[] = {0xFF, 0xC0, 0, 17, 8, static_cast<uint8_t>(h >> 8), static_cast<uint8_t>(h),
                           static_cast<uint8_t>(w >> 8), static_cast<uint8_t>(w), 3, 1,
                           static_cast<uint8_t>(chroma420 ? 0x22 : 0x11), 0, 2, 0x11, 1, 3, 0x11, 1};
    marker(sof, sizeof(sof));
    // DHT: DC 0, AC 0, DC 1, AC 1.
    const struct
    {
        uint8_t cls;
        const uint8_t *bits;
        const uint8_t *vals;
        int n;
    } dht[] = {{0x00, kDcLumBits, kDcVals, 12}, {0x10, kAcLumBits, kAcLumVals, 162}, {0x01, kDcChrBits, kDcVals, 12},
               {0x11, kAcChrBits, kAcChrVals, 162}};
    for (const auto &t : dht)
    {
        const int len = 2 + 1 + 16 + t.n;
        const uint8_t head[] = {0xFF, 0xC4, static_cast<uint8_t>(len >> 8), static_cast<uint8_t>(len), t.cls};
        marker(head, sizeof(head));
        marker(t.bits, 16);
        marker(t.vals, static_cast<size_t>(t.n));
    }
    static const uint8_t sos[] = {0xFF, 0xDA, 0, 12, 3, 1, 0x00, 2, 0x11, 3, 0x11, 0, 63, 0};
    marker(sos, sizeof(sos));
    return ok_;
}

bool JpegWriter::block(const float *in, const uint8_t *, int comp)
{
    const Tables &t = tables();
    float rows[64];
    for (int y = 0; y < 8; ++y)  // 1-D DCT of each row
        for (int u = 0; u < 8; ++u)
        {
            float s = 0;
            for (int x = 0; x < 8; ++x)
                s += in[y * 8 + x] * t.cosT[u][x];
            rows[y * 8 + u] = s;
        }
    const float *f = comp == 0 ? fY_ : fC_;
    int coef[64];  // natural order, quantised
    for (int u = 0; u < 8; ++u)  // then of each column
        for (int v = 0; v < 8; ++v)
        {
            float s = 0;
            for (int y = 0; y < 8; ++y)
                s += rows[y * 8 + u] * t.cosT[v][y];
            const float q   = s * f[v * 8 + u];
            coef[v * 8 + u] = static_cast<int>(q + (q < 0 ? -0.5f : 0.5f));  // lround without a call per coefficient
        }
    const int tab = comp == 0 ? 0 : 1;
    // DC: difference to the previous block of this component.
    const int diff = coef[0] - dc_[comp];
    dc_[comp]      = coef[0];
    int cat        = category(diff);
    putBits(t.dc[tab][cat].code, t.dc[tab][cat].len);
    if (cat)
        putBits(static_cast<uint32_t>(diff < 0 ? diff + (1 << cat) - 1 : diff), cat);
    // AC: zero runs, ZRL for 16 zeros, EOB after the last non-zero.
    int last = 63;
    while (last > 0 && coef[kZigzag[last]] == 0)
        --last;
    int run = 0;
    for (int k = 1; k <= last; ++k)
    {
        const int v = coef[kZigzag[k]];
        if (v == 0)
        {
            ++run;
            continue;
        }
        while (run >= 16)
        {
            putBits(t.ac[tab][0xF0].code, t.ac[tab][0xF0].len);
            run -= 16;
        }
        cat           = category(v);
        const int sym = (run << 4) | cat;
        putBits(t.ac[tab][sym].code, t.ac[tab][sym].len);
        putBits(static_cast<uint32_t>(v < 0 ? v + (1 << cat) - 1 : v), cat);
        run = 0;
    }
    if (last < 63)
        putBits(t.ac[tab][0x00].code, t.ac[tab][0x00].len);
    return ok_;
}

bool JpegWriter::addRows(const uint8_t *rgb, size_t stride, int rows)
{
    if (!ok_ || rows < 1 || rowsDone_ + rows > h_ || (rows % mcu_ != 0 && rowsDone_ + rows != h_))
        return ok_ = false;
    float Y[4][64], Cb[64], Cr[64];
    const int m = mcu_;  // 8: one Y block per MCU, 16: four, each MCU's chroma the mean of 2x2
    for (int band = 0; band < rows && ok_; band += m)
    {
        const int n = rows - band < m ? rows - band : m;  // rows in this band; the rest repeats the last one
        for (int bx = 0; bx < w_ && ok_; bx += m)
        {
            if (m == 16)
                std::memset(Cb, 0, sizeof(Cb)), std::memset(Cr, 0, sizeof(Cr));
            for (int y = 0; y < m; ++y)
            {
                const uint8_t *row = rgb + static_cast<size_t>(band + (y < n ? y : n - 1)) * stride;
                for (int x = 0; x < m; ++x)
                {
                    const int px  = bx + x < w_ ? bx + x : w_ - 1;  // right edge: repeat the last column
                    const float r = row[3 * px], g = row[3 * px + 1], b = row[3 * px + 2];
                    const float cb = -0.168736f * r - 0.331264f * g + 0.5f * b;
                    const float cr = 0.5f * r - 0.418688f * g - 0.081312f * b;
                    Y[(y >> 3) * 2 + (x >> 3)][(y & 7) * 8 + (x & 7)] = 0.299f * r + 0.587f * g + 0.114f * b - 128.0f;
                    if (m == 8)
                        Cb[y * 8 + x] = cb, Cr[y * 8 + x] = cr;
                    else
                        Cb[(y >> 1) * 8 + (x >> 1)] += 0.25f * cb, Cr[(y >> 1) * 8 + (x >> 1)] += 0.25f * cr;
                }
            }
            for (int k = 0; k < (m == 16 ? 4 : 1); ++k)
                block(Y[k], qY_, 0);
            block(Cb, qC_, 1);
            block(Cr, qC_, 2);
        }
    }
    rowsDone_ += rows;
    return ok_;
}

bool JpegWriter::end()
{
    if (!ok_ || rowsDone_ != h_)
        return ok_ = false;
    if (bitCnt_ > 0)
        putBits((1u << (8 - bitCnt_)) - 1, 8 - bitCnt_);  // pad with 1 bits
    put(0xFF);
    put(0xD9);
    if (ok_ && outLen_ > 0)
        ok_ = sink_(ctx_, out_, outLen_);
    outLen_ = 0;
    return ok_;
}
}  // namespace bridge
