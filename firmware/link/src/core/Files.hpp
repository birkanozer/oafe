#pragma once

#include <cstddef>
#include <cstdint>

// The pure half of the card's file routes (net/Files): which paths a phone may list, download or delete, which folders
// a writer holds, the paged listing, the session rows (GET /api/sessions) and their JSON bodies.
// Paths are card-relative, no leading slash: "DCIM", "OAFE/RAW/<id>", "OAFE/STACK/<name>.jpg".
namespace bridge::files
{
constexpr size_t kNameMax        = 96;  // one path part: [A-Za-z0-9._-], 1..96, no leading or trailing '.'
constexpr size_t kPathMax        = 9 + kNameMax + 1 + kNameMax;  // "OAFE/RAW/<dir>/<name>"
constexpr int kPageMax           = 50;  // GET /api/files n=
constexpr int kPageDefault       = 20;
constexpr int kSessionsPageMax   = 20;  // GET /api/sessions n=
constexpr int kSessionsDefault   = 10;
constexpr size_t kSessionLogHead = 1024;  // bytes of session.txt read for the gain

// The folders the phone sees: OAFE/RAW, OAFE/STACK, OAFE/DARK, DCIM, OAFE/BACKUP, OAFE/FIRMWARE, and one level of
// session folders OAFE/RAW/<name>. Nothing else on the card (catalog, boot check, other trees) is reachable.
bool nameOk(const char *s, size_t n);
bool dirOk(const char *dir);
bool fileOk(const char *path);        // <dirOk>/<name>
bool sessionDirOk(const char *path);  // OAFE/RAW/<name>: the one kind of folder a delete may take
// The part of `path` after its last '/', or path itself.
const char *baseName(const char *path);

// Content-Type by extension (any case): .jpg image/jpeg, .fits application/fits, .txt text/plain, .json
// application/json, anything else application/octet-stream. Every file goes out as a download (attachment).
const char *contentType(const char *name);
bool disposition(const char *name, char *out, size_t cap);  // attachment; filename="<name>"

// What writes to the card now. sessionId: the imaging session (exposing) or the stack (stacking) running, else "".
struct Writers
{
    const char *sessionId;
    bool exposing;    // frames go to OAFE/RAW/<id>
    bool stacking;    // reads OAFE/RAW/<id>, writes OAFE/STACK (and OAFE/DARK for a dark)
    bool capture;     // DCIM
    bool firmware;    // a controller update: OAFE/FIRMWARE, OAFE/BACKUP
    bool formatting;  // the whole card
};
// Whether `path` (a folder, or a file in one) is being written: the route refuses it (409 "writing"). Listing
// OAFE/RAW itself stays allowed while a session writes into one of its folders.
bool beingWritten(const char *path, const Writers &w);

// FAT date and time fields to Unix seconds (the Link's clock is UTC); 0 before 2020 (the clock was never set: SNTP
// sets it only once a hotspot with internet is joined).
uint32_t fatTime(uint16_t date, uint16_t time);

// One page of a folder: the `cap` largest names below `after` ("" = from the top), largest first. FAT keeps no order,
// so the whole folder is read for each page; only this page is kept. Names that fail nameOk are left out.
// Name order is newest first for the Link's own names (OAE_nnnn.jpg, dated session ids, numbered frames).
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
// {"dir":"DCIM","entries":[{"name":"OAE_0002.jpg","dir":false,"size":123,"time":0},...],"more":false}
bool listJson(const char *dir, const Page &p, char *out, size_t cap);

// A session id as hw/Session names it: "20261129-210304_M42_0.5s_x20" or "S0007_0.5s_x20" (core/Session sessionId).
struct SessionName
{
    char date[16];    // "20261129-210304", "" for a numbered one
    char target[17];  // "" = none
    char exp[16];     // "0.5" as in the id, "" when the id is not one of ours
    double expS;      // the same in seconds (the JSON writes this, formatted here), 0 when not ours
    int count;        // frames asked for
};
bool parseSessionId(const char *id, SessionName &out);  // false (out cleared) for another name
// The gain from session.txt's head ("frames: 20, gain: x4"), 0 when not there.
int gainFromLog(const char *text, size_t n);
bool isFits(const char *name);  // *.fits, any case

struct SessionRow
{
    const char *id;
    bool running;  // the session or its stack runs: nothing else read
    int frames;    // *.fits files in its folder
    int gain;      // 0 = unknown
    bool jpg;      // OAFE/STACK/<id>_stack.jpg exists
    bool fits;     // OAFE/STACK/<id>_stack.fits exists (a dark's stack is its master in OAFE/DARK instead)
};
// {"sessions":[{"id":"...","date":"20261129-210304","target":"M42","exp":0.5,"count":20,"frames":20,"gain":1,
// "stack":"OAFE/STACK/<id>_stack.jpg","fits":"OAFE/STACK/<id>_stack.fits","running":false},...],"more":false}
bool sessionsJson(const SessionRow *rows, int n, bool more, char *out, size_t cap);
}  // namespace bridge::files
