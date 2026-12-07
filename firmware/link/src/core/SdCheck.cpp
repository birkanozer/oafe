#include "core/SdCheck.hpp"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/Files.hpp"
#include "core/Nights.hpp"
#include "core/SdApi.hpp"
#include "core/Session.hpp"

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

// "/OAFE/NIGHTS/<night>/<folder>", made when missing. The old card's moves fill SESSIONS and SHOTS (in the form before
// v0.21.1); moveNights takes them on into STACKED / RAWS.
bool groupDir(Fs &fs, const std::string &root, const char *night, const char *folder, Report &r, std::string &dir)
{
    const std::string nightDir = std::string("/OAFE/NIGHTS/") + night;
    dir                        = nightDir + "/" + folder;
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
            !groupDir(fs, root, st.night, "SHOTS", r, dir))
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
        !groupDir(fs, root, st.night, dark ? "DARKRUNS" : "SESSIONS", r, dir))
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

// ---- v0.21.1: each night's SESSIONS and SHOTS into STACKED / RAWS ----
constexpr size_t kShotsTxtMax = 8192;  // bytes of shots.txt read (on the heap); a shot past it gets NA

// Stops before the next unit once kMoveCap renames are done this mount.
bool capped(Report &r)
{
    if (r.moved < kMoveCap)
        return false;
    r.more = true;
    return true;
}

// The length of a name's clash suffix "-<1..2 digits>" after its last '_', 0 when it has none.
size_t suffixLen(const std::string &n)
{
    const size_t d = n.rfind('-'), u = n.rfind('_');
    if (d == std::string::npos || (u != std::string::npos && d < u) || n.size() - d < 2 || n.size() - d > 3 ||
        !digitsOnly(n.c_str() + d + 1, n.size() - d - 1))
        return 0;
    return n.size() - d;
}

// One rename (card-relative), never over a name: `to`, or "-2".."-99" before its extension when `to` is taken.
bool renameFree(Fs &fs, const std::string &root, const std::string &from, const std::string &dir, const std::string &name,
                Report &r)
{
    std::string to = fs.kind(root + dir + "/" + name) == Kind::None ? name : "";
    char alt[160];
    for (int n = 2; to.empty() && n <= kMaxClash; ++n)
        if (clashName(name.c_str(), n, true, alt, sizeof(alt)) && fs.kind(root + dir + "/" + alt) == Kind::None)
            to = alt;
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

// The first of `b`, then b (without its own clash suffix) "-2".."-99", that is free in night folder `nd` as RAWS/<c>
// (or an empty folder there when `emptyOk`: a cut between a shot's mkdir and its rename), STACKED/<c>.jpg and
// SESSIONS/<c> (`self`, the unit's own SESSIONS name, counts as free). "" when none is.
std::string freeBase(Fs &fs, const std::string &root, const std::string &nd, const std::string &b, const std::string &self,
                     bool emptyOk)
{
    auto isFree = [&](const std::string &c) {
        const std::string raws = root + nd + "/RAWS/" + c;
        const Kind rk          = fs.kind(raws);
        return (rk == Kind::None || (emptyOk && rk == Kind::Dir && fs.findSuffix(raws, "").empty())) &&
               fs.kind(root + nd + "/STACKED/" + c + ".jpg") == Kind::None &&
               (c == self || fs.kind(root + nd + "/SESSIONS/" + c) == Kind::None);
    };
    if (isFree(b))
        return b;
    const std::string stem = b.substr(0, b.size() - suffixLen(b));
    for (int n = 2; n <= kMaxClash; ++n)
    {
        const std::string c = stem + "-" + std::to_string(n);
        if (c != b && isFree(c))
            return c;
    }
    return "";
}

// A session text's "night_noon_utc=2026-12-05T12:00:00Z" as UTC seconds, 0 when it has none.
uint32_t noonOf(const char *text, size_t n)
{
    static const char kKey[] = "night_noon_utc=";
    const std::string s(text, n);
    const size_t at = s.find(kKey);
    if (at == std::string::npos || (at > 0 && s[at - 1] != '\n') || s.size() < at + sizeof(kKey) - 1 + 20)
        return 0;
    const char *v = s.c_str() + at + sizeof(kKey) - 1;  // "2026-12-05T12:00:00Z"
    char compact[20];
    std::snprintf(compact, sizeof(compact), "%.4s%.2s%.2sT%.2s%.2s%.2sZ", v, v + 5, v + 8, v + 11, v + 14, v + 17);
    return nights::utcOfCompact(compact);
}

// The files of run folder `dir` (card-relative, its name `b`) to the base form: frames from the last down (frame 1
// last, so a folder whose <b>_001.fits is there has none left), then the stack FITS, the stack JPEG (kept inside as
// <b>.jpg: the RAWS pass moves it to STACKED) and the text. Each name is renamed only while its new one is free.
void fixFiles(Fs &fs, const std::string &root, const std::string &dir, const std::string &b, Report &r)
{
    nights::Leaf l;
    if (!nights::parseLeaf(b.c_str(), l))
        return;
    const std::string stem = suffixLen(b) ? b.substr(0, b.size() - suffixLen(b)) : "";  // a new-form folder moved to -<n>
    auto has  = [&](const std::string &f) { return fs.kind(root + dir + "/" + f) == Kind::File; };
    auto move = [&](const std::string &from, const std::string &to) {
        if (has(from))
            renameFree(fs, root, dir + "/" + from, dir, to, r);
    };
    char name[nights::kLeafMax + 16];
    if (!has(b + "_001.fits"))
    {
        std::string prefix = fs.findSuffix(root + dir, "_0001.fits");  // an old card's "<old id>_0001.fits"
        prefix             = prefix.empty() ? "" : prefix.substr(0, prefix.size() - 9);
        if (l.count > 999)
            note(r, "kept the frames above 999 of " + dir + " as they are");
        for (int k = l.count > 999 ? 999 : l.count; k >= 1; --k)
        {
            std::snprintf(name, sizeof(name), "%s_%03d.fits", b.c_str(), k);
            char old[16];
            std::snprintf(old, sizeof(old), "%04d.fits", k);
            for (const std::string &c : {std::string(old), prefix.empty() ? std::string() : prefix + old,
                                         stem.empty() ? std::string() : stem + std::string(name).substr(b.size())})
                if (!c.empty() && has(c))
                {
                    move(c, name);
                    break;
                }
        }
    }
    for (const char *ext : {".fits", ".jpg", ".txt"})
    {
        if (has(b + ext))
            continue;
        const std::string old = std::string(ext[1] == 't' ? "session" : "stack") + ext;
        if (has(old))
            move(old, b + ext);
        else if (!stem.empty())
            move(stem + ext, b + ext);
    }
}

// One SESSIONS folder (a unit), see SdCheck.hpp.
void moveSession(Fs &fs, const std::string &root, const std::string &night, const std::string &x, Report &r)
{
    const std::string nd = "/OAFE/NIGHTS/" + night, ses = nd + "/SESSIONS";
    nights::Leaf l;
    if (!nights::parseLeaf(x.c_str(), l))
    {
        ++r.left;
        return;
    }
    std::string b = x;
    if (l.legacy)
    {
        std::vector<char> head(files::kSessionLogHead);  // on the heap: the SD task's stack is small
        const size_t got = fs.readHead(root + ses + "/" + x + "/session.txt", head.data(), head.size());
        nights::Stamp st{};
        char leaf[nights::kLeafMax];
        std::snprintf(st.night, sizeof(st.night), "%s", night.c_str());
        if (!nights::legacyStart(night.c_str(), l.head, got ? noonOf(head.data(), got) : 0, st.head, sizeof(st.head)) ||
            !nights::runLeaf(st, false, l.target, false, l.expS, l.gain, l.count, leaf, sizeof(leaf)))
        {
            ++r.left;
            return;
        }
        b = leaf;
    }
    const std::string t = freeBase(fs, root, nd, b, x, false);
    if (t.empty())
    {
        ++r.errors;
        note(r, "no free name for " + ses + "/" + x);
        return;
    }
    if (t != x)
    {
        if (!fs.rename(root + ses + "/" + x, root + ses + "/" + t))
        {
            ++r.errors;
            note(r, "cannot move " + ses + "/" + x + " -> " + ses + "/" + t);
            return;
        }
        ++r.moved;
        note(r, "moved " + ses + "/" + x + " -> " + ses + "/" + t);
    }
    fixFiles(fs, root, ses + "/" + t, t, r);
    if (!need(fs, root, nd + "/RAWS", r))
        return;
    if (fs.rename(root + ses + "/" + t, root + nd + "/RAWS/" + t))
    {
        ++r.moved;
        note(r, "moved " + ses + "/" + t + " -> " + nd + "/RAWS/" + t);
    }
    else
    {
        ++r.errors;
        note(r, "cannot move " + ses + "/" + t + " -> " + nd + "/RAWS/" + t);
    }
}

// shots.txt's exposure and gain for `file`: its last "file=<file> " line, only for a FITS shot (the Frame loop's
// seconds and gain; a Live JPEG's line has the sensor's units or "auto"); "NA" for what is not there.
void shotValues(const std::string &text, const std::string &file, std::string &exp, std::string &gain)
{
    exp = gain = "NA";
    const size_t at = text.rfind("file=" + file + " ");
    if (at == std::string::npos || !endsWith(file, ".fits"))
        return;
    const std::string line = text.substr(at, text.find('\n', at) - at);
    auto value             = [&](const char *key) {
        const size_t k = line.find(key);
        return k == std::string::npos ? std::string() : line.substr(k + std::strlen(key), line.find(' ', k + 1) - k - std::strlen(key));
    };
    const std::string e = value(" exposure="), g = value(" gain=");
    char *end    = nullptr;
    const double s = std::strtod(e.c_str(), &end);
    char text16[16];
    if (!e.empty() && end == e.c_str() + e.size() && s > 0 && s <= 3600 && sessionExpText(s, text16, sizeof(text16)))
        exp = std::string(text16) + "s";
    if (g.size() >= 1 && g.size() <= 2 && digitsOnly(g.c_str(), g.size()) && std::atoi(g.c_str()) >= 1)
        gain = g;
}

// One SHOTS file (a unit), see SdCheck.hpp.
void moveShot(Fs &fs, const std::string &root, const std::string &night, const std::string &f, const std::string &text,
              Report &r)
{
    const std::string nd = "/OAFE/NIGHTS/" + night, from = nd + "/SHOTS/" + f;
    const bool fits = endsWith(f, ".fits");
    const size_t u = f.find('_'), dot = f.rfind('.');
    char ts[nights::kHeadMax];
    if (!(fits || endsWith(f, ".jpg")) || u == std::string::npos || dot <= u + 1 ||
        !nights::legacyStart(night.c_str(), f.substr(0, u).c_str(), 0, ts, sizeof(ts)))
    {
        ++r.left;
        return;
    }
    const std::string part = f.substr(u + 1, dot - u - 1);
    char target[nights::kTargetMax + 1];
    nights::nameTarget(part == "SHOT" || (part.compare(0, 5, "SHOT-") == 0 && suffixLen(part)) ? "" : part.c_str(), target,
                       sizeof(target));
    std::string exp, gain;
    shotValues(text, f, exp, gain);
    const std::string b = std::string(target[0] ? target : "NT") + "_" + exp + "_x" + gain + "_n1_" + ts;
    const std::string t = freeBase(fs, root, nd, b, "", fits);
    if (t.empty())
    {
        ++r.errors;
        note(r, "no free name for " + from);
        return;
    }
    const std::string dir = fits ? nd + "/RAWS/" + t : nd + "/STACKED";
    if (need(fs, root, fits ? nd + "/RAWS" : dir, r) && need(fs, root, dir, r))
        renameFree(fs, root, from, dir, t + (fits ? ".fits" : ".jpg"), r);
}

void moveNights(Fs &fs, const std::string &root, Report &r)
{
    std::vector<Entry> nightsList;
    if (fs.kind(root + "/OAFE/NIGHTS") != Kind::Dir || !fs.list(root + "/OAFE/NIGHTS", nightsList))
        return;  // counted by removeTemps
    for (const Entry &n : nightsList)
    {
        if (!n.dir || nights::nightKey(n.name.c_str()) == 0)
            continue;
        const std::string nd = "/OAFE/NIGHTS/" + n.name;
        std::vector<Entry> list;
        if (listOld(fs, root, (nd + "/SESSIONS").c_str(), list, r))
        {
            for (const Entry &e : list)
            {
                if (!e.dir)
                    ++r.left;
                else if (!capped(r))
                    moveSession(fs, root, n.name, e.name, r);
            }
            fs.removeDir(root + nd + "/SESSIONS");  // only when it emptied
        }
        list.clear();
        if (listOld(fs, root, (nd + "/SHOTS").c_str(), list, r))
        {
            std::string text;  // shots.txt, read on the first shot (it stays: no read for a SHOTS holding only it)
            bool read = false;
            for (const Entry &e : list)
            {
                if (e.dir)
                    ++r.left;
                else if (e.name != "shots.txt" && !capped(r))
                {
                    if (!read)
                    {
                        std::vector<char> buf(kShotsTxtMax);  // on the heap
                        text.assign(buf.data(), fs.readHead(root + nd + "/SHOTS/shots.txt", buf.data(), buf.size()));
                        read = true;
                    }
                    moveShot(fs, root, n.name, e.name, text, r);
                }
            }
            fs.removeDir(root + nd + "/SHOTS");  // only when it emptied (shots.txt keeps it)
        }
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

// Every night's run folders with no stack (RAWS: its STACKED JPEG or its stack FITS; DARKRUNS: its own JPEG or FITS).
// A RAWS folder whose STACKED JPEG is missing first gets its own <name>.jpg moved there (a cut before the move).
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
                char jpg[nights::kRunDirMax + 16], fits[nights::kLeafMax + 8];
                const std::string dir = "OAFE/NIGHTS/" + rel + "/" + e.name;
                if (!nights::stackJpg(dir.c_str(), jpg, sizeof(jpg)) ||
                    !nights::runFile(nights::RunFile::StackFits, e.name.c_str(), 0, fits, sizeof(fits)))
                    continue;
                bool stacked = fs.kind(root + "/" + jpg) != Kind::None;
                const std::string inner = "/" + dir + "/" + e.name + ".jpg";
                if (!stacked && g == nights::Group::Sessions && fs.kind(root + inner) == Kind::File &&
                    need(fs, root, "/OAFE/NIGHTS/" + n.name + "/STACKED", r))
                    stacked = renameFree(fs, root, inner, "/OAFE/NIGHTS/" + n.name + "/STACKED", e.name + ".jpg", r);
                if (stacked || fs.kind(run + "/" + fits) != Kind::None)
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
    if (fs.kind(root + "/OAFE/NIGHTS") == Kind::Dir)
        moveNights(fs, root, r);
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
                      "card from before this layout: moved %d files and folders into /OAFE/NIGHTS (STACKED, RAWS) and "
                      "/OAFE/DARKS, left %d that are not the Link's in the old folders\n",
                      r.moved, r.left);
        s += line;
    }
    for (const std::string &a : r.actions)
        s += "  " + a + "\n";
    if (r.more)
    {
        std::snprintf(line, sizeof(line),
                      "more sessions and shots to move into STACKED / RAWS at the next mount (%d renames a mount)\n",
                      kMoveCap);
        s += line;
    }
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
