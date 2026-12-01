#pragma once

#include <cstddef>
#include <string>
#include <vector>

// The card's folder check and repair, run by the SD task at every mount (boot, card inserted, after a format) before
// anything else uses the card (hw/Sd). Pure: it sees the card only through Fs (POSIX on /sd on the bridge, an
// in-memory fake in the tests).
// - First, a card from before the OAFE rename: a folder /OAE with no /OAFE beside it is renamed /OAFE (one rename, the
//   data goes with it). With both there, /OAE is left as it is and the report says so (merge them by hand).
// - Expected tree: /OAFE, /OAFE/RAW, /OAFE/STACK, /OAFE/DARK, /OAFE/CATALOG, /DCIM. A missing folder is created; a FILE where
//   a folder belongs is renamed to <name>.bad-<n> (first free n) and the folder created.
// - Leftover temp files (*.part: the catalog upload and download write one) are removed from /OAFE, /OAFE/RAW,
//   /OAFE/STACK, /OAFE/DARK, /OAFE/CATALOG and /DCIM. At mount time no writer can have one open, so every one found is
//   from before this mount (the bridge has no clock to compare dates with).
// - The catalog swap (stars.bin -> stars.bin.old, stars.bin.part -> stars.bin): stars.bin missing with a
//   stars.bin.old there is put back; an old copy beside a stars.bin is removed.
// - A session folder in /OAFE/RAW whose stack never finished (no /OAFE/STACK/<id>_stack.jpg nor _stack.fits) stays (it can
//   be re-stacked) and is listed in the report.
// - Never deletes user data: RAW frames, stacks, darks and DCIM photos are only listed, never removed or renamed.
namespace bridge::sdcheck
{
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

// Paths are absolute below the card root, e.g. "/sd/OAFE/RAW".
class Fs
{
  public:
    virtual ~Fs()                                                     = default;
    virtual Kind kind(const std::string &path)                        = 0;
    virtual bool makeDir(const std::string &path)                     = 0;
    virtual bool rename(const std::string &from, const std::string &to) = 0;
    virtual bool remove(const std::string &path)                      = 0;
    virtual bool list(const std::string &dir, std::vector<Entry> &out) = 0;  // false: cannot be read
};

constexpr size_t kMaxActions  = 16;  // repair lines kept for the report (counts go on)
constexpr size_t kMaxSessions = 8;   // unfinished sessions named in the report (the count goes on)

struct Report
{
    int created   = 0;  // folders made
    int renamed   = 0;  // files moved out of a folder's way
    int removed   = 0;  // temp files and a stale catalog copy deleted
    int unstacked = 0;  // session folders without a stack
    int errors    = 0;  // a repair that failed (mkdir, rename, remove, a folder that cannot be listed)
    bool restored = false;  // stars.bin put back from stars.bin.old
    bool migrated = false;  // /OAE renamed /OAFE
    bool oldKept  = false;  // /OAE left beside an existing /OAFE
    std::vector<std::string> actions;   // "created /OAFE/DARK", "renamed /DCIM -> /DCIM.bad-1", ... (card-relative)
    std::vector<std::string> sessions;  // unfinished session folder names
};

Report check(Fs &fs, const std::string &root);

bool isTempName(const char *name);  // "*.part", any case

// /OAFE/boot-check.txt: a few plain lines. `version` goes on the first line.
std::string reportText(const Report &r, const char *version);

// The "check" object of GET /api/sd: {"state":"ok"|"repaired"|"errors","created":n,"renamed":n,"removed":n,
// "restored":bool,"unstacked":n,"errors":n,"sessions":["...",...]}. Session names with characters outside
// [A-Za-z0-9._-] are counted but not listed. False when it does not fit `cap` (with NUL).
bool reportJson(const Report &r, char *out, size_t cap);
}  // namespace bridge::sdcheck
