#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "OafeImage.hpp"

// Pure parts of the controller update over the bridge (hw/RobinUpdate, docs/loader-protocol.md): the :XNV# answer,
// release asset names, the offer and the refusals, the settings backup and its comparison, the GET body.
namespace bridge::robinfw
{
// :XNV# -> "0.16.0,3001,O,1#": version, board id, O official / C custom, 1 with the OAFE loader.
struct FwInfo
{
    char version[16];
    uint16_t board;
    bool official;
    bool loader;
};
bool parseXnv(const char *reply, size_t n, FwInfo &out);

// The controller env name of a board id ("robin_e3"), nullptr when the board has no OAFE loader.
const char *boardEnv(uint16_t board);
// Where a board's app runs behind its loader (the image check's target); false when the board has no OAFE loader.
bool target(uint16_t board, oafe::Target &out);
// Release asset of a board's app image: "robin-<env>-firmware.bin" (its signature: + ".sig"). 0 when unknown or cap small.
size_t assetName(uint16_t board, char *out, size_t cap);

// What the update box offers for the Robin's firmware against an available (signed) version ("" = not known).
enum class Offer : uint8_t
{
    Unknown,   // the Robin did not answer :XNV# (no Robin, an old firmware, or it waits in the loader)
    NoLoader,  // it runs without the OAFE loader: install the loader once with the ST-Link (installer)
    Custom,    // a custom build: official updates are not offered over it ("Custom build: update with the installer")
    None,      // nothing available to compare yet
    Older,     // the available version is older than the Robin's
    Same,      // the same version
    Newer,     // newer than the Robin's: offer it
};
Offer offer(const FwInfo *robin, const char *available);
const char *offerName(Offer o);

// Why an install may not start now (nullptr: it may). `robin` null = the Robin does not answer (an install from the
// card still may: the loader is reached by power-cycling the controller).
struct StartCheck
{
    const FwInfo *robin;
    uint16_t imageBoard;   // from the image header
    const char *imageVersion;
    bool downgrade;        // the user confirmed an image not newer than the Robin's
    bool official;         // the image header says OFFICIAL
    bool quiet;            // nothing moves or tracks, no client command pending (main.cpp's update gate)
    bool camBusy;          // an imaging session, plate solve, guiding or autofocus runs
    bool focusMoving;
    bool otherJob;         // a bridge update or a catalog upload runs
};
const char *startRefusal(const StartCheck &c);

// What one LX200 probe of an install got: an answer, silence (the reply cap ran out), or it never went out (clients kept
// the arbiter busy and it was withdrawn).
enum class Probe : uint8_t
{
    Reply,
    Silent,
    NotSent,
};
// An install whose :XNV# gave no good answer (hw/RobinUpdate): may the bridge take the UART for a recovery through the
// loader? Only when the Robin was silent to both :XNV# and :GVP# (it waits in its loader, or is off). Anything that
// answers runs an app without the loader ("noloader": never a blind takeover, STOP must keep reaching it); a probe that
// never went out proves nothing ("mount busy"). The downgrade check uses `lastVersion`, the app version the Robin
// reported earlier ("" = none seen: nothing to compare). nullptr: go ahead.
const char *recoveryRefusal(Probe xnv, Probe gvp, const char *lastVersion, const char *imageVersion, bool downgrade);

// One :XCL<id># row as the backup keeps it: "<id>,<type>,<min>,<max>,<def>,<value>,<group>,<key>,..." (the rest kept raw).
struct Row
{
    int id;
    long value;
    std::string key;
    std::string raw;  // the whole row without '#'
};
bool parseRow(const char *reply, size_t n, Row &out);
// The Robin's RA ring end from its :XCL42# reply (row `raphys`, 0.01 h; firmware with the setup rows), with or
// without the closing '#': false for any other row or an older firmware (then the bridge keeps its compile-time mirror).
constexpr int kRaPhysRowId = 42;
bool ringEndHours(const char *reply, size_t n, double &hours);
// /OAFE/BACKUP/robin-settings-<stamp>.json body. stamp "20261201-213000" (UTC) or "" when no clock is known.
std::string backupJson(const FwInfo *robin, const char *stamp, const std::vector<Row> &rows);
// The backup's file name for a UTC time in ms since 1970; without a clock (0) "robin-settings-nodate-<tag>.json", tag a
// number the caller makes unique.
std::string backupName(uint64_t utcMs, uint32_t tag);
std::string stampOf(uint64_t utcMs);  // "20261201-213000", "" for 0

// Rows whose value differs between before and after the update, matched by key: "rasteps 8812->8800", a row gone
// "lang 0->-" and a new one "newkey -->5". At most `max` entries.
std::vector<std::string> diff(const std::vector<Row> &before, const std::vector<Row> &after, size_t max);

// ---- Settings restore (Settings > Update: a backup written before an update, or any earlier one) ----
// A backup file's name as the bridge writes it: "robin-settings-<...>.json", only [A-Za-z0-9_-] between, at most 64
// characters, no path. Anything else is refused (the name comes from the page).
bool validBackupName(const char *name);
// GET /api/robin/backups: {"files":[...]} the valid names, newest first (the stamps sort; "nodate" ones last).
std::string backupListJson(std::vector<std::string> names);
// The rows of a backup file (backupJson's format): key and value of each; false when it is not one.
bool parseBackup(const char *json, size_t n, std::vector<Row> &out);
// What a restore writes: rows matched by key against the controller's current rows (:XCL), one :XCS per value that
// differs and lies in the current row's range; keys this firmware does not have (or whose value is out of range now)
// are skipped and listed. Rows already equal need nothing.
struct RestorePlan
{
    std::vector<std::pair<int, long>> sets;  // current row id, value
    std::vector<std::string> skipped;        // "key" (unknown) or "key=value" (out of range)
    size_t same = 0;                         // rows already at the backup's value
};
RestorePlan restorePlan(const std::vector<Row> &backup, const std::vector<Row> &current);
// The :XCS command of one set: ":XCS<id>,<value>#"; 0 when the value does not fit :XCS (4 digits) or cap is small.
size_t setCommand(int id, long value, char *out, size_t cap);

// ---- Update all (hw/RobinUpdate: both parts from one release of the channel, the Drive first) ----
// The steps in their order: download Drive (PSRAM, then /OAFE/FIRMWARE), download Link (streamed into the inactive
// slot, signed and checked, not selected; last, so the Update library's internal buffer is not held through the Drive's
// TLS sessions), install Drive (backup, loader, :XNV# reports the new version), restart Link (the slot selected).
enum class AllStep : uint8_t { Drive, Link, Install, Restart };
const char *allStepName(AllStep s);  // "drive", "link", "install", "restart"
struct AllPlan
{
    bool link           = false;  // the Link goes to the release: download Link, restart Link
    bool drive          = false;  // the Drive goes to the release: download Drive, install Drive
    const char *refusal = nullptr;
};
// Which parts move to `release` ("0.19.0", no "v"). A part already on it is skipped (never reinstalled); one newer than
// it (Beta -> Stable) goes back only with `downgrade`, else "older". The Drive must answer, with the loader, as an
// official build, else norobin, noloader, custom (the single updates stay for those). A version that does not parse:
// "internal". Mixed versions are fine: nothing here refuses a Link and a Drive that differ.
AllPlan allPlan(const char *link, const FwInfo *drive, const char *release, bool downgrade);
int allSteps(const AllPlan &p);              // 0..4
int allStepNo(const AllPlan &p, AllStep s);  // s's number (from 1) among p's steps, 0 when p skips it
// The Drive is behind (GET /api/info "driveOld", the page's banner): it answers and runs a version older than the
// Link's or than the channel's latest release (`latest` with or without "v", "" = not known).
bool driveBehind(const FwInfo *drive, const char *link, const char *latest);

// GET /api/robin/update.
struct Status
{
    const char *phase;      // idle, checking, downloading, verifying, backup, entering, sync, writing, finishing,
                            // starting, readback, done, failed
    uint8_t percent;        // image written, 0..100
    const FwInfo *robin;    // null: not known
    const char *available;  // the latest release's version for this board, "" = not known
    const char *card;       // the version of the image kept on the card, "" = none
    bool cardOfficial;
    const char *error;      // when failed
    const char *backup;     // the backup file, "" = none yet
    const std::vector<std::string> *diff;
    bool quiet;
    bool internet;
    // The last settings restore: "" none yet; "running", "done", "failed" (restoreError then says why).
    const char *restore = "";
    const char *restoreError = nullptr;
    const std::vector<std::string> *restoreSkipped = nullptr;
    size_t restoreSet = 0;  // rows written
    // The bridge's own build and channel (the page shows both boards' status in one box).
    bool bridgeOfficial = false;
    const char *channel = "stable";
    // Update all, as "all":{phase,step,steps,name,percent,link,drive[,error]}: phase idle, checking (the release
    // lookup, no steps yet), running, done, failed (allError says why, at step allStep).
    const char *allPhase = "idle";
    AllPlan allPlan{};
    AllStep allStep    = AllStep::Drive;
    uint8_t allPercent = 0;  // within the step
    const char *allError = nullptr;
};
std::string statusJson(const Status &s);
}  // namespace bridge::robinfw
