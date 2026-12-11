#pragma once

#include <esp_http_server.h>

#include <cstddef>
#include <cstdint>
#include <string>

#include "core/Jobs.hpp"

// Controller (Robin) firmware updates through the OAFE loader (docs/loader-protocol.md, docs/wiki/Updates.md). One job at
// a time in its own task: the release check, the GitHub download (the shared outbound slot), an upload saved to the card,
// the install. Images are kept on the card in /OAFE/FIRMWARE (<asset> and <asset>.sig), so an interrupted install can
// run again from there (the controller waits in its loader). Only signed release images (domain "oafe-robin ") whose
// header matches the board the Robin reports go over; a custom build or a Robin without the loader is told to use the
// installer.
//
// An install: back up every settings row (:XCN#, :XCL<id>#) to /OAFE/BACKUP/robin-settings-<UTC>.json, :XNB#, then the
// update owns the Robin UART (RobinUart::own, the arbiter offline: clients get refusals, nothing can move), runs the
// loader session (core oafe::ldr::Host, three tries), gives the UART back, reads :XNV# and the rows again and lists the
// settings that differ.
//
// GET  /api/robin/update -> core/RobinFw statusJson.
// POST /api/robin/update {"check":true} | {"install":"github"|"card"|"all"[,"downgrade":true]}: 202 started; 400
//      invalid; 403 origin; 409 busy, mount busy, offline (github without a joined hotspot), nocard, norobin, custom,
//      noloader, board, older (the page asks, then sends downgrade).
// Update all ({"install":"all"}, startAll): both parts from the channel's latest release in one job, the Drive first:
//      download Drive (PSRAM, the card), download Link (net/Update stage: the inactive slot, signed, not selected),
//      install Drive (as above, until :XNV# reports the new version), restart Link (net/Update select). Steps for a part
//      already on the release are skipped; a part ahead of it goes back only with downgrade. Any failure before the
//      restart leaves the Link as it was. Progress in GET's "all" object (core/RobinFw Status).
// POST /api/robin/update?sig=<version>:<128 hex> with the image as the body: kept in PSRAM, checked and saved to the
//      card by the task (GET shows it as "card"); 202, or 400 nosig/size, 403, 409 busy.
namespace bridge::robinfw
{
void begin();                            // setup()
esp_err_t get(httpd_req_t *req);         // GET /api/robin/update
esp_err_t post(httpd_req_t *req);        // POST /api/robin/update
bool busy();                             // any task: a job runs (an install also holds the mount gate shut)
bool installing();                       // any task: an install runs (backup to read-back)

// Loop task: the bridge's own LX200 commands of this module (the task's :XC rows, :XNB#, :XNV#) and the :XNV# poll.
// nextCommand() only while the arbiter is idle; its reply goes to onReply() (Poll::Fw in main.cpp), or noReply() when
// the arbiter gave it up.
size_t nextCommand(uint32_t nowMs, char *out, size_t cap);
void onReply(const char *p, size_t n);
void noReply();
// Loop task, every pass: the arbiter goes offline while the update owns the UART (RobinUart::owned()).
bool offline();
// The loop's update gate inputs, published each pass (read by the task from another core).
void setGate(bool quiet, bool camBusy, bool focusMoving);

// Starts a check (github), or an install from GitHub (the update channel's latest, net/Update channel()) or from the
// card's image: the page's POST and the USB console go through it. nullptr when started, else the refusal (offline,
// nocard, mount busy, noloader, custom, busy, memory); *status gets the HTTP status line.
const char *startJob(bool check, bool github, bool down, const char **status);
// Update all (the page's POST and the USB console): nullptr when started, else the refusal (custom, offline, nocard,
// mount busy, norobin, noloader, busy, memory); the job's own errors (GET "all".error) are the single updates' codes.
const char *startAll(bool down, const char **status);
// The activity banner (core/Jobs): jobsFill() sets Inputs' Drive and Update all fields (any task); cancel(all) stops the
// Drive update (or Update all) before the loader hand-over: the download, the checks and the settings backup end with
// phase idle and no error. Ok, or NotNow once "entering" (all: from the Link download on), or NoJob. The check and the
// hand-over are atomic (a request before ":XNB#" is always seen). A Drive image uploaded to the card is not a job.
void jobsFill(jobs::Inputs &in);
jobs::Verdict cancel(bool all);
// GET /api/info "driveOld" (any task; takes the state lock briefly): the Drive answers and is older than
// this Link or than the channel's latest release (core/RobinFw driveBehind).
bool driveBehind();
// The Drive's version from its last :XNV# answer ("0.22.0", " custom" added for a custom build; any task, the state lock
// briefly), for the session text. False when the Drive has not answered it.
bool driveVersion(char *out, size_t cap);
// A settings restore from /OAFE/BACKUP/<name> (core/RobinFw restorePlan, rows matched by key; the page confirms first):
// POST /api/robin/update {"restore":"<name>"}. nullptr when started, else invalid, nocard, norobin, busy, memory.
const char *startRestore(const char *name);
// GET /api/robin/backups: {"files":[...]} newest first.
esp_err_t backups(httpd_req_t *req);
// The GET /api/robin/update body (the USB console prints it).
void statusText(std::string &out);
}  // namespace bridge::robinfw
