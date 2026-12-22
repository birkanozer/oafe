#pragma once

#include <cstddef>
#include <cstdint>

// The card's nights tree (v0.21) and its names:
//   /OAC/NIGHTS/<night>/STACKED/<base>.jpg  the stacked JPEGs only
//   /OAC/NIGHTS/<night>/RAWS/<base>/       <base>_001.fits.., <base>.fits (stack), <base>.txt: the folder is named as
//                                           its JPEG (stackJpg)
//   /OAC/DARKS/<exp>s_x<gain>_b2ispB_<notemp|t<C>>.fits (+ .txt)                    master darks (core/Session darkName)
//   /OAC/DARKS/RUNS/<base>/                 a dark run beside its master: <base>_001.fits.., <base>.fits, <base>.jpg (its
//                                           stack preview), <base>.txt (v0.22; older Iris versions wrote them into
//                                           /OAC/NIGHTS/<night>/DARKRUNS/<base>/, still read, never moved)
// <base> = <target>_<exp>s_x<gain>_n<count>_<yyyymmddhhmmss>: the target NT with none (a user target NT is refused:
// targetOk), the exposure auto<exp>s for an Auto session (its metered one), the full UTC start. With no clock the
// S nnnn number (the S number the SD task hands out) stands in the place of the time. `x` is always the gain, `n`
// the frame count (n1: a single shot, a session of one frame). Frames are numbered 001..999 (kSessionCountMax).
// The names before v0.21.1 are still read: "<HHMMSS|S nnnn>[_<TARGET>]_<exp>s_x<gain>_n<count>" with frames 0001.fits,
// stack.jpg, stack.fits and session.txt in it (a folder keeps the form it was made in: runFile).
// Every time in a name is UTC. A night is the local date of the evening: it starts at 10:00 local solar time
// (cfg::kNightSwitchBeforeNoonH before the site's solar noon, from the longitude Motus stores: nightOf); with no
// site known, noon UTC. The old <head> is the start's HHMMSS: those names were all filed noon to noon UTC, which is how
// runDate and orderKey read them; every new name carries its full UTC time.
namespace iris::nights
{
constexpr uint32_t kClockFrom = 1577836800;  // 2020-01-01T00:00:00Z: any earlier time is a clock that was never set
constexpr uint32_t kSeqMax    = 9999;        // S0001..S9999
constexpr size_t kNightMax    = 11;          // "2026-12-05", "NODATE" (+NUL)
constexpr size_t kHeadMax     = 15;          // "20261205213000", "S0007" (+NUL)
constexpr size_t kTargetMax   = 16;          // characters of a target in a name
// The longest run folder Iris names: "<16>_auto12.345s_x16_n999_20261205213000" is 52 characters (+NUL, + a "-99"
// clash suffix).
constexpr size_t kLeafMax   = 56;
constexpr size_t kRunDirMax = 32 + kLeafMax;  // "OAC/NIGHTS/<night>/DARKRUNS/<leaf>"
extern const char *const kNoDate;            // "NODATE"
extern const char *const kDarkRunsDir;       // "OAC/DARKS/RUNS": the dark runs (DarkRuns with no night)

// Civil dates (H. Hinnant's algorithms): days since 1970-01-01 and back.
long daysFromCivil(long y, unsigned m, unsigned d);
void civilFromDays(long z, long &y, unsigned &m, unsigned &d);

// UTC seconds of the phone's "YYYYMMDDTHHMMSSZ", 0 when the text is not that form.
uint32_t utcOfCompact(const char *compact);
// A phone's time in a POST body (sessions, dark runs): utcOfCompact, and 0 too before kClockFrom (a phone
// clock that was never set is refused, not taken for NODATE) or a year after 2099 (checked on the text: the seconds of a
// later year wrap 32 bits).
uint32_t phoneUtc(const char *compact);
// UTC seconds as "20261205T213000Z" / "2026-12-05T21:30:00Z"; false before kClockFrom or when `cap` is short.
bool compactOf(uint32_t utc, char *out, size_t cap);
bool isoOf(uint32_t utc, char *out, size_t cap);

// The site's longitude as Iris last read it from Motus (`:Gg#`), degrees east; not known: the noon UTC rule.
struct Site
{
    double lonEast  = 0;
    bool known      = false;  // the longitude (the night rule needs only it)
    double latNorth = 0;      // Motus's :Gt# (core/ClockSync SiteRead), for the images' site (core/Optics opticsSite)
    bool latKnown   = false;
};
// Motus's `:Gg#` reply "sDDD*MM#" (OAT: east negative on the wire, as `:Sg`; "+000*00#" at Greenwich; the sign may
// be missing, meaning west) in degrees east, -180 < lon <= 180 (a west count past 180 wraps). False for anything else.
bool parseSiteLon(const char *reply, size_t n, double &lonEast);
// The night of a UTC time, as days since 1970: the date of utc + lonEast / 15 h - (12 h - cfg::kNightSwitchBeforeNoonH),
// so it starts at 10:00 local solar time; not known: the date of utc - 12 h (noon UTC, as before).
long nightOf(uint32_t utc, double lonEast, bool known);
// The UTC time of that night's local solar noon (noon UTC with no site): the session text's night_noon_utc.
uint32_t nightNoonUtc(long night, const Site &site);

// Where a new file or folder goes: its night folder and the time part of its name.
struct Stamp
{
    char night[kNightMax];
    char head[kHeadMax];  // "20261205213000" (UTC), or "S0007" with no clock
};
// utc >= kClockFrom: the night of that UTC time at `site` (nightOf) and head yyyymmddhhmmss; else NODATE and head
// S nnnn (seq 1..kSeqMax). False when there is no clock and no valid seq.
bool stampOf(uint32_t utc, uint32_t seq, const Site &site, Stamp &out);

// A target as a name writes it: [A-Za-z0-9-] kept, any other character becomes '-', at most kTargetMax. FIELD (any case,
// the OBJECT card of a light with no target) is no target: "".
void nameTarget(const char *target, char *out, size_t cap);
// A target as the phone sends one (a session's): [A-Za-z0-9-] only ("" too, but never NT or FIELD in any case: NT is
// the name's "no target", FIELD the card's); the length is the caller's buffer (kTargetMax + 1: a longer JSON string does not parse).
bool targetOk(const char *t);

enum class Group : uint8_t
{
    Sessions,  // the RAWS folders (the Images page shows each with its STACKED JPEG)
    DarkRuns,  // a dark run's folders: OAC/DARKS/RUNS (night ""), or an older Iris's NIGHTS/<night>/DARKRUNS
    Darks,    // not a night folder: /OAC/DARKS (the listing's master darks)
    Stacked,  // the STACKED JPEGs
    Bench,    // the sky test runs (m21): RAWS folders whose target is BENCH-, listed across every night
};
const char *groupFolder(Group g);  // "RAWS", "DARKRUNS", "DARKS", "STACKED" (Bench: "RAWS")

// A run folder's name, the <base>: "<TARGET>_<exp>s_x<gain>_n<count>_<head>" (no target: NT; a dark run's target is
// always DARK; `autoExp`: "auto<exp>s", the exposure the Auto metering locked). The exposure as core/Session
// sessionExpText writes it ("0.5", "20", "12.345": FAT allows the dot).
bool runLeaf(const Stamp &st, bool dark, const char *target, bool autoExp, double exp, int gain, int count, char *out,
             size_t cap);

// A file inside a run folder, named by the folder's name (`leaf`) and what it is.
enum class RunFile : uint8_t
{
    Frame,      // frame `k` (1..999)
    StackFits,
    StackJpg,
    Text,       // the session text
};
// A new-form leaf: "<leaf>_001.fits", "<leaf>.fits", "<leaf>.jpg", "<leaf>.txt". A folder in the old form (or a name
// that is not ours) keeps the old names: "0001.fits" (4 digits), "stack.fits", "stack.jpg", "session.txt". False when
// `cap` is short or a frame's k is outside 1..999. `k` is not read for the other files.
bool runFile(RunFile f, const char *leaf, int k, char *out, size_t cap);
// Whether a folder name is in the old form (or not ours): its files have the old names.
bool legacyLeaf(const char *leaf);
// A group's folder, card-relative: "OAC/NIGHTS/<night>/<RAWS|DARKRUNS|STACKED>", "OAC/DARKS" (Darks), and for
// DarkRuns with no night (""), kDarkRunsDir. False when it does not fit `cap` or a night group has no night.
bool groupDir(const char *night, Group g, char *out, size_t cap);
// "<groupDir>/<leaf>" (card-relative): "OAC/NIGHTS/<night>/RAWS/<leaf>", "OAC/DARKS/RUNS/<leaf>" (a new dark run).
bool runDir(const char *night, Group g, const char *leaf, char *out, size_t cap);
// A run's stacked JPEG, card-relative, from its folder `dir` (as runDir makes it, any root before "OAC/" kept):
// "OAC/NIGHTS/<night>/STACKED/<leaf>.jpg" for a RAWS folder, "<dir>/<runFile StackJpg>" for a dark run (its JPEG
// stays in its folder) or any other folder. False when it does not fit `cap`.
bool stackJpg(const char *dir, char *out, size_t cap);
// A new run folder, never an earlier run's (two phones with skewed clocks or a clock stepping back give a repeated name,
// whose frames would overwrite the earlier run's): `dir` (card-relative, runDir's form) as it is, else with the clash
// suffix "-2" up to "-99" (parseLeaf reads it). `make(ctx, dir, jpg)` gets each candidate and its stackJpg: 1 made new,
// 0 taken (the folder, or its STACKED JPEG left by a raws-only delete, is there), -1 the card failed. True with `dir`
// the one made; false (`dir` as it came) on a card failure or all 99 taken.
bool newRunDir(char *dir, size_t cap, int (*make)(void *ctx, const char *dir, const char *jpg), void *ctx);

// A run folder name read back, new or old form (also with a "-<n>" clash suffix at its end: newRunDir, older Iris versions);
// false, out cleared, for another name. The new form is told by its end (a 14-digit UTC time or S nnnn), the old one by its
// start, so a target such as 213000 or S0007 is no trouble.
struct Leaf
{
    char head[kHeadMax];          // the time part: "20261205213000", "S0007", or an old name's "213000"
    char target[kTargetMax + 1];  // "" = none (NT in the new form)
    char exp[16];                 // as in the name, without "auto"
    double expS;
    int gain;
    int count;
    bool autoExp;                 // the new form's "auto<exp>s"
    bool legacy;                  // the old form
};
bool parseLeaf(const char *leaf, Leaf &out);

// Newest first inside a night by a larger key: a new-form run folder gets its UTC
// seconds (above every old key: a new name is always newer than an old one); an old dated name (head HHMMSS, filed noon
// to noon UTC) its seconds since noon UTC + 1, so 02:30 sorts above 21:30 of the same night; an S nnnn name (either
// form) its number; any other name 0 (last).
uint32_t orderKey(const char *name);
// Nights newest first by a larger key: YYYYMMDD; NODATE above every date; 0 = not a night folder name.
uint32_t nightKey(const char *name);
bool nightOk(const char *s, size_t n);  // "YYYY-MM-DD" (a real date) or "NODATE"
// The UTC start "20261205-213000" of a head: a 14-digit one as it is, an old HHMMSS one in `night` (filed noon to noon
// UTC: before noon, the next day). False and "" for NODATE or another head.
bool runDate(const char *night, const char *head, char *out, size_t cap);

// "OAC/NIGHTS/<night>/<RAWS|DARKRUNS>/<leaf>" or "OAC/DARKS/RUNS/<leaf>" (DarkRuns, night "") split (leaf: one path
// part, core/Files nameOk rules); false for any other path.
struct RunDir
{
    char night[kNightMax];  // "" for OAC/DARKS/RUNS
    Group group;
    const char *leaf;  // points into the path
};
bool parseRunDir(const char *path, RunDir &out);
}  // namespace iris::nights
