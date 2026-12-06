#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// The object catalog, OAFE/CATALOG/objects.bin (hw/Catalog builds it on the Link, uploads it, serves GET /api/objects):
// the NGC, IC and addendum objects of OpenNGC (Mattia Verga, CC BY-SA 4.0; never in the repo or a release, the user's
// Link or PC builds it from the pinned release files), byte for byte what firmware/link/tools/make_objects.py writes
// (change both together, then rerun `make_objects.py --fixture` for test/test_core/objects_fixture.inc).
//
// File (little-endian):
//   header, 40 bytes: "OAFEOBJ1", u32 version 1, u32 objects, u32 file bytes, char[20] source (NUL padded)
//   objects x record, in source order (NGC.csv, then addendum.csv):
//     u8 record bytes (17..255), u32 RA (0.01 s of time, 0..8639999), i32 Dec (0.1 arcsec), i16 magnitude (0.01 mag,
//     V else B, kNoMag = none), u16 major axis (0.1 arcmin, 0 = none), u8 type (kTypes index), u8 Messier number
//     (0 = none), then the id ("NGC 1976": letters, the number without leading zeros, the rest) NUL, then the common
//     names, comma separated, to the record's end.
// Rows kept: every row with a valid RA and Dec but the header and the NonEx type. A Dup row (another designation of an
// object listed under its master id) stays searchable by its own id, without its Messier number (the master has it:
// "M101" is NGC 5457 only; "M102" finds the Dup row's id).
// Text bytes outside printable ASCII, '"' and '\\' become '?'. A row line is cut at tycho::Lines::kMaxLine bytes.
namespace bridge::objects
{
constexpr size_t kHeadBytes   = 40;
constexpr size_t kFixedBytes  = 15;  // the record before the id
constexpr size_t kIdMax       = 23;  // longer ids: the row is skipped
constexpr size_t kNamesMax    = 255 - kFixedBytes - 2;  // a record holds at most 255 bytes
constexpr int16_t kNoMag      = 32767;
constexpr uint32_t kMaxObjects = 100000;
constexpr char kSource[]      = "OpenNGC v20260501";  // the pinned release (cfg::kOpenNgcFiles, make_objects.py URLS)
extern const char *const kTypes[];  // "Other" at 0, then the OpenNGC type codes
constexpr int kTypeCount = 21;

struct Obj
{
    uint32_t ra   = 0;
    int32_t dec   = 0;
    int16_t mag   = kNoMag;
    uint16_t size = 0;
    uint8_t type  = 0;
    uint8_t m     = 0;
    char id[kIdMax + 1] = "";
    char names[kNamesMax + 1] = "";  // as many as fit the record
};

// One OpenNGC CSV line (semicolon separated, double-quoted fields may hold ';' and "" for a quote; a CR before the LF
// is ignored). False: not kept (header, NonEx, no or bad position, id too long).
bool parseRow(const char *line, size_t n, Obj &out);
// Field `index` of a CSV line, unquoted, NUL-terminated. False when the line has fewer fields or the field holds cap
// bytes or more (parseRow then treats it as missing, as make_objects.py does with the same caps).
bool csvField(const char *line, size_t n, int index, char *out, size_t cap);

// Record bytes (0 = cannot be packed). out holds 255.
size_t packRec(const Obj &o, uint8_t *out);
void header(uint32_t objects, uint32_t bytes, uint8_t out[kHeadBytes]);
// A header that adds up: magic, version 1, objects <= kMaxObjects, bytes == total and room for that many records.
bool checkHead(const uint8_t *p, size_t n, uint64_t total, uint32_t &objects);

// ---- GET /api/objects?q=<text>&limit=<n> ----
constexpr size_t kQueryMax  = 32;
constexpr int kLimitDefault = 20;
constexpr int kLimitMax     = 50;
// The decoded q (trimmed: 1..kQueryMax of letters, digits, space ' - . & +) and limit (1..kLimitMax, default when
// absent). False: 400 query.
bool queryOk(const char *q, char *out, size_t cap);
bool limitOk(const char *text, bool present, int &limit);
// Match key of an id or a query: upper case, no spaces, leading zeros of a number after letters dropped
// ("ngc 0224" -> "NGC224").
void idKey(const char *in, char *out, size_t cap);
// 0 exact (the id, "M<n>", or a whole common name), 1 prefix (of those), 2 substring, -1 no match. Names compare
// without case; ids by idKey.
int rank(const Obj &o, const char *query);

// Walks a record stream (any piece sizes) with every bound checked (a card-reader copy is not checked anywhere else):
// keeps the `limit` best matches of `query` (rank, then brightness, unknown last, then file order). An empty query
// matches nothing (the upload check). feed false: a bad record (the file is not an objects.bin). About 14 KB: the Link
// puts it in PSRAM.
class Scan
{
  public:
    Scan(const char *query, int limit);
    bool feed(const uint8_t *p, size_t n);
    bool finish(uint32_t objects) const;  // whole records only, exactly that many
    uint32_t seen() const { return seen_; }
    uint32_t total() const { return total_; }  // matches
    // {"ok":true,"total":n,"results":[{"id":"NGC 1976","m":42,"type":"Cl+N","ra":83.81867,"dec":-5.38967,
    //  "mag":4.00,"size":90.0,"names":["Great Orion Nebula","Orion Nebula"]},...]} (m, mag, size, names left out when
    // none). 0 when it does not fit.
    size_t json(char *out, size_t cap) const;

  private:
    bool record(const uint8_t *r, size_t n);
    char query_[kQueryMax + 1];
    int limit_;
    struct Hit
    {
        int rank;
        int16_t mag;
        uint32_t order;
        Obj o;
    };
    Hit hits_[kLimitMax];
    int nHits_ = 0;
    uint8_t carry_[255];
    size_t carryN_ = 0;
    uint32_t seen_ = 0, total_ = 0;
};

// The whole file from CSV lines (the host tests; the Link streams the same steps to the card).
std::vector<uint8_t> buildInMemory(const std::vector<const char *> &lines);
}  // namespace bridge::objects
