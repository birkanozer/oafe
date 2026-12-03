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
#include "ff.h"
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
    Sessions,
    Delete,         // a file, or a folder OAFE/RAW/<name> with its files
    DeleteSession,  // OAFE/RAW/<id> and its stack files
};
struct Work
{
    Kind kind;
    httpd_req_t *req;         // the async copy; nullptr for a delete (answered 202 already)
    char path[kPathMax + 1];  // Send, Delete: the card path; List: the folder; DeleteSession: the id
    char after[kNameMax + 1];
    int n;
};
constexpr int kQueue         = 2;          // one running, one waiting (a preview and a tapped download)
constexpr size_t kOutCap     = 12 * 1024;  // a list or session page body (PSRAM, per request)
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

Writers writers(char *id, size_t cap)
{
    bool exposing = false, stacking = false;
    session::writingTo(id, cap, exposing, stacking);
    return Writers{id, exposing, stacking, sd::captureActive(), robinfw::busy(), sd::formatting()};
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
    char id[48];
    if (beingWritten(path, writers(id, sizeof(id))))
        return reply(req, "409 Conflict", "writing");
    refused = false;
    return ESP_OK;
}

// Hands `w` to the worker (a GET keeps its request through httpd_req_async_handler_begin).
esp_err_t submit(httpd_req_t *req, Work &w)
{
    const bool del = w.kind == Kind::Delete || w.kind == Kind::DeleteSession;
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
    int fits;     // or count *.fits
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
        else if (!dir && isFits(name))
            ++c->fits;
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

// The folder rule again right before the card is touched: a session, capture or update may have started since the
// request was accepted.
bool writtenNow(const char *path)
{
    char id[48];
    return beingWritten(path, writers(id, sizeof(id)));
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
    DirCtx sub;  // a session's folder
    Page page;
    SessionRow rows[kSessionsPageMax];
    char head[kSessionLogHead];
    char out[kOutCap];
};
PageCtx *newPageCtx()
{
    void *m = heap_caps_calloc(1, sizeof(PageCtx), MALLOC_CAP_SPIRAM);
    return m ? new (m) PageCtx() : nullptr;
}

void list(const Work &w)
{
    PageCtx *c = newPageCtx();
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

void sessions(const Work &w)
{
    PageCtx *c = newPageCtx();
    if (!c)
    {
        reply(w.req, "503 Service Unavailable", "lowmem");
        return;
    }
    c->page.reset(w.n, w.after, true);
    c->dir.page = &c->page;
    if (!walk(c->dir, "OAFE/RAW"))
    {
        reply(w.req, "404 Not Found", "gone");
        heap_caps_free(c);
        return;
    }
    SessionRow *rows = c->rows;
    char id[48];
    for (int i = 0; i < c->page.n; ++i)
    {
        const char *sid = c->page.e[i].name;
        SessionRow &r   = rows[i];
        r               = SessionRow{sid, false, 0, 0, false, false};
        char rel[kPathMax], full[kPathMax + 8];
        std::snprintf(rel, sizeof(rel), "OAFE/RAW/%s", sid);
        if (beingWritten(rel, writers(id, sizeof(id))))
        {
            r.running = true;
            continue;
        }
        std::memset(&c->sub, 0, sizeof(c->sub));
        walk(c->sub, rel);
        r.frames = c->sub.fits;
        std::snprintf(full, sizeof(full), "/sd/%s/session.txt", rel);
        Head h{full, c->head, sizeof(c->head), 0};
        if (sd::job(headJob, &h))
            r.gain = gainFromLog(c->head, h.got);
        std::snprintf(full, sizeof(full), "/sd/OAFE/STACK/%s_stack.jpg", sid);
        r.jpg = exists(full);
        std::snprintf(full, sizeof(full), "/sd/OAFE/STACK/%s_stack.fits", sid);
        r.fits = exists(full);
    }
    if (!sessionsJson(rows, c->page.n, c->page.more, c->out, sizeof(c->out)))
        reply(w.req, "500 Internal Server Error", "size");  // never: sized for a full page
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

// A session: its folder OAFE/RAW/<id> (if there) and its stack files.
bool deleteSession(const char *id)
{
    char rel[kPathMax + 1], full[kPathMax + 8];
    std::snprintf(rel, sizeof(rel), "OAFE/RAW/%s", id);
    std::snprintf(full, sizeof(full), "/sd/%s", rel);
    bool dir = false, ok = true;
    if (exists(full, &dir) && dir)
        ok = deleteFolder(rel);
    for (const char *ext : {"jpg", "fits"})
    {
        std::snprintf(rel, sizeof(rel), "OAFE/STACK/%s_stack.%s", id, ext);
        std::snprintf(full, sizeof(full), "/sd/%s", rel);
        if (exists(full))
        {
            const bool gone = removeFile(rel);
            ok              = ok && gone;
            blog::printf("files: delete %s: %s\n", rel, gone ? "done" : "FAILED");
        }
    }
    return ok;
}

void erase(const Work &w)
{
    bool ok = true;
    if (w.kind == Kind::DeleteSession)
        ok = deleteSession(w.path);
    else
    {
        char full[kPathMax + 8];
        std::snprintf(full, sizeof(full), "/sd/%s", w.path);
        bool dir = false;
        if (!exists(full, &dir))
            ok = true;  // gone already
        else if (dir)  // a session folder from the browser: the session with its stack files, as the Sessions view
            ok = sessionDirOk(w.path) && deleteSession(w.path + 9);
        else
        {
            ok = removeFile(w.path);
            blog::printf("files: delete %s: %s\n", w.path, ok ? "done" : "FAILED");
        }
    }
    sd::refreshFreeSpace();
    done(ok);
}

void run(void *)
{
    UBaseType_t low = kStack;  // the stack's low-water mark so far (bytes), logged when it drops
    for (;;)
    {
        static Work w;  // this task only
        xQueueReceive(queue, &w, portMAX_DELAY);
        switch (w.kind)
        {
            case Kind::Send: send(w); break;
            case Kind::List: list(w); break;
            case Kind::Sessions: sessions(w); break;
            case Kind::Delete:
            case Kind::DeleteSession: erase(w); break;
        }
        if (w.req)
            httpd_req_async_handler_complete(w.req);
        release(w.kind == Kind::Delete || w.kind == Kind::DeleteSession);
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

esp_err_t getSessions(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return reply(req, "403 Forbidden", "host");
    char query[3 * kNameMax + 32] = "";
    Work w{};
    w.kind = Kind::Sessions;
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK &&
        queryValue(query, "after", w.after, sizeof(w.after)) && !nameOk(w.after, std::strlen(w.after)))
        return reply(req, "400 Bad Request", "path");
    w.n          = pageSize(query, kSessionsDefault, kSessionsPageMax);
    bool refused = false;
    const esp_err_t e = refuse(req, "OAFE/RAW", refused);
    return refused ? e : submit(req, w);
}

esp_err_t postFiles(httpd_req_t *req)
{
    char body[2 * kPathMax];
    const int got = http::readPost(req, body, sizeof(body));
    if (got < 0)
        return ESP_FAIL;
    Work w{};
    bool hasDelete = false, hasSession = false;
    char sid[kNameMax + 1] = "";
    if (!jsonFlatString(body, static_cast<size_t>(got), "delete", w.path, sizeof(w.path), hasDelete) ||
        !jsonFlatString(body, static_cast<size_t>(got), "session", sid, sizeof(sid), hasSession) ||
        hasDelete == hasSession)
        return reply(req, "400 Bad Request", "path");
    char rel[kPathMax + 1];
    if (hasSession)
    {
        if (std::snprintf(rel, sizeof(rel), "OAFE/RAW/%s", sid) >= static_cast<int>(sizeof(rel)) || !sessionDirOk(rel))
            return reply(req, "400 Bad Request", "path");
        w.kind = Kind::DeleteSession;
        std::snprintf(w.path, sizeof(w.path), "%s", sid);
    }
    else
    {
        if (!fileOk(w.path))  // a file, or OAFE/RAW/<folder>; never a top folder
            return reply(req, "400 Bad Request", "path");
        w.kind = Kind::Delete;
        std::snprintf(rel, sizeof(rel), "%s", w.path);
    }
    bool refused = false;
    esp_err_t e  = refuse(req, rel, refused);
    if (!refused && hasSession)  // its stacks too
        e = refuse(req, "OAFE/STACK", refused);
    return refused ? e : submit(req, w);
}
}  // namespace bridge::files
