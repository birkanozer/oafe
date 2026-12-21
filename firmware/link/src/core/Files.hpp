#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Bench.hpp"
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

// The folders the phone sees: OAFE/NIGHTS, OAFE/NIGHTS/<night>, its STACKED, RAWS and DARKRUNS, one level of
// run folders below RAWS and DARKRUNS, OAFE/DARKS, OAFE/DARKS/RUNS and one level of dark run folders below it,
// OAFE/BACKUP, OAFE/FIRMWARE, OAFE/LOGS. Nothing else on the card (catalog, boot check, an older layout's folders kept with Use
// anyway) is reachable.
bool nameOk(const char *s, size_t n);
bool dirOk(const char *dir);
bool fileOk(const char *path);        // <dirOk>/<name>
bool sessionDirOk(const char *path);  // a run folder (nights parseRunDir): the one kind of folder a delete may take
// The part of `path` after its last '/', or path itself.
const char *baseName(const char *path);
// A master dark's sidecar: "OAFE/DARKS/<name>.fits" -> "OAFE/DARKS/<name>.txt" in out (deleted with it); false for any
// other path (a dark run's files in OAFE/DARKS/RUNS/<run>/ included) or when it does not fit cap.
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
    bool firmware;         // a controller update: OAFE/FIRMWARE, OAFE/BACKUP
    bool formatting;       // the whole card
    const char *darkFile = nullptr;  // "OAFE/DARKS/<exp>s_x<gain>_b2ispB_<key>.fits": the master the exposing session picked (pickMaster)
};
// Whether `path` (a folder, or a file in one) is being written: the route refuses it (409 "writing"); the run's STACKED
// JPEG (nights stackJpg) counts as its folder. A night's folders stay listable while a session writes into one of its
// run folders; a stack holds OAFE/DARKS (a master may be written) but not the other dark runs in OAFE/DARKS/RUNS.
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
    void add(uint32_t key, const char *name, bool dir, uint32_t size, uint32_t time);
    void sort();  // after the last add: e[0..n) in list order
};
// Whether a folder entry is an item of group `g` and its list key: Sessions (RAWS)/DarkRuns run folders, Stacked .jpg files keyed by the name without ".jpg" (core/Nights orderKey: newest first), Darks .fits masters
// (shortest exposure first, then the lowest gain; others last).
bool listItem(nights::Group g, const char *name, bool dir, uint32_t &key);

// GET /api/images query, parsed strictly (the trust boundary): only these keys, each once, digits or names, nothing
// %-encoded.
//   (none) | offset=&limit=&per=        the nights page: nights newest first (NODATE on top), `limit` nights from
//                                        `offset` (default 3, 1..5), each with its first `per` items per group (5, 1..10)
//   night=<night>&group=sessions|darkruns[&offset=][&limit=]   more of one group of one night (5, 1..20)
//   group=darkruns[&offset=][&limit=]    the dark runs in OAFE/DARKS/RUNS (5, 1..20)
//   group=darks[&offset=][&limit=]       the master darks (6, 1..20)
//   group=bench[&offset=][&limit=]       the sky test runs of every night (5, 1..20; no night)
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

// One item of a group page. Sessions: one per base, a RAWS folder and its STACKED JPEG together (either may be missing);
// runs: the stack JPEG / FITS (nights stackJpg, runFile: stats, no folder walk), running (its session or stack writes:
// nothing read); darks: size and fatTime.
struct Item
{
    char name[kNameMax + 1];
    uint32_t size;
    uint32_t time;
    int frames;
    bool running;
    bool jpg;
    bool fits;
    bool raws;  // the run folder is there (a sessions item may be its STACKED JPEG alone)
    bool txt;   // its session text is there
    bool master;  // a dark run: the master dark of its exposure, gain and step (its text's master= line) is in OAFE/DARKS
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
        GroupPage sessions, darkRuns;
    } nights[kNightsMax];
};
// {"total":12,"offset":0,"nights":[{"night":"2026-12-05","sessions":{"total":7,"items":[RUN,...]},
//   "darkruns":{"total":1,"items":[RUN,...]}},...]}
// RUN  {"name":"M42_20s_x2_n20_20261205213000","date":"20261205-213000","target":"M42","exp":20,["auto":true,]"gain":2,"count":20,
//       "stack":true,"fits":true,"raws":true,"txt":true,["master":true,]"running":false}   (sessions: the folder
//       OAFE/NIGHTS/<night>/RAWS/<name> when raws, the JPEG OAFE/NIGHTS/<night>/STACKED/<name>.jpg when stack; dark
//       runs: OAFE/DARKS/RUNS/<name> (or a night's DARKRUNS/<name>), the JPEG in it, "master" (dark runs only): its
//       master dark is on the card; txt: <name>.txt (old form session.txt) is in the folder; its frames: list the
//       folder)
// DARK {"name":"20s_x2.fits","size":123,"time":1796506212}                     (OAFE/DARKS/<name>; .txt beside it)
// date: the UTC start ("" for NODATE or a name that is not ours), exp/gain/count 0 when the name is not ours.
constexpr size_t kImagesOutMax = 40 * 1024;

// ---- Sky test runs (m21): GET /api/images?group=bench ----
// A run folder whose target is "BENCH-..." across every night, newest first (orderKey: the UTC time in its name). The
// ranking keeps "<night>/<leaf>" as a name (benchEntry / benchEntrySplit); the card task reads each run's text for its
// `bench:` line (core/Bench), its last `bench result:` line and its `optics=` label (the tree is the index).
constexpr int kBenchKeys = kBenchMeasN;
extern const char *const kBenchKeyNames[kBenchKeys];  // core/Bench BenchMeas's keys, in its order
struct BenchResult
{
    bool has[kBenchKeys];  // `-` (null) is false
    double v[kBenchKeys];
};
constexpr size_t kBenchOpticsMax = 160;
struct BenchItem
{
    char night[nights::kNightMax];
    char id[kNameMax + 1];
    BenchInfo info;
    bool result;  // a valid `bench result:` line is in the text
    BenchResult meas;
    bool stack;   // its stack FITS is there (what the phone measures)
    char optics[kBenchOpticsMax];
};
struct BenchPage
{
    int total;
    int n;
    BenchItem items[kGroupMax];
};
// "<night>/<leaf>" into out (kNameMax + 1); split back (night: kNightMax, leaf: kNameMax + 1). False when it does not fit
// or is not that form.
bool benchEntry(const char *night, const char *leaf, char *out, size_t cap);
bool benchEntrySplit(const char *entry, char *night, char *leaf);
// The last well-formed "bench result: stars=12 fwhm=3.1 ... limmag=17.2 meas=oafe-measure 1" line of a session text
// (every key present, each a finite number or `-`; unknown keys ignored); false: none.
bool parseBenchResult(const char *text, BenchResult &out);
// The `optics=` line's value of a session text (up to kBenchOpticsMax - 1 characters); "" when it has none.
void benchOptics(const char *text, char *out, size_t cap);
// Not measured yet and worth offering: no result, a stack present, the batch ended ok or lost tracking. Runs that ended
// cancel or error, or still say run (power lost), are never offered; a retried run is not listed at all.
bool benchUnmeasured(const BenchItem &b);
// {"group":"bench","total":3,"offset":0,"items":[{"night":"2026-12-05","id":"BENCH-NPS1_10s_x2_n10_20261205213000",
//   "bench":{"test":"short","try":1,"pair":1,"n":1,"loc":"off","campos":"eyepiece","end":"ok","ver":1},"stack":true,
//   "result":{"stars":12,"fwhm":3.1,...,"limmag":null}|null,"unmeasured":false,"optics":"..."}]}
bool benchJson(const ImagesQuery &q, const BenchPage &p, char *out, size_t cap);
bool nightsJson(const NightsPage &p, char *out, size_t cap);
// {"night":"2026-12-05","group":"sessions","total":7,"offset":5,"items":[...]}; darks and OAFE/DARKS/RUNS: no "night"
// ({"group":"darks",...}, {"group":"darkruns",...})
bool groupJson(const ImagesQuery &q, const GroupPage &p, char *out, size_t cap);

}  // namespace bridge::files
