#pragma once

#include <cstddef>
#include <cstdint>

// What the readers of stars.bin and stars.ids need from their builders (app/catwork.js on the phone page,
// firmware/iris/tools/make_catalog.py on a PC: the same bytes): the epoch and the proper motion of the star positions, and
// the Tycho IDs. The ID format is tested against the script's output (test/test_core/tycho_fixture.inc from
// firmware/iris/tools/make_tycho_fixture.py).
namespace iris::tycho
{
constexpr double kEpoch = 2027.0;  // of the positions in stars.bin
// make_catalog.py move(): linear proper motion (mas/yr, RA times cos Dec) over `years`, then the RA wrap and the Dec
// clamp. The star names' fast movers (core/Stars matchNames).
void move(double ra, double dec, double pmRa, double pmDec, double years, double &raOut, double &decOut);

// ---- stars.ids: the Tycho ID of each stars.bin record, same order ----
// Header 16 bytes: "OACTYCID", u32 version 1, u32 stars; then a u32 per star: TYC1 << 17 | TYC2 << 3 | TYC3 (TYC1 1..9537
// and TYC2 1..12121 fit 14 bits, TYC3 1..4 fits 3), 0 = none: 8.0 MB for 2.0 million stars.
constexpr size_t kIdsHeadBytes = 16;
void tycText(uint32_t id, char out[24]);  // "1234-5678-1", "" for 0
bool idsCheckHead(const uint8_t *p, size_t n, uint64_t total, uint32_t &stars);  // magic, version, 16 + 4 * stars == total
}  // namespace iris::tycho
