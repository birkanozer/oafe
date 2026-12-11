#include "hw/BayerFix.hpp"

#include <Arduino.h>
#include <Preferences.h>
#include <dirent.h>
#include <esp_heap_caps.h>
#include <sys/stat.h>
#include <utime.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "BridgeConfig.hpp"
#include "core/BayerWalk.hpp"
#include "core/Fits.hpp"
#include "net/Log.hpp"

namespace bridge::bayerfix
{
namespace
{
using bayerwalk::Level;
using bayerwalk::Outcome;

constexpr const char *kDoneKey = "bayerfix";  // NVS: the card id of the last walk that ended with no failure
const std::string kNights      = "/sd/OAFE/NIGHTS";
const char *const kSections[]  = {"DARKRUNS", "RAWS"};

// A folder's names, listed once (FS_LOCK is off, so no DIR stays open between passes: a delete may come between),
// packed NUL-separated in one PSRAM block (internal RAM is short; 999 frame names are ~70 KB). Freed when the walk ends.
struct List
{
    char *buf  = nullptr;
    size_t len = 0, cap = 0, pos = 0;
    const char *next()
    {
        if (pos >= len)
            return nullptr;
        const char *n = buf + pos;
        pos += std::strlen(n) + 1;
        return n;
    }
    void release()
    {
        heap_caps_free(buf);
        *this = List{};
    }
};

bool armed      = false;
int stage       = 0;  // 0 the masters (/OAFE/DARKS), 1 the nights list, 2 the nights' run folders
int section     = 0;  // kSections index in `night`
uint64_t cardId = 0;
std::string night, sectionDir, dir;  // the night, its RAWS or DARKRUNS folder, the folder `files` lists
List nights, runs, files;
bayerwalk::Counts counts;
uint32_t longestMs = 0;

// One folder into `out`, the walk's names only (core/BayerWalk). A missing folder is empty (a night without
// DARKRUNS); one that cannot be read, or a list that cannot grow, is a failure (no done mark for that card).
void load(List &out, const std::string &path, Level lv)
{
    out.len = out.pos = 0;
    errno           = 0;
    DIR *d          = opendir(path.c_str());
    if (!d)
    {
        if (errno != ENOENT)
            ++counts.failed;
        return;
    }
    for (;;)
    {
        errno            = 0;
        const dirent *e  = readdir(d);
        if (!e)
        {
            if (errno != 0)
                ++counts.failed;
            break;
        }
        if (!bayerwalk::walkName(lv, e->d_name, e->d_type == DT_DIR))
            continue;
        const size_t n = std::strlen(e->d_name) + 1;
        if (out.len + n > out.cap)
        {
            const size_t cap = (out.len + n) * 2;
            char *grown      = static_cast<char *>(heap_caps_realloc(out.buf, cap, MALLOC_CAP_SPIRAM));
            if (!grown)
            {
                ++counts.failed;
                break;
            }
            out.buf = grown, out.cap = cap;
        }
        std::memcpy(out.buf + out.len, e->d_name, n);
        out.len += n;
    }
    closedir(d);
}

// The next folder's listing. False when the walk is over.
bool nextFolder()
{
    if (stage == 0)
    {
        dir = "/sd/OAFE/DARKS";
        load(files, dir, Level::File);
        stage = 1;
        return true;
    }
    if (stage == 1)
    {
        load(nights, kNights, Level::Night);
        stage = 2, section = 1;  // the next call takes the first night
        return true;
    }
    if (const char *r = runs.next())
    {
        dir = sectionDir + "/" + r;
        load(files, dir, Level::File);
        return true;
    }
    if (++section > 1)
    {
        const char *n = nights.next();
        if (!n)
            return false;
        night = n, section = 0;
    }
    sectionDir = kNights + "/" + night + "/" + kSections[section];
    load(runs, sectionDir, Level::Run);
    return true;
}

// One FITS: its first block read, patched by core/Fits, the 4 changed bytes written back in place, its modified time
// put back. fstat has no time here (vfs_fat), so a file to change is stat'ed first.
Outcome fixFile(const std::string &path, char *buf)
{
    errno   = 0;
    FILE *f = std::fopen(path.c_str(), "r+b");
    if (!f)
        return bayerwalk::outcome(-1, errno == ENOENT, 0, -1, false, false);
    struct stat sb {};
    const long size = fstat(fileno(f), &sb) == 0 ? static_cast<long>(sb.st_size) : -1;
    size_t got      = 0;
    long at         = -1;
    bool wrote = false, timed = false;
    struct stat before {};
    if (size >= static_cast<long>(kFitsBlock))
    {
        got = std::fread(buf, 1, kFitsBlock, f);
        at  = got == kFitsBlock ? fitsBayerFix(buf, got) : -1;
        if (at >= 0)
        {
            timed = stat(path.c_str(), &before) == 0;
            wrote = std::fseek(f, at, SEEK_SET) == 0 && std::fwrite(buf + at, 1, 4, f) == 4;
        }
    }
    const bool closed = std::fclose(f) == 0;
    const Outcome o   = bayerwalk::outcome(size, false, got, at, wrote, closed);
    if (o == Outcome::Rewritten && timed)
    {
        const utimbuf t{before.st_atime, before.st_mtime};
        utime(path.c_str(), &t);  // a failed restore only leaves today's time: not a failure (it would re-walk forever)
    }
    return o;
}

void release()
{
    nights.release(), runs.release(), files.release();
    night.clear(), sectionDir.clear(), dir.clear();
}

void finish(bool (*answers)())
{
    armed = false;
    const bool clean = counts.failed == 0 && cardId != 0 && answers();
    if (clean)
    {
        Preferences prefs;
        if (prefs.begin(cfg::kNvsNamespace, false))
        {
            prefs.putULong64(kDoneKey, cardId);
            prefs.end();
        }
    }
    blog::printf("bayerfix: %u checked, %u rewritten, %u failed, longest step %lu ms%s\n", counts.checked,
                 counts.rewritten, counts.failed, static_cast<unsigned long>(longestMs),
                 clean ? ", card marked done" : "");
    release();
}
}  // namespace

void arm(uint64_t id)
{
    disarm();
    uint64_t done = 0;
    Preferences prefs;
    if (prefs.begin(cfg::kNvsNamespace, true))
    {
        done = prefs.getULong64(kDoneKey, 0);
        prefs.end();
    }
    if (id != 0 && id == done)
    {
        blog::printf("bayerfix: card walked before, skipped\n");
        return;
    }
    armed  = true;
    stage  = 0;
    cardId = id;
    counts = {};
    longestMs = 0;
}

void disarm()
{
    armed = false;
    release();
}

bool pending() { return armed; }

void forget()
{
    Preferences prefs;
    if (prefs.begin(cfg::kNvsNamespace, false))
    {
        prefs.remove(kDoneKey);
        prefs.end();
    }
}

bool step(bool (*answers)())
{
    if (!armed)
        return false;
    const uint32_t t0 = millis();
    if (const char *name = files.next())
    {
        char *buf = static_cast<char *>(heap_caps_malloc(kFitsBlock, MALLOC_CAP_SPIRAM));
        if (!buf)
        {
            files.pos -= std::strlen(name) + 1;  // the same file on the next pass
            return true;
        }
        counts.add(fixFile(dir + "/" + name, buf));
        heap_caps_free(buf);
    }
    else if (!nextFolder())
    {
        finish(answers);
        return false;
    }
    const uint32_t ms = millis() - t0;
    longestMs         = ms > longestMs ? ms : longestMs;
    return true;
}
}  // namespace bridge::bayerfix
