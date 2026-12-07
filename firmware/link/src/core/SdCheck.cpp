#include "core/SdCheck.hpp"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/Files.hpp"
#include "core/Nights.hpp"
#include "core/SdApi.hpp"

namespace bridge::sdcheck
{
namespace
{
// FIRMWARE: controller images and their .sig (hw/RobinUpdate); BACKUP: the controller's settings before an update.
constexpr const char *kFolders[] = {"/OAFE",          "/OAFE/NIGHTS", "/OAFE/DARKS", "/OAFE/CATALOG",
                                    "/OAFE/FIRMWARE", "/OAFE/BACKUP"};
constexpr int kMaxBad             = 99;
constexpr int kMaxClash           = 99;
// The old card's runs keep the noon UTC night: they get old-form names (HHMMSS heads, which nights::runDate reads that
// way), and the card is checked at mount, often before the Link has read the site longitude.
const nights::Site kOldRule{};

void note(Report &r, const std::string &line)
{
    if (r.actions.size() < kMaxActions)
        r.actions.push_back(line);
}

bool safeName(const std::string &s)
{
    for (const char c : s)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-' || c == '/'))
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

// ---- A card from before the nights tree ----
// An old session id: "20261129-210304_M42_0.5s_x20" (the phone's UTC time) or "S0007_M42_0.5s_x20"; the number after
// "x" is the frame count.
struct OldId
{
    uint32_t utc;  // dated ids, else 0
    uint32_t seq;  // numbered ids, else 0
    char target[17];
    double exp;
    int count;
};

bool digitsOnly(const char *s, size_t n)
{
    for (size_t i = 0; i < n; ++i)
        if (s[i] < '0' || s[i] > '9')
            return false;
    return n > 0;
}

bool parseOldId(const std::string &idText, OldId &out)
{
    out            = OldId{};
    const char *id = idText.c_str();
    const char *part[5];
    size_t len[5];
    int k = 0;
    for (const char *p = id;; ++k)
    {
        if (k == 5)
            return false;
        const char *e = std::strchr(p, '_');
        part[k]       = p;
        len[k]        = e ? static_cast<size_t>(e - p) : std::strlen(p);
        if (!e)
        {
            ++k;
            break;
        }
        p = e + 1;
    }
    if (k < 3 || k > 4)
        return false;
    const char *ep = part[k - 2], *cp = part[k - 1];
    const size_t el = len[k - 2], cl = len[k - 1];
    if (el < 2 || el > 10 || ep[el - 1] != 's' || cl < 2 || cl > 4 || cp[0] != 'x' || !digitsOnly(cp + 1, cl - 1))
        return false;
    char exp[12];
    std::memcpy(exp, ep, el - 1);
    exp[el - 1] = '\0';
    char *end   = nullptr;
    out.exp     = std::strtod(exp, &end);
    if (end != exp + el - 1 || !(out.exp > 0) || !digitsOnly(exp, std::strcspn(exp, ".")))
        return false;
    out.count = std::atoi(cp + 1);
    if (len[0] == 15 && digitsOnly(part[0], 8) && part[0][8] == '-' && digitsOnly(part[0] + 9, 6))
    {
        char compact[17];
        std::snprintf(compact, sizeof(compact), "%.8sT%.6sZ", part[0], part[0] + 9);
        out.utc = nights::utcOfCompact(compact);
        if (out.utc == 0)
            return false;
    }
    else if (len[0] == 5 && (part[0][0] == 'S' || part[0][0] == 's') && digitsOnly(part[0] + 1, 4))
        out.seq = static_cast<uint32_t>(std::atoi(part[0] + 1));
    if ((out.utc == 0 && out.seq == 0) || out.count < 1)
        return false;
    if (k == 4)
    {
        if (len[1] < 1 || len[1] > nights::kTargetMax)
            return false;
        for (size_t i = 0; i < len[1]; ++i)
            if (!(std::isalnum(static_cast<unsigned char>(part[1][i])) || part[1][i] == '-'))
                return false;
        std::memcpy(out.target, part[1], len[1]);
    }
    return true;
}

bool endsWith(const std::string &s, const char *tail)
{
    const size_t n = std::strlen(tail);
    return s.size() > n && s.compare(s.size() - n, n, tail) == 0;
}

// root + dir + "/" + the first free name for `name` there (itself, then "-1".."-99": core/SdApi clashName), "" when none.
std::string freeName(Fs &fs, const std::string &root, const std::string &dir, const std::string &name, bool file)
{
    if (fs.kind(root + dir + "/" + name) == Kind::None)
        return name;
    char alt[160];
    for (int n = 1; n <= kMaxClash; ++n)
        if (clashName(name.c_str(), n, file, alt, sizeof(alt)) && fs.kind(root + dir + "/" + alt) == Kind::None)
            return alt;
    return "";
}

// One rename into the new tree (`from` and `dir` card-relative): never over an existing name.
bool moveInto(Fs &fs, const std::string &root, const std::string &from, const std::string &dir, const std::string &name,
              bool file, Report &r)
{
    const std::string to = freeName(fs, root, dir, name, file);
    if (to.empty() || !fs.rename(root + from, root + dir + "/" + to))
    {
        ++r.errors;
        note(r, "cannot move " + from + " -> " + dir + "/" + name);
        return false;
    }
    ++r.moved;
    note(r, "moved " + from + " -> " + dir + "/" + to);
    return true;
}

// A folder that must be there for a move (card-relative), made when missing.
bool need(Fs &fs, const std::string &root, const std::string &dir, Report &r)
{
    const Kind k = fs.kind(root + dir);
    if (k == Kind::Dir)
        return true;
    if (k == Kind::None && fs.makeDir(root + dir))
        return true;
    ++r.errors;
    note(r, "cannot create " + dir);
    return false;
}

// "/OAFE/NIGHTS/<night>/<GROUP>", made when missing.
bool groupDir(Fs &fs, const std::string &root, const char *night, nights::Group g, Report &r, std::string &dir)
{
    const std::string nightDir = std::string("/OAFE/NIGHTS/") + night;
    dir                        = nightDir + "/" + nights::groupFolder(g);
    return need(fs, root, nightDir, r) && need(fs, root, dir, r);
}

bool listOld(Fs &fs, const std::string &root, const char *rel, std::vector<Entry> &out, Report &r)
{
    if (fs.kind(root + rel) != Kind::Dir)
        return false;
    if (fs.list(root + rel, out))
        return true;
    ++r.errors;
    note(r, std::string("cannot list ") + rel);
    return false;
}

// /DCIM/OAE_nnnn.jpg -> SHOTS. Other files in DCIM (another camera's) are not ours and not counted.
void moveShots(Fs &fs, const std::string &root, Report &r)
{
    std::vector<Entry> list;
    if (!listOld(fs, root, "/DCIM", list, r))
        return;
    for (const Entry &e : list)
    {
        const uint32_t idx = e.dir ? 0 : captureIndexOf(e.name.c_str());
        if (idx == 0)
            continue;
        const std::string from = "/DCIM/" + e.name;
        nights::Stamp st;
        char name[40];
        std::string dir;
        if (!nights::stampOf(fs.mtime(root + from), idx, kOldRule, st) || !nights::shotName(st, "", "jpg", name, sizeof(name)) ||
            !groupDir(fs, root, st.night, nights::Group::Shots, r, dir))
            continue;
        moveInto(fs, root, from, dir, name, true, r);
    }
}

// The new tree's place for an old run: `dir` (its night's SESSIONS or DARKRUNS, made) and `leaf`. The night from the
// dated id, else the date of `dated` (a card path), else NODATE with the old S number.
bool newRun(Fs &fs, const std::string &root, const OldId &o, const std::string &dated, int gain, Report &r,
            std::string &dir, std::string &leaf)
{
    const bool dark = std::strcmp(o.target, "DARK") == 0;
    nights::Stamp st;
    char name[nights::kLeafMax];
    if (!nights::stampOf(o.utc ? o.utc : fs.mtime(root + dated), o.seq, kOldRule, st) ||
        !nights::legacyRunLeaf(st, dark, o.target, o.exp, gain > 0 ? gain : 1, o.count, name, sizeof(name)) ||
        !groupDir(fs, root, st.night, dark ? nights::Group::DarkRuns : nights::Group::Sessions, r, dir))
        return false;
    leaf = name;
    return true;
}

// /OAFE/STACK/<id>_stack.jpg|.fits -> /OAFE/RAW/<id>/stack.jpg|.fits, so the folder move below takes them along; an
// orphan stack (its run folder is gone) straight into its run folder in the new tree (gain unknown: 1). A stack whose
// place is taken stays where it is (left).
void pullStacks(Fs &fs, const std::string &root, Report &r)
{
    std::vector<Entry> list;
    if (!listOld(fs, root, "/OAFE/STACK", list, r))
        return;
    for (const Entry &e : list)
    {
        const char *ext = endsWith(e.name, "_stack.jpg") ? "jpg" : endsWith(e.name, "_stack.fits") ? "fits" : nullptr;
        const std::string id = ext ? e.name.substr(0, e.name.size() - std::strlen(ext) - 7) : "";
        const std::string from = "/OAFE/STACK/" + e.name;
        OldId o;
        if (e.dir || !ext || !parseOldId(id, o))
        {
            ++r.left;
            continue;
        }
        const std::string name = std::string("stack.") + ext;
        std::string to = "/OAFE/RAW/" + id, dir, leaf;
        if (fs.kind(root + to) != Kind::Dir)
        {
            if (!newRun(fs, root, o, from, 1, r, dir, leaf))
                continue;
            to = dir + "/" + leaf;
            if (!need(fs, root, to, r))
                continue;
        }
        if (fs.kind(root + to + "/" + name) != Kind::None)
        {
            ++r.left;
            continue;
        }
        moveInto(fs, root, from, to, name, true, r);
    }
}

// /OAFE/RAW/<id>/ -> NIGHTS/<night>/SESSIONS|DARKRUNS/<run>/ in one rename.
void moveRuns(Fs &fs, const std::string &root, Report &r)
{
    std::vector<Entry> list;
    if (!listOld(fs, root, "/OAFE/RAW", list, r))
        return;
    for (const Entry &e : list)
    {
        OldId o;
        if (!e.dir || !parseOldId(e.name, o))
        {
            ++r.left;
            continue;
        }
        const std::string from = "/OAFE/RAW/" + e.name;
        std::vector<char> head(files::kSessionLogHead);  // on the heap: the SD task's stack is small
        const size_t got = fs.readHead(root + from + "/session.txt", head.data(), head.size());
        std::string dir, leaf;
        if (newRun(fs, root, o, from, got ? files::gainFromLog(head.data(), got) : 0, r, dir, leaf))
            moveInto(fs, root, from, dir, leaf, false, r);
    }
}

// /OAFE/DARK/<exp>s_g<gain>_dark.fits -> /OAFE/DARKS/<exp>s_x<gain>.fits.
void moveDarks(Fs &fs, const std::string &root, Report &r)
{
    std::vector<Entry> list;
    if (!listOld(fs, root, "/OAFE/DARK", list, r))
        return;
    for (const Entry &e : list)
    {
        const size_t g = e.name.find("s_g");
        std::string name;
        if (!e.dir && g != std::string::npos && endsWith(e.name, "_dark.fits"))
        {
            const std::string gain = e.name.substr(g + 3, e.name.size() - 10 - (g + 3));
            if (digitsOnly(gain.c_str(), gain.size()) && g > 0)
                name = e.name.substr(0, g) + "s_x" + gain + ".fits";
        }
        if (name.empty())
        {
            ++r.left;
            continue;
        }
        moveInto(fs, root, "/OAFE/DARK/" + e.name, "/OAFE/DARKS", name, true, r);
    }
}

void moveOldTree(Fs &fs, const std::string &root, Report &r)
{
    if (fs.kind(root + "/OAFE/NIGHTS") != Kind::Dir || fs.kind(root + "/OAFE/DARKS") != Kind::Dir)
        return;  // could not be made: counted already, the next mount tries again
    moveShots(fs, root, r);
    pullStacks(fs, root, r);
    moveRuns(fs, root, r);
    moveDarks(fs, root, r);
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

// Every night's run folders with neither stack.jpg nor stack.fits.
void unstacked(Fs &fs, const std::string &root, Report &r)
{
    const std::string top = root + "/OAFE/NIGHTS";
    std::vector<Entry> nightsList;
    if (fs.kind(top) != Kind::Dir || !fs.list(top, nightsList))
        return;  // an unreadable NIGHTS was counted by removeTemps
    for (const Entry &n : nightsList)
    {
        if (!n.dir || nights::nightKey(n.name.c_str()) == 0)
            continue;
        for (const nights::Group g : {nights::Group::Sessions, nights::Group::DarkRuns})
        {
            const std::string rel = n.name + "/" + nights::groupFolder(g);
            std::vector<Entry> runs;
            if (fs.kind(top + "/" + rel) != Kind::Dir || !fs.list(top + "/" + rel, runs))
                continue;
            for (const Entry &e : runs)
            {
                if (!e.dir || e.name == "." || e.name == "..")
                    continue;
                const std::string run = top + "/" + rel + "/" + e.name;
                char jpg[nights::kLeafMax + 8], fits[nights::kLeafMax + 8];
                if (!nights::runFile(nights::RunFile::StackJpg, e.name.c_str(), 0, jpg, sizeof(jpg)) ||
                    !nights::runFile(nights::RunFile::StackFits, e.name.c_str(), 0, fits, sizeof(fits)) ||
                    fs.kind(run + "/" + jpg) != Kind::None || fs.kind(run + "/" + fits) != Kind::None)
                    continue;
                ++r.unstacked;
                if (r.sessions.size() < kMaxSessions)
                    r.sessions.push_back(rel + "/" + e.name);
            }
        }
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
    moveOldTree(fs, root, r);
    for (const char *rel : kFolders)  // the temp files are looked for in the same folders
        removeTemps(fs, root, rel, r);
    catalogSwap(fs, root, r);
    unstacked(fs, root, r);
    return r;
}

std::string reportText(const Report &r, const char *version)
{
    std::string s = std::string("OAFE Link ") + (version ? version : "?") + ": SD card check at mount\n";
    char line[200];
    std::snprintf(line, sizeof(line),
                  "folders created %d, files moved aside %d, temp files removed %d, catalog restored %s, errors %d\n",
                  r.created, r.renamed, r.removed, r.restored ? "yes" : "no", r.errors);
    s += line;
    if (r.moved || r.left)
    {
        std::snprintf(line, sizeof(line),
                      "card from before the nights tree: moved %d files and folders into /OAFE/NIGHTS and /OAFE/DARKS, "
                      "left %d that are not the Link's in the old folders\n",
                      r.moved, r.left);
        s += line;
    }
    for (const std::string &a : r.actions)
        s += "  " + a + "\n";
    if (r.oldKept)
        s += "old folder /OAE (from before OAFE) is still on the card beside /OAFE: the Link uses /OAFE only\n";
    std::snprintf(line, sizeof(line), "sessions without a stack (re-stack them from the phone): %d\n", r.unstacked);
    s += line;
    for (const std::string &n : r.sessions)
        s += "  /OAFE/NIGHTS/" + n + "\n";
    if (r.unstacked > static_cast<int>(r.sessions.size()))
        s += "  ...\n";
    return s;
}

bool reportJson(const Report &r, char *out, size_t cap)
{
    const char *state = r.errors ? "errors"
                        : (r.created || r.renamed || r.removed || r.restored || r.migrated || r.moved) ? "repaired"
                                                                                                        : "ok";
    std::string s = std::string("{\"state\":\"") + state + "\"";
    char nums[200];
    std::snprintf(nums, sizeof(nums),
                  ",\"created\":%d,\"renamed\":%d,\"removed\":%d,\"moved\":%d,\"left\":%d,\"restored\":%s,"
                  "\"unstacked\":%d,\"errors\":%d,\"sessions\":[",
                  r.created, r.renamed, r.removed, r.moved, r.left, r.restored ? "true" : "false", r.unstacked,
                  r.errors);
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
