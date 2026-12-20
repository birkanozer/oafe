#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Solve.hpp"

// The pure half of the star catalog on the card (hw/Catalog): OAFE/CATALOG/stars.bin (firmware/link/tools/make_catalog.py)
// checked against its header, its SHA-256 (our sidecar file), the upload pieces, the start rules and the GET
// /api/catalog body. The build from the Tycho-2 source files is core/Tycho.
namespace bridge::catapi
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

// Our sidecar OAFE/CATALOG/stars.bin.sha256: the sha256sum line, then "<size> <mtime>" of the stars.bin it was made for,
// so a stars.bin copied over it later (card reader) is not taken for the hashed one. parseSidecar: both lines.
size_t sidecarText(const uint8_t sha[32], uint64_t size, long long mtime, char *out, size_t cap);
bool parseSidecar(const char *s, size_t n, uint8_t sha[32], uint64_t &size, long long &mtime);

// ---- Upload: POST /api/catalog/upload?offset=<o>&total=<t>, the body one piece of the file ----
enum class Piece : uint8_t
{
    Start,   // offset 0: a new upload (any earlier one is dropped); the piece holds at least the header
    Next,    // the piece that follows what the bridge has
    Bad,     // 400 size: empty, longer than pieceMax, past total, total out of range, a first piece without the header
    Offset,  // 409 offset: no upload of that total going, or not where the bridge is (the phone starts over)
};
Piece pieceVerdict(uint64_t offset, size_t len, uint64_t total, bool active, uint64_t activeTotal, uint64_t got,
                   size_t pieceMax, uint64_t maxBytes);

// ---- Start rules for an upload or a build ----
struct Gate
{
    bool mounted;     // a FAT is mounted and no format runs
    bool busy;        // a format, capture, solve, file download, firmware update or another catalog job
    bool session;     // an imaging session runs or stacks
    bool quiet;       // the mount is quiet (build only)
    bool internet;    // the station is joined (build only)
    uint32_t freeMB;  // free space on the card
};
// nullptr = start; else the error code: "nocard", "session", "busy", "offline", "mount busy", "space" (`bytes` of new
// files next to the old one, plus 8 MB). `bytes` 0 = no space check.
const char *startVerdict(const Gate &g, bool build, uint64_t bytes);

// ---- GET /api/catalog ----
enum class Phase : uint8_t
{
    Idle,
    Upload,   // pieces arriving
    Build,    // the bridge builds stars.bin from the Tycho-2 source files (step "download" or "assemble")
    Waiting,  // a build stopped for now (error says why: mount busy, session, offline, busy); it resumes on its own
    Done,     // the last job put a new stars.bin in place
    Failed,
};
const char *phaseName(Phase p);  // "idle", "upload", "build", "waiting", "done", "failed"

struct Status
{
    bool card;          // a FAT is mounted
    bool present;       // a stars.bin with a good header and size
    uint32_t stars;
    uint64_t bytes;
    float mag;          // faintest magnitude
    char source[33];    // headSource
    char sha[65];       // its SHA-256 when known (written by an upload or a build), else ""
    Phase phase;
    uint64_t got;       // upload: bytes so far; build: source bytes downloaded (compressed) this run
    uint64_t total;     // upload: the file's size; build: 0
    const char *error;  // fixed ASCII code, when Failed or Waiting
    bool assembling;    // build step: false = downloading the source files, true = writing stars.bin
    uint8_t file;       // build: source files finished (0..files)
    uint8_t files;
    uint32_t found;     // build: stars kept so far (finished files)
    uint32_t etaS;      // build: seconds left, 0 = not known yet
    bool internet;
    const char *what;    // the job's file (phase, got, total, step, file, found, eta, error): "stars" (nullptr) or "objects"
    bool objPresent;     // objects.bin (core/Objects): a good header and size
    uint32_t objCount;
    uint64_t objBytes;
    char objSource[21];  // its header's source, made safe as headSource
    char objSha[65];     // its SHA-256 when known, else ""
    long long objTime;   // its file time (s since 1970; about 0 when the Link's clock was not set)
    uint32_t objVer;     // its header's version (1 or 2; 0 when absent)
    bool idsPresent;     // stars.ids (core/Tycho) with a good header and size, counting stars.bin's stars
    uint32_t idsStars;
};
// {"card":..,"present":..,"stars":n,"bytes":n,"mag":12.0,"source":"..","sha":"..","phase":"..","got":n,"total":n,
// "step":"download|assemble","file":k,"files":n,"found":n,"eta":s,"internet":..,"piece":n[,"error":".."],
// "what":"stars|objects|ids","objects":{"present":..,"count":n,"bytes":n,"source":"..","sha":"..","time":s,"ver":1|2},
// "ids":{"present":..,"stars":n}}.
constexpr size_t kStatusMax = 1024;  // the worst case fits (CatalogTest.StatusBodyWorstCaseFits)
size_t statusJson(const Status &s, size_t piece, char *out, size_t cap);
}  // namespace bridge::catapi
