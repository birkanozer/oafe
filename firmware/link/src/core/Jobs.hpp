#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Catalog.hpp"
#include "core/Session.hpp"
#include "core/UpdateApi.hpp"

// The activity banner's list (GET /api/jobs and the `jobs` push topic, net/Http): what the Link runs now, built from the
// status accessors the other routes already read, and which of those a phone may cancel (the cancel rules, one place,
// answered 409 "notnow" once a job passed its safe point). Pure: net/Http fills Inputs, this decides.
//
// {"jobs":[{"kind":"light","state":"exposing","done":3,"count":20,"cancel":true},
//          {"kind":"dark","state":"exposing","done":3,"count":20,"pair":2,"pairs":9,"cancel":true},
//          {"kind":"restack","state":"stacking","cancel":true},
//          {"kind":"link","state":"downloading","percent":41,"cancel":false},
//          {"kind":"drive","state":"writing","percent":12,"cancel":false},
//          {"kind":"all","state":"running","step":1,"steps":4,"name":"drive","percent":10,"cancel":true},
//          {"kind":"catalog","state":"build","percent":38,"cancel":true}]}
// Session order first, then updates, then the catalog; at most one job of each kind. "percent" only when known.
namespace bridge::jobs
{
enum class Kind : uint8_t { Light, Dark, Restack, Link, Drive, All, Catalog };
const char *kindName(Kind k);  // "light", "dark", "restack", "link", "drive", "all", "catalog"

struct Inputs
{
    // session::imagingRun() and session::stacking(), with the status line (core/Session SessionStatus); `dark`: the run is
    // a dark session or a dark run (pairs > 0 says so too).
    bool run      = false;
    bool stacking = false;
    bool dark     = false;
    SessionState state = SessionState::Idle;
    int count = 0, done = 0, pair = 0, pairs = 0;
    // net/Update's status: a GitHub install is Downloading / Verifying. A .bin upload sets no phase: it is not a job (the
    // phone aborts its own request).
    updapi::Phase link = updapi::Phase::Idle;
    uint32_t linkGot = 0, linkTotal = 0;
    // hw/RobinUpdate's status: phase (idle, checking, downloading, verifying, backup, entering, sync, writing, finishing,
    // starting, readback, done, failed) and percent; Update all's "all" object (phase idle, checking, running, done,
    // failed; step "drive", "link", "install", "restart"; step number of `steps` from 1).
    const char *drive = "idle";
    uint8_t drivePercent = 0;
    const char *all = "idle", *allStep = "";
    uint8_t allStepNo = 0, allSteps = 0, allPercent = 0;
    // hw/Catalog's status.
    catapi::Phase cat = catapi::Phase::Idle;
    bool catAssembling = false;
    uint8_t catFile = 0, catFiles = 0;
};

// Whether `k` runs now (the other kinds' fields are ignored).
bool running(const Inputs &in, Kind k);

enum class Verdict : uint8_t
{
    Ok,      // stop it
    NotNow,  // runs, but past its safe point: 409 "notnow"
    NoJob,   // no such job now: 409 "nojob"
};
// The state rules, per kind:
//  - light, dark, restack: always Ok while it runs (frames taken stay on the card; a cancelled stack leaves the RAW files).
//  - link: Ok before its first OTA write (got 0 while Downloading); NotNow once bytes are written or while Verifying.
//  - drive: Ok until the Robin enters its loader (":XNB#", phase "entering"): checking, downloading, verifying, backup;
//    NotNow from there on.
//  - all: Ok while checking and in its Drive download step (nothing installed, nothing selected); NotNow from the Link
//    download on.
//  - catalog: Ok while a build downloads or waits; NotNow while the stars build assembles, or once every file is done (the
//    objects build's read-back, hash and swap ignore a cancel); an upload is not a build: NotNow. A cancel deletes the
//    finished tidNN.bin files, which the confirm text must say.
Verdict cancelVerdict(const Inputs &in, Kind k);
const char *verdictCode(Verdict v);  // "ok", "notnow", "nojob"

// Reads the session fields of a GET /api/cam/session body (core/Session sessionStatusJson) into `in`: state, count, done, pair,
// pairs (absent pair/pairs: 0). False when the state is missing or not one of the status names. run, stacking and dark
// come from the accessors (session::imagingRun, stacking, lightImaging), never from the body.
bool sessionFromStatus(const char *body, Inputs &in);

constexpr size_t kBodyMax = 768;  // the worst case, every kind at once, fits (JobsTest.WorstCaseFits)
// The GET /api/jobs body into out. False when it does not fit cap.
bool toJson(const Inputs &in, char *out, size_t cap);
}  // namespace bridge::jobs
