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
constexpr int kDarkFramesDefault = 20;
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

// 10/20/30/40/50 s at x1, x2 and x4, 20 frames each (15 pairs).
void darkPlanDefault(DarkPlan &p);

// "10x1, 0.5x4;20x8": pairs of exposure (s) and gain, written <exp>x<gain>, apart by commas, semicolons or newlines
// (spaces are ignored). Replaces plan.pair and plan.n (not frames); blank text restores the defaults. A pair that would
// make the same master dark as an earlier one is dropped. False, plan untouched: a malformed or out-of-range pair, none
// of them, or more than kDarkPairsMax.
bool darkPairsParse(const char *text, DarkPlan &plan);
// The same list in its canonical form, "10x1,0.5x4,20x8" (<= kDarkPairsTextMax with the NUL).
bool darkPairsText(const DarkPlan &plan, char *out, size_t cap);

// The master dark's file name for a requested exposure and gain, "10s_g4_dark.fits": the exposure as the frames really
// have it (whole sensor lines), which is what the stack of a dark session and a light stack both use.
bool darkNameFor(double exp, int gain, char *out, size_t cap);

// The pairs of `plan` whose master dark `have(ctx, name)` does not know, as indexes into plan.pair; returns how many.
int darkTodo(const DarkPlan &plan, bool (*have)(void *, const char *), void *ctx, uint8_t *idx);

// Estimated seconds: RAW setup, the settle frames (whole frames, cfg::kSessionSettleMs), `frames` exposures with their
// card writes, and the stack that makes the master dark. Bench-calibrated constants, an estimate for the "about N min".
uint32_t darkPairSeconds(double exp, int frames);
uint32_t darkRunSeconds(const DarkPlan &plan, const uint8_t *idx, int n);

// The dark session of one pair: cap on, `frames` frames, target DARK, no phone time (numbered folders S0007_..., so two
// gains of one exposure never share a folder).
SessionStart darkStart(const DarkPair &p, int frames);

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
};
// {"start":true[,"exp":10,"gain":4]} | {"check":true[,"exp":10,"gain":4]} | {"stop":true} |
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
};
// {"state":"idle","pairs":"10x1,...","frames":10,"todo":0,"made":0,"skipped":0[,"error":"..."],
//  "chk":{"seq":0,"todo":0,"skip":0,"secs":0}}
bool darksStatusJson(const DarksStatus &s, char *out, size_t cap);
}  // namespace bridge
