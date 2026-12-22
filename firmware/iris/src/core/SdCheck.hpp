#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// The card's folder check, run by the SD task at every mount (boot, card inserted, after a format) before anything
// else uses the card (hw/Sd). Pure: it sees the card only through Fs (POSIX on /sd on Iris, an in-memory fake in
// the tests). It never renames or moves anything the user has (no migration of older layouts, 2026-12-07).
// - The layout: a card with the marker /OAC/LAYOUT is Iris's. Without it, everything under /OAC is looked at
//   (scan): only what Iris makes may be there (NIGHTS/<night>/{STACKED/<run>.jpg, RAWS/<run>/, DARKRUNS/<run>/, SKY.txt,
//   MOUNT.txt}, DARKS/*.fits|*.txt, DARKS/RUNS/<run>/, files in CATALOG, FIRMWARE, BACKUP and LOGS, boot-check.txt; *.part
//   too; run folders' own files are not looked into). Anything else (an older layout's SESSIONS, SHOTS, RAW, STACK, DARK,
//   another tool's files), or a folder that cannot be read, makes the layout unknown: the report says so with the
//   first names (the scan stops after more than kMaxSessions), and nothing is written to the card, not even the
//   folders, until the phone's choice: Format, or Use anyway (check with useAnyway: the marker; the old files stay
//   untouched and are never listed). An empty card, or one holding only Iris's files, gets the marker at once.
//   Files outside /OAC are not looked at.
// - Expected tree: /OAC, /OAC/NIGHTS, /OAC/DARKS, /OAC/CATALOG, /OAC/FIRMWARE, /OAC/BACKUP, /OAC/LOGS (core/Nights has the
//   nights tree). A missing folder is created; a FILE where a folder belongs is an error (left as it is).
// - Leftover temp files (*.part: a catalog upload and an update download write one) are removed from CATALOG, DARKS, FIRMWARE
//   and BACKUP (never /OAC itself: one there may be another tool's), and an older Iris's catalog
//   build pieces (tidNN.bin, tycNN.bin) from CATALOG. At mount time no writer can have one open, so every one found is from
//   before this mount.
// - A master dark's swap (DARKS/<name>.fits.part, then the old one removed, then the part renamed): a part whose master
//   is missing and whose size is exactly a whole master (its own header: BITPIX -32, NAXIS1/2, one 2880-byte block of
//   cards, 4 bytes a pixel, padded to 2880) is renamed to <name>.fits (a power cut between the remove and the rename;
//   one that cannot be renamed or read stays, an error); any other part is removed with the rest.
// - The catalog swap (stars.bin -> stars.bin.old, stars.bin.part -> stars.bin): stars.bin missing with a
//   stars.bin.old there is put back; an old copy beside a stars.bin is removed.
// - A stack's own temp files (hw/Session writes the stack FITS and JPEG as <name>.part and renames them once both are
//   whole, so a cut or failed stack never touches the run's earlier ones): a run's <leaf>.fits.part and its JPEG's
//   <jpg>.part (STACKED, or a dark run's own folder) are removed, unless one is the only copy (a swap removes the old
//   file before its rename: a cut or failed rename leaves the part): a whole FITS part whose FITS is gone, or a JPEG
//   part whose JPEG is gone once the FITS swap was done (no FITS part, the FITS there), is renamed into place instead.
//   STACKED may hold one (scan: ours).
// - A run folder (any night's RAWS or DARKRUNS, or DARKS/RUNS) with no stack (neither its STACKED JPEG, or a dark run's
//   own, nor its stack FITS) stays (it can be re-stacked) and is listed in the report as "<night>/<GROUP>/<name>" or
//   "DARKS/RUNS/<name>".
// - Never deletes user data: frames, stacks and darks are only listed, never removed.
namespace iris::sdcheck
{
constexpr const char *kMarker     = "/OAC/LAYOUT";  // below the card root
constexpr const char *kMarkerText = "OAC card layout 1 (Iris's: do not delete; Format or Use anyway wrote it)\n";

enum class Kind : unsigned char
{
    None,
    File,
    Dir,
};

struct Entry
{
    std::string name;
    bool dir;
};

// Paths are absolute below the card root, e.g. "/sd/OAC/NIGHTS".
class Fs
{
  public:
    virtual ~Fs()                                                       = default;
    virtual Kind kind(const std::string &path)                          = 0;
    virtual bool makeDir(const std::string &path)                       = 0;
    virtual bool rename(const std::string &from, const std::string &to) = 0;  // false when `to` exists (FatFs)
    virtual bool remove(const std::string &path)                        = 0;
    virtual bool list(const std::string &dir, std::vector<Entry> &out)  = 0;  // false: cannot be read; no "." or ".."
    virtual bool writeFile(const std::string &path, const char *text)   = 0;  // a new file (the marker)
    // The file's size, its first `n` bytes in `buf` (zero-filled past the end); -1 when it cannot be read.
    virtual long head(const std::string &path, char *buf, size_t n) = 0;
};

constexpr size_t kMaxActions  = 16;  // repair lines kept for the report (counts go on)
constexpr size_t kMaxSessions = 8;   // unfinished sessions (and unknown entries) named in the report (the count goes on)

struct Report
{
    int created   = 0;  // folders made
    int removed   = 0;  // temp files and a stale catalog copy deleted
    int unstacked = 0;  // run folders without a stack
    int errors    = 0;  // a repair that failed (mkdir, rename, remove, a folder that cannot be listed)
    int strangers = 0;  // entries under /OAC that Iris does not make (scan; only without the marker)
    bool restored = false;  // stars.bin put back from stars.bin.old
    bool unknown  = false;  // strangers > 0: nothing was written, the phone offers Format or Use anyway
    bool marked   = false;  // the marker was written at this mount
    bool markerFailed = false;  // it could not be written (GET /api/sd "error":"marker"; the page says so)
    std::vector<std::string> actions;   // "created /OAC/DARKS", ... (card-relative)
    std::vector<std::string> sessions;  // unfinished run folders, "<night>/<GROUP>/<name>" or "DARKS/RUNS/<name>"
    std::vector<std::string> foreign;   // the first unknown entries, card-relative ("OAC/RAW", ...)
};

// `useAnyway` (the phone's POST /api/sd/layout): an unknown layout gets the marker first and is then checked as
// Iris's; the unknown entries stay untouched. A marker that cannot be written leaves the card unknown, nothing else
// written (markerFailed).
Report check(Fs &fs, const std::string &root, bool useAnyway = false);

bool isTempName(const char *name);  // "*.part", any case

// /OAC/boot-check.txt: a few plain lines. `version` goes on the first line.
std::string reportText(const Report &r, const char *version);

// The "check" object of GET /api/sd: {"state":"unknown"|"errors"|"repaired"|"ok",["error":"marker",]"created":n,"removed":n,
// "restored":bool,"unstacked":n,"errors":n,"strangers":n,"sessions":["2026-12-05/RAWS/...",...],"foreign":["OAC/RAW",
// ...]}. Names with characters outside [A-Za-z0-9._/-] are counted but not listed. False when it does not fit `cap`
// (with NUL).
bool reportJson(const Report &r, char *out, size_t cap);
}  // namespace iris::sdcheck
