#pragma once

#include <cstddef>
#include <cstdint>

// The card's nights tree (v0.21) and its names:
//   /OAFE/NIGHTS/<night>/STACKED/<base>.jpg  the stacked JPEGs only (a session's, an old shot's)
//   /OAFE/NIGHTS/<night>/RAWS/<base>/       <base>_001.fits.., <base>.fits (stack), <base>.txt: the folder is named as
//                                           its JPEG (stackJpg)
//   /OAFE/NIGHTS/<night>/SHOTS/<head>_<TARGET|SHOT>.<jpg|fits>  + shots.txt: new shots until they become sessions;
//                                           core/SdCheck moves them into STACKED / RAWS at the next mount
//   /OAFE/NIGHTS/<night>/DARKRUNS/<base>/   <base>_001.fits.., <base>.fits, <base>.jpg (its stack preview), <base>.txt
//   /OAFE/DARKS/<exp>s_x<gain>.fits (+ .txt)                                  master darks (core/Session darkName)
// <base> = <target>_<exp>s_x<gain>_n<count>_<yyyymmddhhmmss>: the target NT with none (a user target NT is refused:
// targetOk), the exposure auto<exp>s for an Auto session (its metered one), the full UTC start. With no clock the
// S nnnn number (the S number the SD task hands out) stands in the place of the time. `x` is always the gain, `n`
// the frame count. Frames are numbered 001..999 (kSessionCountMax). An old shot moved by core/SdCheck may write NA for
// an exposure or gain it does not know: "<target>_NA_xNA_n1_<time>".
// The names before v0.21.1 are still read: "<HHMMSS|S nnnn>[_<TARGET>]_<exp>s_x<gain>_n<count>" with frames 0001.fits,
// stack.jpg, stack.fits and session.txt in it (a folder keeps the form it was made in: runFile).
// Every time in a name is UTC. A night is the local date of the evening: it starts at 10:00 local solar time
// (cfg::kNightSwitchBeforeNoonH before the site's solar noon, from the longitude the Drive stores: nightOf); with no
// site known, noon UTC. The old <head> is the start's HHMMSS: those names were all filed noon to noon UTC (the old
// card move still is), which is how runDate and orderKey read them; every new name carries its full UTC time.
namespace bridge::nights
{
constexpr uint32_t kClockFrom = 1577836800;  // 2020-01-01T00:00:00Z: any earlier time is a clock that was never set
constexpr uint32_t kSeqMax    = 9999;        // S0001..S9999
constexpr size_t kNightMax    = 11;          // "2026-12-05", "NODATE" (+NUL)
constexpr size_t kHeadMax     = 15;          // "20261205213000", "S0007" (+NUL)
constexpr size_t kTargetMax   = 16;          // characters of a target in a name
// The longest run folder the Link names: "<16>_auto12.345s_x16_n999_20261205213000" is 52 characters (+NUL, + a "-99"
// clash suffix).
constexpr size_t kLeafMax   = 56;
constexpr size_t kRunDirMax = 32 + kLeafMax;  // "OAFE/NIGHTS/<night>/DARKRUNS/<leaf>"
extern const char *const kNoDate;            // "NODATE"

// Civil dates (H. Hinnant's algorithms): days since 1970-01-01 and back.
long daysFromCivil(long y, unsigned m, unsigned d);
void civilFromDays(long z, long &y, unsigned &m, unsigned &d);

// UTC seconds of the phone's "YYYYMMDDTHHMMSSZ", 0 when the text is not that form.
uint32_t utcOfCompact(const char *compact);
// A phone's time in a POST body (sessions, captures, dark runs): utcOfCompact, and 0 too before kClockFrom (a phone
// clock that was never set is refused, not taken for NODATE) or a year after 2099 (checked on the text: the seconds of a
// later year wrap 32 bits).
uint32_t phoneUtc(const char *compact);
// UTC seconds as "20261205T213000Z" / "2026-12-05T21:30:00Z"; false before kClockFrom or when `cap` is short.
bool compactOf(uint32_t utc, char *out, size_t cap);
bool isoOf(uint32_t utc, char *out, size_t cap);

// The site's longitude as the Link last read it from the Drive (`:Gg#`), degrees east; not known: the noon UTC rule.
struct Site
{
    double lonEast = 0;
    bool known     = false;
};
// The Drive's `:Gg#` reply "sDDD*MM#" (OAT: east negative on the wire, as `:Sg`; "+000*00#" at Greenwich; the sign may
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

// A target as a name writes it: [A-Za-z0-9-] kept, any other character becomes '-', at most kTargetMax.
void nameTarget(const char *target, char *out, size_t cap);
// A target as the phone sends one (a session's, a shot's): [A-Za-z0-9-] only ("" too, but never NT in any case: that
// is the name's "no target"); the length is the caller's buffer (kTargetMax + 1: a longer JSON string does not parse).
bool targetOk(const char *t);

enum class Group : uint8_t
{
    Shots,
    Sessions,  // the RAWS folders (the Images page shows each with its STACKED JPEG)
    DarkRuns,
    Darks,    // not a night folder: /OAFE/DARKS (the listing's master darks)
    Stacked,  // the STACKED JPEGs
};
const char *groupFolder(Group g);  // "SHOTS", "RAWS", "DARKRUNS", "DARKS", "STACKED"

// A run folder's name, the <base>: "<TARGET>_<exp>s_x<gain>_n<count>_<head>" (no target: NT; a dark run's target is
// always DARK; `autoExp`: "auto<exp>s", the exposure the Auto metering locked). The exposure as core/Session
// sessionExpText writes it ("0.5", "20", "12.345": FAT allows the dot).
bool runLeaf(const Stamp &st, bool dark, const char *target, bool autoExp, double exp, int gain, int count, char *out,
             size_t cap);
// The same in the form before v0.21.1, "<HHMMSS|S nnnn>[_<TARGET>]_<exp>s_x<gain>_n<count>": only core/SdCheck's move
// of an old card makes these (the files in such a folder keep their old names).
bool legacyRunLeaf(const Stamp &st, bool dark, const char *target, double exp, int gain, int count, char *out,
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
// "OAFE/NIGHTS/<night>/<RAWS|DARKRUNS>/<leaf>" (card-relative).
bool runDir(const char *night, Group g, const char *leaf, char *out, size_t cap);
// A run's stacked JPEG, card-relative, from its folder `dir` (as runDir makes it, any root before "OAFE/" kept):
// "OAFE/NIGHTS/<night>/STACKED/<leaf>.jpg" for a RAWS folder, "<dir>/<runFile StackJpg>" for a dark run (its JPEG
// stays in its folder), a SESSIONS folder not moved yet or any other folder. False when it does not fit `cap`.
bool stackJpg(const char *dir, char *out, size_t cap);
// The full UTC start "yyyymmddhhmmss" of an old name's head: a 14-digit head and an S nnnn head as they are; an HHMMSS
// head in `night` by `noonUtc` when it is not 0 (a session text's night_noon_utc: the first time of day HHMMSS at or
// after cfg::kNightSwitchBeforeNoonH before that noon), else the old noon to noon UTC rule (runDate). False else.
bool legacyStart(const char *night, const char *head, uint32_t noonUtc, char *out, size_t cap);
// A shot: "<head>_<TARGET>.<ext>", "..._SHOT.<ext>" with no target; the head is the full UTC time (a shot filed by
// the local night must carry its date) or S nnnn. Shots before v0.21.1 have the short HHMMSS head.
bool shotName(const Stamp &st, const char *target, const char *ext, char *out, size_t cap);

// A run folder name read back, new or old form (also with a migration's "-<n>" clash suffix at its end); false, out
// cleared, for another name. The new form is told by its end (a 14-digit UTC time or S nnnn), the old one by its
// start, so a target such as 213000 or S0007 is no trouble.
struct Leaf
{
    char head[kHeadMax];          // the time part: "20261205213000", "S0007", or an old name's "213000"
    char target[kTargetMax + 1];  // "" = none (NT in the new form)
    char exp[16];                 // as in the name, without "auto"; "" for NA
    double expS;                  // 0 for NA
    int gain;                     // 0 for NA
    int count;
    bool autoExp;                 // the new form's "auto<exp>s"
    bool legacy;                  // the old form
};
bool parseLeaf(const char *leaf, Leaf &out);

// Newest first inside a night by a larger key: a new-form run folder or a shot with a full UTC time gets its UTC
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

// "OAFE/NIGHTS/<night>/<RAWS|SESSIONS|DARKRUNS>/<leaf>" split (leaf: one path part, core/Files nameOk rules); false for
// any other path. SESSIONS: a run core/SdCheck has not moved into RAWS yet (group Sessions, `sessions` set; its JPEG
// is in its folder).
struct RunDir
{
    char night[kNightMax];
    Group group;
    const char *leaf;  // points into the path
    bool sessions;     // in SESSIONS (from before STACKED / RAWS)
};
bool parseRunDir(const char *path, RunDir &out);
}  // namespace bridge::nights
