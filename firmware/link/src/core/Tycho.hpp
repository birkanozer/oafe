#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/Solve.hpp"

// stars.bin built from the original Tycho-2 files (CDS I/259: tyc2.dat.00..19 and suppl_1.dat), byte for byte what
// firmware/link/tools/make_catalog.py writes with its defaults (VT 12, epoch 2027.0, 2 deg bands): the same record fields,
// proper motion, magnitude choice, tile layout, rounding (half to even, as Python's round), order within a tile and
// header. hw/Catalog downloads and gunzips the files on the bridge; this is the pure part (host-tested against the
// script's output on a fixture, test/test_core/tycho_fixture.inc from firmware/link/tools/make_tycho_fixture.py).
namespace bridge::tycho
{
constexpr double kBandDeg = 2.0;
constexpr double kMagMax  = 12.0;
constexpr double kEpoch   = 2027.0;
constexpr char kSource[]  = "Tycho-2 (Hog+ 2000), CDS I/259";
constexpr int kSources    = 21;  // tyc2.dat.00 .. tyc2.dat.19, then suppl_1.dat (index 20)
constexpr uint32_t kMinStars = 1500000;  // a whole build keeps about 2.0 million stars to VT 12; fewer: a source was cut

struct Layout
{
    std::vector<CatBand> bands;  // first tile and RA cells per 2 deg band, south to north
    uint32_t tiles = 0;
};
const Layout &layout();
// make_catalog.py move(): linear proper motion (mas/yr, RA times cos Dec) over `years`, then the RA wrap and the Dec
// clamp. Also the star names' fast movers (core/Stars matchNames).
void move(double ra, double dec, double pmRa, double pmDec, double years, double &raOut, double &decOut);

// One kept star: its tile, its stars.bin fields and its Tycho ID. 16 bytes when packed (the build's temp files).
struct Rec
{
    uint32_t tile;
    int16_t mag;   // VT (else BT) in mmag
    uint16_t x;    // RA offset in the cell, 0..65535
    uint16_t y;    // Dec offset in the band
    int16_t col;   // BT-VT in mmag, -32768 = unknown
    uint32_t tyc;  // packTyc, 0 = none
};
constexpr size_t kRecBytes = 16;
void packRec(const Rec &r, uint8_t out[kRecBytes]);
Rec unpackRec(const uint8_t in[kRecBytes]);
// make_catalog.py's order: tile, then (mag, x, y, col, tyc) as its tuple sort (the ID only orders full ties, so
// stars.bin is the same as before the IDs and stars.ids has one order).
bool recLess(const Rec &a, const Rec &b);

// ---- stars.ids: the Tycho ID of each stars.bin record, same order (make_catalog.py writes it beside stars.bin) ----
// Header 16 bytes: "OAETYCID", u32 version 1, u32 stars; then a u32 per star. A packed u32 (TYC1 1..9537 and TYC2
// 1..12121 fit 14 bits, TYC3 1..4 fits 3) is 4 bytes a star against 5 for u16+u16+u8: 8.0 MB for 2.0 million stars.
constexpr size_t kIdsHeadBytes = 16;
uint32_t packTyc(long tyc1, long tyc2, long tyc3);  // 0 when a part is out of range
void tycText(uint32_t id, char out[24]);            // "1234-5678-1", "" for 0
void idsHeader(uint32_t stars, uint8_t out[kIdsHeadBytes]);
bool idsCheckHead(const uint8_t *p, size_t n, uint64_t total, uint32_t &stars);  // magic, version, 16 + 4 * stars == total
void packStar(const Rec &r, uint8_t out[kCatStarBytes]);  // <HHhh: x, y, mag, col

// One line of tyc2.dat (suppl false) or suppl_1.dat (true), without or with its line end. False: not kept (fainter
// than kMagMax, no magnitude, no position).
bool parseLine(const char *line, size_t n, bool suppl, Rec &out);

// Decimal text of a fixed-width field as Python's float() reads it (blank: false). Exact: the digits as an integer
// divided by a power of ten, one correctly rounded IEEE division.
bool fieldNum(const char *s, size_t n, double &out);

// The 64-byte header for `stars` stars.
void header(uint32_t stars, uint8_t out[kCatHeaderBytes]);

// Splits a byte stream into lines (LF; a CR before it is kept, parseLine ignores it). Lines longer than kMaxLine are
// cut there. fn(ctx, line, n) per complete line; flush() hands over a last line without its LF.
class Lines
{
  public:
    static constexpr size_t kMaxLine = 640;  // OpenNGC rows reach their Common names column within 332 bytes
    using Fn                         = void (*)(void *ctx, const char *line, size_t n);
    void feed(const uint8_t *p, size_t n, Fn fn, void *ctx);
    void flush(Fn fn, void *ctx);

  private:
    char buf_[kMaxLine];
    size_t n_ = 0;
};

// Length of a gzip member header (RFC 1952: magic, deflate, the optional extra, name, comment and header CRC); 0 when
// more bytes are needed, -1 when it is not a gzip deflate stream.
long gzipHeader(const uint8_t *p, size_t n);

// Tile ranges [first, end) whose stars fit `maxStars` each (one tile bigger than that gets a range of its own), in
// order, covering every tile.
struct Range
{
    uint32_t first, end;
    uint32_t stars;
};
std::vector<Range> planRanges(const std::vector<uint32_t> &counts, uint32_t maxStars);

// The whole file in memory (the host tests; the bridge streams the same steps through the card); `ids`: stars.ids too.
std::vector<uint8_t> buildInMemory(std::vector<Rec> recs, std::vector<uint8_t> *ids = nullptr);
}  // namespace bridge::tycho
