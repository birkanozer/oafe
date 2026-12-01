#include "core/SdCheck.hpp"

#include <cctype>
#include <cstdio>
#include <cstring>

namespace bridge::sdcheck
{
namespace
{
// FIRMWARE: controller images and their .sig (hw/RobinUpdate); BACKUP: the controller's settings before an update.
constexpr const char *kFolders[] = {"/OAFE",         "/OAFE/RAW",      "/OAFE/STACK", "/OAFE/DARK",
                                    "/OAFE/CATALOG", "/OAFE/FIRMWARE", "/OAFE/BACKUP", "/DCIM"};
constexpr int kMaxBad             = 99;

void note(Report &r, const std::string &line)
{
    if (r.actions.size() < kMaxActions)
        r.actions.push_back(line);
}

bool safeName(const std::string &s)
{
    for (const char c : s)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-'))
            return false;
    return !s.empty();
}

// A folder where one belongs: made, or a file in its way moved to <name>.bad-<n> first.
void ensureDir(Fs &fs, const std::string &root, const char *rel, Report &r)
{
    const std::string path = root + rel;
    const Kind k           = fs.kind(path);
    if (k == Kind::Dir)
        return;
    if (k == Kind::File)
    {
        int n = 1;
        while (n <= kMaxBad && fs.kind(path + ".bad-" + std::to_string(n)) != Kind::None)
            ++n;
        const std::string to = path + ".bad-" + std::to_string(n);
        if (n > kMaxBad || !fs.rename(path, to))
        {
            ++r.errors;
            note(r, std::string("cannot move the file ") + rel + " out of the way");
            return;
        }
        ++r.renamed;
        note(r, std::string("renamed ") + rel + " -> " + rel + ".bad-" + std::to_string(n));
    }
    if (!fs.makeDir(path))
    {
        ++r.errors;
        note(r, std::string("cannot create ") + rel);
        return;
    }
    ++r.created;
    note(r, std::string("created ") + rel);
}

void removeTemps(Fs &fs, const std::string &root, const char *rel, Report &r)
{
    const std::string dir = root + rel;
    if (fs.kind(dir) != Kind::Dir)
        return;  // could not be made: counted already
    std::vector<Entry> list;
    if (!fs.list(dir, list))
    {
        ++r.errors;
        note(r, std::string("cannot list ") + rel);
        return;
    }
    for (const Entry &e : list)  // listed first, removed after: no removal while the folder is read
    {
        if (e.dir || !isTempName(e.name.c_str()))
            continue;
        if (fs.remove(dir + "/" + e.name))
        {
            ++r.removed;
            note(r, std::string("removed ") + rel + "/" + e.name);
        }
        else
        {
            ++r.errors;
            note(r, std::string("cannot remove ") + rel + "/" + e.name);
        }
    }
}

// Before anything makes /OAFE: the folder of a card from before the rename becomes /OAFE in one rename.
void migrate(Fs &fs, const std::string &root, Report &r)
{
    const std::string old = root + "/OAE", now = root + "/OAFE";
    if (fs.kind(old) != Kind::Dir)
        return;
    if (fs.kind(now) != Kind::None)
    {
        r.oldKept = true;
        note(r, "left /OAE as it is: /OAFE exists too (move its files into /OAFE by hand)");
        return;
    }
    if (fs.rename(old, now))
    {
        r.migrated = true;
        note(r, "renamed /OAE -> /OAFE");
    }
    else
    {
        ++r.errors;
        note(r, "cannot rename /OAE -> /OAFE");
    }
}

void catalogSwap(Fs &fs, const std::string &root, Report &r)
{
    const std::string cat = root + "/OAFE/CATALOG/stars.bin";
    const std::string old = cat + ".old";
    if (fs.kind(old) != Kind::File)
        return;
    if (fs.kind(cat) == Kind::None)
    {
        if (fs.rename(old, cat))
        {
            r.restored = true;
            note(r, "restored /OAFE/CATALOG/stars.bin from stars.bin.old");
        }
        else
            ++r.errors;
        return;
    }
    if (fs.remove(old))
    {
        ++r.removed;
        note(r, "removed /OAFE/CATALOG/stars.bin.old");
    }
    else
        ++r.errors;
}

void unstacked(Fs &fs, const std::string &root, Report &r)
{
    const std::string raw = root + "/OAFE/RAW";
    std::vector<Entry> list;
    if (fs.kind(raw) != Kind::Dir || !fs.list(raw, list))
        return;  // an unreadable RAW was counted by removeTemps
    for (const Entry &e : list)
    {
        if (!e.dir || e.name == "." || e.name == "..")
            continue;
        const std::string stack = root + "/OAFE/STACK/" + e.name + "_stack";
        if (fs.kind(stack + ".jpg") != Kind::None || fs.kind(stack + ".fits") != Kind::None)
            continue;
        ++r.unstacked;
        if (r.sessions.size() < kMaxSessions)
            r.sessions.push_back(e.name);
    }
}
}  // namespace

bool isTempName(const char *name)
{
    static const char kExt[] = ".part";
    const size_t n           = name ? std::strlen(name) : 0;
    const size_t e           = sizeof(kExt) - 1;
    if (n <= e)
        return false;
    for (size_t i = 0; i < e; ++i)
        if (std::tolower(static_cast<unsigned char>(name[n - e + i])) != kExt[i])
            return false;
    return true;
}

Report check(Fs &fs, const std::string &root)
{
    Report r;
    migrate(fs, root, r);
    for (const char *rel : kFolders)
        ensureDir(fs, root, rel, r);
    for (const char *rel : kFolders)  // the temp files are looked for in the same folders
        removeTemps(fs, root, rel, r);
    catalogSwap(fs, root, r);
    unstacked(fs, root, r);
    return r;
}

std::string reportText(const Report &r, const char *version)
{
    std::string s = std::string("OAFE bridge ") + (version ? version : "?") + ": SD card check at mount\n";
    char line[160];
    std::snprintf(line, sizeof(line),
                  "folders created %d, files moved aside %d, temp files removed %d, catalog restored %s, errors %d\n",
                  r.created, r.renamed, r.removed, r.restored ? "yes" : "no", r.errors);
    s += line;
    for (const std::string &a : r.actions)
        s += "  " + a + "\n";
    if (r.oldKept)
        s += "old folder /OAE (from before OAFE) is still on the card beside /OAFE: the bridge uses /OAFE only\n";
    std::snprintf(line, sizeof(line), "sessions without a stack (re-stack them from the phone): %d\n", r.unstacked);
    s += line;
    for (const std::string &n : r.sessions)
        s += "  /OAFE/RAW/" + n + "\n";
    if (r.unstacked > static_cast<int>(r.sessions.size()))
        s += "  ...\n";
    return s;
}

bool reportJson(const Report &r, char *out, size_t cap)
{
    const char *state = r.errors ? "errors" : (r.created || r.renamed || r.removed || r.restored || r.migrated) ? "repaired" : "ok";
    std::string s     = std::string("{\"state\":\"") + state + "\"";
    char nums[160];
    std::snprintf(nums, sizeof(nums),
                  ",\"created\":%d,\"renamed\":%d,\"removed\":%d,\"restored\":%s,\"unstacked\":%d,\"errors\":%d,"
                  "\"sessions\":[",
                  r.created, r.renamed, r.removed, r.restored ? "true" : "false", r.unstacked, r.errors);
    s += nums;
    bool first = true;
    for (const std::string &n : r.sessions)
    {
        if (!safeName(n))
            continue;
        s += (first ? "\"" : ",\"") + n + "\"";
        first = false;
    }
    s += "]}";
    if (s.size() + 1 > cap)
        return false;
    std::memcpy(out, s.c_str(), s.size() + 1);
    return true;
}
}  // namespace bridge::sdcheck
