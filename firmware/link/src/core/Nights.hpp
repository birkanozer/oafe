#pragma once

#include <cstddef>
#include <cstdint>

// The card's nights tree (v0.21) and its names:
//   /OAFE/NIGHTS/<night>/SHOTS/<head>_<TARGET|SHOT>.<jpg|fits>  + shots.txt
//   /OAFE/NIGHTS/<night>/SESSIONS/<head>[_<TARGET>]_<exp>s_x<gain>_n<count>/  frames, stack.jpg, stack.fits, session.txt
//   /OAFE/NIGHTS/<night>/DARKRUNS/<head>_<exp>s_x<gain>_n<count>/             frames, stack.jpg, session.txt
//   /OAFE/DARKS/<exp>s_x<gain>.fits (+ .txt)                                  master darks (core/Session darkName)
// Every time in a name is UTC. A night is the evening's UTC date, noon to noon UTC (a start at 03:10 UTC goes to the
// date before; 12:00:00 starts a new night); <head> is the start's HHMMSS. With no clock: night NODATE and head S nnnn
// (the S number the SD task hands out). `x` is always the gain, `n` the frame count.
namespace bridge::nights
{
constexpr uint32_t kClockFrom = 1577836800;  // 2020-01-01T00:00:00Z: any earlier time is a clock that was never set
constexpr uint32_t kSeqMax    = 9999;        // S0001..S9999
constexpr size_t kNightMax    = 11;          // "2026-12-05", "NODATE" (+NUL)
constexpr size_t kHeadMax     = 7;           // "213000", "S0007" (+NUL)
constexpr size_t kTargetMax   = 16;          // characters of a target in a name
// The longest run folder the Link names: "235959_<16>_12.345s_x16_n999" is 40 characters (+NUL, + a "-99" clash suffix).
constexpr size_t kLeafMax   = 48;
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

// Where a new file or folder goes: its night folder and the head of its name.
struct Stamp
{
    char night[kNightMax];
    char head[kHeadMax];
};
// utc >= kClockFrom: the night of that UTC time and head HHMMSS; else NODATE and head S nnnn (seq 1..kSeqMax). False
// when there is no clock and no valid seq.
bool stampOf(uint32_t utc, uint32_t seq, Stamp &out);

// A target as a name writes it: [A-Za-z0-9-] kept, any other character becomes '-', at most kTargetMax.
void nameTarget(const char *target, char *out, size_t cap);
// A target as the phone sends one (a session's, a shot's): [A-Za-z0-9-] only ("" too); the length is the caller's
// buffer (kTargetMax + 1: a longer JSON string does not parse).
bool targetOk(const char *t);

enum class Group : uint8_t
{
    Shots,
    Sessions,
    DarkRuns,
    Darks,  // not a night folder: /OAFE/DARKS (the listing's master darks)
};
const char *groupFolder(Group g);  // "SHOTS", "SESSIONS", "DARKRUNS", "DARKS"

// A run folder's name: "<head>[_<TARGET>]_<exp>s_x<gain>_n<count>" (no target: that part left out); a dark run never
// names a target. The exposure as core/Session sessionExpText writes it ("0.5", "20", "12.345": FAT allows the dot).
bool runLeaf(const Stamp &st, bool dark, const char *target, double exp, int gain, int count, char *out, size_t cap);
// "OAFE/NIGHTS/<night>/<SESSIONS|DARKRUNS>/<leaf>" (card-relative).
bool runDir(const char *night, Group g, const char *leaf, char *out, size_t cap);
// A shot: "<head>_<TARGET>.<ext>", "<head>_SHOT.<ext>" with no target.
bool shotName(const Stamp &st, const char *target, const char *ext, char *out, size_t cap);

// A run folder name read back (also with a migration's "-<n>" clash suffix); false, out cleared, for another name.
struct Leaf
{
    char head[kHeadMax];
    char target[kTargetMax + 1];  // "" = none
    char exp[16];                 // as in the name
    double expS;
    int gain;
    int count;
};
bool parseLeaf(const char *leaf, Leaf &out);

// Newest first inside a night by a larger key: a dated name (head HHMMSS) gets its seconds since noon UTC + 1, so
// 02:30 sorts above 21:30 of the same night; an S nnnn name its number; any other name 0 (last).
uint32_t orderKey(const char *name);
// Nights newest first by a larger key: YYYYMMDD; NODATE above every date; 0 = not a night folder name.
uint32_t nightKey(const char *name);
bool nightOk(const char *s, size_t n);  // "YYYY-MM-DD" (a real date) or "NODATE"
// The UTC start "20261205-213000" of head HHMMSS in `night` (before noon: the next day). False and "" for NODATE or
// another head.
bool runDate(const char *night, const char *head, char *out, size_t cap);

// "OAFE/NIGHTS/<night>/<SESSIONS|DARKRUNS>/<leaf>" split (leaf: one path part, core/Files nameOk rules); false for any
// other path.
struct RunDir
{
    char night[kNightMax];
    Group group;
    const char *leaf;  // points into the path
};
bool parseRunDir(const char *path, RunDir &out);
}  // namespace bridge::nights
