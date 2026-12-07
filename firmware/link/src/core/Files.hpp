#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Nights.hpp"

// The pure half of the card's file routes (net/Files): which paths a phone may list, download or delete, which folders
// a writer holds, the folder pages, the Images listing (GET /api/images) and their
// JSON bodies. Paths are card-relative, no leading slash: "OAFE/NIGHTS/2026-12-05/RAWS/<run>/<run>.fits".
namespace bridge::files
{
constexpr size_t kNameMax        = 96;  // one path part: [A-Za-z0-9._-], 1..96, no leading or trailing '.'
constexpr size_t kPathMax        = 32 + kNameMax + 1 + kNameMax;  // "OAFE/NIGHTS/<night>/DARKRUNS/<run>/<name>"
constexpr int kPageMax           = 50;  // GET /api/files n=
constexpr int kPageDefault       = 20;
constexpr size_t kSessionLogHead = 1024;  // bytes of an old session.txt read for the gain (core/SdCheck)

// The folders the phone sees: OAFE/NIGHTS, OAFE/NIGHTS/<night>, its SHOTS, STACKED, RAWS, DARKRUNS and SESSIONS (what
// core/SdCheck has not moved yet), one level of run folders below RAWS, DARKRUNS and SESSIONS, OAFE/DARKS, OAFE/BACKUP,
// OAFE/FIRMWARE. Nothing else on the card (catalog, boot
// check, the old folders of a card from before the nights tree) is reachable.
bool nameOk(const char *s, size_t n);
bool dirOk(const char *dir);
bool fileOk(const char *path);        // <dirOk>/<name>
bool sessionDirOk(const char *path);  // a run folder (nights parseRunDir): the one kind of folder a delete may take
// The part of `path` after its last '/', or path itself.
const char *baseName(const char *path);
// A master dark's sidecar: "OAFE/DARKS/<name>.fits" -> "OAFE/DARKS/<name>.txt" in out (deleted with it); false for any
// other path or when it does not fit cap.
bool masterSidecar(const char *path, char *out, size_t cap);

// Content-Type by extension (any case): .jpg image/jpeg, .fits application/fits, .txt text/plain, .json
// application/json, anything else application/octet-stream. Every file goes out as a download (attachment).
const char *contentType(const char *name);
bool disposition(const char *name, char *out, size_t cap);  // attachment; filename="<name>"

// What writes to the card now.
struct Writers
{
    const char *runDir;    // the imaging session (exposing) or the stack (stacking) running: its folder, else ""
    bool exposing;         // frames go to runDir
    bool stacking;         // reads runDir, writes its stack files there (a dark's master to OAFE/DARKS)
    const char *shotsDir;  // a capture writes into this SHOTS folder, else "" (or nullptr)
    bool firmware;         // a controller update: OAFE/FIRMWARE, OAFE/BACKUP
    bool formatting;       // the whole card
    const char *darkFile = nullptr;  // "OAFE/DARKS/<exp>s_x<gain>.fits": the master the exposing session's stack will read
};
// Whether `path` (a folder, or a file in one) is being written: the route refuses it (409 "writing"); the run's STACKED
// JPEG (nights stackJpg) counts as its folder. A night's folders stay listable while a session writes into one of its
// run folders.
bool beingWritten(const char *path, const Writers &w);

// FAT date and time fields to Unix seconds (the Link's clock is UTC); 0 before 2020 (the clock was never set: SNTP
// sets it only once a hotspot with internet is joined).
uint32_t fatTime(uint16_t date, uint16_t time);

// One page of a folder: the `cap` largest names below `after` ("" = from the top), largest first. FAT keeps no order,
// so the whole folder is read for each page; only this page is kept. Names that fail nameOk are left out.
struct Entry
{
    char name[kNameMax + 1];
    bool dir;
    uint32_t size;
    uint32_t time;  // fatTime
};
struct Page
{
    Entry e[kPageMax];
    int cap;
    int n;
    bool more;  // names below the last one remain
    bool dirsOnly;
    char after[kNameMax + 1];
    void reset(int cap, const char *after, bool dirsOnly);  // cap clamped to 1..kPageMax
    void add(const char *name, bool dir, uint32_t size, uint32_t time);
};
// {"dir":"OAFE/DARKS","entries":[{"name":"20s_x2.fits","dir":false,"size":123,"time":0},...],"more":false}
bool listJson(const char *dir, const Page &p, char *out, size_t cap);

// The gain from an old session.txt's head ("frames: 20, gain: x4"), 0 when not there.
int gainFromLog(const char *text, size_t n);
bool isFits(const char *name);  // *.fits, any case

// ---- Ordered pages over the nights tree (GET /api/images) ----
// kWindowMax: the deepest entry a page may reach (offset + limit) in one folder, nights included.
// ponytail: a page keeps every entry above its end in PSRAM (kWindowMax x ~110 bytes); past 400 nights (or 400 items in
// one night's group) the oldest are not reachable from the phone (the folder browser still lists them). Upgrade: a
// two-pass select (keys first, then the names of the page) if a card ever holds that many.
constexpr int kWindowMax = 400;
struct Ranked
{
    uint32_t key;
    uint32_t size;
    uint32_t time;
    bool dir;
    uint8_t where;  // the caller's tag for the folder it came from (net/Files: 1 = SESSIONS)
    char name[kNameMax + 1];
};
// The `want` first entries of a folder in list order (key, then name, both larger first) and how many entries there
// were, from one pass in any order. Storage from the caller (`want` entries).
struct Window
{
    Ranked *e = nullptr;
    int want  = 0;
    int n     = 0;
    int total = 0;
    int low   = -1;  // the last kept entry while full (-1: not known)
    void reset(Ranked *store, int want);
    void add(uint32_t key, const char *name, bool dir, uint32_t size, uint32_t time, uint8_t where = 0);
    void sort();  // after the last add: e[0..n) in list order
};
// Whether a folder entry is an item of group `g` and its list key: Sessions (RAWS)/DarkRuns run folders, Shots .jpg/.fits
// files, Stacked .jpg files keyed by the name without ".jpg" (core/Nights orderKey: newest first), Darks .fits masters
// (shortest exposure first, then the lowest gain; others last).
bool listItem(nights::Group g, const char *name, bool dir, uint32_t &key);

// GET /api/images query, parsed strictly (the trust boundary): only these keys, each once, digits or names, nothing
// %-encoded.
//   (none) | offset=&limit=&per=        the nights page: nights newest first (NODATE on top), `limit` nights from
//                                        `offset` (default 3, 1..5), each with its first `per` items per group (5, 1..10)
//   night=<night>&group=sessions|shots|darkruns[&offset=][&limit=]   more of one group of one night (5, 1..20)
//   group=darks[&offset=][&limit=]       the master darks (6, 1..20)
// offset + limit stays within kWindowMax.
constexpr int kNightsDefault = 3;
constexpr int kNightsMax     = 5;
constexpr int kPerDefault    = 5;
constexpr int kPerMax        = 10;
constexpr int kGroupDefault  = 5;
constexpr int kDarksDefault  = 6;
constexpr int kGroupMax      = 20;
struct ImagesQuery
{
    bool nights;      // the nights page (else one group)
    nights::Group group;
    char night[nights::kNightMax];
    int offset;
    int limit;
    int per;
};
bool imagesQuery(const char *query, ImagesQuery &q);  // false: 400

// One item of a group page. Sessions: one per base, a RAWS folder and its STACKED JPEG together (either may be missing),
// or a SESSIONS folder core/SdCheck has not moved yet;
// runs: the stack JPEG / FITS (nights stackJpg, runFile: stats, no folder walk), running (its session or stack writes:
// nothing read); Shots and darks: size and fatTime.
struct Item
{
    char name[kNameMax + 1];
    uint32_t size;
    uint32_t time;
    int frames;
    bool running;
    bool jpg;
    bool fits;
    bool raws;      // the run folder is there (a sessions item may be its STACKED JPEG alone)
    bool txt;       // its session text is there
    bool sessions;  // the folder is in SESSIONS (not moved into RAWS yet: its JPEG in it)
};
struct GroupPage
{
    int total;
    int n;
    Item items[kGroupMax];
};
struct NightsPage
{
    int total;  // nights on the card
    int offset;
    int n;
    struct Night
    {
        char night[nights::kNightMax];
        GroupPage sessions, shots, darkRuns;
    } nights[kNightsMax];
};
// {"total":12,"offset":0,"nights":[{"night":"2026-12-05","sessions":{"total":7,"items":[RUN,...]},
//   "shots":{"total":3,"items":[SHOT,...]},"darkruns":{"total":1,"items":[RUN,...]}},...]}
// RUN  {"name":"M42_20s_x2_n20_20261205213000","date":"20261205-213000","target":"M42","exp":20,["auto":true,]"gain":2,"count":20,
//       "stack":true,"fits":true,"raws":true,"txt":true,["sessions":true,]"running":false}   (sessions: the folder
//       OAFE/NIGHTS/<night>/RAWS/<name> when raws, the JPEG OAFE/NIGHTS/<night>/STACKED/<name>.jpg when stack;
//       "sessions": the folder is SESSIONS/<name>, not moved yet, the JPEG in it; dark runs: DARKRUNS/<name>, the JPEG
//       in it; txt: <name>.txt (old form session.txt) is in the folder; its frames: list the folder; exp, gain 0: NA)
// SHOT {"name":"20261205213012_M42.jpg","date":"20261205-213012","size":123,"time":1796506212}
// DARK {"name":"20s_x2.fits","size":123,"time":1796506212}                     (OAFE/DARKS/<name>; .txt beside it)
// date: the UTC start ("" for NODATE or a name that is not ours), exp/gain/count 0 when the name is not ours.
constexpr size_t kImagesOutMax = 40 * 1024;
bool nightsJson(const NightsPage &p, char *out, size_t cap);
// {"night":"2026-12-05","group":"sessions","total":7,"offset":5,"items":[...]}; darks: {"group":"darks",...}
bool groupJson(const ImagesQuery &q, const GroupPage &p, char *out, size_t cap);

}  // namespace bridge::files
