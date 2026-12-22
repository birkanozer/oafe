#include "hw/MotusUpdate.hpp"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <dirent.h>
#include <sys/stat.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "IrisConfig.hpp"
#include "LoaderHost.hpp"
#include "OacImage.hpp"
#include "OacSig.hpp"
#include "core/ImageSig.hpp"
#include "core/JsonLite.hpp"
#include "core/Jobs.hpp"
#include "core/MotusFw.hpp"
#include "core/UpdateApi.hpp"
#include "core/Version.hpp"
#include "hw/Catalog.hpp"
#include "hw/MotusUart.hpp"
#include "hw/Sd.hpp"
#include "hw/Session.hpp"
#include "net/Http.hpp"
#include "net/Log.hpp"
#include "net/NetView.hpp"
#include "net/Outbound.hpp"
#include "net/Sntp.hpp"
#include "net/Tls.hpp"
#include "net/Update.hpp"
#include "net/Ws.hpp"

namespace iris::motusfw
{
namespace
{
constexpr const char *kDir       = "/sd/OAC/FIRMWARE";
constexpr const char *kBackupDir = "/sd/OAC/BACKUP";
constexpr size_t kMaxImage       = 256u * 1024u;   // more than any app area
constexpr uint32_t kInfoFirstMs  = 3000;           // the first :XNV# after boot
constexpr uint32_t kInfoRetryMs  = 60000;          // unanswered (no Motus, an old firmware): a reply cap a minute at most
constexpr uint32_t kInfoAgainMs  = 300000;         // known: asked again (the controller may have been reflashed)
constexpr uint32_t kSyncAfterXnbMs = 20000;        // the loader answers within a second of :XNB#
constexpr uint32_t kSyncRecoveryMs = 120000;       // Motus did not answer: time for the user to power-cycle it
constexpr int kTries             = 3;              // loader sessions per install
constexpr uint32_t kStackBytes   = 12288;          // TLS handshake for the GitHub download, SHA-512, the session

// ---- state (GET), under `lock` ----
SemaphoreHandle_t lock = nullptr;
struct State
{
    const char *phase = "idle";
    uint8_t percent   = 0;
    const char *error = nullptr;
    bool haveMotus    = false;
    FwInfo motus{};
    std::string available, card, backup;
    bool cardOfficial = false;
    std::vector<std::string> diff;
    // the last settings restore
    const char *restore = "";
    const char *restoreError = nullptr;
    std::vector<std::string> restoreSkipped;
    size_t restoreSet = 0;
    // Update all (core/MotusFw Status allPhase ...)
    const char *allPhase = "idle";
    AllPlan allPlan{};
    AllStep allStep      = AllStep::Motus;
    const char *allError = nullptr;
} st;

struct Locked
{
    Locked() { xSemaphoreTake(lock, portMAX_DELAY); }
    ~Locked() { xSemaphoreGive(lock); }
};

void phase(const char *p, const char *err = nullptr)
{
    Locked l;
    st.phase = p;
    st.error = err;
}

// ---- the loop's gate, published every pass ----
std::atomic<bool> gQuiet{false}, gCam{false}, gFocus{false};

// ---- jobs ----
enum class Job : uint8_t { Check, Github, Card, Save, Scan, Restore, All };
char restoreName[72];  // Restore: the backup file's name (validBackupName)
std::atomic<bool> running{false};
std::atomic<bool> inst{false};
// The activity banner's cancel (core/Jobs cancelVerdict): set by cancel() under `lock` while the verdict says Ok, read at
// the task's check points (the download's pieces, each All step, the hand-over to the loader). The last point,
// enter(), is under the same lock as the verdict: a request made before "entering" is always seen.
std::atomic<bool> cancelReq{false};
Job job;
bool jobDown = false;
uint8_t *upBuf = nullptr;  // an upload, kept until the Save job has it on the card
size_t upLen   = 0;
char upSig[2 * oac::sig::kSigLen + 32];  // the upload's sig=, copied in only after claim() (the Save job reads it)

// ---- mailbox: the task's LX200 commands go out from the loop ----
portMUX_TYPE mbox = portMUX_INITIALIZER_UNLOCKED;
char mCmd[32];
size_t mLen    = 0;
bool mWant     = false;
bool mSent     = false;
char mReply[160];
size_t mReplyLen = 0;
bool mOk         = false;
SemaphoreHandle_t mDone = nullptr;
// What the loop's last command was: the task's, the :XNV# poll, or neither.
enum class Last : uint8_t { None, Task, Info };
Last last        = Last::None;
uint32_t infoMs  = 0;
uint32_t infoGap = kInfoFirstMs;
std::atomic<bool> wantOwn{false};
bool scanned = false;  // the card's image was looked for once (loop task)

bool claim()
{
    bool expected = false;
    return running.compare_exchange_strong(expected, true);
}

// The task's one command, answered by the loop (onReply / noReply): Reply, Silent (no reply) or NotSent (clients kept
// the arbiter busy, withdrawn).
Probe probe(const char *cmd, std::string &reply)
{
    xSemaphoreTake(mDone, 0);
    portENTER_CRITICAL(&mbox);
    mLen = std::strlen(cmd) < sizeof mCmd ? std::strlen(cmd) : sizeof mCmd - 1;
    std::memcpy(mCmd, cmd, mLen);
    mWant = true;
    mSent = false;
    portEXIT_CRITICAL(&mbox);
    for (int round = 0; round < 3; ++round)
    {
        if (xSemaphoreTake(mDone, pdMS_TO_TICKS(20000)) == pdTRUE)
        {
            portENTER_CRITICAL(&mbox);
            const bool ok = mOk;
            reply.assign(mReply, mReplyLen);
            portEXIT_CRITICAL(&mbox);
            return ok ? Probe::Reply : Probe::Silent;
        }
        portENTER_CRITICAL(&mbox);
        const bool sent = mSent;
        if (!sent)
            mWant = false;  // never went out (clients kept the arbiter busy): withdrawn
        portEXIT_CRITICAL(&mbox);
        if (!sent)
            return Probe::NotSent;
    }
    return Probe::Silent;
}

// False: no reply.
bool ask(const char *cmd, std::string &reply)
{
    return probe(cmd, reply) == Probe::Reply;
}

bool askInfo(FwInfo &f)
{
    std::string r;
    return ask(":XNV#", r) && parseXnv(r.data(), r.size(), f);
}

bool readRows(std::vector<Row> &rows)
{
    std::string r;
    rows.clear();
    if (!ask(":XCN#", r) || r.size() < 2)
        return false;
    const int n = std::atoi(r.c_str());
    for (int id = 0; id < n && id < 200; ++id)
    {
        char cmd[16];
        std::snprintf(cmd, sizeof cmd, ":XCL%d#", id);
        Row row;
        if (!ask(cmd, r))
            return false;
        if (parseRow(r.data(), r.size(), row))
            rows.push_back(row);
    }
    return true;
}

// ---- card I/O through the SD task ----
struct FileJob
{
    const char *path;
    const char *to;     // rename target (write: .part -> final)
    uint8_t *data;
    size_t len;
    size_t cap;         // read: buffer size
};

bool mkdirs()
{
    return sd::job(
        [](void *) {
            mkdir("/sd/OAC", 0775);
            mkdir(kDir, 0775);
            mkdir(kBackupDir, 0775);
            return true;
        },
        nullptr);
}

bool writeFile(const char *path, const uint8_t *data, size_t len)
{
    std::string part = std::string(path) + ".part";  // core/SdCheck removes a .part at the next mount
    FileJob j{part.c_str(), path, const_cast<uint8_t *>(data), len, 0};
    return mkdirs() && sd::job(
                           [](void *c) {
                               FileJob *f = static_cast<FileJob *>(c);
                               FILE *fp   = std::fopen(f->path, "wb");
                               if (!fp)
                                   return false;
                               const bool ok = std::fwrite(f->data, 1, f->len, fp) == f->len;
                               if (std::fclose(fp) != 0 || !ok)
                                   return false;
                               std::remove(f->to);
                               return std::rename(f->path, f->to) == 0;
                           },
                           &j);
}

// Reads at most cap bytes; len gets the file size (0 when missing).
bool readFile(const char *path, uint8_t *buf, size_t cap, size_t &len)
{
    FileJob j{path, nullptr, buf, 0, cap};
    const bool ok = sd::job(
        [](void *c) {
            FileJob *f = static_cast<FileJob *>(c);
            FILE *fp   = std::fopen(f->path, "rb");
            if (!fp)
                return false;
            f->len = std::fread(f->data, 1, f->cap, fp);
            const bool more = std::fgetc(fp) != EOF;
            std::fclose(fp);
            return !more;  // longer than cap: refused
        },
        &j);
    len = ok ? j.len : 0;
    return ok;
}

std::string cardPath(uint16_t board, bool sig)
{
    char name[48];
    if (!assetName(board, name, sizeof name))
        return "";
    return std::string(kDir) + "/" + name + (sig ? ".sig" : "");
}

// ---- image checks ----
struct Image
{
    uint8_t *data = nullptr;
    size_t len    = 0;
    uint8_t sig[oac::sig::kSigLen];
    char version[updapi::kVersionMax + 1];
    oac::Header hdr{};
    ~Image() { heap_caps_free(data); }
};

bool alloc(Image &img)
{
    img.data = static_cast<uint8_t *>(heap_caps_malloc(kMaxImage, MALLOC_CAP_SPIRAM));
    return img.data != nullptr;
}

// The release signature over the whole file and the header against its board. nullptr when good.
const char *checkImage(Image &img)
{
    oac::Header h{};
    oac::Target t{};
    if (img.len < oac::kMinImage || !oac::parseHeader(img.data + oac::kHeaderOffset, h))
        return "image";
    if (!target(h.boardId, t))
        return "board";
    if (oac::checkImage(img.data, img.len, t, h) != oac::Check::Ok)
        return "image";
    if (std::strcmp(h.version, img.version) != 0)
        return "signature";  // the header's version is the one signed
    uint8_t digest[oac::sig::kDigestLen], msg[oac::sig::kDigestLen];
    oac::sig::sha512(img.data, img.len, digest);
    imagesig::motusMessage(img.version, digest, msg);
    if (!imagesig::verifyDigest(msg, img.sig, cfg::kReleasePubKey))
        return "signature";
    img.hdr = h;
    return nullptr;
}

void noteCard(const Image &img)
{
    Locked l;
    st.card         = img.hdr.version;
    st.cardOfficial = (img.hdr.flags & oac::kFlagOfficial) != 0;
}

// The board whose image the card holds: Motus's, else the first board with a loader that has one.
uint16_t cardBoard()
{
    {
        Locked l;
        if (st.haveMotus)
            return st.motus.board;
    }
    return 3001;
}

const char *loadCard(Image &img)
{
    if (!sd::mounted())
        return "nocard";
    const uint16_t board = cardBoard();
    char text[2 * oac::sig::kSigLen + 32] = {};
    size_t n = 0;
    if (!readFile(cardPath(board, true).c_str(), reinterpret_cast<uint8_t *>(text), sizeof text - 1, n) || !n)
        return "nofile";
    if (!updapi::parseSigFile(text, n, img.version, sizeof img.version, img.sig))
        return "nosig";
    if (!alloc(img))
        return "memory";
    if (!readFile(cardPath(board, false).c_str(), img.data, kMaxImage, img.len) || !img.len)
        return "nofile";
    return checkImage(img);
}

const char *saveCard(const Image &img)
{
    char text[2 * oac::sig::kSigLen + 32];
    int k = std::snprintf(text, sizeof text, "%s:", img.version);
    for (size_t i = 0; i < oac::sig::kSigLen; ++i)
        k += std::snprintf(text + k, sizeof text - k, "%02x", img.sig[i]);
    text[k++] = '\n';
    if (!writeFile(cardPath(img.hdr.boardId, false).c_str(), img.data, img.len) ||
        !writeFile(cardPath(img.hdr.boardId, true).c_str(), reinterpret_cast<const uint8_t *>(text), static_cast<size_t>(k)))
        return "card";
    noteCard(img);
    return nullptr;
}

// ---- GitHub (the caller holds outbound::take()) ----
// Collects a download into buf (fetchUrl reads into its own piece buffer first); `progress` sets the percent.
struct BufSink : update::Sink
{
    uint8_t *buf;
    size_t cap, len = 0;
    uint64_t total = 0;
    bool progress  = false;
    BufSink(uint8_t *b, size_t c, bool p) : buf(b), cap(c), progress(p) {}
    const char *size(uint64_t t) override
    {
        total = t;
        return t > cap ? "size" : nullptr;
    }
    const char *data(const uint8_t *p, size_t n) override
    {
        if (cancelReq)
            return "cancelled";
        if (len + n > cap)
            return "size";
        std::memcpy(buf + len, p, n);
        len += n;
        if (progress && total)
        {
            Locked l;
            st.percent = static_cast<uint8_t>(len * 100 / total);
        }
        return nullptr;
    }
};

const char *fetchSig(const char *tag, uint16_t board, Image &img)
{
    char asset[48], url[224];
    if (!assetName(board, asset, sizeof asset))
        return "board";
    std::strncat(asset, ".sig", sizeof asset - std::strlen(asset) - 1);
    if (!updapi::assetUrl(cfg::kReleaseRepo, tag, asset, url, sizeof url))
        return "internal";
    uint8_t text[256], piece[256];
    BufSink s(text, sizeof text - 1, false);
    const char *err = update::fetchUrl(url, piece, sizeof piece, s, "motus sig");
    if (err)
        return std::strcmp(err, "notfound") == 0 ? "nosig" : err;
    if (!updapi::parseSigFile(reinterpret_cast<const char *>(text), s.len, img.version, sizeof img.version, img.sig))
        return "nosig";
    return std::strcmp(img.version, tag + 1) == 0 ? nullptr : "signature";
}

const char *fetchImage(const char *tag, uint16_t board, Image &img)
{
    char asset[48], url[224];
    if (!assetName(board, asset, sizeof asset) || !updapi::assetUrl(cfg::kReleaseRepo, tag, asset, url, sizeof url))
        return "internal";
    if (!alloc(img))
        return "memory";
    uint8_t piece[2048];
    BufSink s(img.data, kMaxImage, true);
    const char *err = update::fetchUrl(url, piece, sizeof piece, s, "motus image");
    img.len         = s.len;
    return err;
}

// ---- the install ----
struct Port : oac::ldr::HostPort
{
    void send(const uint8_t *p, size_t n) override { motusUart().rawWrite(p, n); }
};

const char *refusal(const Image &img, bool down)
{
    FwInfo r{};
    bool have;
    {
        Locked l;
        have = st.haveMotus;
        r    = st.motus;
    }
    StartCheck c{};
    c.motus        = have ? &r : nullptr;
    c.imageBoard   = img.hdr.boardId;
    c.imageVersion = img.hdr.version;
    c.downgrade    = down;
    c.official     = (img.hdr.flags & oac::kFlagOfficial) != 0;
    c.quiet        = gQuiet;
    c.camBusy      = gCam;
    c.focusMoving  = gFocus;
    c.otherJob     = (update::running() && job != Job::All) || catalog::uploading();  // Update all holds Iris's slot
    return startRefusal(c);
}

const char *session(const Image &img, bool motusKnown)
{
    Port port;
    oac::ldr::Host host(port);
    const char *err = "nosync";
    for (int t = 0; t < kTries; ++t)
    {
        motusUart().rawFlushInput();
        oac::ldr::Host::Options o;
        o.syncTimeoutMs = motusKnown || t > 0 ? kSyncAfterXnbMs : kSyncRecoveryMs;
        o.baud          = cfg::kMotusBaud;
        host.begin(img.data, img.len, img.sig, img.hdr.boardId, millis(), o);
        while (!host.finished())
        {
            uint8_t b[256];
            size_t n;
            while ((n = motusUart().rawRead(b, sizeof b)) > 0)
                host.feed(b, n, millis());
            host.tick(millis());
            const auto p = host.phase();
            {
                Locked l;
                st.phase   = p == oac::ldr::Host::Phase::Sync    ? "sync"
                             : p == oac::ldr::Host::Phase::Write ? "writing"
                             : p == oac::ldr::Host::Phase::Start ? "writing"
                                                                  : "finishing";
                st.percent = host.percent();
            }
            vTaskDelay(1);
        }
        if (host.phase() == oac::ldr::Host::Phase::Done)
            return nullptr;
        err = host.error();
        blog::printf("motus update: session %d failed: %s\n", t + 1, err);
        if (std::strcmp(err, "noreply") != 0 && std::strcmp(err, "nosync") != 0)
            break;  // a loader refusal (board, signature, ...) does not change on a retry
    }
    return err;
}

const char *install(Image &img, bool down)
{
    if (const char *why = refusal(img, down))
        return why;
    if (cancelReq)
        return "cancelled";
    inst = true;
    FwInfo before{};
    std::string xnv, gvp;
    Probe px   = probe(":XNV#", xnv);
    bool known = px == Probe::Reply && parseXnv(xnv.data(), xnv.size(), before);
    Probe pg   = Probe::Silent;
    if (!known && px == Probe::Silent)
    {
        pg = probe(":GVP#", gvp);
        if (pg == Probe::Reply)  // it runs an app: a busy Motus may have missed the first :XNV#, ask once more
        {
            px    = probe(":XNV#", xnv);
            known = px == Probe::Reply && parseXnv(xnv.data(), xnv.size(), before);
        }
    }
    if (!known)
    {
        // A recovery through the loader only when Motus is silent (core/MotusFw recoveryRefusal); the loader keeps
        // no version of its own, so the downgrade check uses the app version Motus reported earlier this boot.
        char last[sizeof before.version];
        {
            Locked l;
            std::memcpy(last, st.motus.version, sizeof last);
        }
        last[sizeof last - 1] = '\0';
        if (const char *why = recoveryRefusal(px, pg, last, img.hdr.version, down))
            return why;
    }
    {
        Locked l;
        st.haveMotus = known;
        if (known)
            st.motus = before;
        st.diff.clear();
        st.backup.clear();
    }
    if (known)
        if (const char *why = refusal(img, down))  // what Motus says now
            return why;
    std::vector<Row> rowsBefore;
    if (known)
    {
        phase("backup");
        if (!readRows(rowsBefore))
            return "backup";
        const std::string name = backupName(static_cast<uint64_t>(sntp::utcMs()), esp_random() % 1000000u);
        const std::string body = backupJson(&before, stampOf(static_cast<uint64_t>(sntp::utcMs())).c_str(), rowsBefore);
        const std::string path = std::string(kBackupDir) + "/" + name;
        if (!sd::writable() || !writeFile(path.c_str(), reinterpret_cast<const uint8_t *>(body.data()), body.size()))
            return "backup";
        Locked l;
        st.backup = path.substr(3);  // without "/sd"
    }
    {
        Locked l;
        if (cancelReq)
            return "cancelled";  // the last point: from here on Motus is in its loader
        st.phase = "entering";
        st.error = nullptr;
    }
    if (known)
    {
        std::string r;
        if (!ask(":XNB#", r) || r != "1#")
            return "refused";  // moving or tracking after all, or no loader
    }
    else
    {
        wantOwn = true;  // the loop takes the UART at the start of its next pass
        for (int i = 0; i < 100 && !MotusUart::owned(); ++i)
            vTaskDelay(pdMS_TO_TICKS(10));
    }
    if (!MotusUart::owned())
        return "internal";
    vTaskDelay(pdMS_TO_TICKS(50));  // the controller resets into its loader
    const char *err = session(img, known);
    wantOwn = false;
    MotusUart::own(false);  // the arbiter comes back online with the loop's next pass
    if (err)
        return err;
    phase("starting");
    FwInfo after{};
    bool back = false, current = false;
    for (int i = 0; i < 20 && !current; ++i)  // the app boots, runs its startup and reports the new version
    {
        vTaskDelay(pdMS_TO_TICKS(3000));
        back    = askInfo(after);
        current = back && std::strcmp(after.version, img.hdr.version) == 0;
    }
    {
        Locked l;
        st.haveMotus = back;
        if (back)
            st.motus = after;
    }
    if (!current)  // silent, or still the old version after 60 s: the new firmware did not come up ("did not answer
        return "noanswer";  // after the update"); no closer code exists, and with loader-era images both versions are OAC_FW_VERSION
    if (known)
    {
        phase("readback");
        std::vector<Row> rowsAfter;
        if (readRows(rowsAfter))
        {
            Locked l;
            st.diff = diff(rowsBefore, rowsAfter, 12);
        }
    }
    return nullptr;
}

// Writes a backup's rows back (matched by key, core/MotusFw restorePlan), one :XCS at a time through the loop. A row
// the firmware refuses (e.g. a Motors row while the mount tracks) is listed with the skipped ones.
const char *restoreJob()
{
    {
        Locked l;
        st.restore      = "running";
        st.restoreError = nullptr;
        st.restoreSkipped.clear();
        st.restoreSet = 0;
    }
    constexpr size_t kMax = 32768;
    uint8_t *buf          = static_cast<uint8_t *>(heap_caps_malloc(kMax, MALLOC_CAP_SPIRAM));
    if (!buf)
        return "memory";
    size_t len = 0;
    const std::string path = std::string(kBackupDir) + "/" + restoreName;
    std::vector<Row> backup, now;
    const bool read = readFile(path.c_str(), buf, kMax, len);
    const bool parsed = read && parseBackup(reinterpret_cast<const char *>(buf), len, backup);
    heap_caps_free(buf);
    if (!read)
        return "nobackup";
    if (!parsed)
        return "badfile";
    if (!readRows(now))
        return "nomotus";
    RestorePlan plan = restorePlan(backup, now);
    size_t set = 0;
    for (const auto &s : plan.sets)
    {
        char cmd[24];
        std::string r;
        if (!setCommand(s.first, s.second, cmd, sizeof cmd))
            continue;
        if (ask(cmd, r) && r.size() >= 1 && r[0] == '1')
            ++set;
        else
        {
            for (const Row &n : now)
                if (n.id == s.first)
                    plan.skipped.push_back(n.key + "=" + std::to_string(s.second) + " refused");
        }
    }
    Locked l;
    st.restoreSet     = set;
    st.restoreSkipped = plan.skipped;
    blog::printf("motus restore: %s: %u set, %u already equal, %u skipped\n", restoreName, static_cast<unsigned>(set),
                 static_cast<unsigned>(plan.same), static_cast<unsigned>(plan.skipped.size()));
    return nullptr;
}

// Moves Update all to its next step; false when a cancel was asked (Ok only until Iris step starts, core/Jobs).
bool allAt(AllStep s)
{
    Locked l;
    if (cancelReq)
        return false;
    st.allStep = s;
    st.percent = 0;
    return true;
}

// Update all: both parts from the channel's latest release, Motus first (core/MotusFw allPlan). Both images are
// downloaded and checked before anything changes: Motus's first (PSRAM, then the card), then Iris's streamed
// into its inactive slot, signed but not selected (net/Update stage; last, so the Update library's 4 KB internal
// buffer is not held through Motus's TLS sessions). A failure before the restart step leaves Iris as it was (the staged
// image is dropped by update::release()); a Motus install that failed can run again. The caller holds update::hold()
// and outbound::take(); the slot goes back here once both downloads are done.
const char *allJob(Image &img)
{
    {
        Locked l;
        st.allPhase = "checking";
        st.allPlan  = AllPlan{};
        st.allStep  = AllStep::Motus;
        st.allError = nullptr;
        st.diff.clear();
        st.backup.clear();
    }
    FwInfo d{};
    const bool have = askInfo(d);  // Motus as it is now, not as the last poll saw it
    {
        Locked l;
        st.haveMotus = have;
        if (have)
            st.motus = d;
    }
    char tag[updapi::kTagCap] = "";
    const char *err = update::lookupLatestTag(tag, sizeof tag);
    AllPlan p{};
    if (!err)
    {
        p   = allPlan(kIrisVersion, have ? &d : nullptr, tag + 1, jobDown);
        err = p.refusal;
    }
    {
        Locked l;
        st.allPlan = p;
        if (!err)
            st.allPhase = "running";
    }
    if (!err && cancelReq)
        err = "cancelled";
    if (!err && p.motus)
    {
        if (!allAt(AllStep::Motus))
            err = "cancelled";
        else
            phase("downloading");
        if (!err && (err = fetchSig(tag, d.board, img)) == nullptr)
        {
            Locked l;
            st.available = img.version;
        }
        if (!err && (err = fetchImage(tag, d.board, img)) == nullptr)
        {
            phase("verifying");
            if ((err = checkImage(img)) == nullptr)
                err = saveCard(img);
        }
    }
    if (!err && p.iris)
    {
        if (!allAt(AllStep::Iris))
            err = "cancelled";
        else
            err = update::stage(tag, jobDown);
    }
    outbound::give();  // both downloads done (or failed): the install needs no internet
    if (!err && p.motus)
    {
        if (!allAt(AllStep::Install))
            return "cancelled";
        err = install(img, jobDown);
    }
    if (!err && p.iris)
    {
        allAt(AllStep::Restart);  // a cancel is never accepted past Motus download: nothing to refuse here
        err = update::select();
    }
    blog::printf("update all %s: %s\n", tag, err ? err : p.iris ? "done, Iris restarts once the mount is quiet" : "done");
    return err;
}

// The job body: img (up to 256 KB of PSRAM) is freed when this returns, before task() deletes itself (vTaskDelete
// never returns, so a local of task() would never be destroyed).
void runJob()
{
    const char *err = nullptr;
    Image img;
    switch (job)
    {
        case Job::Scan:
            if (loadCard(img) == nullptr)
                noteCard(img);
            break;
        case Job::Check:
        case Job::Github:
        {
            phase(job == Job::Check ? "checking" : "downloading");
            char tag[updapi::kTagCap];
            const uint16_t board = cardBoard();
            if ((err = update::lookupLatestTag(tag, sizeof tag, "motus lookup")) == nullptr && (err = fetchSig(tag, board, img)) == nullptr)
            {
                Locked l;
                st.available = img.version;
            }
            if (!err && job == Job::Github)
                err = fetchImage(tag, board, img);
            outbound::give();
            if (!err && job == Job::Github)
            {
                phase("verifying");
                if ((err = checkImage(img)) == nullptr && (err = saveCard(img)) == nullptr)
                    err = install(img, jobDown);
            }
            break;
        }
        case Job::Card:
            phase("verifying");
            if ((err = loadCard(img)) == nullptr)
            {
                noteCard(img);
                err = install(img, jobDown);
            }
            break;
        case Job::Restore:
            err = restoreJob();
            {
                Locked l;
                st.restore      = err ? "failed" : "done";
                st.restoreError = err;
            }
            break;
        case Job::Save:
            phase("verifying");
            img.data = upBuf;
            img.len  = upLen;
            upBuf    = nullptr;
            if (!updapi::parseSigFile(upSig, std::strlen(upSig), img.version, sizeof img.version, img.sig))
                err = "nosig";
            else if ((err = checkImage(img)) == nullptr)
                err = saveCard(img);
            break;
        case Job::All:
            err = allJob(img);
            update::release();  // a staged Iris image not selected is dropped: Iris stays as it was
            {
                Locked l;
                const bool stopped = err && std::strcmp(err, "cancelled") == 0;  // the user's stop: idle, no error
                st.allPhase        = stopped ? "idle" : err ? "failed" : "done";
                st.allError        = stopped ? nullptr : err;
            }
            break;
    }
    if (job == Job::All)
    {
        // Motus's own phase tells only about Motus: failed when a Motus step failed, done once its install
        // went through, else idle (Iris's steps, a refusal, nothing to do for Motus).
        Locked l;
        const bool motus  = st.allPlan.motus;
        const bool failed = err && std::strcmp(err, "cancelled") != 0 && motus && (st.allStep == AllStep::Motus || st.allStep == AllStep::Install);
        const bool done   = motus && ((st.allStep == AllStep::Install && !err) || st.allStep == AllStep::Restart);
        st.phase          = failed ? "failed" : done ? "done" : "idle";
        st.error          = failed ? err : nullptr;
    }
    else if (job != Job::Scan && job != Job::Restore)
    {
        const bool stopped = err && std::strcmp(err, "cancelled") == 0;
        phase(stopped ? "idle" : err ? "failed" : job == Job::Check || job == Job::Save ? "idle" : "done", stopped ? nullptr : err);
        if (err)
            blog::printf("motus update: %s\n", err);
    }
}

void task(void *)
{
    runJob();
    inst    = false;
    running = false;
    vTaskDelete(nullptr);
}

bool start(Job j, bool down)
{
    job       = j;
    jobDown   = down;
    cancelReq = false;
    if (xTaskCreatePinnedToCore(task, "oac_rfw", kStackBytes, nullptr, 1, nullptr, 0) != pdPASS)
    {
        running = false;
        return false;
    }
    return true;
}

// ---- upload (httpd task) ----
esp_err_t upload(httpd_req_t *req)
{
    char query[220], sigText[sizeof upSig];
    auto refuse = [&](const char *status, const char *body) {
        httpd_resp_set_hdr(req, "Connection", "close");
        http::sendJson(req, status, body);
        tls::end(httpd_req_to_sockfd(req), false);
        return ESP_FAIL;
    };
    if (!http::requestAllowed(req, true))
        return refuse("403 Forbidden", "{\"ok\":false,\"error\":\"origin\"}");
    if (!http::controlAllowed(req, nullptr, 0))  // one controlling phone (net/Prime)
        return refuse("409 Conflict", "{\"ok\":false,\"error\":\"notprime\"}");
    if (!gQuiet)  // a WebSocket STOP waits while the body comes in
        return refuse("409 Conflict", "{\"ok\":false,\"error\":\"mount busy\"}");
    if (httpd_req_get_url_query_str(req, query, sizeof query) != ESP_OK ||
        httpd_query_key_value(query, "sig", sigText, sizeof sigText) != ESP_OK)
        return refuse("400 Bad Request", "{\"ok\":false,\"error\":\"nosig\"}");
    char v[updapi::kVersionMax + 1];
    uint8_t s[oac::sig::kSigLen];
    if (!updapi::parseSigFile(sigText, std::strlen(sigText), v, sizeof v, s))
        return refuse("400 Bad Request", "{\"ok\":false,\"error\":\"nosig\"}");
    if (req->content_len < oac::kMinImage || req->content_len > kMaxImage)
        return refuse("400 Bad Request", "{\"ok\":false,\"error\":\"size\"}");
    if (!sd::writable())
        return refuse("409 Conflict", sd::cardErrorJson());
    if (!claim())
        return refuse("409 Conflict", "{\"ok\":false,\"error\":\"busy\"}");
    std::memcpy(upSig, sigText, sizeof upSig);  // no job runs now: the Save job started below reads it
    upBuf = static_cast<uint8_t *>(heap_caps_malloc(req->content_len, MALLOC_CAP_SPIRAM));
    if (!upBuf)
    {
        running = false;
        return refuse("500 Internal Server Error", "{\"ok\":false,\"error\":\"memory\"}");
    }
    const uint32_t t0 = millis();
    size_t got       = 0;
    uint8_t timeouts = 0;
    const ws::Upload time(cfg::kUpdateDeadlineMs);
    while (got < req->content_len)
    {
        const int r = httpd_req_recv(req, reinterpret_cast<char *>(upBuf + got), req->content_len - got);
        const bool slow = updapi::uploadTooSlow(millis() - t0, got, cfg::kUpdateDeadlineMs, cfg::kMotusMinRate);
        if (r == HTTPD_SOCK_ERR_TIMEOUT && !slow && ++timeouts < updapi::kMaxTimeouts)
            continue;
        if (r <= 0 || slow)
        {
            heap_caps_free(upBuf);
            upBuf   = nullptr;
            running = false;
            return ESP_FAIL;
        }
        got += static_cast<size_t>(r);
        timeouts = 0;
    }
    upLen = got;
    if (!start(Job::Save, false))
    {
        heap_caps_free(upBuf);
        upBuf = nullptr;
        return http::sendJson(req, "500 Internal Server Error", "{\"ok\":false,\"error\":\"memory\"}");
    }
    return http::sendJson(req, "202 Accepted", "{\"ok\":true}");
}
}  // namespace

void begin()
{
    lock  = xSemaphoreCreateMutex();
    mDone = xSemaphoreCreateBinary();
}

bool busy()
{
    return running;
}

bool installing()
{
    return inst;
}

void setGate(bool quiet, bool camBusy, bool focusMoving)
{
    gQuiet = quiet;
    gCam   = camBusy;
    gFocus = focusMoving;
}

bool offline()
{
    if (wantOwn && !MotusUart::owned())
        MotusUart::own(true);
    return MotusUart::owned();
}

size_t nextCommand(uint32_t nowMs, char *out, size_t cap)
{
    if (MotusUart::owned())
        return 0;
    portENTER_CRITICAL(&mbox);
    if (mWant && !mSent && mLen < cap)
    {
        std::memcpy(out, mCmd, mLen);
        const size_t n = mLen;
        mSent          = true;
        mWant          = false;
        portEXIT_CRITICAL(&mbox);
        last = Last::Task;
        return n;
    }
    portEXIT_CRITICAL(&mbox);
    if (running || nowMs - infoMs < infoGap || cap < 6)
        return 0;
    infoMs = nowMs;
    last   = Last::Info;
    std::memcpy(out, ":XNV#", 5);
    return 5;
}

void onReply(const char *p, size_t n)
{
    if (last == Last::Task)
    {
        portENTER_CRITICAL(&mbox);
        mReplyLen = n < sizeof mReply ? n : sizeof mReply;
        std::memcpy(mReply, p, mReplyLen);
        mOk = true;
        const bool enter = mLen == 5 && std::memcmp(mCmd, ":XNB#", 5) == 0 && n == 2 && p[0] == '1' && p[1] == '#';
        portEXIT_CRITICAL(&mbox);
        if (enter)
            MotusUart::own(true);  // before anything else of the loop's goes out: the controller resets now
        last = Last::None;
        xSemaphoreGive(mDone);
        return;
    }
    if (last == Last::Info)
    {
        FwInfo f{};
        const bool ok = parseXnv(p, n, f);
        bool noCard;
        {
            Locked l;
            st.haveMotus = ok;
            if (ok)
                st.motus = f;
            noCard = st.card.empty();
        }
        infoGap = ok ? kInfoAgainMs : kInfoRetryMs;
        if (noCard && !scanned && sd::mounted() && claim())  // what the card holds, once (a short job of its own)
            scanned = start(Job::Scan, false);
    }
    last = Last::None;
}

void noReply()
{
    if (last == Last::Task)
    {
        portENTER_CRITICAL(&mbox);
        mOk       = false;
        mReplyLen = 0;
        portEXIT_CRITICAL(&mbox);
        xSemaphoreGive(mDone);
    }
    else if (last == Last::Info)
    {
        {
            Locked l;
            st.haveMotus = false;
        }
        infoGap = kInfoRetryMs;
        // A Motus that waits in its loader never answers: the card's image is what the page can offer then.
        if (!scanned && sd::mounted() && claim())
            scanned = start(Job::Scan, false);
    }
    last = Last::None;
}

esp_err_t get(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return http::sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"origin\"}");
    std::string body;
    statusText(body);
    return http::sendJson(req, "200 OK", body.c_str());
}

esp_err_t post(httpd_req_t *req)
{
    // Host and Origin first, for both forms (a page from another site open on the phone starts nothing), as every
    // state-changing route; upload() and readPost() check it again on their own paths.
    if (!http::requestAllowed(req, true))
    {
        httpd_resp_set_hdr(req, "Connection", "close");
        http::sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"origin\"}");
        tls::end(httpd_req_to_sockfd(req), false);  // the reply first, then the unread body is dropped with the close
        return ESP_FAIL;
    }
    if (httpd_req_get_url_query_len(req) > 0)
        return upload(req);
    char body[160], what[12] = "", name[72] = "";
    const int n = http::readPost(req, body, sizeof body);
    if (n < 0)
        return ESP_FAIL;
    bool found = false, check = false, down = false, f2 = false, f3 = false, f4 = false;
    if (!jsonFlatString(body, static_cast<size_t>(n), "restore", name, sizeof name, f4))
        return http::sendJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"invalid\"}");
    if (f4)
    {
        const char *err = startRestore(name);
        if (!err)
            return http::sendJson(req, "202 Accepted", "{\"ok\":true}");
        char out[48];
        std::snprintf(out, sizeof out, "{\"ok\":false,\"error\":\"%s\"}", err);
        return http::sendJson(req, std::strcmp(err, "invalid") == 0 ? "400 Bad Request" : "409 Conflict", out);
    }
    if (!jsonFlatBool(body, static_cast<size_t>(n), "check", check, found) ||
        !jsonFlatString(body, static_cast<size_t>(n), "install", what, sizeof what, f2) ||
        !jsonFlatBool(body, static_cast<size_t>(n), "downgrade", down, f3) || (!check && !f2) ||
        (f2 && std::strcmp(what, "github") != 0 && std::strcmp(what, "card") != 0 && std::strcmp(what, "all") != 0))
        return http::sendJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"invalid\"}");
    const char *status = nullptr;
    const char *err    = !check && std::strcmp(what, "all") == 0 ? startAll(down, &status)
                                                                 : startJob(check, check || std::strcmp(what, "github") == 0, down, &status);
    if (!err)
        return http::sendJson(req, status, "{\"ok\":true}");
    char out[48];
    std::snprintf(out, sizeof out, "{\"ok\":false,\"error\":\"%s\"}", err);
    return http::sendJson(req, status, out);
}

const char *startJob(bool check, bool github, bool down, const char **status)
{
    *status = "409 Conflict";
    if (github && netview::read().staIp == 0)
        return "offline";
    if ((check || github) && session::imagingRun())  // GitHub over HTTPS: not beside an imaging run (hw/Session)
        return "session";
    if (!check)
    {
        if (!sd::writable())
            return sd::cardError();
        if (!gQuiet || gCam || gFocus)
            return "mount busy";
        Locked l;
        if (st.haveMotus && !st.motus.loader)
            return "noloader";
        if (st.haveMotus && !st.motus.official)
            return "custom";
    }
    if (update::running() || catalog::uploading() || !claim())
        return "busy";
    if (github && !outbound::take())
    {
        running = false;
        return "busy";
    }
    if (!start(check ? Job::Check : github ? Job::Github : Job::Card, down))
    {
        if (github)
            outbound::give();
        *status = "500 Internal Server Error";
        return "memory";
    }
    {
        Locked l;
        st.percent = 0;
        st.error   = nullptr;
        st.phase   = check ? "checking" : github ? "downloading" : "verifying";
    }
    *status = "202 Accepted";
    return nullptr;
}

const char *startRestore(const char *name)
{
    if (!validBackupName(name))
        return "invalid";
    if (!sd::mounted())
        return "nocard";
    {
        Locked l;
        if (!st.haveMotus)
            return "nomotus";
    }
    if (update::running() || catalog::uploading() || !claim())
        return "busy";
    std::snprintf(restoreName, sizeof restoreName, "%s", name);
    {
        Locked l;
        st.restore      = "running";
        st.restoreError = nullptr;
    }
    if (!start(Job::Restore, false))
        return "memory";
    return nullptr;
}

esp_err_t backups(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return http::sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"origin\"}");
    if (!sd::mounted())
        return http::sendJson(req, "200 OK", "{\"files\":[]}");
    std::vector<std::string> names;
    sd::job(
        [](void *c) {
            auto *v  = static_cast<std::vector<std::string> *>(c);
            DIR *d   = opendir(kBackupDir);
            if (!d)
                return true;
            for (dirent *e; (e = readdir(d)) != nullptr && v->size() < 200;)
                if (validBackupName(e->d_name))
                    v->push_back(e->d_name);
            closedir(d);
            return true;
        },
        &names);
    const std::string body = backupListJson(names);
    return http::sendJson(req, "200 OK", body.c_str());
}

void statusText(std::string &out)
{
    const uint8_t irisPercent = update::stagePercent();
    Locked l;
    Status s{st.phase, st.percent, st.haveMotus ? &st.motus : nullptr, st.available.c_str(), st.card.c_str(),
             st.cardOfficial, st.error, st.backup.c_str(), &st.diff, gQuiet && !gCam && !gFocus,
             netview::read().staIp != 0};
    s.restore        = st.restore;
    s.restoreError   = st.restoreError;
    s.restoreSkipped = &st.restoreSkipped;
    s.restoreSet     = st.restoreSet;
    s.irisOfficial = kIrisOfficial;
    s.channel        = updapi::channelName(update::channel());
    s.allPhase       = st.allPhase;
    s.allPlan        = st.allPlan;
    s.allStep        = st.allStep;
    s.allPercent     = st.allStep == AllStep::Iris ? irisPercent : st.percent;  // Iris's download is net/Update's
    s.allError       = st.allError;
    out = statusJson(s);
}

namespace
{
void fillLocked(jobs::Inputs &in, uint8_t irisPercent)
{
    // An upload kept on the card (Job::Save) runs through "verifying" too: not an update to stop.
    in.motus        = job == Job::Save ? "idle" : st.phase;
    in.motusPercent = st.percent;
    in.all          = st.allPhase;
    in.allStep      = allStepName(st.allStep);
    in.allStepNo    = static_cast<uint8_t>(allStepNo(st.allPlan, st.allStep));
    in.allSteps     = static_cast<uint8_t>(allSteps(st.allPlan));
    in.allPercent   = st.allStep == AllStep::Iris ? irisPercent : st.percent;
}
}  // namespace

void jobsFill(jobs::Inputs &in)
{
    const uint8_t irisPercent = update::stagePercent();
    Locked l;
    fillLocked(in, irisPercent);
}

jobs::Verdict cancel(bool all)
{
    Locked l;
    jobs::Inputs in;
    fillLocked(in, 0);
    const jobs::Kind k    = all ? jobs::Kind::All : jobs::Kind::Motus;
    const jobs::Verdict v = jobs::cancelVerdict(in, k);
    if (v == jobs::Verdict::Ok)
        cancelReq = true;
    return v;
}

bool motusVersion(char *out, size_t cap)
{
    Locked l;
    if (!st.haveMotus || cap == 0)
        return false;
    std::snprintf(out, cap, "%s%s", st.motus.version, st.motus.official ? "" : " custom");
    return true;
}

bool motusBehind()
{
    char latest[updapi::kTagCap];
    update::latest(latest, sizeof latest);
    Locked l;
    return motusfw::motusBehind(st.haveMotus ? &st.motus : nullptr, kIrisVersion, latest);
}

const char *startAll(bool down, const char **status)
{
    *status = "409 Conflict";
    if (!kIrisOfficial)  // a custom Iris installs nothing over WiFi (USB only)
        return "custom";
    if (netview::read().staIp == 0)
        return "offline";
    if (!sd::writable())  // Motus image goes through the card
        return sd::cardError();
    if (!netview::mountQuiet() || !gQuiet || gCam || gFocus)
        return "mount busy";
    {
        Locked l;
        if (!st.haveMotus)
            return "nomotus";
        if (!st.motus.loader)
            return "noloader";
        if (!st.motus.official)
            return "custom";
    }
    if (catalog::uploading() || !update::hold())  // an upload, a GitHub job or a reboot of Iris
        return "busy";
    if (!claim())
    {
        update::release();
        return "busy";
    }
    if (!outbound::take())
    {
        running = false;
        update::release();
        return "busy";
    }
    {
        Locked l;
        st.percent  = 0;
        st.error    = nullptr;
        st.phase    = "checking";
        st.allPhase = "checking";
        st.allPlan  = AllPlan{};
        st.allError = nullptr;
    }
    if (!start(Job::All, down))
    {
        outbound::give();
        update::release();
        {
            Locked l;
            st.phase = st.allPhase = "idle";
        }
        *status = "500 Internal Server Error";
        return "memory";
    }
    *status = "202 Accepted";
    return nullptr;
}
}  // namespace iris::motusfw
