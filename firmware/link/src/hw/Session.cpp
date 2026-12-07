#include "net/Log.hpp"
#include "hw/Session.hpp"

#include <Arduino.h>
#include <esp_camera.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/idf_additions.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cmath>
#include <cstdarg>
#include <cstdlib>
#include <utility>
#include <cstdio>
#include <cstring>

#include "BridgeConfig.hpp"
#include "core/Fits.hpp"
#include "core/Jpeg.hpp"
#include "core/JsonLite.hpp"
#include "core/Nights.hpp"
#include "core/Stack.hpp"
#include "core/Version.hpp"
#include "hw/Autofocus.hpp"
#include "hw/Cam.hpp"
#include "hw/Catalog.hpp"
#include "hw/Darks.hpp"
#include "hw/Frame.hpp"
#include "hw/Guide.hpp"
#include "hw/Mem.hpp"
#include "hw/Optics.hpp"
#include "hw/Sd.hpp"
#include "hw/Solve.hpp"
#include "net/Files.hpp"
#include "net/Http.hpp"
#include "net/NetView.hpp"
#include "net/Sntp.hpp"

namespace bridge::session
{
namespace
{
// ---- Sensor facts (bench, camera-stack phase 1) ----
// The prebuilt esp32-camera cannot capture PIXFORMAT_RAW on the S3 (its ll_cam takes GRAYSCALE, YUV422, RGB565 and
// JPEG only) and caps the OV5640 at QSXGA: the driver runs in GRAYSCALE (1 byte per pixel) at 2560x1920 with one
// frame buffer (4.9 MB PSRAM) and the sensor is switched to SNR RAW (0x501F=4: sensor data, no ISP lens correction,
// white balance or defect correction). SNR RAW skips the ISP crop, so the sensor window itself is 2560x1920 at
// (32,16) (even offsets keep BGGR, proven with the sensor's colour bar pattern); its last 3 columns are invalid, so
// files keep 2556 columns. The DVP bus carries the sensor's top 8 of 10 bits (D9..D2).
constexpr int kFbW       = 2560;
constexpr int kW         = 2556;  // stored width
constexpr int kH         = 1920;
constexpr int kBinW      = kW / kStackBin;  // 639
constexpr int kBinH      = kH / kStackBin;  // 480
constexpr int kMaxStars  = 30;
constexpr int kStripRows = 128;
constexpr int kCrop      = 256;  // centre crop for the noise check
constexpr uint16_t kWbClip = 250 * 256;  // white balance: a preview block at 250 ADU or more in a channel is clipped
// Black level calibration off (0x4000 bit 0): with the sensor's own BLC on, the black level and the clip point moved
// between runs (pedestal 0 to 42 ADU, clip 129 to 206 at the same settings) and faint pixels clipped to 0 (bench; the
// cause is not known). Off, the raw black sits at about 67 ADU at every gain and nothing clips at 0; darks calibrate
// it as usual.
constexpr const char *kBayer = "BGGR";
constexpr size_t kRowBytes   = kW * 2;           // a stored frame row
constexpr int kIoRows        = 4;                // rows per card transfer (internal DMA buffer)
// The stack task's stack, in PSRAM: it never writes flash or NVS (its card work goes through sd::job, the SD task).
constexpr uint32_t kStackStack = 8192;
constexpr size_t kTextCap      = 3072;           // session.txt's header (PSRAM)
// Card paths of a run: "/sd/" + its folder (nights::kRunDirMax) + "/" + a file's name (nights::runFile: "<leaf>_001.fits"
// is 9 characters more than the leaf; an old card's frames keep their old "<id>_nnnn.fits", core/SdCheck, 63 + 9).
constexpr size_t kRunPathMax   = 4 + nights::kRunDirMax + 80;
constexpr size_t kRunFileMax   = kRunPathMax;  // card-relative "<dir>/<leaf>.fits", "OAFE/DARKS/<name>" (and the "/sd/" one)
// Card room per session (sessionFitsCard): a 16-bit frame FITS, and the stack's 32-bit FITS plus its full-size colour
// JPEG (counted at the uncompressed size, more than it ever takes).
constexpr uint64_t fitsRound(uint64_t bytes) { return (bytes + kFitsBlock - 1) / kFitsBlock * kFitsBlock; }
constexpr uint64_t kFrameFileBytes = kFitsBlock + fitsRound(static_cast<uint64_t>(kW) * kH * 2);
constexpr uint64_t kStackFileBytes = kFitsBlock + fitsRound(static_cast<uint64_t>(kW) * kH * 4) + static_cast<uint64_t>(kW) * kH * 3;
// core/MemBudget's sizes are these buffers'.
static_assert(kMemRawFrame == static_cast<uint32_t>(kFbW) * kH, "RAW frame");
static_assert(kMemCardIo == kIoRows * kRowBytes && kMemCardIoHalf == static_cast<size_t>(kW) * 4, "card buffer");
static_assert(kMemBinned == sizeof(uint16_t) * kBinW * kBinH && kMemStackPreview == 3 * kMemBinned, "binned");
static_assert(kStripRows == 128 && kCrop == 256, "stack buffers (kMemStackPsram)");
static_assert(kMemSessionPsram == kMemBinned + kTextCap, "session buffers");

struct FrameInfo
{
    int16_t dx;      // full-resolution shift to frame 1 (frame x = ref x + dx), even
    int16_t dy;
    uint8_t stars;
    bool aligned;    // confident match (else zero offset)
};

// Shared state (lock): what GET answers and the hand-overs.
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
SessionState state = SessionState::Idle;
char curId[nights::kLeafMax] = "";
char curDir[nights::kRunDirMax] = "";  // the run folder of curId
double curExp      = 0;  // as requested; Auto: 0 while metering, then the locked exposure
int curCount       = 0;
SessionMode curMode = SessionMode::Custom;
int curGain        = 0;
bool curDark       = false;
bool curListed     = false;  // a preset whose pair is in the Frame presets list (hw/Darks listed)
bool curMasterThere = true;  // the light stack found OAFE/DARKS/<exp>s_x<gain>.fits (false: the dark advice)
int curDone        = 0;
float curSat       = 0;  // the last frame's pixels >= 250 ADU, percent (status "sat"/"over")
int curStacked     = 0;
const char *curError = nullptr;
char curStack[kRunFileMax] = "";
char curFits[kRunFileMax]  = "";
bool queued        = false;  // a start waits for the camera task
bool capturing     = false;  // the camera task runs it
bool loopJob       = false;  // ...and it is the autoguider's exposure loop
bool frameJobOn    = false;  // ...in its Frame loop form (hw/Frame)
Job pending{};
bool stopReq   = false;
const char *stopWhy = nullptr;  // the stop's reason (session::stop), session.txt end_reason
bool stopStack = true;
bool stackCancel = false;  // a stop while stacking: the stack task ends at its next strip or frame (queueStack clears it)
// Stack hand-over: the camera task (after a run) or POST /api/cam/stack queues it, the stack task takes it.
struct StackJob
{
    char id[nights::kLeafMax];
    char dir[nights::kRunDirMax];  // card-relative run folder
    char prefix[64];               // an old card's frame names: prefix + "nnnn.fits" ("<old id>_"); "" = nights::runFile names them
    SessionStart req;
    int frames;          // 0 = count the files (re-stack)
    FrameInfo *info;     // nullptr = align from the files; else the session's (mem::port), the stack task frees it
    uint8_t *io;         // the session's card buffer (kMemCardIo, mem::port) handed on, or nullptr: the stack takes one
    double exposure;     // s, 0 = from the first frame's header
    int gain;
    FitsOptics optics;   // the session's optics (snapshot at its start); focalLen 0 = from the first frame's header
};
bool stackQueued = false;
// A dark run (hw/Darks) holds the camera across its pairs: busy() stays true between one session's end and the next
// one's start, so nothing else slips in. Cancel (any stop) ends the run, not only the pair.
bool hold        = false;
bool holdCancel  = false;
int holdPair     = 0;
int holdPairs    = 0;
int holdGain     = 0;
StackJob stackJob{};
Star lastStar[kMaxStars];  // the last session frame's stars (lock), for the plate solver
int lastStarCount = 0;
uint32_t lastStarMs = 0;
uint32_t lastStarStart = 0;  // millis() when that frame's exposure began (the Frame loop's; a session's: 0)
TaskHandle_t stackTask = nullptr;

const char *software()
{
    static char sw[32] = "";
    if (!sw[0])
        std::snprintf(sw, sizeof(sw), "OAFE Link %s", kBridgeVersion);
    return sw;
}

void setState(SessionState s, const char *error = nullptr)
{
    portENTER_CRITICAL(&lock);
    state    = s;
    curError = error;
    portEXIT_CRITICAL(&lock);
}

bool stopRequested()
{
    portENTER_CRITICAL(&lock);
    const bool s = stopReq;
    portEXIT_CRITICAL(&lock);
    return s;
}

bool stackCancelled()
{
    portENTER_CRITICAL(&lock);
    const bool c = stackCancel;
    portEXIT_CRITICAL(&lock);
    return c;
}

bool removeJob(void *p)
{
    std::remove(static_cast<const char *>(p));
    return true;
}

// ---- Card jobs (run in the SD task) ----
struct TextJob
{
    const char *path;
    const char *text;
    const char *mode;  // "w" or "a"
};
bool textJob(void *p)
{
    auto *j = static_cast<TextJob *>(p);
    FILE *f = std::fopen(j->path, j->mode);
    if (!f)
        return false;
    const size_t n = std::strlen(j->text);
    bool ok        = std::fwrite(j->text, 1, n, f) == n;
    return std::fclose(f) == 0 && ok;
}

bool appendText(const char *path, const char *text)
{
    TextJob j{path, text, "a"};
    return sd::job(textJob, &j);
}

struct DirsJob
{
    const char *dir;  // /sd/OAFE/NIGHTS/<night>/<GROUP>/<id>
};
bool dirsJob(void *p)
{
    const char *dir = static_cast<DirsJob *>(p)->dir;
    char part[kRunPathMax];
    for (const char *q = std::strchr(dir + 4, '/'); q; q = std::strchr(q + 1, '/'))  // every folder on the way
    {
        std::snprintf(part, sizeof(part), "%.*s", static_cast<int>(q - dir), dir);
        mkdir(part, 0775);
    }
    mkdir(dir, 0775);
    struct stat st{};
    return stat(dir, &st) == 0;
}

// One frame from the camera's buffer (stride kFbW) to a FITS file, 2556 columns, through an internal DMA buffer.
struct FrameJob
{
    const char *path;
    const char *hdr;  // whole header (kFitsBlock)
    size_t hdrLen;
    const uint8_t *fb;
    uint8_t *io;      // kIoRows * kRowBytes, internal
    const char *log;  // session.txt line
    const char *logPath;
};
// The FITS of one frame from the camera's buffer to an open file (header, 2556 columns of 16-bit rows through `io`,
// the padding). False on a write error.
bool writeFits(FILE *f, const char *hdr, size_t hdrLen, const uint8_t *fb, uint8_t *io)
{
    bool ok = std::fwrite(hdr, 1, hdrLen, f) == hdrLen;
    std::fflush(f);
    const int fd = fileno(f);
    for (int y = 0; ok && y < kH; y += kIoRows)
    {
        const int rows = kH - y < kIoRows ? kH - y : kIoRows;
        for (int r = 0; r < rows; ++r)
            fitsRow16(fb + static_cast<size_t>(y + r) * kFbW, kW, io + r * kRowBytes);
        const size_t n = rows * kRowBytes;
        ok             = write(fd, io, n) == static_cast<ssize_t>(n);
    }
    static const uint8_t zeros[256] = {};
    size_t pad = fitsPadding(static_cast<size_t>(kH) * kRowBytes);
    while (ok && pad > 0)
    {
        const size_t n = pad < sizeof(zeros) ? pad : sizeof(zeros);
        ok             = write(fd, zeros, n) == static_cast<ssize_t>(n);
        pad -= n;
    }
    return ok;
}

bool frameJob(void *p)
{
    auto *j = static_cast<FrameJob *>(p);
    FILE *f = std::fopen(j->path, "wb");
    if (!f)
        return false;
    bool ok = writeFits(f, j->hdr, j->hdrLen, j->fb, j->io);
    ok      = std::fclose(f) == 0 && ok;
    if (!ok)
    {
        std::remove(j->path);  // no half frame
        return false;
    }
    TextJob t{j->logPath, j->log, "a"};
    return textJob(&t);
}

// Rows [y0, y0+n) of a stored frame, as ADU, into `adu` (n * kW bytes, PSRAM), through `io`.
struct ReadJob
{
    const char *path;
    int y0;
    int n;
    uint8_t *adu;
    uint8_t *io;
    char *hdr;  // optional: the first kFitsBlock bytes (the header) too
};
bool readJob(void *p)
{
    auto *j      = static_cast<ReadJob *>(p);
    const int fd = open(j->path, O_RDONLY);  // POSIX, not stdio: big reads go straight to FatFs
    if (fd < 0)
        return false;
    bool ok = true;
    if (j->hdr)
        ok = read(fd, j->hdr, kFitsBlock) == static_cast<ssize_t>(kFitsBlock);
    const off_t at = static_cast<off_t>(kFitsBlock + static_cast<size_t>(j->y0) * kRowBytes);
    ok             = ok && lseek(fd, at, SEEK_SET) == at;
    for (int y = 0; ok && y < j->n; y += kIoRows)
    {
        const int rows   = j->n - y < kIoRows ? j->n - y : kIoRows;
        const size_t len = rows * kRowBytes;
        ok               = read(fd, j->io, len) == static_cast<ssize_t>(len);
        if (ok)
            stackAduFrom16(j->io, static_cast<size_t>(rows) * kW, j->adu + static_cast<size_t>(y) * kW);
    }
    close(fd);
    return ok;
}

// Appends bytes to a file (the stack FITS, the JPEG): data in PSRAM is copied through `io` (internal).
struct WriteJob
{
    const char *path;
    const char *mode;
    const uint8_t *data;
    size_t len;
    uint8_t *io;
    size_t ioCap;
};
bool writeJob(void *p)
{
    auto *j = static_cast<WriteJob *>(p);
    FILE *f = std::fopen(j->path, j->mode);
    if (!f)
        return false;
    std::fflush(f);
    const int fd = fileno(f);
    bool ok      = true;
    for (size_t off = 0; ok && off < j->len; off += j->ioCap)
    {
        const size_t n = j->len - off < j->ioCap ? j->len - off : j->ioCap;
        std::memcpy(j->io, j->data + off, n);
        ok = write(fd, j->io, n) == static_cast<ssize_t>(n);
    }
    return std::fclose(f) == 0 && ok;
}

struct StatJob
{
    const char *path;
    long size;  // -1 = none
};
bool statJob(void *p)
{
    auto *j = static_cast<StatJob *>(p);
    struct stat st{};
    j->size = stat(j->path, &st) == 0 ? static_cast<long>(st.st_size) : -1;
    return true;
}

bool fileSize(const char *path, long &size)
{
    StatJob j{path, -1};
    if (!sd::job(statJob, &j))
        return false;
    size = j.size;
    return size >= 0;
}

// A run's file named by its folder's name `id` (nights::runFile): "/sd/<dir>/<file>" with root "/sd/", the card-relative
// "<dir>/<file>" with root "". `out` is empty when it does not fit (never: kRunPathMax) or k is not 1..999.
bool runPath(const char *root, nights::RunFile f, const char *dir, const char *id, int k, char *out, size_t cap)
{
    char name[nights::kLeafMax + 16], jpg[kRunPathMax];
    int n = 0;
    if (f == nights::RunFile::StackJpg)  // a RAWS run's JPEG goes to its night's STACKED (nights stackJpg)
        n = nights::stackJpg(dir, jpg, sizeof(jpg)) ? std::snprintf(out, cap, "%s%s", root, jpg) : 0;
    else if (nights::runFile(f, id, k, name, sizeof(name)))
        n = std::snprintf(out, cap, "%s%s/%s", root, dir, name);
    if (n > 0 && static_cast<size_t>(n) < cap)
        return true;
    if (cap)
        out[0] = '\0';
    return false;
}

// Frame k of run `id` in `dir`: the Link's own "<id>_001.fits" (old-form folder: "0001.fits"), or `prefix` + "nnnn.fits"
// for an old card's frames ("<old id>_0001.fits").
void framePath(const char *dir, const char *id, const char *prefix, int k, char *out, size_t cap)
{
    if (prefix[0])
        std::snprintf(out, cap, "/sd/%s/%s%04d.fits", dir, prefix, k);
    else
        runPath("/sd/", nights::RunFile::Frame, dir, id, k, out, cap);
}

// An old card's frames keep their names in the run folder core/SdCheck moved: "<old id>_0001.fits". `prefix` gets
// "<old id>_" when the folder has no 0001.fits of the Link's own naming (else ""). SD task.
struct PrefixJob
{
    const char *dir;  // /sd/...
    char *prefix;
    size_t cap;
};
bool prefixJob(void *p)
{
    auto *j = static_cast<PrefixJob *>(p);
    j->prefix[0] = '\0';
    char path[kRunPathMax];
    std::snprintf(path, sizeof(path), "%s/0001.fits", j->dir);
    struct stat st{};
    if (stat(path, &st) == 0)
        return true;
    DIR *d = opendir(j->dir);
    if (!d)
        return false;
    static const char kFirst[] = "_0001.fits";
    while (const dirent *e = readdir(d))
    {
        const size_t n = std::strlen(e->d_name), k = sizeof(kFirst) - 1;
        if (n > k && n - k + 1 < j->cap && std::strcmp(e->d_name + n - k, kFirst) == 0)
        {
            std::snprintf(j->prefix, j->cap, "%.*s", static_cast<int>(n - k + 1), e->d_name);
            break;
        }
    }
    closedir(d);
    return true;
}

// ---- Frame statistics (camera task, on the frame buffer) ----
struct Stats
{
    float mean;
    int median;
    float sd;
    int min;
    int max;
    uint32_t zero;
    uint32_t sat;  // >= 250
    uint32_t hot;  // >= median + kHotAdu
};
// A hot pixel in the frame statistics: kHotAdu or more above the frame's median (8-bit ADU; read noise is about 2.3 ADU
// at x16, so this is far above noise).
constexpr int kHotAdu = 20;
Stats frameStats(const uint8_t *fb)
{
    static uint32_t hist[256];
    std::memset(hist, 0, sizeof(hist));
    for (int y = 0; y < kH; ++y)
    {
        const uint8_t *row = fb + static_cast<size_t>(y) * kFbW;
        for (int x = 0; x < kW; ++x)
            ++hist[row[x]];
    }
    const double n = static_cast<double>(kW) * kH;
    double s = 0, q = 0, acc = 0;
    Stats st{0, 0, 0, 255, 0, hist[0], 0, 0};
    bool med = false;
    for (int v = 0; v < 256; ++v)
    {
        if (!hist[v])
            continue;
        s += static_cast<double>(v) * hist[v];
        q += static_cast<double>(v) * v * hist[v];
        st.min = v < st.min ? v : st.min;
        st.max = v;
        acc += hist[v];
        if (!med && acc * 2 >= n)
        {
            st.median = v;
            med       = true;
        }
        if (v >= 250)
            st.sat += hist[v];
    }
    for (int v = st.median + kHotAdu; v < 256; ++v)
        st.hot += hist[v];
    st.mean = static_cast<float>(s / n);
    st.sd   = static_cast<float>(std::sqrt(std::fmax(0.0, q / n - (s / n) * (s / n))));
    return st;
}

// Alignment of one binned frame to the reference stars. Not confident (too few stars, too few agreeing pairs, or a
// shift over a tenth of the frame): zero offset, so noise or a lit scene never shifts a frame by mistake.
void align(const Star *ref, int nRef, const Star *stars, int n, FrameInfo &fi)
{
    int dx = 0, dy = 0;
    fi.aligned = stackAlign(ref, nRef, stars, n, kBinW, kBinH, dx, dy);
    fi.dx      = static_cast<int16_t>(dx);
    fi.dy      = static_cast<int16_t>(dy);
    fi.stars   = static_cast<uint8_t>(n);
}

// The same from an offset already computed (stackOffset, tolerance 1.5): the live session hands it to the guider too.
void alignFrom(bool found, float fx, float fy, int matches, int nRef, int n, FrameInfo &fi)
{
    fi.aligned = stackConfident(nRef, n, found, fx, fy, matches, kBinW, kBinH);
    fi.dx      = static_cast<int16_t>(fi.aligned ? stackEvenShift(fx) : 0);
    fi.dy      = static_cast<int16_t>(fi.aligned ? stackEvenShift(fy) : 0);
    fi.stars   = static_cast<uint8_t>(n);
}

int binnedStars(const uint8_t *rows, size_t stride, uint16_t *bin, Star *out)
{
    for (int by = 0; by < kBinH; ++by)
        stackBinRow(rows + static_cast<size_t>(by) * kStackBin * stride, stride, kW, bin + by * kBinW);
    return stackFindStars(bin, kBinW, kBinH, out, kMaxStars);
}

// ---- Sensor setup (camera task) ----
sensor_t *sensor()
{
    return esp_camera_sensor_get();
}

void reg(int r, int v)
{
    sensor()->set_reg(sensor(), r, 0xFF, v);
}

// The RAW setup. Its internal DMA buffer comes from the RAW DMA reserve (hw/Mem), lent here and taken back by
// deinitRaw() (every RAW run ends there, its init failed or not).
esp_err_t initRaw()
{
    mem::reserveLend(DmaReserve::Raw);
    camera_config_t c{};
    c.pin_pwdn     = cfg::kCamPwdnPin;
    c.pin_reset    = cfg::kCamResetPin;
    c.pin_xclk     = cfg::kCamXclkPin;
    c.pin_sccb_sda = cfg::kCamSiodPin;
    c.pin_sccb_scl = cfg::kCamSiocPin;
    c.pin_d7       = cfg::kCamD7Pin;
    c.pin_d6       = cfg::kCamD6Pin;
    c.pin_d5       = cfg::kCamD5Pin;
    c.pin_d4       = cfg::kCamD4Pin;
    c.pin_d3       = cfg::kCamD3Pin;
    c.pin_d2       = cfg::kCamD2Pin;
    c.pin_d1       = cfg::kCamD1Pin;
    c.pin_d0       = cfg::kCamD0Pin;
    c.pin_vsync    = cfg::kCamVsyncPin;
    c.pin_href     = cfg::kCamHrefPin;
    c.pin_pclk     = cfg::kCamPclkPin;
    c.xclk_freq_hz = static_cast<int>(cfg::kCamXclkHz);
    c.ledc_timer   = LEDC_TIMER_0;
    c.ledc_channel = LEDC_CHANNEL_0;
    c.pixel_format = PIXFORMAT_GRAYSCALE;  // 1 byte per pixel: the RAW bytes pass through unchanged
    c.frame_size   = FRAMESIZE_QSXGA;      // the driver's largest for the OV5640 (5MP is clamped to it)
    c.jpeg_quality = 12;
    c.fb_count     = 1;                    // 4.9 MB: one fits the PSRAM, two do not
    c.fb_location  = CAMERA_FB_IN_PSRAM;
    c.grab_mode    = CAMERA_GRAB_WHEN_EMPTY;
    return esp_camera_init(&c);
}

// The RAW setup off, then the reserve taken back at once: before the run's buffers go and the live view's init, so
// neither lands in the hole the driver's DMA buffer leaves.
void deinitRaw()
{
    esp_camera_deinit();
    mem::reserveBack(DmaReserve::Raw);
}

// SNR RAW, the 2560x1920 window, manual exposure and gain, no flip or mirror (they would move the Bayer phase), the
// black level calibration off, then the timing. Fills `regs` with what was written (session.txt).
void setupRaw(const SessionTiming &t, int gainReg, char *regs, size_t cap)
{
    const int expQ = t.lines * 16;  // 1/16 lines
    const int seq[][2] = {
        {0x3503, 0x03},  // manual exposure and gain
        {0x4300, 0x00},  // formatter: RAW, BGGR order as read
        {0x501F, 0x04},  // SNR RAW
        {0x3800, 0x00}, {0x3801, 0x20}, {0x3802, 0x00}, {0x3803, 0x10},  // window start (32,16)
        {0x3804, 0x0A}, {0x3805, 0x1F}, {0x3806, 0x07}, {0x3807, 0x8F},  // window end (2591,1935)
        {0x380C, t.hts >> 8}, {0x380D, t.hts & 0xFF},
        {0x380E, t.vts >> 8}, {0x380F, t.vts & 0xFF},
        {0x3500, (expQ >> 16) & 0x0F}, {0x3501, (expQ >> 8) & 0xFF}, {0x3502, expQ & 0xF0},
        {0x350A, gainReg >> 8}, {0x350B, gainReg & 0xFF},
    };
    size_t n = 0;
    for (const auto &r : seq)
    {
        reg(r[0], r[1]);
        n += std::snprintf(regs + n, n < cap ? cap - n : 0, "%04X=%02X ", r[0], r[1]);
    }
    const int blc = sensor()->get_reg(sensor(), 0x4000, 0xFF) & ~0x01;
    reg(0x4000, blc);
    n += std::snprintf(regs + n, n < cap ? cap - n : 0, "4000=%02X ", blc);
    const int v20 = sensor()->get_reg(sensor(), 0x3820, 0xFF) & ~0x06;
    const int v21 = sensor()->get_reg(sensor(), 0x3821, 0xFF) & ~0x06;
    reg(0x3820, v20);
    reg(0x3821, v21);
    std::snprintf(regs + n, n < cap ? cap - n : 0, "3820=%02X 3821=%02X", v20, v21);
}

// The next frame, or nullptr after `deadline` (millis) or a stop. The driver's own wait is 4 s per call.
camera_fb_t *nextFrame(uint32_t deadline, void (*idle)(), bool stoppable)
{
    for (;;)
    {
        if (idle)
            idle();
        camera_fb_t *fb = esp_camera_fb_get();
        if (fb)
            return fb;
        if (idle)
            idle();
        if ((stoppable && stopRequested()) || static_cast<int32_t>(millis() - deadline) > 0)
            return nullptr;
    }
}

// Rows [y0, y0+n) of a master dark (32-bit float FITS, kW wide) as ADU * 256 into `out`, through `io`.
struct DarkReadJob
{
    const char *path;
    int y0;
    int n;
    uint16_t *out;
    uint8_t *io;
    size_t ioCap;
};
bool darkReadJob(void *p)
{
    auto *j            = static_cast<DarkReadJob *>(p);
    constexpr size_t kRow = static_cast<size_t>(kW) * 4;
    const int per      = static_cast<int>(j->ioCap / kRow);
    const int fd       = open(j->path, O_RDONLY);
    if (fd < 0 || per < 1)
    {
        if (fd >= 0)
            close(fd);
        return false;
    }
    const off_t at = static_cast<off_t>(kFitsBlock + static_cast<size_t>(j->y0) * kRow);
    bool ok        = lseek(fd, at, SEEK_SET) == at;
    for (int y = 0; ok && y < j->n; y += per)
    {
        const int rows   = j->n - y < per ? j->n - y : per;
        const size_t len = rows * kRow;
        ok               = read(fd, j->io, len) == static_cast<ssize_t>(len);
        if (ok)
            stackDarkFrom32(j->io, static_cast<size_t>(rows) * kW, j->out + static_cast<size_t>(y) * kW);
    }
    close(fd);
    return ok;
}

bool darkDirJob(void *)
{
    mkdir("/sd/OAFE", 0775);
    mkdir("/sd/OAFE/DARKS", 0775);
    struct stat st{};
    return stat("/sd/OAFE/DARKS", &st) == 0;
}

void queueStack(const StackJob &j)
{
    portENTER_CRITICAL(&lock);
    stackJob    = j;
    stackQueued = true;
    stackCancel = false;
    capturing   = false;  // in the same section: busy() never reads false between a session and its stack
    state       = SessionState::Stacking;
    curStacked  = 0;
    portEXIT_CRITICAL(&lock);
    xTaskNotifyGive(stackTask);
}

// ---- Stacking (its own task) ----
struct Stacker
{
    StackJob job;
    char logPath[kRunPathMax];
    uint8_t *io = nullptr;  // internal, kIoRows * kRowBytes
};

bool readRows(Stacker &s, int k, int y0, int n, uint8_t *adu, char *hdr = nullptr)
{
    char path[kRunPathMax];
    framePath(s.job.dir, s.job.id, s.job.prefix, k, path, sizeof(path));
    ReadJob r{path, y0, n, adu, s.io, hdr};
    return sd::job(readJob, &r);
}

void logf(Stacker &s, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void logf(Stacker &s, const char *fmt, ...)
{
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    blog::printf("session %s: %s", s.job.id, line);
    appendText(s.logPath, line);
}

// Re-stack: frames counted on the card, exposure/gain from frame 1's header, alignment from the files.
bool prepareFromFiles(Stacker &s, BufSet &bufs, uint8_t *strip, uint16_t *bin)
{
    int frames = 0;
    char dir[kRunPathMax];
    std::snprintf(dir, sizeof(dir), "/sd/%s", s.job.dir);
    s.job.prefix[0] = '\0';
    PrefixJob pj{dir, s.job.prefix, sizeof(s.job.prefix)};
    if (nights::legacyLeaf(s.job.id) && !sd::job(prefixJob, &pj))  // an old-form folder may hold an older card's names
        return false;
    for (int k = 1; k <= kSessionCountMax; ++k)
    {
        char path[kRunPathMax];
        long size = 0;
        framePath(s.job.dir, s.job.id, s.job.prefix, k, path, sizeof(path));
        if (!fileSize(path, size))
            break;
        frames = k;
    }
    if (frames == 0)
        return false;
    s.job.frames = frames;
    s.job.info   = bufs.get<FrameInfo>(frames, MemKind::PsramZero);
    if (!s.job.info)
        return false;
    static Star ref[kMaxStars];
    int nRef = 0;
    static char hdr[kFitsBlock];
    for (int k = 1; k <= frames; ++k)
    {
        // Binned luminance strip by strip (kStripRows is a multiple of 4).
        for (int y0 = 0; y0 < kH; y0 += kStripRows)
        {
            const int n = kH - y0 < kStripRows ? kH - y0 : kStripRows;
            if (stackCancelled() || !readRows(s, k, y0, n, strip, k == 1 && y0 == 0 ? hdr : nullptr))
                return false;
            for (int by = 0; by < n / kStackBin; ++by)
                stackBinRow(strip + static_cast<size_t>(by) * kStackBin * kW, kW, kW, bin + (y0 / kStackBin + by) * kBinW);
        }
        static Star stars[kMaxStars];
        const int ns = stackFindStars(bin, kBinW, kBinH, stars, kMaxStars);
        if (k == 1)
        {
            std::memcpy(ref, stars, sizeof(Star) * ns);
            nRef = ns;
            char v[72];
            if (fitsCard(hdr, sizeof(hdr), "EXPTIME", v, sizeof(v)))
                s.job.exposure = std::atof(v);
            if (fitsCard(hdr, sizeof(hdr), "GAIN", v, sizeof(v)))
                s.job.gain = std::atoi(v);
            if (fitsCard(hdr, sizeof(hdr), "OBJECT", v, sizeof(v)))
                std::snprintf(s.job.req.target, sizeof(s.job.req.target), "%s", v);
            s.job.req.dark = fitsCard(hdr, sizeof(hdr), "IMAGETYP", v, sizeof(v)) && std::strcmp(v, "DARK") == 0;
            FitsOptics &o = s.job.optics;  // the optics the frames were taken with, not today's
            o             = FitsOptics{};
            if (fitsCard(hdr, sizeof(hdr), "FOCALLEN", v, sizeof(v)))
                o.focalLen = std::atof(v);
            if (fitsCard(hdr, sizeof(hdr), "APTDIA", v, sizeof(v)))
                o.aperture = std::atof(v);
            if (fitsCard(hdr, sizeof(hdr), "XPIXSZ", v, sizeof(v)))
                o.pixelUm = std::atof(v);
            if (fitsCard(hdr, sizeof(hdr), "PIXSCALE", v, sizeof(v)))
                o.scale = std::atof(v);
            fitsCard(hdr, sizeof(hdr), "TELESCOP", o.telescope, sizeof(o.telescope));
            fitsComment(hdr, sizeof(hdr), "optics: ", o.note, sizeof(o.note));
        }
        align(ref, nRef, stars, ns, s.job.info[k - 1]);
        if (k == 1)
            s.job.info[0].aligned = nRef >= 3;
    }
    return true;
}

// ---- The full-size colour JPEG of a stack ----
constexpr int kJpegQuality = 90;
struct OutFile
{
    const char *path;
    FILE *f;
};
bool outOpenJob(void *p)
{
    auto *o = static_cast<OutFile *>(p);
    o->f    = std::fopen(o->path, "wb");
    if (!o->f)  // the night's STACKED folder (a stacked JPEG) is made on its first JPEG
    {
        char dir[kRunPathMax];
        const char *slash = std::strrchr(o->path, '/');
        std::snprintf(dir, sizeof(dir), "%.*s", slash ? static_cast<int>(slash - o->path) : 0, o->path);
        mkdir(dir, 0775);
        o->f = std::fopen(o->path, "wb");
    }
    return o->f != nullptr;
}
struct OutWrite
{
    FILE *f;
    const uint8_t *data;
    size_t n;
};
bool outWriteJob(void *p)
{
    auto *w = static_cast<OutWrite *>(p);
    return std::fwrite(w->data, 1, w->n, w->f) == w->n;
}
bool outCloseJob(void *p)
{
    return std::fclose(static_cast<FILE *>(p)) == 0;
}
struct JpegSinkCtx
{
    FILE *f;
    size_t bytes;
};
bool jpegSink(void *ctx, const uint8_t *data, size_t n)
{
    auto *c = static_cast<JpegSinkCtx *>(ctx);
    OutWrite w{c->f, data, n};
    c->bytes += n;
    return sd::job(outWriteJob, &w);
}

// Reads the stack FITS back (rows with one above and below), demosaics, stretches through a table and encodes.
// Returns nullptr or an error token.
// The card buffer is split: its first half takes the FITS rows read back (one float row each), its second half is the
// encoder's output (internal, so no second internal block for the JPEG).
const char *colourJpeg(Stacker &s, const char *fitsPath, const char *jpgPath, const Stretch &st, const WhiteBal &wb,
                       size_t &bytes)
{
    constexpr size_t kOut = kMemCardIo - kMemCardIoHalf;
    BufSet bufs(mem::port());
    auto *rows  = bufs.get<uint16_t>(static_cast<size_t>(kW) * (kStripRows + 2), MemKind::Psram);
    auto *rgb16 = bufs.get<uint16_t>(static_cast<size_t>(3) * kW, MemKind::Psram);
    auto *rgb8  = bufs.get<uint8_t>(static_cast<size_t>(3) * kW * 8, MemKind::Psram);
    auto *lut   = bufs.get<uint8_t>(3 * 65536, MemKind::Psram);  // R, G, B tables
    uint8_t *out = s.io + kMemCardIoHalf;
    const char *error = nullptr;
    OutFile of{jpgPath, nullptr};
    if (!bufs.ok())
        error = "lowmem";
    else if (!sd::job(outOpenJob, &of))
        error = "card";
    JpegSinkCtx ctx{of.f, 0};
    JpegWriter jw;
    if (!error)
    {
        stackWhiteBalLut(st, wb, lut);
        if (!jw.begin(kW, kH, kJpegQuality, out, kOut, jpegSink, &ctx))
            error = "card";
    }
    for (int y0 = 0; !error && y0 < kH; y0 += kStripRows)
    {
        if (stackCancelled())
        {
            error = "stopped";
            break;
        }
        const int n  = kH - y0 < kStripRows ? kH - y0 : kStripRows;
        const int r0 = y0 > 0 ? y0 - 1 : 0, r1 = y0 + n < kH ? y0 + n + 1 : kH;  // rows [r0, r1) in `rows`
        DarkReadJob rj{fitsPath, r0, r1 - r0, rows, s.io, kMemCardIoHalf};  // float FITS -> ADU * 256
        if (!sd::job(darkReadJob, &rj))
        {
            error = "read";
            break;
        }
        for (int y = y0; y < y0 + n && !error; ++y)
        {
            const int yu = y > 0 ? y - 1 : y + 1, yd = y < kH - 1 ? y + 1 : y - 1;
            stackDebayerRow(rows + static_cast<size_t>(yu - r0) * kW, rows + static_cast<size_t>(y - r0) * kW,
                            rows + static_cast<size_t>(yd - r0) * kW, kW, y, rgb16);
            uint8_t *dst = rgb8 + static_cast<size_t>(y % 8) * 3 * kW;
            for (int i = 0; i < 3 * kW; i += 3)
            {
                dst[i]     = lut[rgb16[i]];
                dst[i + 1] = lut[65536 + rgb16[i + 1]];
                dst[i + 2] = lut[2 * 65536 + rgb16[i + 2]];
            }
            if (y % 8 == 7 && !jw.addRows(rgb8, static_cast<size_t>(3) * kW, 8))
                error = "card";
        }
    }
    if (!error && !jw.end())
        error = "card";
    if (of.f && !sd::job(outCloseJob, of.f) && !error)
        error = "card";
    bytes = ctx.bytes;
    return error;
}

void stack(StackJob job)
{
    Stacker s{};
    s.job = job;
    runPath("/sd/", nights::RunFile::Text, job.dir, job.id, 0, s.logPath, sizeof(s.logPath));
    if (job.info == nullptr)
    {
        // A re-stack appends its own block (dark=/master=, frames_kept, frames_dropped, stack=) after the first one: a
        // key=value reader takes the last value of a key. The block starts with restack=<UTC> (the Link's clock, else
        // "none").
        char line[48], iso[24];
        const int64_t ms = sntp::utcMs();
        std::snprintf(line, sizeof(line), "restack=%s\n",
                      ms > 0 && nights::isoOf(static_cast<uint32_t>(ms / 1000), iso, sizeof(iso)) ? iso : "none");
        appendText(s.logPath, line);
    }
    const uint32_t t0 = millis();
    uint32_t readMs = 0, readBytes = 0, writeMs = 0;
    // Every buffer of the stack is the set's (freed on every path out); the session's card buffer and frame list come
    // with the job (bench check: DMA largest in `heap stack end` against the session's `heap session start`).
    BufSet bufs(mem::port());
    bufs.adopt(job.io);
    bufs.adopt(job.info);
    s.io        = job.io ? job.io : bufs.get<uint8_t>(kMemCardIo, MemKind::Dma);
    auto *sum   = bufs.get<float>(static_cast<size_t>(kStripRows) * kW, MemKind::Psram);
    auto *cnt   = bufs.get<uint16_t>(static_cast<size_t>(kStripRows) * kW, MemKind::Psram);
    auto *strip = bufs.get<uint8_t>(static_cast<size_t>(kStripRows) * kW, MemKind::Psram);
    auto *prev  = bufs.get<uint16_t>(static_cast<size_t>(3) * kBinW * kBinH, MemKind::Psram);
    auto *cropA = bufs.get<float>(kCrop * kCrop, MemKind::PsramZero);  // odd frames
    auto *cropB = bufs.get<float>(kCrop * kCrop, MemKind::PsramZero);  // even
    auto *crop1 = bufs.get<uint8_t>(kCrop * kCrop * 2, MemKind::PsramZero);  // frames 1 and 2
    const char *error = nullptr;
    static char memLine[200];  // stack task only (off its 8 KB stack)
    mem::log("stack buffers taken", memLine, sizeof(memLine));
    appendText(s.logPath, memLine);
    if (!bufs.ok())
        error = "lowmem";
    if (!error && s.job.info == nullptr)
    {
        auto *bin = bufs.get<uint16_t>(static_cast<size_t>(kBinW) * kBinH, MemKind::Psram);
        if (!bin || !prepareFromFiles(s, bufs, strip, bin))
            error = !bufs.ok() ? "lowmem" : stackCancelled() ? "stopped" : "frames";
        bufs.drop(bin);
        if (!error)
            logf(s, "re-stack: %d frames found, alignment from the files\n", s.job.frames);
    }
    const int N = s.job.frames;
    const bool isDark = s.job.req.dark;
    bool fitsStarted = false;
    char fitsPath[kRunPathMax], jpgPath[kRunPathMax], jpgRel[kRunFileMax], darkFile[40] = "", history[72] = "";
    FitsHeader fh{};  // kept: the header is written again at the end with the white balance HISTORY card
    char fhDate[24];
    static char hdr[kFitsBlock];
    size_t hn = 0;
    runPath("/sd/", nights::RunFile::StackFits, job.dir, job.id, 0, fitsPath, sizeof(fitsPath));
    // Master darks: a dark session's stack is the master dark for its exposure and gain (no alignment: the sensor's
    // own pixels); a light stack subtracts the matching one, per frame at the sensor pixel, before the shift.
    uint16_t *darkBuf = nullptr;
    int dyMin = 0, dyMax = 0;
    char darkPath[96] = "";
    if (!error && !darkName(s.job.exposure, s.job.gain, darkFile, sizeof(darkFile)))
        darkFile[0] = '\0';
    if (!error && darkFile[0])
        std::snprintf(darkPath, sizeof(darkPath), "/sd/OAFE/DARKS/%s", darkFile);
    if (!error && isDark)
    {
        for (int k = 0; k < N; ++k)
            s.job.info[k] = FrameInfo{0, 0, s.job.info[k].stars, false};
        if (!darkPath[0] || !sd::job(darkDirJob, nullptr))
            error = "card";
        else
        {
            std::snprintf(fitsPath, sizeof(fitsPath), "%s", darkPath);
            logf(s, "dark session: no alignment; the stack is the master dark OAFE/DARKS/%s\n", darkFile);
        }
    }
    else if (!error && darkPath[0])
    {
        static char dhdr[kFitsBlock];
        ReadJob r{darkPath, 0, 0, nullptr, s.io, dhdr};
        long size = 0;
        const bool there = fileSize(darkPath, size);
        if (job.info)  // the session's own stack (never a re-stack): the dark advice reads it (haveMaster's rule)
        {
            portENTER_CRITICAL(&lock);
            curMasterThere = there;
            portEXIT_CRITICAL(&lock);
        }
        if (!there)
            logf(s, "dark: none (no OAFE/DARKS/%s), not subtracted\n", darkFile);
        else if (size < static_cast<long>(kFitsBlock + static_cast<size_t>(kW) * kH * 4) || !sd::job(readJob, &r) ||
                 !darkMatches(dhdr, sizeof(dhdr), s.job.exposure, s.job.gain, kW, kH))
            logf(s, "dark: OAFE/DARKS/%s does not match this session (size, exposure, gain or type), not subtracted\n",
                 darkFile);
        else
        {
            for (int k = 0; k < N; ++k)
            {
                dyMin = s.job.info[k].dy < dyMin ? s.job.info[k].dy : dyMin;
                dyMax = s.job.info[k].dy > dyMax ? s.job.info[k].dy : dyMax;
            }
            if (dyMax - dyMin > kStripRows)
                logf(s, "dark: frames drift %d rows, more than %d: OAFE/DARKS/%s not subtracted\n", dyMax - dyMin,
                     kStripRows, darkFile);
            else
            {
                darkBuf = bufs.maybe<uint16_t>(static_cast<size_t>(kW) * (kStripRows + dyMax - dyMin), MemKind::Psram);
                if (!darkBuf)
                    logf(s, "dark: no memory for OAFE/DARKS/%s, not subtracted\n", darkFile);
                else
                {
                    std::snprintf(history, sizeof(history), "dark subtracted: OAFE/DARKS/%s", darkFile);
                    logf(s, "dark: subtracting OAFE/DARKS/%s at each frame's sensor pixels\n", darkFile);
                }
            }
        }
    }
    runPath("/sd/", nights::RunFile::StackJpg, job.dir, job.id, 0, jpgPath, sizeof(jpgPath));
    runPath("", nights::RunFile::StackJpg, job.dir, job.id, 0, jpgRel, sizeof(jpgRel));
    if (!error)
    {
        int aligned = 0, stars0 = s.job.info[0].stars;
        for (int k = 0; k < N; ++k)
            aligned += s.job.info[k].aligned;
        if (stars0 < 3)
            logf(s, "stack: %d frames; the first frame has %d star(s), fewer than 3: no alignment, zero offsets\n", N,
                 stars0);
        else
            logf(s, "stack: %d frames, %d aligned to frame 1, the rest at zero offset\n", N, aligned);
        for (int k = 0; k < N; ++k)
            if (!s.job.info[k].aligned && stars0 >= 3 && k > 0)
                logf(s, "frame %04d: not aligned (%u stars), zero offset\n", k + 1, s.job.info[k].stars);
        // Header, then strips.
        fh = FitsHeader{-32, kW, kH, s.job.exposure, s.job.gain, nullptr, s.job.req.target, kBayer,
                        isDark ? "DARK" : "LIGHT", N, nullptr, software(), history[0] ? history : nullptr,
                        s.job.optics.focalLen > 0 && !isDark ? &s.job.optics : nullptr};
        if (s.job.req.time[0] && fitsDate(s.job.req.time, fhDate, sizeof(fhDate)))
            fh.dateObs = fhDate;
        hn = fitsHeader(fh, hdr, sizeof(hdr));
        WriteJob w{fitsPath, "wb", reinterpret_cast<const uint8_t *>(hdr), hn, s.io, kIoRows * kRowBytes};
        fitsStarted = hn > 0;  // from here a failure leaves a cut file (an earlier stack of this id is overwritten)
        if (hn == 0 || !sd::job(writeJob, &w))
            error = "card";
    }
    const int cx = (kW - kCrop) / 2 & ~1, cy = (kH - kCrop) / 2 & ~1;
    const int halves = N - N % 2;  // odd/even halves of equal size
    double total     = 0;          // the stack's mean level (session.txt; after a dark it sits near 0)
    for (int y0 = 0; !error && y0 < kH; y0 += kStripRows)
    {
        const int n = kH - y0 < kStripRows ? kH - y0 : kStripRows;
        std::memset(sum, 0, sizeof(float) * n * kW);
        std::memset(cnt, 0, sizeof(uint16_t) * n * kW);
        // The master dark rows every frame of this strip needs (frame rows y0 + dyMin .. y0 + n + dyMax).
        const int d0 = y0 + dyMin < 0 ? 0 : y0 + dyMin;
        const int d1 = y0 + n + dyMax > kH ? kH : y0 + n + dyMax;
        if (darkBuf)
        {
            DarkReadJob dr{darkPath, d0, d1 - d0, darkBuf, s.io, kIoRows * kRowBytes};
            const uint32_t r0 = millis();
            if (!sd::job(darkReadJob, &dr))
                error = "dark";
            readMs += millis() - r0;
            readBytes += static_cast<uint32_t>(d1 - d0) * kW * 4;
        }
        for (int k = 0; !error && k < N; ++k)
        {
            if (stackCancelled())
            {
                error = "stopped";
                break;
            }
            const FrameInfo &fi = s.job.info[k];
            // Reference rows r in [y0, y0+n) whose frame row r + dy exists.
            int ra = 0, rb = 0;
            if (!stackRowRange(y0, n, fi.dy, kH, ra, rb))
                continue;
            const uint32_t r0 = millis();
            const bool got    = readRows(s, k + 1, ra + fi.dy, rb - ra, strip);
            readMs += millis() - r0;
            readBytes += static_cast<uint32_t>(rb - ra) * kRowBytes;
            if (!got)
            {
                error = "read";
                break;
            }
            for (int r = ra; r < rb; ++r)
            {
                const uint8_t *row = strip + static_cast<size_t>(r - ra) * kW;
                if (darkBuf)
                    stackAddRowDark(row, darkBuf + static_cast<size_t>(r + fi.dy - d0) * kW, kW, fi.dx,
                                    sum + static_cast<size_t>(r - y0) * kW, cnt + static_cast<size_t>(r - y0) * kW);
                else
                    stackAddRow(row, kW, fi.dx, sum + static_cast<size_t>(r - y0) * kW,
                                cnt + static_cast<size_t>(r - y0) * kW);
                if (r >= cy && r < cy + kCrop && cx + fi.dx >= 0 && cx + kCrop + fi.dx <= kW)
                {
                    const uint8_t *c = row + cx + fi.dx;
                    float *dst       = (k % 2 ? cropA : cropB) + (r - cy) * kCrop;
                    if (k < halves)
                        for (int x = 0; x < kCrop; ++x)
                            dst[x] += c[x];
                    if (k < 2)
                        std::memcpy(crop1 + k * kCrop * kCrop + (r - cy) * kCrop, c, kCrop);
                }
            }
        }
        if (error)
            break;
        for (int i = 0; i < n * kW; ++i)
        {
            sum[i] = cnt[i] ? sum[i] / cnt[i] : 0;  // the mean, ADU
            total += sum[i];
        }
        for (int g = 0; g < n / kStackBin; ++g)
            stackPreviewRow(sum + static_cast<size_t>(g) * kStackBin * kW, kW, kW,
                            prev + static_cast<size_t>(y0 / kStackBin + g) * kBinW * 3);
        // Normalised to 0..1, big-endian (in `strip`, free now: 16 rows at a time), appended through `io`.
        for (int i = 0; i < n * kW; ++i)
            sum[i] /= 255.0f;
        constexpr int kOutRows = kStripRows * 1 / 4 / 2;  // 16 rows * kW * 4 bytes fit in `strip`
        for (int r = 0; r < n && !error; r += kOutRows)
        {
            const int rows = n - r < kOutRows ? n - r : kOutRows;
            fitsRowF32(sum + static_cast<size_t>(r) * kW, static_cast<size_t>(rows) * kW, strip);
            WriteJob w{fitsPath, "ab", strip, static_cast<size_t>(rows) * kW * 4, s.io, kIoRows * kRowBytes};
            const uint32_t w0 = millis();
            const bool put    = sd::job(writeJob, &w);
            writeMs += millis() - w0;
            if (!put)
                error = "card";
        }
        portENTER_CRITICAL(&lock);
        curStacked = N * (y0 + n) / kH;
        portEXIT_CRITICAL(&lock);
    }
    bool fitsWhole = false;
    if (!error)
    {
        static const uint8_t zeros[kFitsBlock] = {};
        WriteJob w{fitsPath, "ab", zeros, fitsPadding(static_cast<size_t>(kW) * kH * 4), s.io, kIoRows * kRowBytes};
        fitsWhole = sd::job(writeJob, &w);
        if (!fitsWhole)
            error = "card";
    }
    // Noise check on the centre crop: single-frame temporal noise from frames 1 - 2, half-stack noise from the mean of
    // the odd frames minus the mean of the even ones (each N/2 frames).
    if (!error && N >= 2)
    {
        double d1 = 0, q1 = 0, dh = 0, qh = 0;
        const double half = halves / 2.0;
        for (int i = 0; i < kCrop * kCrop; ++i)
        {
            const double a = static_cast<double>(crop1[i]) - crop1[kCrop * kCrop + i];
            d1 += a;
            q1 += a * a;
            const double b = cropA[i] / half - cropB[i] / half;
            dh += b;
            qh += b * b;
        }
        const double m  = kCrop * kCrop;
        const double s1 = std::sqrt(std::fmax(0.0, q1 / m - (d1 / m) * (d1 / m))) / std::sqrt(2.0);
        const double sh = std::sqrt(std::fmax(0.0, qh / m - (dh / m) * (dh / m))) / std::sqrt(2.0);
        logf(s,
             "noise (centre %dx%d, ADU): one frame %.3f, mean of %d frames %.3f, ratio %.2f (sqrt(%d) = %.2f); "
             "full stack of %d expected %.3f\n",
             kCrop, kCrop, s1, halves / 2, sh, sh > 0 ? s1 / sh : 0.0, halves / 2, std::sqrt(half), N,
             s1 / std::sqrt(static_cast<double>(N)));
    }
    for (void *p : {static_cast<void *>(sum), static_cast<void *>(cnt), static_cast<void *>(strip),
                    static_cast<void *>(cropA), static_cast<void *>(cropB), static_cast<void *>(crop1),
                    static_cast<void *>(darkBuf)})
        bufs.drop(p);  // PSRAM for the colour JPEG
    sum = nullptr;
    // The colour JPEG at full size: the stretch of the binned preview, the stack read back strip by strip from its FITS,
    // bilinear demosaic, encoded eight rows at a time (core/Jpeg).
    if (!error)
    {
        // White balance for the JPEG only (the FITS data keeps the sensor's colours): grey world on the binned
        // preview above each channel's black, clipped blocks left out, or the manual gains of the optics settings.
        const size_t np = static_cast<size_t>(kBinW) * kBinH;
        float wbR = 0, wbB = 0;
        optics::whiteBalance(wbR, wbB);
        WhiteBal wb = kWhiteBalNone;
        if (!isDark)
            wb = stackWhiteBalance(prev, np, kWbClip, wbR, wbB);
        const bool manual = !isDark && wbR > 0 && wbB > 0;
        char wbText[100];
        if (isDark)
            std::snprintf(wbText, sizeof(wbText), "JPEG white balance: none (dark)");
        else if (!manual && !wb.fromStack)
            std::snprintf(wbText, sizeof(wbText), "JPEG white balance: none (too little signal above black)");
        else
            std::snprintf(wbText, sizeof(wbText), "JPEG white balance R %.3f B %.3f (%s), black %.1f/%.1f/%.1f",
                          wb.gain[0], wb.gain[2], manual ? "manual" : "grey world", wb.black[0] / 256,
                          wb.black[1] / 256, wb.black[2] / 256);  // fits one 72-char HISTORY card
        logf(s, "%s; the FITS data is unchanged\n", wbText);
        stackApplyWhiteBal(prev, np, wb);
        // The FITS header again, same size, with the white balance as a second HISTORY card (written in place).
        if (!isDark)
        {
            char hist2[sizeof(history) + sizeof(wbText) + 2];
            std::snprintf(hist2, sizeof(hist2), "%s%s%s", history, history[0] ? "\n" : "", wbText);
            fh.history = hist2;
            const size_t hn2 = fitsHeader(fh, hdr, sizeof(hdr));  // the first header's buffer, done with
            WriteJob w{fitsPath, "r+b", reinterpret_cast<const uint8_t *>(hdr), hn2, s.io, kIoRows * kRowBytes};
            if (hn2 != hn || !sd::job(writeJob, &w))
                logf(s, "FITS header: white balance HISTORY not written\n");
        }
        const Stretch st = stackStretchFor(prev, np);
        size_t jpgBytes  = 0;
        const uint32_t j0 = millis();
        error = colourJpeg(s, fitsPath, jpgPath, st, wb, jpgBytes);
        if (!error)
            logf(s, "colour JPEG %s: %dx%d, %u bytes, quality %d, bilinear demosaic, stretch black %.0f white %.0f "
                    "midtone %.3f, %lu s\n",
                 jpgRel, kW, kH, static_cast<unsigned>(jpgBytes), kJpegQuality, st.lo / 256, st.hi / 256, st.m,
                 static_cast<unsigned long>((millis() - j0) / 1000));
        else
            sd::job(removeJob, jpgPath);  // no cut JPEG
    }
    bufs.release();
    s.io = nullptr;
    mem::log("stack end", memLine, sizeof(memLine));
    appendText(s.logPath, memLine);
    if (error)
    {
        if (fitsStarted && !fitsWhole)
            sd::job(removeJob, fitsPath);  // a cut FITS whose header promises the whole image: never leave one behind
        const bool stopped = std::strcmp(error, "stopped") == 0;
        blog::printf("session %s: stack %s: %s\n", job.id, stopped ? "stopped" : "FAILED", error);
        char line[96];
        if (stopped)
            std::snprintf(line, sizeof(line), "stack stopped on request: no stack written\nstack=stopped\n");
        else
            std::snprintf(line, sizeof(line), "stack FAILED: %s\nstack=failed:%s\n", error, error);
        appendText(s.logPath, line);
        sd::refreshFreeSpace();
        setState(SessionState::Failed, error);
        return;
    }
    logf(s, "stack level: mean %.2f ADU%s\n", total / (static_cast<double>(kW) * kH),
         history[0] ? " (dark subtracted)" : "");
    logf(s, "stack done: %s and %s in %lu s (frame reads %lu MB in %lu s, stack writes %lu s)\n", jpgRel,
         fitsPath + 4, static_cast<unsigned long>((millis() - t0) / 1000), static_cast<unsigned long>(readBytes >> 20),
         static_cast<unsigned long>(readMs / 1000), static_cast<unsigned long>(writeMs / 1000));
    {
        // session.txt's end keys; a dark run's master gets its .txt beside it (shared by every night).
        char kv[kRunFileMax + 160];
        std::snprintf(kv, sizeof(kv), "%s=%s%s\nframes_kept=%d\nframes_dropped=0\nstack=done\n",
                      isDark ? "master" : "dark", isDark || history[0] ? "OAFE/DARKS/" : "none",
                      isDark || history[0] ? darkFile : "", N);
        appendText(s.logPath, kv);
        if (isDark)
        {
            char txtPath[kRunPathMax], start[24] = "none", exp[16] = "";
            std::snprintf(txtPath, sizeof(txtPath), "%.*s.txt", static_cast<int>(std::strlen(darkPath) - 5), darkPath);
            nights::isoOf(nights::utcOfCompact(s.job.req.time), start, sizeof(start));
            sessionExpText(s.job.exposure, exp, sizeof(exp));
            static char txt[kRunFileMax + 160];  // stack task only
            std::snprintf(txt, sizeof(txt), "exposure=%s\ngain=%d\nframes=%d\nrun=%s\nstart_utc=%s\nlink=%s\n", exp,
                          s.job.gain, N, s.job.dir, start, kBridgeVersion);
            TextJob tj{txtPath, txt, "w"};
            sd::job(textJob, &tj);
            darks::masterMade(s.job.exposure, s.job.gain);  // a dark run's pair, or any dark session: its preset mark
        }
    }
    sd::refreshFreeSpace();
    portENTER_CRITICAL(&lock);
    std::snprintf(curStack, sizeof(curStack), "%s", jpgRel);
    std::snprintf(curFits, sizeof(curFits), "%s", fitsPath + 4);
    curStacked = N;
    state      = SessionState::Done;
    curError   = nullptr;
    portEXIT_CRITICAL(&lock);
}

void stackRun(void *)
{
    for (;;)
    {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        portENTER_CRITICAL(&lock);
        const bool have = stackQueued;
        StackJob j      = stackJob;
        stackQueued     = false;
        portEXIT_CRITICAL(&lock);
        if (!have)
            continue;
        // A re-stack takes its own card buffer (a session's stack brings the session's): from the RAW DMA reserve when no
        // internal DMA block of its size is free, back once the stack has freed it (stack() returns on every path).
        const bool lent = j.io == nullptr && mem::reserveIfShort(kMemStackDmaNeed, DmaReserve::Stack);
        stack(j);
        if (lent)
            mem::reserveBack(DmaReserve::Stack);
    }
}

// The full-sensor FITS of the frame in hand to the shot the Frame loop's Save image reserved (hw/Sd writeShot).
struct ShotFits
{
    const char *hdr;
    size_t hn;
    const uint8_t *fb;
    uint8_t *io;
};
bool writeShotFits(FILE *f, void *ctx)
{
    const auto *s = static_cast<const ShotFits *>(ctx);
    return writeFits(f, s->hdr, s->hn, s->fb, s->io);
}

// Camera task: the Save image of the Frame loop, from the frame in hand (Photo rule: the full stored frame, 8-bit RAW
// as BITPIX 16). Its card buffer is taken for the write only.
void saveFrame(const uint8_t *fb, double exposure, int gain)
{
    // Its buffers for the write only: the card buffer (internal DMA, as a session's), the header and the optics (PSRAM).
    struct Head
    {
        Optics o;
        FitsOptics fo;
        char hdr[kFitsBlock];
    };
    BufSet bufs(mem::port());
    uint8_t *io = bufs.get<uint8_t>(kMemCardIo, MemKind::Dma);
    Head *h     = bufs.get<Head>(1, MemKind::PsramZero);
    size_t hn   = 0;
    if (io && h)
    {
        optics::get(h->o);
        opticsFits(h->o, h->fo);
        char date[24] = "", iso[24];
        const int64_t ms   = sntp::utcMs();
        const bool hasDate = ms / 1000 >= nights::kClockFrom && nights::isoOf(static_cast<uint32_t>(ms / 1000), iso, sizeof(iso));
        if (hasDate)
            std::snprintf(date, sizeof(date), "%.19s", iso);  // "2026-12-05T21:30:12" (no Z)
        FitsHeader fh{16, kW, kH, exposure, gain, hasDate ? date : nullptr, nullptr, kBayer, "LIGHT", 0, nullptr,
                      software(), nullptr, &h->fo};
        hn = fitsHeader(fh, h->hdr, sizeof(h->hdr));
    }
    if (hn == 0)
    {
        sd::abortCapture();
        blog::printf("frame: save image failed (%s)\n", io && h ? "header" : "lowmem");
        return;
    }
    char e[16], g[8];
    std::snprintf(e, sizeof(e), "%.3f", exposure);
    std::snprintf(g, sizeof(g), "%d", gain);
    ShotFits sf{h->hdr, hn, fb, io};
    sd::writeShot(writeShotFits, &sf, e, g);
}

// The autoguider's exposure loop (a session job with `loop`): RAW frames as a session takes them, nothing saved, each
// frame's star-field offset to the loop's reference (its first frame, again after every guider epoch change) to the
// guider. Ends when the guider no longer wants it, on POST /api/cam/session {"stop":true} or without frames.
// With `frame` it is the Frame loop (hw/Frame): it goes on while the Frame loop is asked for (its exposure and gain may
// change: the sensor is set up again), each frame also becomes the preview, its stars the plate solver's (Centre on
// target), a Save image writes the frame in hand; the guider takes its frames when it guides from a loop (Keep centred,
// the finder).
void guideLoop(const Job &job, void (*idle)())
{
    const bool fm   = job.frame;
    double curExp   = job.req.exp;
    int curGain     = job.req.gain;
    SessionTiming t = sessionTiming(curExp);
    uint32_t frameMs = static_cast<uint32_t>(t.frame * 1000);
    const char *error = nullptr;
    mem::log(fm ? "frame loop start" : "guide loop start");
    esp_camera_deinit();  // the live view setup; the camera task re-inits it after this returns
    if (initRaw() != ESP_OK)
    {
        mem::log("guide loop RAW init failed");
        error = "lowmem";
    }
    char regs[400] = "";
    if (!error)
        setupRaw(t, sessionGainReg(curGain), regs, sizeof(regs));
    BufSet bufs(mem::port());
    auto *bin = error ? nullptr : bufs.get<uint16_t>(static_cast<size_t>(kBinW) * kBinH, MemKind::Psram);
    if (!error && !bin)
        error = "lowmem";
    if (!error && fm && !frame::open())
        error = "lowmem";
    blog::printf("%s loop: %.4f s exposures (frame %.3f s), gain x%d%s%s\n", fm ? "frame" : "guide", t.exposure, t.frame,
                  curGain, error ? ": " : "", error ? error : "");
    uint32_t lastReturn = millis();
    const auto dropTwo = [&]() {  // the frames that may predate the setup
        for (int i = 0; !error && i < 2; ++i)
        {
            camera_fb_t *fb = nextFrame(millis() + 3 * frameMs + 10000, idle, true);
            if (!fb)
            {
                error = stopRequested() ? nullptr : "frame";
                break;
            }
            esp_camera_fb_return(fb);
            lastReturn = millis();
        }
    };
    dropTwo();
    static Star ref[kMaxStars];
    static Star stars[kMaxStars];
    int nRef       = 0;
    uint32_t epoch = 0;
    bool haveRef   = false;
    while (!error && !stopRequested() && (fm ? frame::keepGoing() : guide::loopContinue()))
    {
        if (fm)
        {
            double e = curExp;
            int g    = curGain;
            frame::setup(e, g);
            if (e != curExp || g != curGain)  // the page's new exposure or gain: the sensor is set up again
            {
                curExp  = e;
                curGain = g;
                t       = sessionTiming(curExp);
                frameMs = static_cast<uint32_t>(t.frame * 1000);
                setupRaw(t, sessionGainReg(curGain), regs, sizeof(regs));
                blog::printf("frame loop: %.4f s exposures, gain x%d\n", t.exposure, curGain);
                dropTwo();
                haveRef = false;
                continue;
            }
        }
        if (guide::nudgeHold(idle, stopRequested, frameMs, nullptr, 0))  // a polar nudge went between two frames
        {
            if (camera_fb_t *old = nextFrame(millis() + 3 * frameMs + 10000, idle, true))  // exposed during the move
                esp_camera_fb_return(old);
            lastReturn = millis();
            continue;
        }
        camera_fb_t *fb = nextFrame(millis() + 3 * frameMs + 10000, idle, true);
        if (!fb)
        {
            if (!stopRequested())
                error = "frame";
            break;
        }
        const uint32_t endMs   = millis();
        const uint32_t startMs = lastReturn - frameMs;  // may be early: the freshness rules stay safe
        const int ns           = binnedStars(fb->buf, kFbW, bin, stars);
        if (fm)
        {
            portENTER_CRITICAL(&lock);  // the plate solver's stars (Centre on target), with when the frame began
            std::memcpy(lastStar, stars, sizeof(Star) * ns);
            lastStarCount = ns;
            lastStarMs    = endMs;
            lastStarStart = startMs;
            portEXIT_CRITICAL(&lock);
            if (frame::takeSave())
                saveFrame(fb->buf, t.exposure, curGain);  // the frame in hand: the next exposure waits for the write
        }
        esp_camera_fb_return(fb);
        GuideFrame f{false, 0, 0, 0, ns, startMs, endMs};
        lastReturn       = millis();
        const uint32_t e = guide::epoch();
        if (!haveRef || nRef == 0 || e != epoch)  // a new reference: none yet, an empty one, or a new run
        {
            std::memcpy(ref, stars, sizeof(Star) * ns);
            nRef      = ns;
            epoch     = e;
            haveRef   = true;
            f.ok      = ns > 0;
            f.matches = ns;
        }
        else
        {
            float fx = 0, fy = 0;
            f.ok = stackOffset(ref, nRef, stars, ns, 1.5f, fx, fy, f.matches);
            f.dx = fx * kStackBin;
            f.dy = fy * kStackBin;
        }
        guide::onFrame(f, GuideSource::Loop);
        if (fm)
            frame::preview(bin);  // while the next exposure runs
    }
    deinitRaw();
    bufs.release();
    mem::log(fm ? "frame loop end (RAW released)" : "guide loop end (RAW released)");
    portENTER_CRITICAL(&lock);
    const bool stopped = stopReq;
    stopReq            = false;
    stopStack          = true;
    capturing          = false;
    loopJob            = false;
    frameJobOn         = false;
    portEXIT_CRITICAL(&lock);
    if (error)
        blog::printf("%s loop ended: %s\n", fm ? "frame" : "guide", error);
    if (fm)
    {
        frame::close(error ? error : stopped ? "stopped" : nullptr);  // frees the previews once no GET reads them
        guide::frameEnded();
    }
    else
        guide::loopEnded(error ? error : stopped ? "stopped" : nullptr);
}

// A session or its stack is queued or running (not counting a dark run's hold).
bool working()
{
    return queued || capturing || stackQueued || state == SessionState::Stacking;  // under lock
}
}  // namespace

bool begin()
{
    return files::begin() &&
           xTaskCreatePinnedToCoreWithCaps(stackRun, "stack", kStackStack, nullptr, tskIDLE_PRIORITY + 1, &stackTask, 0,
                                           MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) == pdPASS;
}

bool active()
{
    portENTER_CRITICAL(&lock);
    const bool a = queued || capturing;
    portEXIT_CRITICAL(&lock);
    return a;
}

bool busy()
{
    portENTER_CRITICAL(&lock);
    const bool b = working() || hold;
    portEXIT_CRITICAL(&lock);
    return b;
}

bool imaging()
{
    portENTER_CRITICAL(&lock);
    const bool i = (queued || capturing) && !loopJob;
    portEXIT_CRITICAL(&lock);
    return i;
}

bool lightImaging()
{
    portENTER_CRITICAL(&lock);
    const bool i = (queued || capturing) && !loopJob && !curDark;
    portEXIT_CRITICAL(&lock);
    return i;
}

bool startLoop(double exp, int gain, bool frame)
{
    Job j{};
    j.loop     = true;
    j.frame    = frame;
    j.req.exp  = exp;
    j.req.gain = gain;
    std::snprintf(j.id, sizeof(j.id), "guide");
    portENTER_CRITICAL(&lock);
    const bool ok = !(working() || hold);
    if (ok)
    {
        pending   = j;
        queued    = true;
        loopJob   = true;
        frameJobOn = frame;
        stopReq   = false;
        stopStack = true;
    }
    portEXIT_CRITICAL(&lock);
    if (ok)
        cam::wake();
    return ok;
}

bool take(Job &job)
{
    portENTER_CRITICAL(&lock);
    const bool have = queued;
    if (have)
    {
        job       = pending;
        queued    = false;
        capturing = true;
    }
    portEXIT_CRITICAL(&lock);
    return have;
}

bool refuseQueued(const char *error)
{
    portENTER_CRITICAL(&lock);
    const bool have = queued;
    const bool loop = loopJob;
    const bool fr   = frameJobOn;
    if (have)
    {
        queued  = false;
        loopJob = false;
        frameJobOn = false;
        stopReq = false;
        if (!loop)
        {
            state    = SessionState::Failed;
            curError = error;
        }
    }
    portEXIT_CRITICAL(&lock);
    if (have)
    {
        blog::printf("session: queued run refused: %s\n", error);
        if (loop && fr)
        {
            frame::close(error);
            guide::frameEnded();
        }
        else if (loop)
            guide::loopEnded(error);
    }
    return have;
}

void capture(const Job &taken, void (*idle)())
{
    if (taken.loop)
        return guideLoop(taken, idle);
    // Auto (core/Session sessionAutoLock): settle and one probe frame at kAutoProbeExp first, then the exposure is set
    // once in this copy and every frame, FITS header, session.txt line and the stack read it from here; the run's id and
    // folder are named only then (start() left them empty).
    static Job job;  // camera task only
    job                 = taken;
    SessionStart &q     = job.req;
    const bool metered  = q.mode == SessionMode::Auto;
    SessionTiming t     = sessionTiming(metered ? kAutoProbeExp : q.exp);
    const int gainReg   = sessionGainReg(q.gain);
    const uint32_t started = millis();
    char dir[kRunPathMax], logPath[kRunPathMax];
    auto paths = [&]() {
        std::snprintf(dir, sizeof(dir), "/sd/%s", job.dir);
        runPath("/sd/", nights::RunFile::Text, job.dir, job.id, 0, logPath, sizeof(logPath));
    };
    paths();
    const uint32_t startUtc = nights::utcOfCompact(q.time);  // 0 = no clock (NODATE)
    if (metered)
        blog::printf("session (auto): %d frames at gain x%d; probe %.4f s after the %lu s settle\n", q.count, q.gain,
                      t.exposure, static_cast<unsigned long>(cfg::kSessionSettleMs / 1000));
    else
        blog::printf("session %s: %d x %.4f s (lines %d, HTS %d, VTS %d, frame %.3f s), gain x%d\n", job.id, q.count,
                      t.exposure, t.lines, t.hts, t.vts, t.frame, q.gain);
    const char *error = nullptr;
    int done          = 0;
    static char memStart[200], memRaw[200];  // camera task only (off its stack: esp_camera_init runs below)
    memRaw[0]          = '\0';
    bool headerWritten = false;  // session.txt exists
    mem::log("session start", memStart, sizeof(memStart));  // the live view still up
    DirsJob dj{dir};
    if (!metered && !sd::job(dirsJob, &dj))
        error = "card";
    esp_camera_deinit();  // the live view setup; the camera task re-inits it after this returns
    if (!error)
    {
        const esp_err_t e = initRaw();
        if (e != ESP_OK)
        {
            // The driver needs one PSRAM block for the frame (kMemRawFrame) and one internal DMA block (kMemRawDma).
            blog::printf("session %s: RAW init %s (needs a %lu PSRAM block and a %lu internal DMA block)\n", job.id,
                         esp_err_to_name(e), static_cast<unsigned long>(kMemRawFrame),
                         static_cast<unsigned long>(kMemRawDma));
            mem::log("RAW init failed");
            error = "lowmem";
        }
    }
    char regs[400] = "";
    if (!error)
        setupRaw(t, gainReg, regs, sizeof(regs));
    // Session buffers after the frame buffer, so they never split the 4.9 MB block it needs. All of them are the set's;
    // the card buffer and the frame list go on to the stack.
    BufSet bufs(mem::port());
    uint8_t *io     = nullptr;
    uint16_t *bin   = nullptr;
    FrameInfo *info = nullptr;
    char *text      = nullptr;
    if (!error)
    {
        io   = bufs.get<uint8_t>(kMemCardIo, MemKind::Dma);
        bin  = bufs.get<uint16_t>(static_cast<size_t>(kBinW) * kBinH, MemKind::Psram);
        info = bufs.get<FrameInfo>(q.count, MemKind::PsramZero);
        text = bufs.get<char>(kTextCap, MemKind::Psram);
        mem::log("session RAW and buffers", memRaw, sizeof(memRaw));
        if (!bufs.ok())
            error = "lowmem";
    }
    // The optics at the start (the phone may switch the eyepiece during a session): FITS cards and session.txt.
    static FitsOptics fo;      // camera task only
    static char optLine[224];
    {
        static Optics o;  // camera task only (~560 bytes, off its stack)
        optics::get(o);
        opticsFits(o, fo);
        opticsText(o, optLine, sizeof(optLine));
    }
    // Two frames out first: the one left in the buffer from before the setup, and one that may straddle it; then more
    // until cfg::kSessionSettleMs after the setup (the level above black falls after the setup).
    uint32_t frameMs = static_cast<uint32_t>(t.frame * 1000);
    // The next frame's exposure began after the last buffer return minus a frame period (one buffer, grabbed when
    // empty): an early estimate, which keeps the guider's settle rule safe.
    uint32_t lastReturn = millis();
    auto settle = [&]() {
        for (int i = 0; !error && (i < 2 || millis() - started < cfg::kSessionSettleMs) && !stopRequested(); ++i)
        {
            camera_fb_t *fb = nextFrame(millis() + 3 * frameMs + 10000, idle, true);
            if (!fb)
            {
                error = stopRequested() ? nullptr : "frame";
                break;
            }
            if (i < 3)  // no write in between: the frame period
                blog::printf("session %s: settle frame %d at %lu ms\n", metered && !job.id[0] ? "(auto)" : job.id,
                             i + 1, static_cast<unsigned long>(millis() - started));
            esp_camera_fb_return(fb);
            lastReturn = millis();
        }
    };
    int probeMedian = -1;
    if (metered && !error)
    {
        // The probe: the first frame after the settle, measured and handed straight back. It never reaches the stars,
        // the guider (guide::onFrame), the stack's reference or the card.
        settle();
        camera_fb_t *fb = error || stopRequested() ? nullptr : nextFrame(millis() + 3 * frameMs + 10000, idle, true);
        if (fb)
        {
            probeMedian = frameStats(fb->buf).median;
            esp_camera_fb_return(fb);
            lastReturn = millis();
            sessionAutoLock(q, kAutoProbeExp, probeMedian);
            t       = sessionTiming(q.exp);
            frameMs = static_cast<uint32_t>(t.frame * 1000);
            setupRaw(t, gainReg, regs, sizeof(regs));
            char locked[16] = "?";
            sessionExpText(q.exp, locked, sizeof(locked));
            blog::printf("session (auto): probe %.4f s median %d ADU -> %s s locked\n", kAutoProbeExp, probeMedian,
                          locked);
            if (!sessionId(q, job.seq, job.id, sizeof(job.id)) || !sessionDir(q, job.seq, job.dir, sizeof(job.dir)))
                error = "full";
            else
            {
                paths();
                if (!sd::job(dirsJob, &dj))
                    error = "card";
                portENTER_CRITICAL(&lock);
                std::memcpy(curId, job.id, sizeof(curId));
                std::memcpy(curDir, job.dir, sizeof(curDir));
                curExp = q.exp;  // the page shows it from here on
                state  = SessionState::Exposing;
                portEXIT_CRITICAL(&lock);
            }
        }
        else if (!error && !stopRequested())
            error = "frame";
    }
    if (!error && q.exp > 0)  // Auto: only once locked (named, its folder made); a stop while metering leaves nothing
    {
        // What is known at the start as key=value lines first (core/Session sessionLogHead), the run's log after.
        char startIso[24] = "", ra[push::kMntPos + 1] = "", dec[push::kMntPos + 1] = "";
        nights::isoOf(startUtc, startIso, sizeof(startIso));
        const netview::Mount m = netview::readMount();  // the Link's last :GR#/:GD# (only while a page shows the mount)
        if (m.xuMs && millis() - m.xuMs < 10000 && m.ra[0] && m.dec[0])
        {
            std::snprintf(ra, sizeof(ra), "%.*s", static_cast<int>(std::strcspn(m.ra, "#")), m.ra);
            std::snprintf(dec, sizeof(dec), "%.*s", static_cast<int>(std::strcspn(m.dec, "#")), m.dec);
        }
        SessionLog kv{&q, t.exposure, startIso[0] ? startIso : nullptr, ra[0] ? ra : nullptr,
                      dec[0] ? dec : nullptr, optLine, kBridgeVersion};
        kv.probeExp    = kAutoProbeExp;
        kv.probeMedian = probeMedian;
        if (!sessionLogHead(kv, text, kTextCap))
            text[0] = '\0';
        const size_t head = std::strlen(text);
        char exp[16];
        sessionExpText(q.exp, exp, sizeof(exp));
        std::snprintf(text + head, kTextCap - head,
                      "OAFE imaging session %s\n"
                      "OAFE Link %s, OV5640 RAW8 %s (SNR RAW: no lens, colour or defect correction)\n"
                      "target: %s\nstart time (UTC; the phone's, else the Link's clock): %s\n"
                      "exposure: %s s %s, %.6f s set (%d lines x HTS %d at 10 MHz), frame period %.4f s\n"
                      "frames: %d, gain: x%d (0x350A/B = 0x%03X), black level calibration off (raw black about 67 ADU)\n"
                      "frame: sensor window 2560x1920 at (32,16), files 2556x1920 (last 3 columns invalid); the bus "
                      "carries 8 of the sensor's 10 bits; full 2592x1944 does not fit the driver's 2560x1920 buffer\n"
                      "registers: %s\n"
                      "%s%s%s"
                      "per frame: t = ms after start; mean/median/sd/min/max/zero/sat (>=250)/hot (>= median + 20) in ADU over the "
                      "frame (mean = the frame's level: scene light plus black and sensor glow); stars on the binned frame; dx/dy = shift to frame 1\n",
                      job.id, kBridgeVersion, kBayer, q.target[0] ? q.target : "(none)",
                      q.time[0] ? q.time : "(none: NODATE, folder numbered)", exp,
                      metered ? "locked by the Auto probe" : "requested", t.exposure, t.lines, t.hts, t.frame, q.count,
                      q.gain, gainReg, regs, optLine, memStart, memRaw);
        TextJob tj{logPath, text, "w"};
        headerWritten = sd::job(textJob, &tj);
        if (!headerWritten)
            error = "card";
    }
    // Auto: the settle is long past, so this drops only the two frames around the new exposure.
    // ponytail: two frames, as after any setup (up to 100 s at 50 s); not benched whether the level also needs a fresh
    // settle after an exposure change (then settle again here, or meter at the session's first rung).
    settle();
    static Star ref[kMaxStars];
    static Star stars[kMaxStars];
    int nRef = 0;
    static char hdr[kFitsBlock];
    for (int k = 1; !error && k <= q.count && !stopRequested(); ++k)
    {
        setState(SessionState::Exposing);
        // A polar nudge goes between frames only: no light frame sees the ALT/AZ move.
        char nudgeLine[200];
        if (guide::nudgeHold(idle, stopRequested, frameMs, nudgeLine, sizeof(nudgeLine)))
        {
            if (camera_fb_t *old = nextFrame(millis() + 3 * frameMs + 10000, idle, true))  // exposed during the move
                esp_camera_fb_return(old);
            lastReturn = millis();
            if (nudgeLine[0])  // empty when a session stop ended the wait before the nudge did
                appendText(logPath, nudgeLine);
            if (stopRequested())
                break;  // the motors may still move: frame k would show it
        }
        camera_fb_t *fb = nextFrame(millis() + 3 * frameMs + 10000, idle, true);
        if (!fb)
        {
            if (!stopRequested())
                error = "frame";
            break;
        }
        const uint32_t endMs = millis();
        const uint32_t tMs   = endMs - started;
        const int ns         = binnedStars(fb->buf, kFbW, bin, stars);
        portENTER_CRITICAL(&lock);
        std::memcpy(lastStar, stars, sizeof(Star) * ns);
        lastStarCount = ns;
        lastStarMs    = millis();
        lastStarStart = 0;  // a session's frame: never a Centre's fresh frame
        portEXIT_CRITICAL(&lock);
        FrameInfo &fi        = info[k - 1];
        GuideFrame gf{false, 0, 0, 0, ns, lastReturn - frameMs, endMs};
        if (k == 1)
        {
            std::memcpy(ref, stars, sizeof(Star) * ns);
            nRef       = ns;
            fi.stars   = static_cast<uint8_t>(ns);
            fi.aligned = ns >= 3;
            gf.ok      = ns > 0;
            gf.matches = ns;
        }
        else
        {
            float fx = 0, fy = 0;
            int m            = 0;
            const bool found = stackOffset(ref, nRef, stars, ns, 1.5f, fx, fy, m);
            alignFrom(found, fx, fy, m, nRef, ns, fi);
            gf = GuideFrame{found, fx * kStackBin, fy * kStackBin, m, ns, lastReturn - frameMs, endMs};
        }
        guide::onFrame(gf, GuideSource::Session);  // before the save: a correction runs while the card writes
        const Stats st = frameStats(fb->buf);
        portENTER_CRITICAL(&lock);
        curSat = 100.0f * static_cast<float>(st.sat) / (static_cast<float>(kW) * kH);  // the page warns over 1 %
        portEXIT_CRITICAL(&lock);
        setState(SessionState::Saving);
        char date[24];
        const bool hasDate = q.time[0] && sessionTimeAfter(q.time, tMs / 1000, date, sizeof(date));
        FitsHeader fh{16, kW, kH, t.exposure, q.gain, hasDate ? date : nullptr, q.target, kBayer,
                      q.dark ? "DARK" : "LIGHT", 0, nullptr, software(), nullptr, q.dark ? nullptr : &fo};
        const size_t hn = fitsHeader(fh, hdr, sizeof(hdr));
        char path[kRunPathMax], line[200];
        framePath(job.dir, job.id, "", k, path, sizeof(path));
        std::snprintf(line, sizeof(line),
                      "%04d t=%lu mean=%.2f median=%d sd=%.2f min=%d max=%d zero=%lu sat=%lu hot=%lu stars=%d dx=%d dy=%d%s\n",
                      k, static_cast<unsigned long>(tMs), st.mean, st.median, st.sd, st.min, st.max,
                      static_cast<unsigned long>(st.zero), static_cast<unsigned long>(st.sat),
                      static_cast<unsigned long>(st.hot), ns, fi.dx, fi.dy,
                      k == 1 ? " (reference)" : fi.aligned ? "" : " (not aligned: zero offset)");
        FrameJob fj{path, hdr, hn, fb->buf, io, line, logPath};
        const uint32_t w0 = millis();
        const bool ok     = hn > 0 && sd::job(frameJob, &fj);
        if (idle)
            idle();  // live view requests that came during the write
        esp_camera_fb_return(fb);
        lastReturn = millis();
        blog::printf("session %s: frame %d %s in %lu ms: %s", job.id, k, ok ? "saved" : "FAILED",
                      static_cast<unsigned long>(millis() - w0), line);
        if (!ok)
        {
            error = "card";
            break;
        }
        done = k;
        portENTER_CRITICAL(&lock);
        curDone = done;
        portEXIT_CRITICAL(&lock);
    }
    deinitRaw();
    guide::sessionEnded();
    portENTER_CRITICAL(&lock);
    const bool stopped = stopReq;
    const bool wantStack = stopStack;
    const char *why      = stopWhy;
    stopWhy   = nullptr;
    stopReq   = false;
    stopStack = true;
    portEXIT_CRITICAL(&lock);
    if (stopped && headerWritten)  // an Auto run stopped while metering has no folder
    {
        char line[96];
        std::snprintf(line, sizeof(line), "stopped on request after %d of %d frames\n", done, q.count);
        appendText(logPath, line);
    }
    if (headerWritten)
    {
        char endIso[24] = "", line[160];
        nights::isoOf(startUtc ? startUtc + (millis() - started) / 1000 : 0, endIso, sizeof(endIso));
        std::snprintf(line, sizeof(line), "frames_saved=%d\n%s%s%send_reason=%s\n", done, endIso[0] ? "end_utc=" : "",
                      endIso, endIso[0] ? "\n" : "", sessionEndReason(error, stopped ? (why ? why : "cancel") : nullptr));
        appendText(logPath, line);
    }
    if (error && done == 0)
        blog::printf("session %s: FAILED: %s\n", job.id[0] ? job.id : "(auto)", error);
    else if (error)
    {
        char line[96];
        std::snprintf(line, sizeof(line), "ended early: %s after %d frames\n", error, done);
        appendText(logPath, line);
    }
    sd::refreshFreeSpace();  // GET /api/sd showed the free space from before the frames
    // A dark session that ended early (an error, a stop) makes no master dark: a few frames would stand in for a good one
    // and the run would count the pair as made.
    const bool stackIt = done >= 1 && wantStack && !(q.dark && (error || stopped)) &&
                         !(error && std::strcmp(error, "card") == 0 && done == 0);
    StackJob sj{};
    // The card buffer and the frame list move on to the stack (no free and malloc in between). Bench check: the DMA
    // largest in `heap live view back after the session` and `heap stack end` (the live view's re-init lands beside
    // the held card buffer); if it splits the RAW block, free io here before the live view comes back instead.
    if (stackIt)
    {
        sj.io   = bufs.take(io);
        sj.info = bufs.take(info);
    }
    bufs.release();  // the rest before the stack starts
    {
        char line[200];
        mem::log("session end (RAW released)", line, sizeof(line));
        if (headerWritten)
            appendText(logPath, line);
    }
    if (stackIt)
    {
        std::snprintf(sj.id, sizeof(sj.id), "%s", job.id);
        std::snprintf(sj.dir, sizeof(sj.dir), "%s", job.dir);
        sj.req      = q;
        sj.frames   = done;
        sj.exposure = t.exposure;
        sj.gain     = q.gain;
        sj.optics   = fo;
        queueStack(sj);  // clears `capturing` in its own section
        return;
    }
    portENTER_CRITICAL(&lock);
    capturing = false;
    state     = done >= 1 && !error ? SessionState::Done : done >= 1 && stopped ? SessionState::Done : SessionState::Failed;
    curError  = state == SessionState::Failed ? (error ? error : "stopped") : nullptr;
    portEXIT_CRITICAL(&lock);
}

int snapStars(double exp, int gain, Star *out, int max, void (*idle)(), bool (*stopped)(), const char **error,
              double *satPct)
{
    const SessionTiming t = sessionTiming(exp);
    *error                = nullptr;
    *satPct               = 0;
    mem::log("solve exposure start");
    esp_camera_deinit();  // the live view setup; the camera task re-inits it after this returns
    const esp_err_t e = initRaw();
    if (e != ESP_OK)
    {
        blog::printf("solve: RAW init %s\n", esp_err_to_name(e));
        mem::log("solve RAW init failed");
        deinitRaw();
        *error = "lowmem";
        return -1;
    }
    char regs[400];
    setupRaw(t, sessionGainReg(gain), regs, sizeof(regs));
    BufSet bufs(mem::port());
    auto *bin = bufs.get<uint16_t>(static_cast<size_t>(kBinW) * kBinH, MemKind::Psram);
    int n     = -1;
    if (!bin)
        *error = "lowmem";
    // Two frames out first (the one from before the setup and one that may straddle it), as a session does.
    const uint32_t frameMs = static_cast<uint32_t>(t.frame * 1000);
    for (int i = 0; bin && i < 3; ++i)
    {
        camera_fb_t *fb = nullptr;
        for (const uint32_t deadline = millis() + 3 * frameMs + 10000; !fb;)
        {
            if (idle)
                idle();
            if (stopped && stopped())
                break;
            fb = esp_camera_fb_get();
            if (!fb && static_cast<int32_t>(millis() - deadline) > 0)
                break;
        }
        if (!fb)
        {
            *error = stopped && stopped() ? "stopped" : "frame";
            break;
        }
        if (i == 2)
        {
            Star s[kMaxStars];
            const int ns = binnedStars(fb->buf, kFbW, bin, s);
            n            = ns < max ? ns : max;
            std::memcpy(out, s, sizeof(Star) * n);
            *satPct = 100.0 * static_cast<double>(frameStats(fb->buf).sat) / (static_cast<double>(kW) * kH);
        }
        esp_camera_fb_return(fb);
    }
    bufs.release();
    deinitRaw();
    mem::log("solve exposure end (RAW released)");
    blog::printf("solve: RAW %.3f s gain x%d: %d stars, %.2f %% clipped%s%s\n", t.exposure, gain, n, *satPct,
                  *error ? ", " : "", *error ? *error : "");
    return n;
}

bool cameraTaken()
{
    // imaging() and darks: a session or a dark hold may begin while the finder loop's flag is still set (it ends at its
    // next frame), so busy() && !autoLoop alone would miss them.
    return imaging() || darks::running() || (busy() && !guide::autoLoop()) || sd::captureActive() || autofocus::running();
}

bool frameLoop()
{
    portENTER_CRITICAL(&lock);
    const bool f = (queued || capturing) && loopJob && frameJobOn;
    portEXIT_CRITICAL(&lock);
    return f;
}

int frameStars(uint32_t startedAfterMs, Star *out, int max)
{
    portENTER_CRITICAL(&lock);
    const bool fresh = lastStarStart != 0 && static_cast<int32_t>(lastStarStart - startedAfterMs) >= 0;
    const int n      = !fresh ? -1 : lastStarCount < max ? lastStarCount : max;
    if (n > 0)
        std::memcpy(out, lastStar, sizeof(Star) * n);
    portEXIT_CRITICAL(&lock);
    return n;
}

int lastStars(Star *out, int max, uint32_t &ageMs)
{
    portENTER_CRITICAL(&lock);
    const int n = lastStarCount < max ? lastStarCount : max;
    std::memcpy(out, lastStar, sizeof(Star) * n);
    ageMs = lastStarMs ? millis() - lastStarMs : 0xFFFFFFFFu;
    portEXIT_CRITICAL(&lock);
    return n;
}

const char *statusBody(char *out, size_t cap)
{
    char id[sizeof(curId)], dir[sizeof(curDir)], stackPath[kRunFileMax];
    portENTER_CRITICAL(&lock);
    SessionStatus s{state, nullptr, curExp, curCount, curDone, curStacked, curError, nullptr, nullptr, curSat};
    s.pair  = holdPair;
    s.pairs = hold ? holdPairs : 0;
    s.gain  = holdGain;
    s.mode       = curMode;
    s.darkAdvice = sessionDarkAdvice(curMode, curListed, curDark, state, curCount, curDone, curStacked, curMasterThere);
    s.adviceGain = curGain;
    char fitsPath[kRunFileMax];
    std::memcpy(fitsPath, curFits, sizeof(fitsPath));
    std::memcpy(id, curId, sizeof(id));
    std::memcpy(dir, curDir, sizeof(dir));
    std::memcpy(stackPath, curStack, sizeof(stackPath));
    portEXIT_CRITICAL(&lock);
    s.id    = id;
    s.dir   = dir;
    s.stack = stackPath;
    s.fits  = fitsPath;
    return sessionStatusJson(s, out, cap) ? "200 OK" : nullptr;
}

esp_err_t getSession(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return http::sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"host\"}");
    char body[768];  // the longest id (55), folder (87), stack and FITS paths (148 each), an error and the fixed text
    return http::sendBody(req, statusBody(body, sizeof(body)), body);
}

void stop(bool stack, const char *reason)
{
    portENTER_CRITICAL(&lock);
    if (hold)
        holdCancel = true;  // the run ends with the pair, or between pairs
    if (queued || capturing)
    {
        stopReq   = true;
        stopStack = stack;
        stopWhy   = reason;
    }
    else if (stackQueued || state == SessionState::Stacking)
        stackCancel = true;  // the frames stay on the card; POST /api/cam/stack stacks them again
    portEXIT_CRITICAL(&lock);
}

StartResult start(const SessionStart &q, bool chain, char *id, size_t idCap)
{
    portENTER_CRITICAL(&lock);
    const bool held = working() || (hold && !chain);
    portEXIT_CRITICAL(&lock);
    if (held || sd::captureActive() || sd::formatting() || autofocus::running() || solve::busy() ||
        catalog::uploading() ||  // a catalog upload writes the card (a catalog build steps aside instead)
        files::deleting())       // net/Files removes files meanwhile
        return StartResult::Busy;
    if (!cam::ready())
        return StartResult::NoCam;
    if (!sd::mounted())
        return StartResult::NoCard;
    if (!sessionFitsCard(q.count, kFrameFileBytes, kStackFileBytes, sd::freeSpaceMB()))
        return StartResult::Space;
    // A loose PSRAM total (the live view's buffers come back first; none while a catalog build runs, which steps aside and
    // gives its PSRAM back: mem::refusal); the RAW init and the session's buffers are the exact check (internal RAM too)
    // and end the session with "lowmem".
    if (mem::refusal("session", memNeedRaw(kMemSessionPsram + static_cast<uint32_t>(q.count * sizeof(FrameInfo)))) ||
        mem::refusal("session stack", memNeedStack(false)))
        return StartResult::LowMem;
    Job j{};
    j.req = q;
    if (!q.nightUtc)  // the night is decided here, once: a later site change (or Auto's lock) keeps it
        j.req.site = netview::readSite();  // a dark batch brings its own (hw/Darks: its first pair's)
    if (!j.req.time[0])  // no phone time (a dark run, a page that sends none): the Link's clock from SNTP, else NODATE
    {
        const int64_t ms = sntp::utcMs();
        if (ms > 0)
            nights::compactOf(static_cast<uint32_t>(ms / 1000), j.req.time, sizeof(j.req.time));
    }
    const uint32_t seq = j.req.time[0] ? 0 : sd::reserveSessionSeq();
    const bool metered = q.mode == SessionMode::Auto;  // named by capture() once its exposure is locked
    if ((!j.req.time[0] && seq == 0) ||
        (!metered && (!sessionId(j.req, seq, j.id, sizeof(j.id)) || !sessionDir(j.req, seq, j.dir, sizeof(j.dir)))))
        return StartResult::Full;
    j.seq = seq;
    const bool inList = q.mode == SessionMode::Preset && darks::listed(q.exp, q.gain);
    portENTER_CRITICAL(&lock);
    if (working() || (hold && !chain))  // another task started one since the check above
    {
        portEXIT_CRITICAL(&lock);
        return StartResult::Busy;
    }
    pending    = j;
    queued     = true;
    loopJob    = false;
    frameJobOn = false;
    stopReq    = false;
    stopStack  = true;
    state      = metered ? SessionState::Metering : SessionState::Exposing;
    curError   = nullptr;
    curExp     = q.exp;
    curCount   = q.count;
    curMode    = q.mode;
    curGain    = q.gain;
    curDark    = q.dark;
    curListed  = inList;
    curMasterThere = true;
    curDone    = 0;
    curSat     = 0;
    curStacked = 0;
    curStack[0] = '\0';
    curFits[0]  = '\0';
    std::memcpy(curId, j.id, sizeof(curId));
    std::memcpy(curDir, j.dir, sizeof(curDir));
    portEXIT_CRITICAL(&lock);
    cam::wake();
    std::snprintf(id, idCap, "%s", j.id);
    return StartResult::Ok;
}

bool roomFor(int frames)
{
    return sd::mounted() && sessionFitsCard(frames, kFrameFileBytes, kStackFileBytes, sd::freeSpaceMB());
}

bool holdBegin()
{
    // The finder's automatic guide loop steps aside (a dark run counts as busy for automatic guiding): the hold is
    // taken over it, and the first pair's start waits for its end (the dark run retries a Busy start).
    const bool autoLoop = guide::autoLoop();
    portENTER_CRITICAL(&lock);
    const bool loopOnly = (queued || capturing) && loopJob && !frameJobOn && !stackQueued &&
                          state != SessionState::Stacking;
    const bool ok       = !hold && (!working() || (autoLoop && loopOnly));
    if (ok)
    {
        hold       = true;
        holdCancel = false;
        holdPair   = 0;
        holdPairs  = 0;
        holdGain   = 0;
    }
    portEXIT_CRITICAL(&lock);
    return ok;
}

void holdAt(int pair, int pairs, int gain)
{
    portENTER_CRITICAL(&lock);
    holdPair  = pair;
    holdPairs = pairs;
    holdGain  = gain;
    portEXIT_CRITICAL(&lock);
}

void holdEnd()
{
    portENTER_CRITICAL(&lock);
    hold      = false;
    holdPair  = 0;
    holdPairs = 0;
    holdGain  = 0;
    portEXIT_CRITICAL(&lock);
}

bool holdCancelled()
{
    portENTER_CRITICAL(&lock);
    const bool c = holdCancel;
    portEXIT_CRITICAL(&lock);
    return c;
}

bool pairBusy()
{
    portENTER_CRITICAL(&lock);
    const bool b = working();
    portEXIT_CRITICAL(&lock);
    return b;
}

bool lastDone(const char **error)
{
    portENTER_CRITICAL(&lock);
    const bool ok = state == SessionState::Done && curDone == curCount && curStacked == curCount;
    *error        = ok ? nullptr : curError ? curError : "frames";
    portEXIT_CRITICAL(&lock);
    return ok;
}

esp_err_t postSession(httpd_req_t *req)
{
    char body[256];
    const int got = http::readPost(req, body, sizeof(body));
    if (got < 0)
        return ESP_FAIL;
    SessionStart q{};
    bool stackIt = true;
    switch (sessionPostVerdict(body, static_cast<size_t>(got), q, stackIt))
    {
    case SessionPost::BadRequest:
        return http::sendJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"invalid\"}");
    case SessionPost::Stop:
        stop(stackIt, "cancel");
        return http::sendJson(req, "200 OK", "{\"ok\":true}");
    case SessionPost::Start:
        break;
    }
    char id[nights::kLeafMax];
    switch (start(q, false, id, sizeof(id)))
    {
    case StartResult::Ok: break;
    case StartResult::Busy: return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"busy\"}");
    case StartResult::NoCam:
        return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"nocam\"}");
    case StartResult::NoCard:
        return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"nocard\"}");
    case StartResult::Space:
        return http::sendJson(req, "507 Insufficient Storage", "{\"ok\":false,\"error\":\"space\"}");
    case StartResult::LowMem:
        return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"lowmem\"}");
    case StartResult::Full: return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"full\"}");
    }
    char reply[192];
    std::snprintf(reply, sizeof(reply), "{\"ok\":true,\"id\":\"%s\"}", id);
    return http::sendJson(req, "202 Accepted", reply);
}

esp_err_t postStack(httpd_req_t *req)
{
    char body[128];
    const int got = http::readPost(req, body, sizeof(body));
    if (got < 0)
        return ESP_FAIL;
    char dir[nights::kRunDirMax];
    bool found = false;
    nights::RunDir rd;
    if (!jsonFlatString(body, static_cast<size_t>(got), "dir", dir, sizeof(dir), found) || !found ||
        !nights::parseRunDir(dir, rd) || std::strlen(rd.leaf) >= nights::kLeafMax)
        return http::sendJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"invalid\"}");
    if (busy() || sd::captureActive() || sd::formatting() || catalog::uploading() || files::deleting())
        return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"busy\"}");
    if (!sd::mounted())
        return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"nocard\"}");
    if (mem::refusal("re-stack", memNeedStack(true), true))
        return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"lowmem\"}");
    StackJob sj{};
    std::snprintf(sj.id, sizeof(sj.id), "%s", rd.leaf);
    std::snprintf(sj.dir, sizeof(sj.dir), "%s", dir);
    portENTER_CRITICAL(&lock);
    std::memcpy(curId, sj.id, sizeof(curId));
    std::memcpy(curDir, sj.dir, sizeof(curDir));
    curExp      = 0;
    curCount    = 0;
    curDone     = 0;
    curSat      = 0;
    curStack[0] = '\0';
    curFits[0]  = '\0';
    curError    = nullptr;
    curMode     = SessionMode::Custom;
    curDark     = false;
    curMasterThere = true;
    portEXIT_CRITICAL(&lock);
    queueStack(sj);
    return http::sendJson(req, "202 Accepted", "{\"ok\":true}");
}

bool fileBusy() { return files::busy(); }

bool writingTo(char *dir, size_t cap, bool &exposing, bool &stacking, char *dark, size_t darkCap)
{
    char cur[sizeof(curDir)];
    portENTER_CRITICAL(&lock);
    exposing         = (queued || capturing) && !loopJob;
    stacking         = stackQueued || state == SessionState::Stacking;
    const bool light = exposing && !curDark && curExp > 0;
    const double exp = curExp;
    const int gain   = curGain;
    std::memcpy(cur, curDir, sizeof(cur));
    portEXIT_CRITICAL(&lock);
    cur[sizeof(cur) - 1] = '\0';
    std::snprintf(dir, cap, "%s", exposing || stacking ? cur : "");
    if (dark && darkCap)
    {
        char name[40];
        dark[0] = '\0';
        if (light && darkName(exp, gain, name, sizeof(name)))  // its stack will subtract this master
            std::snprintf(dark, darkCap, "OAFE/DARKS/%s", name);
    }
    return exposing || stacking;
}
}  // namespace bridge::session
