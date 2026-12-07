#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// The card's folder check and repair, run by the SD task at every mount (boot, card inserted, after a format) before
// anything else uses the card (hw/Sd). Pure: it sees the card only through Fs (POSIX on /sd on the bridge, an
// in-memory fake in the tests).
// - First, a card from before the OAFE rename: a folder /OAE with no /OAFE beside it is renamed /OAFE (one rename, the
//   data goes with it). With both there, /OAE is left as it is and the report says so (merge them by hand).
// - Expected tree: /OAFE, /OAFE/NIGHTS, /OAFE/DARKS, /OAFE/CATALOG, /OAFE/FIRMWARE, /OAFE/BACKUP (core/Nights has the
//   nights tree). A missing folder is created; a FILE where a folder belongs is renamed to <name>.bad-<n> (first free
//   n) and the folder created.
// - A card from before the nights tree: its files move into it by FAT renames (nothing copied, nothing deleted, a taken
//   name gets a "-<n>" suffix: core/SdApi clashName). Each step leaves the card consistent, so a crash or a pulled card
//   midway resumes at the next mount; what is still in the old folders is what is left to do. These old files keep
//   the old night rule, noon to noon UTC (core/Nights: their old-form names are read that way).
//   * /DCIM/OAE_nnnn.jpg -> NIGHTS/<night>/SHOTS/<yyyymmddhhmmss>_SHOT.jpg (the file's date: the Link's clock is UTC), or
//     NIGHTS/NODATE/SHOTS/S nnnn_SHOT.jpg (no date: nnnn is the old capture number).
//   * /OAFE/STACK/<id>_stack.jpg|.fits -> /OAFE/RAW/<id>/stack.jpg|.fits first (an orphan stack straight into its run
//     folder in the new tree; a stack whose place is taken stays, counted as left), then
//   * /OAFE/RAW/<id>/ -> NIGHTS/<night>/SESSIONS/<new name>/ (target DARK: DARKRUNS), one folder rename: the frames keep
//     their old names "<id>_nnnn.fits" (hw/Session's re-stack finds them). The night and HHMMSS from the old dated id
//     (the phone's UTC time, the same one the frames' DATE-OBS carries), else the folder's date, else NODATE with the
//     old S number. The gain from the old session.txt ("gain: xN"), 1 when it is not there (the old id held the count
//     after its "x").
//   * /OAFE/DARK/<exp>s_g<gain>_dark.fits -> /OAFE/DARKS/<exp>s_x<gain>.fits.
//   Anything else in the old folders stays where it is (counted as left). The old folders themselves stay.
// - Leftover temp files (*.part: the catalog upload and download write one) are removed from the expected folders. At
//   mount time no writer can have one open, so every one found is from before this mount.
// - The catalog swap (stars.bin -> stars.bin.old, stars.bin.part -> stars.bin): stars.bin missing with a
//   stars.bin.old there is put back; an old copy beside a stars.bin is removed.
// - A run folder (any night's SESSIONS or DARKRUNS) with neither stack.jpg nor stack.fits stays (it can be re-stacked)
//   and is listed in the report as "<night>/<GROUP>/<name>".
// - Never deletes user data: frames, stacks, darks and shots are only listed or moved, never removed.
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

// Paths are absolute below the card root, e.g. "/sd/OAFE/NIGHTS".
class Fs
{
  public:
    virtual ~Fs()                                                       = default;
    virtual Kind kind(const std::string &path)                          = 0;
    virtual bool makeDir(const std::string &path)                       = 0;
    virtual bool rename(const std::string &from, const std::string &to) = 0;  // false when `to` exists (FatFs)
    virtual bool remove(const std::string &path)                        = 0;
    virtual bool list(const std::string &dir, std::vector<Entry> &out)  = 0;  // false: cannot be read
    virtual uint32_t mtime(const std::string &path)                     = 0;  // UTC seconds of the last write, 0 unknown
    virtual size_t readHead(const std::string &path, char *buf, size_t cap) = 0;  // bytes read, 0 when unreadable
};

constexpr size_t kMaxActions  = 16;  // repair lines kept for the report (counts go on)
constexpr size_t kMaxSessions = 8;   // unfinished sessions named in the report (the count goes on)

struct Report
{
    int created   = 0;  // folders made
    int renamed   = 0;  // files moved out of a folder's way
    int removed   = 0;  // temp files and a stale catalog copy deleted
    int moved     = 0;  // renames of a card from before the nights tree into it
    int left      = 0;  // entries of the old folders that are not ours, left where they are
    int unstacked = 0;  // run folders without a stack
    int errors    = 0;  // a repair that failed (mkdir, rename, remove, a folder that cannot be listed)
    bool restored = false;  // stars.bin put back from stars.bin.old
    bool migrated = false;  // /OAE renamed /OAFE
    bool oldKept  = false;  // /OAE left beside an existing /OAFE
    std::vector<std::string> actions;   // "created /OAFE/DARKS", "moved /OAFE/RAW/x -> ...", ... (card-relative)
    std::vector<std::string> sessions;  // unfinished run folders, "<night>/<GROUP>/<name>"
};

Report check(Fs &fs, const std::string &root);

bool isTempName(const char *name);  // "*.part", any case

// /OAFE/boot-check.txt: a few plain lines. `version` goes on the first line.
std::string reportText(const Report &r, const char *version);

// The "check" object of GET /api/sd: {"state":"ok"|"repaired"|"errors","created":n,"renamed":n,"removed":n,
// "moved":n,"left":n,"restored":bool,"unstacked":n,"errors":n,"sessions":["2026-12-05/SESSIONS/...",...]}. Session
// names with characters outside [A-Za-z0-9._/-] are counted but not listed. False when it does not fit `cap` (with NUL).
bool reportJson(const Report &r, char *out, size_t cap);
}  // namespace bridge::sdcheck
