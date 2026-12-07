#include "net/Files.hpp"

#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/idf_additions.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#include "BridgeConfig.hpp"
#include "core/Files.hpp"
#include "core/JsonLite.hpp"
#include "core/Objects.hpp"
#include "core/Stars.hpp"
#include "ff.h"
#include "hw/Catalog.hpp"
#include "hw/RobinUpdate.hpp"
#include "hw/Sd.hpp"
#include "hw/Session.hpp"
#include "net/Http.hpp"
#include "net/Log.hpp"

namespace bridge::files
{
namespace
{
enum class Kind : uint8_t
{
    Send,
    List,
    Images,
    Delete,   // a file, or a run folder with its files (its stack files are in it)
    Objects,  // GET /api/objects (hw/Catalog queryObjects)
    Stars,    // GET /api/stars (hw/Catalog queryStars)
};
struct Work
{
    Kind kind;
    httpd_req_t *req;         // the async copy; nullptr for a delete (answered 202 already)
    char path[kPathMax + 1];  // Send, Delete: the card path; List: the folder
    char after[kNameMax + 1];
    int n;
    ImagesQuery q;   // Images
    char text[objects::kQueryMax + 1];  // Objects: the query (n: the limit)
    double ra, dec, r;                  // Stars
};
constexpr int kQueue         = 2;          // one running, one waiting (a preview and a tapped download)
constexpr size_t kOutCap     = 12 * 1024;  // a folder page body (PSRAM, per request)
constexpr int kDirBatch      = 64;         // directory entries read per SD job
constexpr int kDeleteBatch   = 16;         // names collected per round of a folder delete
constexpr uint32_t kStack    = 6144;       // the worker's stack, in PSRAM (it never writes flash or NVS)
constexpr size_t kChunkLow   = 4096;       // the download chunk from internal RAM when PSRAM has no block

QueueHandle_t queue = nullptr;
portMUX_TYPE lock   = portMUX_INITIALIZER_UNLOCKED;
int inFlight        = 0;      // running + waiting
bool deleting_      = false;  // a delete holds the worker: nothing else meanwhile (never beside a download)
const char *lastDelete = "";  // "ok" | "failed" once a delete ended (GET /api/files with no dir)

esp_err_t reply(httpd_req_t *req, const char *status, const char *error)
{
    char body[48];
    std::snprintf(body, sizeof(body), "{\"ok\":false,\"error\":\"%s\"}", error);
    return http::sendJson(req, status, body);
}

bool admit(bool del)
{
    portENTER_CRITICAL(&lock);
    const bool ok = queue != nullptr && !deleting_ && (del ? inFlight == 0 : inFlight < kQueue);
    if (ok)
    {
        ++inFlight;
        deleting_ = del;
        if (del)
            lastDelete = "";
    }
    portEXIT_CRITICAL(&lock);
    return ok;
}

void release(bool del)
{
    portENTER_CRITICAL(&lock);
    --inFlight;
    if (del)
        deleting_ = false;
    portEXIT_CRITICAL(&lock);
}

// What writes to the card now; `runDir` (nights::kRunDirMax), `shotsDir` (kShotPathMax) and `dark` (kDarkMax) hold the
// folders and the exposing session's master dark.
constexpr size_t kDarkMax = 64;
Writers writers(char *runDir, char *shotsDir, char *dark)
{
    bool exposing = false, stacking = false;
    session::writingTo(runDir, nights::kRunDirMax, exposing, stacking, dark, kDarkMax);
    sd::captureWriting(shotsDir, kShotPathMax);
    return Writers{runDir, exposing, stacking, shotsDir, robinfw::busy(), sd::formatting(), dark};
}

bool writtenNow(const char *path)
{
    char runDir[nights::kRunDirMax], shotsDir[kShotPathMax], dark[kDarkMax];
    return beingWritten(path, writers(runDir, shotsDir, dark));
}

// %XX decoding in place ('/' may come as %2F).
void urlDecode(char *s)
{
    char *o = s;
    for (const char *p = s; *p; ++p)
    {
        if (p[0] == '%' && std::isxdigit(static_cast<unsigned char>(p[1])) &&
            std::isxdigit(static_cast<unsigned char>(p[2])))
        {
            const char hex[3] = {p[1], p[2], 0};
            *o++              = static_cast<char>(std::strtol(hex, nullptr, 16));
            p += 2;
        }
        else
            *o++ = *p;
    }
    *o = '\0';
}

// The query value of `key`, %-decoded: false when missing or longer than cap - 1.
bool queryValue(const char *query, const char *key, char *out, size_t cap)
{
    char raw[3 * kPathMax];
    if (httpd_query_key_value(query, key, raw, sizeof(raw)) != ESP_OK)
        return false;
    urlDecode(raw);
    if (std::strlen(raw) >= cap)
        return false;
    std::strcpy(out, raw);
    return true;
}

// The checks every route shares, in the httpd task: the card is there and nobody writes to `path`.
esp_err_t refuse(httpd_req_t *req, const char *path, bool &refused)
{
    refused = true;
    if (!sd::mounted())
        return reply(req, "503 Service Unavailable", "nocard");
    if (writtenNow(path))
        return reply(req, "409 Conflict", "writing");
    refused = false;
    return ESP_OK;
}

// Hands `w` to the worker (a GET keeps its request through httpd_req_async_handler_begin).
esp_err_t submit(httpd_req_t *req, Work &w)
{
    const bool del = w.kind == Kind::Delete;
    if (!admit(del))
        return reply(req, "503 Service Unavailable", "busy");
    w.req = nullptr;
    if (!del && httpd_req_async_handler_begin(req, &w.req) != ESP_OK)
    {
        release(del);
        return reply(req, "503 Service Unavailable", "busy");
    }
    if (xQueueSend(queue, &w, 0) != pdTRUE)  // never: the queue holds every admitted request
    {
        release(del);
        if (!w.req)
            return reply(req, "503 Service Unavailable", "busy");
        reply(w.req, "503 Service Unavailable", "busy");
        httpd_req_async_handler_complete(w.req);
        return ESP_OK;
    }
    return del ? http::sendJson(req, "202 Accepted", "{\"ok\":true}") : ESP_OK;
}

// ---- SD jobs (the SD task runs them) ----
struct FileOpen
{
    const char *path;
    FILE *f;
};
bool fileOpenJob(void *p)
{
    auto *j = static_cast<FileOpen *>(p);
    j->f    = std::fopen(j->path, "rb");
    return j->f != nullptr;
}
struct FileRead
{
    FILE *f;
    uint8_t *buf;
    size_t cap;
    size_t got;
};
bool fileReadJob(void *p)
{
    auto *j = static_cast<FileRead *>(p);
    j->got  = std::fread(j->buf, 1, j->cap, j->f);
    return !std::ferror(j->f);
}
bool fileCloseJob(void *p)
{
    std::fclose(static_cast<FILE *>(p));
    return true;
}
bool removeJob(void *p) { return unlink(static_cast<const char *>(p)) == 0; }
bool rmdirJob(void *p) { return rmdir(static_cast<const char *>(p)) == 0; }
struct StatJob
{
    const char *path;
    bool dir;
};
bool statJob(void *p)
{
    auto *j = static_cast<StatJob *>(p);
    struct stat st{};
    if (stat(j->path, &st) != 0)
        return false;
    j->dir = S_ISDIR(st.st_mode);
    return true;
}

// A folder through FatFs itself: f_readdir gives the name, size and date in one pass (a stat per name would scan
// the folder again each time). The card's volume is the one FatFs drive that opens ("0:" while it is the only FAT).
struct DirCtx
{
    FF_DIR dir;
    FILINFO fi;
    char fatPath[kPathMax + 8];
    bool open;
    bool end;
    // what a batch does with each entry
    Page *page;   // add it
    Window *win;  // or rank it: the nights (winNights) or group `group`'s items (core/Files listItem)
    bool winNights;
    nights::Group group;
    char (*names)[kNameMax + 1];  // or collect up to `cap` files (a delete)
    int count;
    int cap;
    bool other;  // a delete found a folder or a name it cannot take
};
bool dirOpenJob(void *p)
{
    auto *c = static_cast<DirCtx *>(p);
    for (int d = 0; d < FF_VOLUMES; ++d)
    {
        const char root[4] = {static_cast<char>('0' + d), ':', '/', '\0'};
        FF_DIR t;
        if (f_opendir(&t, root) != FR_OK)
            continue;
        f_closedir(&t);
        char full[sizeof(c->fatPath)];
        std::snprintf(full, sizeof(full), "%d:/%s", d, c->fatPath);
        c->open = f_opendir(&c->dir, full) == FR_OK;
        c->end  = false;
        return c->open;
    }
    return false;
}
bool dirReadJob(void *p)
{
    auto *c = static_cast<DirCtx *>(p);
    for (int i = 0; i < kDirBatch; ++i)
    {
        if (f_readdir(&c->dir, &c->fi) != FR_OK)
            return false;
        const char *name = c->fi.fname;
        if (name[0] == '\0')
        {
            c->end = true;
            return true;
        }
        if (std::strcmp(name, ".") == 0 || std::strcmp(name, "..") == 0)
            continue;
        const bool dir = (c->fi.fattrib & AM_DIR) != 0;
        if (c->page)
            c->page->add(name, dir, static_cast<uint32_t>(c->fi.fsize), fatTime(c->fi.fdate, c->fi.ftime));
        else if (c->win)
        {
            uint32_t key = c->winNights && dir ? nights::nightKey(name) : 0;
            if (c->winNights ? key > 0 : listItem(c->group, name, dir, key))
                c->win->add(key, name, dir, static_cast<uint32_t>(c->fi.fsize), fatTime(c->fi.fdate, c->fi.ftime));
        }
        else if (c->names)
        {
            if (dir || !nameOk(name, std::strlen(name)))
                c->other = true;
            else if (c->count < c->cap)
                std::memcpy(c->names[c->count++], name, std::strlen(name) + 1);  // nameOk: at most kNameMax
            else
            {
                c->end = true;  // a full round: delete these, then read again
                return true;
            }
        }
    }
    return true;
}
bool dirCloseJob(void *p)
{
    auto *c = static_cast<DirCtx *>(p);
    if (c->open)
        f_closedir(&c->dir);
    c->open = false;
    return true;
}
// Reads the whole folder `rel` (card-relative) with the action set in `c`; false when it cannot be read.
bool walk(DirCtx &c, const char *rel)
{
    std::snprintf(c.fatPath, sizeof(c.fatPath), "%s", rel);
    c.open = false;
    if (!sd::job(dirOpenJob, &c))
        return false;
    bool ok = true;
    while (ok && !c.end)
        ok = sd::job(dirReadJob, &c);
    sd::job(dirCloseJob, &c);
    return ok;
}

struct Head
{
    const char *path;
    char *buf;
    size_t cap;
    size_t got;
};
bool headJob(void *p)
{
    auto *j = static_cast<Head *>(p);
    FILE *f = std::fopen(j->path, "rb");
    if (!f)
        return false;
    j->got = std::fread(j->buf, 1, j->cap, f);
    std::fclose(f);
    return true;
}

bool exists(const char *full, bool *dir = nullptr)
{
    StatJob s{full, false};
    if (!sd::job(statJob, &s))
        return false;
    if (dir)
        *dir = s.dir;
    return true;
}

// ---- The worker's jobs ----
// The chunk buffer lives only for its download. A 16 KB internal DMA block when no session or stack runs and the
// internal heap keeps a 48 KB block (the card reads straight into it); else PSRAM (the SD driver bounces it through
// 512-byte internal copies: slower, but it never takes the ~30 KB internal DMA block a RAW re-init needs); 4 KB
// internal as the last resort.
constexpr size_t kInternalChunkFrom = 48 * 1024;
uint8_t *chunkBuffer(size_t &cap)
{
    cap = cfg::kCamFileChunk;
    if (!session::busy() && heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA) >= kInternalChunkFrom)
        if (auto *b = static_cast<uint8_t *>(heap_caps_malloc(cap, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA)))
            return b;
    if (auto *b = static_cast<uint8_t *>(heap_caps_malloc(cap, MALLOC_CAP_SPIRAM)))
        return b;
    cap = kChunkLow;
    return static_cast<uint8_t *>(heap_caps_malloc(cap, MALLOC_CAP_INTERNAL));
}

void send(const Work &w)
{
    httpd_req_t *req = w.req;
    if (writtenNow(w.path))
    {
        reply(req, "409 Conflict", "writing");
        return;
    }
    size_t cap   = 0;
    uint8_t *buf = chunkBuffer(cap);
    char full[kPathMax + 8];
    std::snprintf(full, sizeof(full), "/sd/%s", w.path);
    FileOpen o{full, nullptr};
    if (!buf)
    {
        reply(req, "503 Service Unavailable", "lowmem");
        return;
    }
    if (!sd::job(fileOpenJob, &o))
    {
        heap_caps_free(buf);
        reply(req, "404 Not Found", "gone");
        return;
    }
    const char *name = baseName(w.path);
    char disp[160];
    disposition(name, disp, sizeof(disp));  // fits: a name is at most kNameMax
    httpd_resp_set_type(req, contentType(name));
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "Content-Disposition", disp);
    bool ok = true;
    for (;;)
    {
        FileRead r{o.f, buf, cap, 0};
        if (!sd::job(fileReadJob, &r))
        {
            ok = false;
            break;
        }
        if (r.got == 0)
            break;
        if (httpd_resp_send_chunk(req, reinterpret_cast<const char *>(buf), static_cast<ssize_t>(r.got)) != ESP_OK)
        {
            ok = false;  // the phone went away
            break;
        }
    }
    sd::job(fileCloseJob, o.f);
    heap_caps_free(buf);
    if (ok)
        httpd_resp_send_chunk(req, nullptr, 0);
    else  // cut mid-file: close the socket, so the phone sees the transfer fail and the session slot frees
        httpd_sess_trigger_close(req->handle, httpd_req_to_sockfd(req));
}

// Per request, in PSRAM (the worker's stack is small).
struct PageCtx
{
    DirCtx dir;
    Page page;
    char out[kOutCap];
};
template <typename T>
T *newCtx()
{
    void *m = heap_caps_calloc(1, sizeof(T), MALLOC_CAP_SPIRAM);
    return m ? new (m) T() : nullptr;
}

void list(const Work &w)
{
    auto *c = newCtx<PageCtx>();
    if (!c)
    {
        reply(w.req, "503 Service Unavailable", "lowmem");
        return;
    }
    c->page.reset(w.n, w.after, false);
    c->dir.page = &c->page;
    if (!walk(c->dir, w.path))
        reply(w.req, "404 Not Found", "gone");
    else if (!listJson(w.path, c->page, c->out, sizeof(c->out)))
        reply(w.req, "500 Internal Server Error", "size");  // never: sized for a full page
    else
        http::sendJson(w.req, "200 OK", c->out);
    heap_caps_free(c);
}

// One folder ranked into `win` (core/Files Window): the nights of OAFE/NIGHTS, or group g's items. A folder that is
// not there is an empty one.
void rank(DirCtx &d, Window &win, const char *rel, bool nightsList, nights::Group g)
{
    std::memset(&d, 0, sizeof(d));
    d.win       = &win;
    d.winNights = nightsList;
    d.group     = g;
    walk(d, rel);
    win.sort();
}

// Items [offset, offset + limit) of group g (of `night`; Darks: OAFE/DARKS) into `out`. `store` holds offset + limit.
void fillGroup(DirCtx &d, Ranked *store, const char *night, nights::Group g, int offset, int limit, GroupPage &out)
{
    char rel[kPathMax];
    if (g == nights::Group::Darks)
        std::snprintf(rel, sizeof(rel), "OAFE/DARKS");
    else
        std::snprintf(rel, sizeof(rel), "OAFE/NIGHTS/%s/%s", night, nights::groupFolder(g));
    Window win;
    win.reset(store, offset + limit);
    rank(d, win, rel, false, g);
    out       = GroupPage{};
    out.total = win.total;
    for (int i = offset; i < win.n && out.n < limit && out.n < kGroupMax; ++i)
    {
        Item &it = out.items[out.n++];
        std::snprintf(it.name, sizeof(it.name), "%s", win.e[i].name);
        it.size = win.e[i].size;
        it.time = win.e[i].time;
        if (g == nights::Group::Sessions || g == nights::Group::DarkRuns)
        {
            // Two stats, no walk of the folder (up to 999 frames); the frames list only when the page opens one run.
            char run[kPathMax], full[kPathMax + 16];
            std::snprintf(run, sizeof(run), "%s/%s", rel, it.name);
            it.running = writtenNow(run);
            std::snprintf(full, sizeof(full), "/sd/%s/stack.jpg", run);
            it.jpg = !it.running && exists(full);
            std::snprintf(full, sizeof(full), "/sd/%s/stack.fits", run);
            it.fits = !it.running && exists(full);
        }
    }
}

Ranked *newStore(int n) { return static_cast<Ranked *>(heap_caps_malloc(sizeof(Ranked) * (n > 0 ? n : 1), MALLOC_CAP_SPIRAM)); }

struct ImagesCtx
{
    DirCtx dir;
    NightsPage page;  // a group request uses page.nights[0].sessions
    char out[kImagesOutMax];
};

void images(const Work &w)
{
    const ImagesQuery &q = w.q;
    auto *c              = newCtx<ImagesCtx>();
    const int want       = q.offset + q.limit > q.per ? q.offset + q.limit : q.per;
    Ranked *store        = newStore(want);
    if (!c || !store)
    {
        heap_caps_free(c);
        heap_caps_free(store);
        reply(w.req, "503 Service Unavailable", "lowmem");
        return;
    }
    bool ok = true;
    if (q.nights)
    {
        Window win;
        win.reset(store, q.offset + q.limit);
        rank(c->dir, win, "OAFE/NIGHTS", true, nights::Group::Sessions);
        NightsPage &p = c->page;
        p.total       = win.total;
        p.offset      = q.offset;
        for (int i = q.offset; i < win.n && p.n < q.limit; ++i)  // the names first: the store is reused below
            std::snprintf(p.nights[p.n++].night, sizeof(p.nights[0].night), "%s", win.e[i].name);
        for (int i = 0; i < p.n; ++i)
        {
            NightsPage::Night &nt = p.nights[i];
            fillGroup(c->dir, store, nt.night, nights::Group::Sessions, 0, q.per, nt.sessions);
            fillGroup(c->dir, store, nt.night, nights::Group::Shots, 0, q.per, nt.shots);
            fillGroup(c->dir, store, nt.night, nights::Group::DarkRuns, 0, q.per, nt.darkRuns);
        }
        ok = nightsJson(p, c->out, sizeof(c->out));
    }
    else
    {
        GroupPage &g = c->page.nights[0].sessions;
        fillGroup(c->dir, store, q.night, q.group, q.offset, q.limit, g);
        ok = groupJson(q, g, c->out, sizeof(c->out));
    }
    heap_caps_free(store);
    if (!ok)
        reply(w.req, "500 Internal Server Error", "size");  // never: sized for the largest page (core/Files test)
    else
        http::sendJson(w.req, "200 OK", c->out);
    heap_caps_free(c);
}

// One file (card-relative `rel`), with the folder rule checked again right before: false when refused or failed.
bool removeFile(const char *rel)
{
    if (writtenNow(rel))
        return false;
    char full[kPathMax + 8];
    std::snprintf(full, sizeof(full), "/sd/%s", rel);
    return sd::job(removeJob, full);
}

// A folder and the files in it, a file per SD job. False on the first file that cannot go (the rest stays).
bool deleteFolder(const char *rel)
{
    struct Ctx
    {
        DirCtx d;
        char names[kDeleteBatch][kNameMax + 1];
    };
    auto *c = static_cast<Ctx *>(heap_caps_malloc(sizeof(Ctx), MALLOC_CAP_SPIRAM));
    if (!c)
        return false;
    DirCtx &d = c->d;
    int removed = 0;
    bool ok     = true;
    for (;;)
    {
        std::memset(&d, 0, sizeof(d));
        d.names = c->names;
        d.cap   = kDeleteBatch;
        if (!walk(d, rel) || d.other)
        {
            ok = false;  // unreadable, or a sub-folder or a name it cannot take: left for the card reader
            break;
        }
        if (d.count == 0)
            break;
        for (int i = 0; ok && i < d.count; ++i)
        {
            char file[kPathMax + 1];
            std::snprintf(file, sizeof(file), "%s/%s", rel, c->names[i]);
            ok = removeFile(file);
            removed += ok;
        }
        if (!ok)
            break;
    }
    heap_caps_free(c);
    char full[kPathMax + 8];
    std::snprintf(full, sizeof(full), "/sd/%s", rel);
    ok = ok && !writtenNow(rel) && sd::job(rmdirJob, full);
    blog::printf("files: delete %s: %d files, %s\n", rel, removed, ok ? "done" : "FAILED (the rest stays)");
    return ok;
}

void done(bool ok)
{
    portENTER_CRITICAL(&lock);
    lastDelete = ok ? "ok" : "failed";
    portEXIT_CRITICAL(&lock);
}

void erase(const Work &w)
{
    bool ok = true;
    char full[kPathMax + 8];
    std::snprintf(full, sizeof(full), "/sd/%s", w.path);
    bool dir = false;
    if (!exists(full, &dir))
        ok = true;  // gone already
    else if (dir)  // a run folder (its stack files are in it; a dark run's master in OAFE/DARKS stays)
        ok = sessionDirOk(w.path) && deleteFolder(w.path);
    else
    {
        ok = removeFile(w.path);
        blog::printf("files: delete %s: %s\n", w.path, ok ? "done" : "FAILED");
        char side[kPathMax + 1];
        if (ok && masterSidecar(w.path, side, sizeof(side)))  // a master dark goes with its .txt
        {
            char sideFull[kPathMax + 8];
            std::snprintf(sideFull, sizeof(sideFull), "/sd/%s", side);
            if (exists(sideFull))
                ok = removeFile(side);
        }
    }
    sd::refreshFreeSpace();
    done(ok);
}

void objectsQuery(const Work &w)
{
    auto *out = static_cast<char *>(heap_caps_malloc(cfg::kObjBodyBytes, MALLOC_CAP_SPIRAM));
    if (!out)
    {
        reply(w.req, "503 Service Unavailable", "lowmem");
        return;
    }
    const char *e = catalog::queryObjects(w.text, w.n, out, cfg::kObjBodyBytes);
    if (!e)
        http::sendJson(w.req, "200 OK", out);
    else
        reply(w.req,
              std::strcmp(e, "noobjects") == 0                              ? "404 Not Found"
              : std::strcmp(e, "busy") == 0 || std::strcmp(e, "lowmem") == 0 ? "503 Service Unavailable"
                                                                             : "500 Internal Server Error",
              e);
    heap_caps_free(out);
}

void starsQuery(const Work &w)
{
    auto *out = static_cast<char *>(heap_caps_malloc(stars::kBodyMax, MALLOC_CAP_SPIRAM));
    if (!out)
    {
        reply(w.req, "503 Service Unavailable", "lowmem");
        return;
    }
    const char *e = catalog::queryStars(w.ra, w.dec, w.r, out, stars::kBodyMax);
    if (!e)
        http::sendJson(w.req, "200 OK", out);
    else
        reply(w.req,
              std::strcmp(e, "nocatalog") == 0 ? "404 Not Found"
              : std::strcmp(e, "lowmem") == 0  ? "503 Service Unavailable"
                                               : "500 Internal Server Error",
              e);
    heap_caps_free(out);
}

void run(void *)
{
    UBaseType_t low = kStack;  // the stack's low-water mark so far (bytes), logged when it drops
    for (;;)
    {
        static Work w;  // this task only
        xQueueReceive(queue, &w, portMAX_DELAY);
        {
            // Every job's reply, not only a download's chunks: a folder page or star cone is up to 12 KB too, and the server's
            // 1 s send timeout cuts any of them at the first stall. Restored before the request is handed back.
            http::SendTimeout slow(w.req, cfg::kFileSendTimeoutS);
            switch (w.kind)
            {
                case Kind::Send: send(w); break;
                case Kind::List: list(w); break;
                case Kind::Images: images(w); break;
                case Kind::Delete: erase(w); break;
                case Kind::Objects: objectsQuery(w); break;
                case Kind::Stars: starsQuery(w); break;
            }
        }
        if (w.req)
            httpd_req_async_handler_complete(w.req);
        release(w.kind == Kind::Delete);
        const UBaseType_t mark = uxTaskGetStackHighWaterMark(nullptr);
        if (mark < low)
        {
            low = mark;
            blog::printf("files: stack low %u of %u bytes\n", static_cast<unsigned>(mark), static_cast<unsigned>(kStack));
        }
    }
}

int pageSize(const char *query, int def, int max)
{
    char v[8];
    if (httpd_query_key_value(query, "n", v, sizeof(v)) != ESP_OK)
        return def;
    const int n = std::atoi(v);
    return n < 1 ? def : n > max ? max : n;
}

// The raw query string ("" when none); false when it does not fit (a query longer than any valid one).
bool rawQuery(httpd_req_t *req, char *out, size_t cap)
{
    out[0] = '\0';
    const size_t n = httpd_req_get_url_query_len(req);
    return n < cap && (n == 0 || httpd_req_get_url_query_str(req, out, cap) == ESP_OK);
}
}  // namespace

bool begin()
{
    queue = xQueueCreate(kQueue, sizeof(Work));
    return queue && xTaskCreatePinnedToCoreWithCaps(run, "files", kStack, nullptr, tskIDLE_PRIORITY + 1, nullptr, 0,
                                                    MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) == pdPASS;
}

bool busy()
{
    portENTER_CRITICAL(&lock);
    const bool b = inFlight > 0;
    portEXIT_CRITICAL(&lock);
    return b;
}

bool deleting()
{
    portENTER_CRITICAL(&lock);
    const bool d = deleting_;
    portEXIT_CRITICAL(&lock);
    return d;
}

esp_err_t getFile(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return reply(req, "403 Forbidden", "host");
    char query[3 * kPathMax + 32];
    Work w{};
    w.kind = Kind::Send;
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK ||
        !queryValue(query, "path", w.path, sizeof(w.path)) || !fileOk(w.path))
        return reply(req, "400 Bad Request", "path");
    bool refused = false;
    const esp_err_t e = refuse(req, w.path, refused);
    return refused ? e : submit(req, w);
}

esp_err_t getList(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return reply(req, "403 Forbidden", "host");
    char query[3 * kPathMax + 3 * kNameMax + 64] = "";
    Work w{};
    w.kind      = Kind::List;
    const bool q = httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK;
    if (!q || httpd_query_key_value(query, "dir", w.path, 1) == ESP_ERR_NOT_FOUND)
    {
        // No folder: the worker's state, answered here (no card access): a delete's end and result for the page.
        portENTER_CRITICAL(&lock);
        const bool b = inFlight > 0, d = deleting_;
        const char *last = lastDelete;
        portEXIT_CRITICAL(&lock);
        char body[80];
        std::snprintf(body, sizeof(body), "{\"busy\":%s,\"deleting\":%s,\"last\":\"%s\"}", b ? "true" : "false",
                      d ? "true" : "false", last);
        return http::sendJson(req, "200 OK", body);
    }
    if (!queryValue(query, "dir", w.path, sizeof(w.path)) || !dirOk(w.path))
        return reply(req, "400 Bad Request", "path");
    if (queryValue(query, "after", w.after, sizeof(w.after)) && !nameOk(w.after, std::strlen(w.after)))
        return reply(req, "400 Bad Request", "path");
    w.n          = pageSize(query, kPageDefault, kPageMax);
    bool refused = false;
    const esp_err_t e = refuse(req, w.path, refused);
    return refused ? e : submit(req, w);
}

// GET /api/images: the Images page's listing, by night, newest first, paged (core/Files imagesQuery has the query and
// the defaults the page uses: 3 nights, 5 items per group, 6 master darks; nightsJson / groupJson the bodies):
//   GET /api/images[?offset=0&limit=3&per=5]
//     -> {"total":<nights>,"offset":0,"nights":[{"night":"2026-12-05","sessions":{"total":7,"items":[RUN...]},
//         "shots":{"total":3,"items":[SHOT...]},"darkruns":{"total":1,"items":[RUN...]}},...]}
//   GET /api/images?night=2026-12-05&group=sessions|shots|darkruns[&offset=5&limit=5]
//     -> {"night":"2026-12-05","group":"sessions","total":7,"offset":5,"items":[RUN...]}
//   GET /api/images?group=darks[&offset=0&limit=6] -> {"group":"darks","total":4,"offset":0,"items":[DARK...]}
//   RUN  {"name":"213000_M42_20s_x2_n20","date":"20261205-213000","target":"M42","exp":20,"gain":2,"count":20,
//         "stack":true,"fits":true,"running":false}: OAFE/NIGHTS/<night>/<SESSIONS|DARKRUNS>/<name>/ (stack.jpg,
//         stack.fits, session.txt, frames: GET /api/files?dir=<that folder> when the page opens it; "running": its
//         session writes, nothing read)
//   SHOT {"name":"213012_M42.jpg","date":"20261205-213012","size":123,"time":<fatTime>}: .../<night>/SHOTS/<name>
//         (shots.txt beside them)
//   DARK {"name":"20s_x2.fits","size":123,"time":<fatTime>}: OAFE/DARKS/<name> (its .txt beside it)
// Totals let the page offer "More sessions (n)" and "Older nights". No thumbnails: pictures load only when tapped
// (GET /api/cam/file). 400 query, 403 origin, 503 nocard | busy | lowmem, 409 writing (a format; one night's group
// while it is written, the same rule as GET /api/files: SHOTS during a capture).
esp_err_t getImages(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return reply(req, "403 Forbidden", "host");
    char query[128];
    Work w{};
    w.kind = Kind::Images;
    if (!rawQuery(req, query, sizeof(query)) || !imagesQuery(query, w.q))
        return reply(req, "400 Bad Request", "query");
    char path[kPathMax] = "OAFE/NIGHTS";  // the folder the request lists (the busy rule, as /api/files)
    if (!w.q.nights && w.q.group == nights::Group::Darks)
        std::snprintf(path, sizeof(path), "OAFE/DARKS");
    else if (!w.q.nights)
        std::snprintf(path, sizeof(path), "OAFE/NIGHTS/%s/%s", w.q.night, nights::groupFolder(w.q.group));
    bool refused = false;
    const esp_err_t e = refuse(req, path, refused);
    return refused ? e : submit(req, w);
}

esp_err_t getObjects(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return reply(req, "403 Forbidden", "host");
    char query[3 * objects::kQueryMax + 48], q[3 * objects::kQueryMax + 1], lim[8] = "";
    Work w{};
    w.kind        = Kind::Objects;
    const bool ok = rawQuery(req, query, sizeof(query)) && queryValue(query, "q", q, sizeof(q)) &&
                    objects::queryOk(q, w.text, sizeof(w.text));
    const esp_err_t lq = ok ? httpd_query_key_value(query, "limit", lim, sizeof(lim)) : ESP_FAIL;
    if (!ok || (lq != ESP_OK && lq != ESP_ERR_NOT_FOUND) || !objects::limitOk(lim, lq == ESP_OK, w.n))
        return reply(req, "400 Bad Request", "query");
    bool refused = false;  // no card, or a format (409 writing), as the other routes
    const esp_err_t e = refuse(req, "OAFE/CATALOG", refused);
    return refused ? e : submit(req, w);
}

esp_err_t getStars(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return reply(req, "403 Forbidden", "host");
    char query[96], ra[24], dec[24], r[24];
    Work w{};
    w.kind = Kind::Stars;
    RaDec c{};
    if (!rawQuery(req, query, sizeof(query)) || httpd_query_key_value(query, "ra", ra, sizeof(ra)) != ESP_OK ||
        httpd_query_key_value(query, "dec", dec, sizeof(dec)) != ESP_OK ||
        httpd_query_key_value(query, "r", r, sizeof(r)) != ESP_OK || !stars::queryOk(ra, dec, r, c, w.r))
        return reply(req, "400 Bad Request", "query");
    w.ra  = c.ra;
    w.dec = c.dec;
    bool refused = false;
    const esp_err_t e = refuse(req, "OAFE/CATALOG", refused);
    return refused ? e : submit(req, w);
}

esp_err_t postFiles(httpd_req_t *req)
{
    char body[2 * kPathMax + 32];
    const int got = http::readPost(req, body, sizeof(body));
    if (got < 0)
        return ESP_FAIL;
    Work w{};
    bool hasDelete = false, hasSession = false;
    char sdir[kPathMax + 1] = "";
    if (!jsonFlatString(body, static_cast<size_t>(got), "delete", w.path, sizeof(w.path), hasDelete) ||
        !jsonFlatString(body, static_cast<size_t>(got), "session", sdir, sizeof(sdir), hasSession) ||
        hasDelete == hasSession)
        return reply(req, "400 Bad Request", "path");
    if (hasSession)
    {
        if (!sessionDirOk(sdir))  // a run folder (its stacks are in it)
            return reply(req, "400 Bad Request", "path");
        w.kind = Kind::Delete;
        std::snprintf(w.path, sizeof(w.path), "%s", sdir);
    }
    else
    {
        if (!fileOk(w.path))  // a file, or a run folder; never a top or night folder
            return reply(req, "400 Bad Request", "path");
        w.kind = Kind::Delete;
    }
    bool refused = false;
    const esp_err_t e = refuse(req, w.path, refused);
    return refused ? e : submit(req, w);
}
}  // namespace bridge::files
