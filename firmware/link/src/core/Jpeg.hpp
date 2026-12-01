#pragma once

#include <cstddef>
#include <cstdint>

// A small baseline JPEG encoder (JFIF, 8-bit YCbCr 4:4:4, the standard Annex K quantisation and Huffman tables)
// that takes the image eight rows at a time, so a full-size frame never has to sit in RAM (the session stack's colour
// JPEG, hw/Session). Written for this project from the JPEG standard (ITU-T T.81); GPL-3.0-or-later like the rest.
namespace bridge
{
class JpegWriter
{
public:
    // Called with encoded bytes as the output buffer fills and at the end; false aborts the encode.
    using Sink = bool (*)(void *ctx, const uint8_t *data, size_t n);

    // Writes the headers. w, h: 1..65535; quality 1..100 (IJG scaling of the Annex K tables); `out` (outCap >= 64
    // bytes) buffers the output between sink calls.
    bool begin(int w, int h, int quality, uint8_t *out, size_t outCap, Sink sink, void *ctx);
    // `rows` RGB rows (R, G, B bytes, w pixels each, `stride` bytes apart). Every call but the last brings a multiple
    // of 8 rows; the last may bring the rest (the bottom edge is padded by repeating the last row).
    bool addRows(const uint8_t *rgb, size_t stride, int rows);
    // Flushes the bits, writes EOI and hands the rest to the sink. False if fewer than h rows came or a sink failed.
    bool end();

private:
    bool put(uint8_t b);
    bool putBits(uint32_t bits, int n);
    bool marker(const uint8_t *p, size_t n);
    bool block(const float *in, const uint8_t *q, int comp);  // one 8x8 block: DCT, quantise, Huffman

    int w_ = 0, h_ = 0, rowsDone_ = 0;
    uint8_t qY_[64]{}, qC_[64]{};  // natural order
    float fY_[64]{}, fC_[64]{};    // 1 / q, natural order
    int dc_[3]{};
    uint32_t bitBuf_ = 0;
    int bitCnt_      = 0;
    uint8_t *out_    = nullptr;
    size_t outCap_ = 0, outLen_ = 0;
    Sink sink_ = nullptr;
    void *ctx_ = nullptr;
    bool ok_   = false;
};
}  // namespace bridge
