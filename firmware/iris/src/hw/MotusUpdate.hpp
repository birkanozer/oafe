#pragma once

#include <esp_http_server.h>

#include <cstddef>
#include <cstdint>
#include <string>

#include "core/Jobs.hpp"

// Controller (Motus) firmware updates through the OAC loader (docs/loader-protocol.md, docs/wiki/Updates.md). One job at
// a time in its own task: the release check, the GitHub download (the shared outbound slot), an upload saved to the card,
// the install. Images are kept on the card in /OAC/FIRMWARE (<asset> and <asset>.sig), so an interrupted install can
// run again from there (the controller waits in its loader). Only signed release images (domain "oac-motus ") whose
// header matches the board Motus reports go over; a custom build or a Motus without the loader is told to use the
// installer.
//
// An install: back up every settings row (:XCN#, :XCL<id>#) to /OAC/BACKUP/motus-settings-<UTC>.json, :XNB#, then the
// update owns Motus UART (MotusUart::own, the arbiter offline: clients get refusals, nothing can move), runs the
// loader session (core oac::ldr::Host, three tries), gives the UART back, reads :XNV# and the rows again and lists the
// settings that differ.
//
// GET  /api/motus/update -> core/MotusFw statusJson.
// POST /api/motus/update {"check":true} | {"install":"github"|"card"|"all"[,"downgrade":true]}: 202 started; 400
//      invalid; 403 origin; 409 busy, mount busy, offline (github without a joined hotspot), nocard, nomotus, custom,
//      noloader, board, older (the page asks, then sends downgrade).
// Update all ({"install":"all"}, startAll): both parts from the channel's latest release in one job, Motus first:
//      download Motus (PSRAM, the card), download Iris (net/Update stage: the inactive slot, signed, not selected),
//      install Motus (as above, until :XNV# reports the new version), restart Iris (net/Update select). Steps for a part
//      already on the release are skipped; a part ahead of it goes back only with downgrade. Any failure before the
//      restart leaves Iris as it was. Progress in GET's "all" object (core/MotusFw Status).
// POST /api/motus/update?sig=<version>:<128 hex> with the image as the body: kept in PSRAM, checked and saved to the
//      card by the task (GET shows it as "card"); 202, or 400 nosig/size, 403, 409 busy.
namespace iris::motusfw
{
void begin();                            // setup()
esp_err_t get(httpd_req_t *req);         // GET /api/motus/update
esp_err_t post(httpd_req_t *req);        // POST /api/motus/update
bool busy();                             // any task: a job runs (an install also holds the mount gate shut)
bool installing();                       // any task: an install runs (backup to read-back)

// Loop task: Iris's own LX200 commands of this module (the task's :XC rows, :XNB#, :XNV#) and the :XNV# poll.
// nextCommand() only while the arbiter is idle; its reply goes to onReply() (Poll::Fw in main.cpp), or noReply() when
// the arbiter gave it up.
size_t nextCommand(uint32_t nowMs, char *out, size_t cap);
void onReply(const char *p, size_t n);
void noReply();
// Loop task, every pass: the arbiter goes offline while the update owns the UART (MotusUart::owned()).
bool offline();
// The loop's update gate inputs, published each pass (read by the task from another core).
void setGate(bool quiet, bool camBusy, bool focusMoving);

// Starts a check (github), or an install from GitHub (the update channel's latest, net/Update channel()) or from the
// card's image: the page's POST and the USB console go through it. nullptr when started, else the refusal (offline,
// nocard, mount busy, noloader, custom, busy, memory); *status gets the HTTP status line.
const char *startJob(bool check, bool github, bool down, const char **status);
// Update all (the page's POST and the USB console): nullptr when started, else the refusal (custom, offline, nocard,
// mount busy, nomotus, noloader, busy, memory); the job's own errors (GET "all".error) are the single updates' codes.
const char *startAll(bool down, const char **status);
// The activity banner (core/Jobs): jobsFill() sets Inputs' Motus and Update all fields (any task); cancel(all) stops
// Motus update (or Update all) before the loader hand-over: the download, the checks and the settings backup end with
// phase idle and no error. Ok, or NotNow once "entering" (all: from Iris download on), or NoJob. The check and the
// hand-over are atomic (a request before ":XNB#" is always seen). A Motus image uploaded to the card is not a job.
void jobsFill(jobs::Inputs &in);
jobs::Verdict cancel(bool all);
// GET /api/info "motusOld" (any task; takes the state lock briefly): Motus answers and is older than
// this Iris or than the channel's latest release (core/MotusFw motusBehind).
bool motusBehind();
// Motus's version from its last :XNV# answer ("0.22.0", " custom" added for a custom build; any task, the state lock
// briefly), for the session text. False when Motus has not answered it.
bool motusVersion(char *out, size_t cap);
// A settings restore from /OAC/BACKUP/<name> (core/MotusFw restorePlan, rows matched by key; the page confirms first):
// POST /api/motus/update {"restore":"<name>"}. nullptr when started, else invalid, nocard, nomotus, busy, memory.
const char *startRestore(const char *name);
// GET /api/motus/backups: {"files":[...]} newest first.
esp_err_t backups(httpd_req_t *req);
// The GET /api/motus/update body (the USB console prints it).
void statusText(std::string &out);
}  // namespace iris::motusfw
