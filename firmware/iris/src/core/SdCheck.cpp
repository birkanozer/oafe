#include "core/SdCheck.hpp"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/Fits.hpp"
#include "core/Nights.hpp"

namespace iris::sdcheck
{
namespace
{
// FIRMWARE: controller images and their .sig (hw/MotusUpdate); BACKUP: the controller's settings before an update;
// LOGS: the temperature log's TEMP_<date>.csv (hw/TempLog, m30).
constexpr const char *kFolders[] = {"/OAC",          "/OAC/NIGHTS", "/OAC/DARKS", "/OAC/CATALOG",
                                    "/OAC/FIRMWARE", "/OAC/BACKUP", "/OAC/LOGS"};
// Where Iris's own temp files are (catalog uploads, update downloads): never /OAC itself, where a
// *.part may be another tool's.
constexpr const char *kTempFolders[] = {"/OAC/CATALOG", "/OAC/DARKS", "/OAC/FIRMWARE", "/OAC/BACKUP"};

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

// A folder where one belongs, made when missing (a file in its way is an error: never moved, never removed).
void ensureDir(Fs &fs, const std::string &root, const char *rel, Report &r)
{
    const std::string path = root + rel;
    const Kind k           = fs.kind(path);
    if (k == Kind::Dir)
        return;
    if (k == Kind::File || !fs.makeDir(path))
    {
        ++r.errors;
        note(r, std::string("cannot create ") + rel);
        return;
    }
    ++r.created;
    note(r, std::string("created ") + rel);
}

// `keep`: parts that are the only copy and could not be put back (restoreMasters): never removed.
bool same(const std::string &a, const char *b)  // ASCII case folded: FAT finds either
{
    const size_t n = std::strlen(b);
    if (a.size() != n)
        return false;
    for (size_t i = 0; i < n; ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    return true;
}

// tidNN.bin, tycNN.bin in CATALOG: pieces of a build by an older Iris (the phone builds the catalogs now).
bool oldBuildPiece(const char *rel, const std::string &n)
{
    return same(rel, "/OAC/CATALOG") && n.size() == 9 && (same(n.substr(0, 3), "tid") || same(n.substr(0, 3), "tyc")) &&
           std::isdigit(static_cast<unsigned char>(n[3])) && std::isdigit(static_cast<unsigned char>(n[4])) &&
           same(n.substr(5), ".bin");
}

void removeTemps(Fs &fs, const std::string &root, const char *rel, Report &r, const std::vector<std::string> &keep)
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
        if (e.dir || (!isTempName(e.name.c_str()) && !oldBuildPiece(rel, e.name)))
            continue;
        bool kept = false;
        for (const std::string &k : keep)
            kept = kept || k == dir + "/" + e.name;
        if (kept)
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

// ---- What Iris makes under /OAC (anything else: an older layout or another tool's files) ----
bool endsWith(const std::string &s, const char *tail)  // case folded too
{
    const size_t n = std::strlen(tail);
    return s.size() > n && same(s.substr(s.size() - n), tail);
}

void stranger(Report &r, const std::string &rel)
{
    r.unknown = true;
    ++r.strangers;
    if (r.foreign.size() < kMaxSessions)
        r.foreign.push_back(rel);
}

// Enough seen: the scan stops once more than kMaxSessions entries are unknown (the count reads "more than 8").
bool enough(const Report &r) { return r.strangers > static_cast<int>(kMaxSessions); }

// The entries of card folder `rel`; one that cannot be read is an error and makes the layout unknown too (the card is
// not known to be Iris's: no marker on a guess).
bool entries(Fs &fs, const std::string &root, const std::string &rel, std::vector<Entry> &out, Report &r)
{
    if (fs.list(root + "/" + rel, out))
        return true;
    ++r.errors;
    note(r, "cannot list /" + rel);
    stranger(r, rel);
    return false;
}

// A night's folder: STACKED (<run>.jpg), RAWS and DARKRUNS (run folders, core/Nights parseLeaf; their files are not
// looked into). Anything else (a SHOTS folder of older Iris versions included: single shots are sessions now) is a stranger.
void scanNight(Fs &fs, const std::string &root, const std::string &rel, Report &r)
{
    std::vector<Entry> groups;
    if (!entries(fs, root, rel, groups, r))
        return;
    for (const Entry &g : groups)
    {
        if (enough(r))
            return;
        const std::string grel = rel + "/" + g.name;
        if (!g.dir && (same(g.name, "SKY.txt") || same(g.name, "MOUNT.txt")))  // the night's logs: Measure sky (m27), the load check (m20)
            continue;
        const bool stacked = same(g.name, "STACKED"), runs = same(g.name, "RAWS") || same(g.name, "DARKRUNS");
        if (!g.dir || !(stacked || runs))
        {
            stranger(r, grel);
            continue;
        }
        std::vector<Entry> list;
        if (!entries(fs, root, grel, list, r))
            continue;
        for (const Entry &e : list)
        {
            if (enough(r))
                return;
            nights::Leaf l;
            const std::string base = endsWith(e.name, ".jpg")        ? e.name.substr(0, e.name.size() - 4)
                                     : endsWith(e.name, ".jpg.part") ? e.name.substr(0, e.name.size() - 9)  // a cut stack's
                                                                     : "";
            const bool ours = stacked ? !e.dir && !base.empty() && nights::parseLeaf(base.c_str(), l)
                                      : e.dir && nights::parseLeaf(e.name.c_str(), l);
            if (!ours)
                stranger(r, grel + "/" + e.name);
        }
    }
}

// /OAC: NIGHTS (night folders, scanNight), DARKS (master darks *.fits and their *.txt, RUNS with the dark run folders
// in it), CATALOG, FIRMWARE, BACKUP and LOGS
// (Iris's own files, no folders in them), boot-check.txt and the layout marker. No /OAC: an empty card.
void scan(Fs &fs, const std::string &root, Report &r)
{
    std::vector<Entry> top;
    if (fs.kind(root + "/OAC") != Kind::Dir || !entries(fs, root, "OAC", top, r))
        return;
    for (const Entry &e : top)
    {
        if (enough(r))
            return;
        const std::string rel = "OAC/" + e.name;
        if (!e.dir)
        {
            if (!same(e.name, "boot-check.txt") && !same(e.name, "LAYOUT"))
                stranger(r, rel);
            continue;
        }
        const bool darks = same(e.name, "DARKS");
        if (same(e.name, "NIGHTS"))
        {
            std::vector<Entry> nightsList;
            if (entries(fs, root, rel, nightsList, r))
                for (const Entry &n : nightsList)
                {
                    if (enough(r))
                        return;
                    if (n.dir && nights::nightOk(n.name.c_str(), n.name.size()))
                        scanNight(fs, root, rel + "/" + n.name, r);
                    else
                        stranger(r, rel + "/" + n.name);
                }
        }
        else if (darks || same(e.name, "CATALOG") || same(e.name, "FIRMWARE") || same(e.name, "BACKUP") ||
                 same(e.name, "LOGS"))
        {
            std::vector<Entry> list;
            if (entries(fs, root, rel, list, r))
                for (const Entry &f : list)
                {
                    if (enough(r))
                        return;
                    if (darks && f.dir && same(f.name, "RUNS"))  // the dark runs: run folders only (parseLeaf)
                    {
                        std::vector<Entry> runs;
                        if (entries(fs, root, rel + "/" + f.name, runs, r))
                            for (const Entry &d : runs)
                            {
                                nights::Leaf l;
                                if (!d.dir || !nights::parseLeaf(d.name.c_str(), l))
                                    stranger(r, rel + "/" + f.name + "/" + d.name);
                            }
                    }
                    else if (f.dir || (darks && !endsWith(f.name, ".fits") && !endsWith(f.name, ".txt") &&
                                       !isTempName(f.name.c_str())))
                        stranger(r, rel + "/" + f.name);
                }
        }
        else
            stranger(r, rel);
    }
}

// A whole stack FITS (a master dark or a run's stack): its own header says BITPIX -32 and NAXIS1/2, and its size is the
// header's blocks (core/Fits fitsHeaderBytes: one, or two for a light stack since m18; a longer one is never Iris's)
// plus 4 bytes a pixel padded to 2880. The writer (hw/Session stack) makes the header, the float pixels row by row, then
// the zero padding, so a cut file is always short. 1 whole, 0 not, -1 it could not be read (a card error: the part is
// kept, counted as an error, never removed on a failed read).
int wholeFits(Fs &fs, const std::string &root, const std::string &path, Report &r)
{
    std::vector<char> buf(kFitsHeaderMax);  // off the SD task's 10 KB stack; over the malloc limit: PSRAM
    char *const hdr = buf.data();
    char v[32];
    const long size = fs.head(path, hdr, buf.size());
    if (size < 0)
    {
        ++r.errors;
        note(r, "cannot read " + path.substr(root.size()) + ": kept");
        return -1;
    }
    auto num        = [&](const char *key) { return fitsCard(hdr, buf.size(), key, v, sizeof(v)) ? std::atof(v) : 0.0; };
    auto dim        = [&](const char *key) {  // a whole number 1..4096 or 0 (a card is untrusted: "nan" must not reach a cast)
        char *end = nullptr;
        const long d = fitsCard(hdr, buf.size(), key, v, sizeof(v)) ? std::strtol(v, &end, 10) : 0;
        return end && *end == '\0' && d >= 1 && d <= 4096 ? d : 0;
    };
    const long w = dim("NAXIS1"), h = dim("NAXIS2");
    const long head = static_cast<long>(fitsHeaderBytes(hdr, static_cast<size_t>(size) < buf.size() ? size : buf.size()));
    if (head == 0 || num("BITPIX") != -32 || w == 0 || h == 0)
        return 0;
    const long data = w * h * 4, block = static_cast<long>(kFitsBlock);
    return size == head + (data + block - 1) / block * block ? 1 : 0;
}

// A part put back in place of its file (gone: a swap cut or failed between the remove and the rename). One that cannot be
// renamed stays (maybe the only copy): an error, never removed.
bool restorePart(Fs &fs, const std::string &root, const std::string &part, Report &r)
{
    const std::string fin = part.substr(0, part.size() - 5), rel = fin.substr(root.size());
    if (fs.rename(part, fin))
    {
        r.restored = true;
        note(r, "restored " + rel + " from its .part");
        return true;
    }
    ++r.errors;
    note(r, "cannot restore " + rel + " from its .part");
    return false;
}

// A master dark's .part that is a whole master (wholeFits) and whose master is gone is put back before the temp files go;
// one that cannot be renamed goes into `keep` (removeTemps leaves it).
void restoreMasters(Fs &fs, const std::string &root, Report &r, std::vector<std::string> &keep)
{
    const std::string dir = root + "/OAC/DARKS";
    std::vector<Entry> list;
    if (fs.kind(dir) != Kind::Dir || !fs.list(dir, list))
        return;  // removeTemps counts an unreadable folder
    static const char kTail[] = ".fits.part";
    for (const Entry &e : list)
    {
        if (e.dir || !endsWith(e.name, kTail))
            continue;
        const std::string name = e.name.substr(0, e.name.size() - 5), master = dir + "/" + name;
        if (fs.kind(master) != Kind::None)
            continue;  // the old master is still there: the part is a cut one
        const int whole = wholeFits(fs, root, dir + "/" + e.name, r);
        if (whole < 0 || (whole > 0 && !restorePart(fs, root, dir + "/" + e.name, r)))
            keep.push_back(dir + "/" + e.name);
    }
}

void catalogSwap(Fs &fs, const std::string &root, Report &r)
{
    const std::string cat = root + "/OAC/CATALOG/stars.bin";
    const std::string old = cat + ".old";
    if (fs.kind(old) != Kind::File)
        return;
    if (fs.kind(cat) == Kind::None)
    {
        if (fs.rename(old, cat))
        {
            r.restored = true;
            note(r, "restored /OAC/CATALOG/stars.bin from stars.bin.old");
        }
        else
            ++r.errors;
        return;
    }
    if (fs.remove(old))
    {
        ++r.removed;
        note(r, "removed /OAC/CATALOG/stars.bin.old");
    }
    else
        ++r.errors;
}

// Every run folder (each night's RAWS and DARKRUNS, and OAC/DARKS/RUNS): a stack's temp files (its <leaf>.fits.part and
// its JPEG's .part) put back when they are the only copy, else removed; the ones with no stack listed (RAWS: its STACKED
// JPEG or its stack FITS; a dark run: its own JPEG or FITS). The stack writes the FITS part, then the JPEG part, then
// swaps the FITS and only then the JPEG, each swap removing the old file before the rename. So a FITS part is put back
// when it is whole (wholeFits) and its FITS is gone; a JPEG part (no size rule) only once the FITS swap was done (no FITS
// part, the FITS in place) and its JPEG is gone. A dark run that made the master has no FITS of its own: its JPEG part
// goes (the frames stay for a re-stack).
void unstackedIn(Fs &fs, const std::string &root, const std::string &folder, Report &r)
{
    std::vector<Entry> runs;
    if (fs.kind(root + "/" + folder) != Kind::Dir || !fs.list(root + "/" + folder, runs))
        return;
    static const std::string kNightsTop = "OAC/NIGHTS/";
    // The report's name: "<night>/<GROUP>/<run>" in a night, "DARKS/RUNS/<run>" (reportText adds /OAC/[NIGHTS/]).
    const std::string shown = folder.compare(0, kNightsTop.size(), kNightsTop) == 0 ? folder.substr(kNightsTop.size())
                                                                                     : folder.substr(4);
    for (const Entry &e : runs)
    {
        if (!e.dir || e.name == "." || e.name == "..")
            continue;
        const std::string dir = folder + "/" + e.name, run = root + "/" + dir;
        char jpg[nights::kRunDirMax + 16], fits[nights::kLeafMax + 8];
        if (!nights::stackJpg(dir.c_str(), jpg, sizeof(jpg)) ||
            !nights::runFile(nights::RunFile::StackFits, e.name.c_str(), 0, fits, sizeof(fits)))
            continue;
        const std::string fitsFile = run + "/" + fits, jpgFile = root + "/" + jpg;
        const bool fitsPart = fs.kind(fitsFile + ".part") == Kind::File;
        for (const std::string &part : {fitsFile + ".part", jpgFile + ".part"})
        {
            if (fs.kind(part) != Kind::File)
                continue;
            const bool isFits = part == fitsFile + ".part";
            const int whole   = isFits && fs.kind(fitsFile) == Kind::None ? wholeFits(fs, root, part, r) : 0;
            if (whole < 0)
                continue;  // unreadable: kept (counted)
            const bool only = isFits ? whole > 0
                                     : !fitsPart && fs.kind(fitsFile) == Kind::File && fs.kind(jpgFile) == Kind::None;
            if (only)
            {
                restorePart(fs, root, part, r);
                continue;
            }
            const std::string prel = part.substr(root.size());
            if (fs.remove(part))
            {
                ++r.removed;
                note(r, "removed " + prel);
            }
            else
            {
                ++r.errors;
                note(r, "cannot remove " + prel);
            }
        }
        if (fs.kind(root + "/" + jpg) != Kind::None || fs.kind(run + "/" + fits) != Kind::None)
            continue;
        ++r.unstacked;
        if (r.sessions.size() < kMaxSessions)
            r.sessions.push_back(shown + "/" + e.name);
    }
}

void unstacked(Fs &fs, const std::string &root, Report &r)
{
    const std::string top = root + "/OAC/NIGHTS";
    std::vector<Entry> nightsList;
    if (fs.kind(top) == Kind::Dir && fs.list(top, nightsList))  // an unreadable NIGHTS was counted by removeTemps
        for (const Entry &n : nightsList)
        {
            if (!n.dir || nights::nightKey(n.name.c_str()) == 0)
                continue;
            for (const nights::Group g : {nights::Group::Sessions, nights::Group::DarkRuns})
                unstackedIn(fs, root, "OAC/NIGHTS/" + n.name + "/" + nights::groupFolder(g), r);
        }
    unstackedIn(fs, root, nights::kDarkRunsDir, r);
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

Report check(Fs &fs, const std::string &root, bool useAnyway)
{
    Report r;
    const bool marked = fs.kind(root + kMarker) == Kind::File;
    if (!marked)
    {
        scan(fs, root, r);
        if (r.unknown && !useAnyway)
            return r;  // nothing written until the phone's choice (Format, or Use anyway)
    }
    auto mark = [&]() {
        if (fs.writeFile(root + kMarker, kMarkerText))
            return r.marked = true;
        ++r.errors;
        r.markerFailed = true;
        note(r, std::string("cannot write ") + kMarker);
        return false;
    };
    if (r.unknown)  // Use anyway: the marker first; without it the card stays unknown and nothing else is written
    {
        if (!mark())
            return r;
        r.unknown = false;
    }
    for (const char *rel : kFolders)
        ensureDir(fs, root, rel, r);
    if (!marked && !r.marked)  // an empty card, or one that holds only what Iris makes
        mark();
    std::vector<std::string> keep;
    restoreMasters(fs, root, r, keep);  // before the temp files go
    for (const char *rel : kTempFolders)
        removeTemps(fs, root, rel, r, keep);
    catalogSwap(fs, root, r);
    unstacked(fs, root, r);
    return r;
}

std::string reportText(const Report &r, const char *version)
{
    std::string s = std::string("OAC Iris ") + (version ? version : "?") + ": SD card check at mount\n";
    char line[200];
    std::snprintf(line, sizeof(line), "folders created %d, temp files removed %d, catalog restored %s, errors %d\n",
                  r.created, r.removed, r.restored ? "yes" : "no", r.errors);
    s += line;
    for (const std::string &a : r.actions)
        s += "  " + a + "\n";
    if (r.unknown)
    {
        std::snprintf(line, sizeof(line),
                      "%d entries under /OAC are not Iris's (an older layout or another tool): nothing written "
                      "until Format or Use anyway on the phone\n",
                      r.strangers);
        s += line;
        for (const std::string &n : r.foreign)
            s += "  /" + n + "\n";
    }
    std::snprintf(line, sizeof(line), "sessions without a stack (re-stack them from the phone): %d\n", r.unstacked);
    s += line;
    for (const std::string &n : r.sessions)
        s += (n.compare(0, 6, "DARKS/") == 0 ? "  /OAC/" : "  /OAC/NIGHTS/") + n + "\n";
    if (r.unstacked > static_cast<int>(r.sessions.size()))
        s += "  ...\n";
    return s;
}

bool reportJson(const Report &r, char *out, size_t cap)
{
    const char *state = r.unknown ? "unknown"
                        : r.errors ? "errors"
                        : (r.created || r.removed || r.restored) ? "repaired"
                                                                 : "ok";
    std::string s = std::string("{\"state\":\"") + state + "\"";
    if (r.markerFailed)
        s += ",\"error\":\"marker\"";
    char nums[200];
    std::snprintf(nums, sizeof(nums),
                  ",\"created\":%d,\"removed\":%d,\"restored\":%s,\"unstacked\":%d,\"errors\":%d,\"strangers\":%d,"
                  "\"sessions\":[",
                  r.created, r.removed, r.restored ? "true" : "false", r.unstacked, r.errors, r.strangers);
    s += nums;
    auto names = [&](const std::vector<std::string> &list) {
        bool first = true;
        for (const std::string &n : list)
        {
            if (!safeName(n))
                continue;
            s += (first ? "\"" : ",\"") + n + "\"";
            first = false;
        }
    };
    names(r.sessions);
    s += "],\"foreign\":[";
    names(r.foreign);
    s += "]}";
    if (s.size() + 1 > cap)
        return false;
    std::memcpy(out, s.c_str(), s.size() + 1);
    return true;
}
}  // namespace iris::sdcheck
