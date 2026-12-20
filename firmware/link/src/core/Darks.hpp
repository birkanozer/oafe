#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Session.hpp"

// The pure half of "Create dark frames" (hw/Darks): the list of exposure/gain pairs, which of them still lack a master
// dark, the time a run takes, and the /api/cam/darks bodies. Each pair is an ordinary dark session (core/Session,
// hw/Session), so the master dark is the one a light session of that exposure and gain subtracts.
namespace bridge
{
constexpr int kDarkPairsMax      = 24;
constexpr int kDarkFramesDefault = 30;
constexpr int kDarkFramesMax     = 99;
constexpr size_t kDarkPairsTextMax = 256;  // "12.345x16," is 10 characters
constexpr size_t kDarksJsonMax     = 512;

struct DarkPair
{
    double exp;  // s, kSessionExpMin..kSessionExpMax, up to 3 decimals
    int gain;    // x1..kSessionGainMax
};

struct DarkPlan
{
    DarkPair pair[kDarkPairsMax];
    int n;       // 1..kDarkPairsMax
    int frames;  // per pair, 1..kDarkFramesMax
};

// 10, 20 and 25 s at x2 and x4, 30 frames each (6 pairs, kDefaultText).
void darkPlanDefault(DarkPlan &p);

// "10x1, 0.5x4;20x8": pairs of exposure (s) and gain, written <exp>x<gain>, apart by commas, semicolons or newlines
// (spaces are ignored). Replaces plan.pair and plan.n (not frames); blank text restores the defaults. A pair that would
// make the same master dark as an earlier one is dropped. False, plan untouched: a malformed or out-of-range pair, none
// of them, or more than kDarkPairsMax. A gain above kSessionGainMax or an exposure above kSessionExpMax is out of
// range; with `dropOver` (a list stored before the sensor's x8 cap or the 26 s cap) such pairs are dropped instead,
// and the list is refused only when none is left.
bool darkPairsParse(const char *text, DarkPlan &plan, bool dropOver = false);
// The same list in its canonical form, "10x1,0.5x4,20x8" (<= kDarkPairsTextMax with the NUL).
bool darkPairsText(const DarkPlan &plan, char *out, size_t cap);

// The master dark's file name for a requested exposure and gain, "10s_x4_b2ispB_notemp.fits" (/OAFE/DARKS): the exposure as the frames really
// have it (whole sensor lines), which is what the stack of a dark session and a light stack both use; `key` the
// temperature step (core/Session darkName).
bool darkNameFor(double exp, int gain, char *out, size_t cap, const char *key = kTempKeyNone);

// Whether a finished dark run of `newCount` frames replaces the master that has `oldCount` (its STACKCNT; 0: none, or
// no count): at least as many frames (the ruling says "more"; one comparison, so a veto is a one-character change).
bool masterReplaces(int oldCount, int newCount);

// What the card says of a pair's master dark (OAFE/DARKS/<name>) before a dark run's stack replaces it (hw/Session). Only
// a stat() failing with ENOENT says it is missing; any other failure is a card error: the master may be there.
struct MasterSeen
{
    int statErr     = 0;      // 0: stat() found it; else its errno (ENOENT: missing)
    bool partWaits  = false;  // missing, and <name>.part is there: a failed swap's, the only copy until the mount check
    bool unreadable = false;  // a whole header block that could not be read: its count is unknown
    int count       = 0;      // its STACKCNT (0: none, no END card, shorter than a block: no master)
};
// Whether a dark run of `newCount` frames replaces it: missing with no part waiting (the run would overwrite that
// part), or read with at most `newCount` frames (masterReplaces); never with `noBias` (a re-stack whose run text has no
// bias= line: its bias frames are never saved, and a master needs its OAFEBIAS), never over a master the card could not
// tell (a stat error that is not ENOENT and a failed read).
bool masterSwapOk(const MasterSeen &m, bool noBias, int newCount);
// Whether a dark run's re-stack may make the master: the run's bias (`bias` >= 0, from its text) and every frame its
// folder name counts (`found` >= the name's n). A stopped or failed pair, which its session never stacked, never turns
// into a master this way; a name that is not ours neither. With a master on the card (`masterThere`) only a run strictly
// newer than the one that made it replaces it: the run's UTC start from its name against the master's DATE-OBS
// (`masterUtc`, 0 = none); equal (the same run), older, or either time unknown (S nnnn) keeps the master.
bool restackMakesMaster(const char *leaf, int found, double bias, bool masterThere, uint32_t masterUtc);
// Whether the plan counts a pair as having its master (hw/Darks): a file with data made after the exposure fix
// (`current`), or one a card error hides (`statErr` not 0 nor ENOENT: a master that may be there is never planned over).
bool masterHave(int statErr, long size, bool current);

// The pairs of `plan` whose master dark `have(ctx, name)` does not know, as indexes into plan.pair; returns how many.
// `key`: the temperature step read at the batch's start (core/CamTemp tempKey; kTempKeyNone with the sensor Off): only
// that step's master counts, never a notemp or a neighbour step's one.
int darkTodo(const DarkPlan &plan, const char *key, bool (*have)(void *, const char *), void *ctx, uint8_t *idx);

// The index of the plan's pair that makes the same master dark as `exp` x `gain` (darkNameFor, darkPairsParse's rule;
// a requested or a real exposure), -1 for none. darkPlanHas: whether there is one.
int darkPlanIndex(const DarkPlan &plan, double exp, int gain);
bool darkPlanHas(const DarkPlan &plan, double exp, int gain);

// Which pairs of `plan` have their master dark, in list order: '1' have, '0' not (the `idx` of darkTodo are the '0's),
// "0110" (<= kDarkPairsMax + 1 with the NUL). The Frame presets' "· no dark yet" marks (decision 0002).
bool darkHaveText(const DarkPlan &plan, const uint8_t *idx, int n, char *out, size_t cap);

// Estimated seconds: RAW setup, the settle frames (whole frames, cfg::kSessionSettleMs), `frames` exposures with their
// save and calibration, and the stack that makes the master dark. Bench-calibrated constants, an estimate for the "about N min".
uint32_t darkPairSeconds(double exp, int frames);
uint32_t darkRunSeconds(const DarkPlan &plan, const uint8_t *idx, int n);

// The dark session of one pair: cap on, `frames` frames, target DARK, no phone time (hw/Darks sets the run's, else
// hw/Session takes the Link's clock, else S nnnn; the gain in the OAFE/DARKS/RUNS folder name keeps two gains of one
// exposure apart).
SessionStart darkStart(const DarkPair &p, int frames);

// The checks the phones asked for and their last answers (hw/Darks, under its lock). Each {"check":true} gets its own
// seq (202 {"seq":n}) and its answer is read back by that seq (GET /api/cam/darks?chk=n), so two phones never take each
// other's answer and a check asked while another one runs waits its turn instead of being refused.
struct DarkCheckReq
{
    uint32_t seq;
    bool hasPair;  // only `pair` (the page's box for one light session), else the whole list
    DarkPair pair;
    bool hasBench = false;  // the sky test's pairs (core/Bench benchPairs) instead of the list
    BenchTest bench = BenchTest::Short;
};
struct DarkCheckAns
{
    uint32_t seq;  // 0: none yet
    int todo;
    int skip;
    uint32_t secs;
};
struct DarkChecks
{
    static constexpr int kSlots = 4;  // checks waiting, and answers kept (four phones at once)
    DarkCheckReq q[kSlots]{};
    int n         = 0;  // waiting, oldest first
    uint32_t next = 0;  // the last seq handed out
    DarkCheckAns a[kSlots]{};  // by seq % kSlots
    uint32_t last = 0;         // the newest seq answered
    // Its seq; 0 when kSlots wait already.
    uint32_t add(bool hasPair, const DarkPair &pair, bool hasBench = false, BenchTest bench = BenchTest::Short);
    bool take(DarkCheckReq &out);                      // the oldest waiting one; false when none
    void drop(uint32_t seq);                           // a waiting one taken back (its task could not start)
    void answer(const DarkCheckAns &ans);
    // The answer of `seq` (0: the newest); nullptr when it is not there yet or no longer kept.
    const DarkCheckAns *find(uint32_t seq) const;
};

// The pairs a check or a run works on: the sky test's (`hasBench`, with the list's frames), the one pair (`hasPair`), or
// the user's whole list. True only for the whole list: only then may its "have" marks change (a bench or one-pair
// check leaves the Frame presets' marks as they are).
bool darkPlanOf(const DarkPlan &list, bool hasPair, const DarkPair &pair, bool hasBench, BenchTest bench, DarkPlan &out);

enum class DarksPost
{
    Start,       // run the plan, or only `pair` when hasPair
    Stop,
    Check,       // which pairs (the plan's, or only `pair`) lack a master, and how long it takes: answered in "chk"
    Set,         // new pairs text and/or frames
    BadRequest,
};
struct DarksReq
{
    bool hasPair;
    DarkPair pair;
    bool hasPairs;
    char pairs[kDarkPairsTextMax];  // checked: darkPairsParse takes it
    int frames;                     // 0 = unchanged
    char time[17];                  // a start's phone UTC "YYYYMMDDTHHMMSSZ" (nights phoneUtc), "" = none
    bool hasBench;                  // "bench":"short"|"long" (start or check only): the sky test's pairs (m21)
    BenchTest bench;
};
// {"start":true[,"exp":10,"gain":4][,"time":"20261205T213000Z"]} | {"check":true[,"exp":10,"gain":4]} (either may
// carry "bench":"short"|"long" instead of exp and gain: the sky test's pairs, m21) | {"stop":true} |
// {"pairs":"10x1,20x4"[,"frames":10]} | {"frames":10}. Anything else is BadRequest.
DarksPost darksPostVerdict(const char *body, size_t n, DarksReq &req);

struct DarksStatus
{
    const char *state;   // "idle", "running", "done", "stopped", "failed"
    const char *pairs;   // darkPairsText
    int frames;
    int todo;            // pairs of the last or current run (those without a master when it began)
    int made;            // finished master darks of that run
    int skipped;         // pairs left out: a master was there
    const char *error;   // nullptr or a fixed token (a session's: "lowmem", "card", "space", "busy", ...)
    uint32_t chkSeq;     // answer to the last {"check":true}: seq counts up, the page waits for a new one
    int chkTodo;
    int chkSkip;
    uint32_t chkSecs;    // estimated seconds of the checked pairs that lack a master
    const char *chkHave; // darkHaveText of the last whole-list check (a one-pair check leaves it), nullptr = ""
};
// {"state":"idle","pairs":"10x1,...","frames":10,"todo":0,"made":0,"skipped":0[,"error":"..."],
//  "chk":{"seq":0,"todo":0,"skip":0,"secs":0,"have":"0110"}}
bool darksStatusJson(const DarksStatus &s, char *out, size_t cap);
}  // namespace bridge
