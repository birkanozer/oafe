#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Solve.hpp"

// The pure half of the star catalog on the card (hw/Catalog): OAC/CATALOG/stars.bin (firmware/iris/tools/make_catalog.py)
// checked against its header, its SHA-256 (our sidecar file), the upload pieces, the start rules and the GET
// /api/catalog body. The files are built by the phone page (app/catwork.js) or a PC, never here.
namespace iris::catapi
{
// The whole file's size from its header: header, band table, tile starts, 8 bytes per star.
uint64_t expectedBytes(const CatFile &f);
// The first bytes of a stars.bin: a v1 header (catParseHeader) whose layout adds up to exactly `total` bytes. A cut or
// padded file fails here, before it replaces a good one.
bool checkHead(const uint8_t *p, size_t n, uint64_t total, CatFile &out);
// The header's source text (32 bytes, NUL padded) as printable ASCII without quotes or backslashes (others become
// '?'), NUL-terminated. cap >= 33.
void headSource(const uint8_t *p, size_t n, char *out, size_t cap);

// A SHA-256 as text: 64 hex digits first (leading whitespace allowed), then the end or whitespace (sha256sum's
// "<hex>  stars.bin" form, as make_catalog.py writes stars.bin.sha256).
bool parseSha(const char *s, size_t n, uint8_t out[32]);
void shaHex(const uint8_t sha[32], char out[65]);

// Our sidecar OAC/CATALOG/stars.bin.sha256: the sha256sum line, then "<size> <mtime>" of the stars.bin it was made for,
// so a stars.bin copied over it later (card reader) is not taken for the hashed one. parseSidecar: both lines.
size_t sidecarText(const uint8_t sha[32], uint64_t size, long long mtime, char *out, size_t cap);
bool parseSidecar(const char *s, size_t n, uint8_t sha[32], uint64_t &size, long long &mtime);

// ---- Upload: POST /api/catalog/upload?offset=<o>&total=<t>, the body one piece of the file ----
enum class Piece : uint8_t
{
    Start,   // offset 0: a new upload (any earlier one is dropped); the piece holds at least the header
    Next,    // the piece that follows what Iris has
    Bad,     // 400 size: empty, longer than pieceMax, past total, total out of range, a first piece without the header
    Offset,  // 409 offset: no upload of that total going, or not where Iris is (the phone starts over)
};
Piece pieceVerdict(uint64_t offset, size_t len, uint64_t total, bool active, uint64_t activeTotal, uint64_t got,
                   size_t pieceMax, uint64_t maxBytes);

// ---- Start rules for an upload ----
struct Gate
{
    bool mounted;     // a FAT is mounted and no format runs
    bool busy;        // a format, capture, solve, file download, firmware update 
    bool session;     // an imaging session runs or stacks
    uint32_t freeMB;  // free space on the card
};
// nullptr = start; else the error code: "nocard", "session", "busy", "space" (`bytes` of a new file next to the old one,
// plus 8 MB). `bytes` 0 = no space check.
const char *startVerdict(const Gate &g, uint64_t bytes);

// ---- GET /api/catalog ----
enum class Phase : uint8_t
{
    Idle,
    Upload,   // pieces arriving
    Done,     // the last upload put its file in place
    Failed,
};
const char *phaseName(Phase p);  // "idle", "upload", "done", "failed"

struct Status
{
    bool card;          // a FAT is mounted
    bool present;       // a stars.bin with a good header and size
    uint32_t stars;
    uint64_t bytes;
    float mag;          // faintest magnitude
    char source[33];    // headSource
    char sha[65];       // its SHA-256 when known (written by an upload), else ""
    Phase phase;
    uint64_t got;       // the upload's bytes so far
    uint64_t total;     // the upload's file size
    const char *error;  // fixed ASCII code, when Failed
    const char *what;    // the upload's file (phase, got, total, error): "stars" (nullptr), "objects" or "ids"
    bool objPresent;     // objects.bin (core/Objects): a good header and size
    uint32_t objCount;
    uint64_t objBytes;
    char objSource[21];  // its header's source, made safe as headSource
    char objSha[65];     // its SHA-256 when known, else ""
    long long objTime;   // its file time (s since 1970; about 0 when Iris's clock was not set)
    uint32_t objVer;     // its header's version (1 or 2; 0 when absent)
    bool idsPresent;     // stars.ids (core/Tycho) with a good header and size, counting stars.bin's stars
    uint32_t idsStars;
};
// {"card":..,"present":..,"stars":n,"bytes":n,"mag":12.0,"source":"..","sha":"..","phase":"..","got":n,"total":n,
// "piece":n[,"error":".."],
// "what":"stars|objects|ids","objects":{"present":..,"count":n,"bytes":n,"source":"..","sha":"..","time":s,"ver":1|2},
// "ids":{"present":..,"stars":n}}.
constexpr size_t kStatusMax = 1024;  // the worst case fits (CatalogTest.StatusBodyWorstCaseFits)
size_t statusJson(const Status &s, size_t piece, char *out, size_t cap);
}  // namespace iris::catapi
