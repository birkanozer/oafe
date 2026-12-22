#include "net/Log.hpp"
#include "hw/Session.hpp"

#include <Arduino.h>
#include <esp_camera.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/idf_additions.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <cstdarg>
#include <cstdlib>
#include <utility>
#include <cstdio>
#include <cstring>

#include "IrisConfig.hpp"
#include "core/Calib.hpp"
#include "core/Exif.hpp"
#include "core/Fits.hpp"
#include "core/Jpeg.hpp"
#include "core/JsonLite.hpp"
#include "core/Moon.hpp"
#include "core/Nights.hpp"
#include "core/Optics.hpp"
#include "core/Session.hpp"
#include "core/Sky.hpp"
#include "core/Stack.hpp"
#include "core/Version.hpp"
#include "hw/Autofocus.hpp"
#include "hw/Cam.hpp"
#include "hw/CamTemp.hpp"
#include "hw/Catalog.hpp"
#include "hw/Darks.hpp"
#include "hw/Frame.hpp"
#include "hw/Guide.hpp"
#include "hw/Mem.hpp"
#include "hw/Optics.hpp"
#include "hw/MotusUpdate.hpp"
#include "hw/Sd.hpp"
#include "hw/Solve.hpp"
#include "net/Files.hpp"
#include "net/Http.hpp"
#include "net/NetView.hpp"
#include "net/Sntp.hpp"

namespace iris::session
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
// That full-resolution geometry is the guide loop's, the Frame loop's and the solve exposure's (they keep no photo).
// Sessions, single shots and dark runs shoot hardware 2x2 binned ISP RAW set B (setupBin2): the driver at
// FRAMESIZE_HD with its size override 1280x948 (no driver entry; 948 rows arrive of the 960 the sensor is set to, the
// ISP's border lines), two frame buffers (frame cadence = exposure), every column stored.
struct Geo
{
    int fbW;      // frame buffer row stride
    int w, h;     // stored frame
    int binW;     // star image (core/Stack, a pixel = 4x4 sensor pixels)
    int binH;
    int bin;      // sensor pixels per stored pixel, each way
    bool binned;  // the binned setup (setupBin2, two buffers) instead of SNR RAW (setupRaw, one buffer)
    int x0 = 32;  // SNR RAW: the sensor window's start (even: BGGR kept); it is fbW x h
    int y0 = 16;
};
constexpr Geo kFull{2560, 2556, 1920, 639, 480, 1, false};
// The guide loop's centre window (v0.22): 1280x960 sensor pixels at full resolution in SNR RAW (the middle of kFull,
// so the same Bayer phase and pixel scale), two 1.2 MB buffers through the driver's size override, so the frame
// cadence is the exposure (one 4.9 MB buffer takes every other frame) and the star search a quarter of kFull's. The
// last 4 columns are left out as kFull's 3. At the finder only (its wide field; the finder's loop and calibration): not
// at the eyepiece, the Frame loop (its preview and Centre solve want the whole field) or the solve. A window whose init or first frames fail falls back to kFull for that loop.
constexpr Geo kGuideWin{1280, 1276, 960, 319, 240, 1, false, 32 + (2560 - 1280) / 2, 16 + (1920 - 960) / 2};
static_assert(kGuideWin.binW == kGuideWin.w / kStackBin && kGuideWin.binH == kGuideWin.h / kStackBin, "window stars");
static_assert(kGuideWin.x0 % 2 == 0 && kGuideWin.y0 % 2 == 0, "BGGR");
constexpr Geo kB2{1280, 1280, 948, 640, 474, 2, true};
// The stack and the card I/O only ever see binned runs (a re-stack refuses any other run: "oldrun"), so they use the
// binned geometry's numbers directly.
constexpr int kFbW       = kB2.fbW;
constexpr int kW         = kB2.w;  // stored width
constexpr int kH         = kB2.h;
constexpr int kBinW      = kB2.binW;
constexpr int kBinH      = kB2.binH;
constexpr int kCell      = kStackBin / kB2.bin;  // 2: a star-image pixel is 2x2 binned pixels
static_assert(kFull.binW == kFull.w / kStackBin && kFull.binH == kFull.h / kStackBin, "full star image");
static_assert(kBinW == kW / kCell && kBinH == kH / kCell, "binned star image");
// The binned star image's search window: star pixels whose whole cell is valid (core/Calib calibValid), so the sensor's
// border never gives fixed "stars" to the alignment, the guider or a solve.
constexpr CalibWin kStarWin = calibStarWin(kCell);
static_assert(kW == kCalibW && kH == kCalibH, "core/Calib's frame");
constexpr int kMaxStars  = 30;
constexpr int kJpegRows  = 128;  // the colour JPEG's read-back strip (core/MemBudget: test_mem's stack model)
constexpr int kCrop      = 256;  // centre crop for the noise check
constexpr float kWbClipAdu = 250;  // white balance: a preview block this close to 255 raw in a channel is clipped
// Black level calibration off (0x4000 bit 0): with the sensor's own BLC on, the black level and the clip point moved
// between runs (pedestal 0 to 42 ADU, clip 129 to 206 at the same settings) and faint pixels clipped to 0 (bench; the
// cause is not known). Off, the raw black sits at about 67 ADU at every gain and nothing clips at 0; darks calibrate
// it as usual.
// Bayer phase of the binned set B frames (every file and stack this writes; the full-resolution SNR RAW reads BGGR,
// setupRaw): GRBG, measured with the sensor's colour-bar test pattern (503D=80) on bin2 + set B (bench B2, 2026-12-10).
// core/Stack's preview and demosaic read the same phase.
constexpr const char *kBayer = "GRBG";
constexpr size_t kRowBytes   = kW * 2;           // a stored frame row
constexpr int kIoRows        = 4;                // rows per card transfer (internal DMA buffer)
// The stack task's stack, in PSRAM: it never writes flash or NVS (its card work goes through sd::job, the SD task).
// 12 KB: at 8 KB every stack left only 864 B (bench t11, before its one StackJob copy), one silent reset at a stack start.
constexpr uint32_t kStackStack = 12288;
constexpr size_t kTextCap      = 3072;           // session.txt's header (PSRAM)
// Card paths of a run: "/sd/" + its folder (nights::kRunDirMax) + "/" + a file's name (nights::runFile: "<leaf>_001.fits"
// is 9 characters more than the leaf; an old card's frames keep their old "<id>_nnnn.fits", core/SdCheck, 63 + 9).
constexpr size_t kRunPathMax   = 4 + nights::kRunDirMax + 80;
constexpr size_t kRunFileMax   = kRunPathMax;  // card-relative "<dir>/<leaf>.fits", "OAC/DARKS/<name>" (and the "/sd/" one)
// Card room per session (sessionFitsCard): a 16-bit frame FITS, and the stack's 32-bit FITS plus its full-size colour
// JPEG (counted at the uncompressed size, more than it ever takes).
constexpr uint64_t fitsRound(uint64_t bytes) { return (bytes + kFitsBlock - 1) / kFitsBlock * kFitsBlock; }
constexpr uint64_t kFrameFileBytes = kFitsHeaderMax + fitsRound(static_cast<uint64_t>(kW) * kH * 2);
constexpr uint64_t kStackFileBytes = kFitsHeaderMax + fitsRound(static_cast<uint64_t>(kW) * kH * 4) + static_cast<uint64_t>(kW) * kH * 3;
// core/MemBudget's sizes are these buffers'.
static_assert(kMemRawFrame == static_cast<uint32_t>(kFull.fbW) * kFull.h, "full RAW frame");
static_assert(kMemSessionRaw == 2u * kFbW * kH && kMemSessionCopy == static_cast<uint32_t>(kFbW) * kH, "binned RAW");
static_assert(kMemCardIo == kIoRows * kRowBytes && kMemCardIoHalf == static_cast<size_t>(kW) * 4, "card buffer");
static_assert(kMemCardIo >= kFitsHeaderMax, "readJob reads a header into the card buffer");
static_assert(kMemBinned == sizeof(uint16_t) * kFull.binW * kFull.binH, "full star image");
static_assert(kMemSessionBinned == sizeof(uint16_t) * kBinW * kBinH && kMemStackPreview == 3 * kMemSessionBinned,
              "binned star image");
static_assert(kCrop == 256 && kMemStackCrops == 2u * kCrop * kCrop * 4u + 2u * kCrop * kCrop, "noise crops");
static_assert(kMemStackHotCap == static_cast<uint32_t>(kW) * kH / 100 + 1, "hot list (core/Calib calibPrepPass2's top 1 %)");
static_assert(kMemSessionPsram == kMemSessionBinned + kMemSessionCopy + kTextCap, "session buffers");

struct FrameInfo
{
    int16_t dx;      // stored-frame shift to frame 1 (frame x = ref x + dx), even
    int16_t dy;
    uint8_t stars;
    bool aligned;    // confident match (else zero offset)
    float k     = 0;  // the dark scale used (core/Calib calibFrame; 0 with no master), for the stack
    float sigma = 0;  // the frame sigma, ADU (0: not measured)
    float ccd   = 0;  // the camera sensor C at readout (hw/CamTemp), NaN: no reading; set for every frame (zeroed lists)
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
bool curBench      = false;  // a sky test session (m21): automatic guiding leaves it alone (unguidedImaging)
char curSkyErr[12] = "";     // the last fresh stack's SKYERR ("" none or not measured yet; hw/Bench's repeat)
bool curListed     = false;  // a preset whose pair is in the Frame presets list (hw/Darks listed)
bool curMasterThere = true;  // the light stack found its own step's master (false: the dark advice)
// A light run's temperature step and the master the camera task picked (core/Session pickMaster): the dark advice and
// net/Files' busy rule. curUsed "" = none picked; kTempKeyNone from the start until the pick (the notemp name, as before).
char curTempKey[12] = "";
char curUsed[12]    = "";
int curGap          = 0;
int curDone        = 0;
int curSkipped     = 0;  // a Moon run's frames dropped before their save (status "skipped")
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
    SessionStart req;
    int frames;          // 0 = count the files (re-stack)
    FrameInfo *info;     // nullptr = align from the files; else the session's (mem::port), the stack task frees it
    uint8_t *io;         // the session's card buffer (kMemCardIo, mem::port) handed on, or nullptr: the stack takes one
    bool ioReserve = false;  // io is the RAW DMA reserve's block (a re-stack short of a block): never freed by the stack
    double exposure;     // s, 0 = from the first frame's header
    int gain;
    int vts;             // OACVTS of the frames (0 = absent: a re-stack of a run made before the exposure fix)
    FitsOptics optics;   // the session's optics (snapshot at its start); focalLen 0 = from the first frame's header
    char objRa[kSessionPointingMax]  = "";  // OBJCTRA / OBJCTDEC at the start (a light run), "" = none
    char objDec[kSessionPointingMax] = "";
    OpticsSite site{};   // SITELAT / SITELONG as the location setting let them out at the start (a re-stack: narrowed)
    double bias = -1;    // a dark run's bias (OACBIAS of its master), ADU; -1 = none (a light run, a re-stack whose text has none)
    double die  = -1;    // the frames' mean ESP32 die C (OACDIE); -1 = not known (a re-stack: the die at stack time)
    uint32_t *hot = nullptr;  // the master hot list of the session's prep (core/Calib, mem::port), the stack frees it
    size_t nHot   = 0;
    float temporalSigma = 0;  // ADU, from the session's frames 1-2 (0 = not measured)
    char tempKey[12] = "";    // the run's temperature step at its start (its frames' OACTEMP; a re-stack: frame 1's)
    MasterPick pick{};        // a light session's master, the camera task's pick (its prep); a re-stack picks in stack()
    Star ref[kMaxStars];      // frame 1's stars (star-image px): the stack rule's free mask; a re-stack finds them
    int nRef = 0;
    int moonSkipped = -1;     // a Moon run's frames dropped before their save (HISTORY); -1: not known (a re-stack)
    const char *ended = nullptr;  // why the capture ended early with frames saved (e.g. moonlost): the Done's error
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
int lastStarW = 0, lastStarH = 0;  // that frame in sensor pixels (binned 2560x1896, full 2556x1920)
// A light session's last frames' stars (lock; slot k % kSkyFrames holds frame k): the sky meter's frame and the ones
// before it (skyMeasure). Never reset: a stack looks only at frames 1..N of its own session, all written by it.
constexpr int kSkyFrames = 4;  // the last frame and three fall-backs
Star skyStar[kSkyFrames][kMaxStars];
int skyStarN[kSkyFrames] = {};
int skyStarK[kSkyFrames] = {};
TaskHandle_t stackTask = nullptr;

const char *software()
{
    static char sw[32] = "";
    if (!sw[0])
        std::snprintf(sw, sizeof(sw), "OAC Iris %s", kIrisVersion);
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

// A part's swap (a master, a run's stack FITS and JPEG): the old file removed, then the part renamed to its place. A cut
// between leaves the part: the mount check (core/SdCheck) puts back one that is the only copy; never a half file.
struct SwapJob
{
    const char *part, *master;
};
bool swapJob(void *p)
{
    auto *j = static_cast<SwapJob *>(p);
    std::remove(j->master);
    return std::rename(j->part, j->master) == 0;
}

// The ESP32 die temperature (OACDIE, information only), fed by the loop task: temperatureRead() must stay there (the
// core's lazy sensor init is unlocked).
std::atomic<float> dieNow{-1.0f};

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

// The last bias= line of a run's session text (core/Session sessionBiasLine): a dark re-stack's bias, the one the
// run measured. Only whole lines count (a longer line's tail is never taken for a key).
struct BiasJob
{
    const char *path;
    double bias = -1;  // the last bias line's value, -1 when that line had none (or there was no bias line)
};
// The session text's last `sky:` line (core/Sky skyLineParse; a re-stack copies it): found stays false without one.
struct SkyRead
{
    const char *path;
    bool wholeAlt;
    SkyCards cards;
    bool found = false;
};
bool skyReadJob(void *p)
{
    auto *j = static_cast<SkyRead *>(p);
    FILE *f = std::fopen(j->path, "r");
    if (!f)
        return false;
    static char line[320];  // the SD task only (off its stack)
    SkyCards c;
    while (std::fgets(line, sizeof(line), f))
        if (skyLineParse(line, j->wholeAlt, c))
        {
            j->cards = c;
            j->found = true;
        }
    std::fclose(f);
    return true;
}

struct BenchRead
{
    const char *path;
    BenchInfo info{};
    bool found = false;
};
bool benchReadJob(void *p)
{
    auto *j = static_cast<BenchRead *>(p);
    FILE *f = std::fopen(j->path, "r");
    if (!f)
        return false;
    static char line[320];  // the SD task only (off its stack)
    while (std::fgets(line, sizeof(line), f))
        j->found = parseBenchLine(line, j->info) || j->found;  // the last valid one wins
    std::fclose(f);
    return true;
}

// The run's mode from its session text (core/Session sessionModeOfText, the last whole mode= line): a re-stack of a
// Moon run aligns by the disc. Only whole lines count, as biasJob's.
struct ModeRead
{
    const char *path;
    SessionMode mode = SessionMode::Custom;
    bool found       = false;
};
bool modeReadJob(void *p)
{
    auto *j = static_cast<ModeRead *>(p);
    FILE *f = std::fopen(j->path, "r");
    if (!f)
        return false;
    static char line[96];  // the SD task only (off its stack)
    bool start = true;
    while (std::fgets(line, sizeof(line), f))
    {
        const size_t n = std::strlen(line);
        SessionMode m;
        if (start && sessionModeOfText(line, n, m))
        {
            j->mode  = m;
            j->found = true;
        }
        start = n > 0 && line[n - 1] == '\n';
    }
    std::fclose(f);
    return true;
}

bool biasJob(void *p)
{
    auto *j = static_cast<BiasJob *>(p);
    FILE *f = std::fopen(j->path, "r");
    if (!f)
        return false;
    static char line[320];  // the SD task only (off its stack)
    bool start = true;
    while (std::fgets(line, sizeof(line), f))
    {
        double b    = 0;
        const int r = start ? sessionBiasLine(line, b) : 0;
        if (r != 0)
            j->bias = r > 0 ? b : -1;
        const size_t n = std::strlen(line);
        start          = n > 0 && line[n - 1] == '\n';
    }
    std::fclose(f);
    return true;
}

// A run's folder, new (nights::newRunDir: a repeated name gets the "-<n>" clash suffix, never an earlier run's folder).
struct DirsJob
{
    char *dir;  // in: OAC/NIGHTS/<night>/<GROUP>/<id> (card-relative, nights::kRunDirMax); out: the one made
    bool cardFailed = false;  // false with dirsJob false: all 99 clash suffixes taken ("full")
};
int makeRunDir(void *ctx, const char *dir, const char *jpg)
{
    char path[kRunPathMax];
    struct stat st{};
    std::snprintf(path, sizeof(path), "/sd/%s", jpg);
    if (stat(path, &st) == 0)
        return 0;  // its STACKED JPEG is there: an earlier run's (a stack would replace it)
    if (errno != ENOENT)  // a card error: the JPEG may be there, never take the name blind
    {
        static_cast<DirsJob *>(ctx)->cardFailed = true;
        return -1;
    }
    std::snprintf(path, sizeof(path), "/sd/%s", dir);
    if (mkdir(path, 0775) == 0)
        return 1;
    if (errno == EEXIST)
        return 0;
    static_cast<DirsJob *>(ctx)->cardFailed = true;
    return -1;
}
bool dirsJob(void *p)
{
    auto *j   = static_cast<DirsJob *>(p);
    char *dir = j->dir;
    j->cardFailed = false;
    char part[kRunPathMax];
    for (const char *q = std::strchr(dir, '/'); q; q = std::strchr(q + 1, '/'))  // every folder on the way
    {
        std::snprintf(part, sizeof(part), "/sd/%.*s", static_cast<int>(q - dir), dir);
        mkdir(part, 0775);
    }
    return nights::newRunDir(dir, nights::kRunDirMax, makeRunDir, j);
}

// One frame from the camera's buffer (stride kFbW) to a FITS file, 2556 columns, through an internal DMA buffer.
struct FrameJob
{
    const char *path;
    const char *hdr;  // whole header (hdrLen: one or two blocks)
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
    char *hdr;  // optional: the header too (kFitsHeaderMax bytes; one block read is enough, the rest blank)
};
bool readJob(void *p)
{
    auto *j      = static_cast<ReadJob *>(p);
    const int fd = open(j->path, O_RDONLY);  // POSIX, not stdio: big reads go straight to FatFs
    if (fd < 0)
        return false;
    // The header into hdr, else into the card buffer: one block (a master, a frame from before m18) or two (a light
    // frame since m18); the rows start after it (core/Fits fitsHeaderBytes). Only the rows need its END.
    char *h        = j->hdr ? j->hdr : reinterpret_cast<char *>(j->io);
    const ssize_t got = read(fd, h, kFitsHeaderMax);
    bool ok        = got >= static_cast<ssize_t>(kFitsBlock);
    if (ok && got < static_cast<ssize_t>(kFitsHeaderMax))
        std::memset(h + got, ' ', kFitsHeaderMax - static_cast<size_t>(got));
    const size_t head = ok && j->n > 0 ? fitsHeaderBytes(h, kFitsHeaderMax) : kFitsBlock;
    ok             = ok && head > 0;
    const off_t at = static_cast<off_t>(head + static_cast<size_t>(j->y0) * kRowBytes);
    ok             = ok && (j->n == 0 || lseek(fd, at, SEEK_SET) == at);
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
    long size;    // -1 = none
    int err = 0;  // stat()'s errno when it failed (ENOENT: not there; else a card error)
};
bool statJob(void *p)
{
    auto *j = static_cast<StatJob *>(p);
    struct stat st{};
    const bool ok = stat(j->path, &st) == 0;
    j->size       = ok ? static_cast<long>(st.st_size) : -1;
    j->err        = ok ? 0 : errno;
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

// pickMaster's question (core/Session): OAC/DARKS/<name> is there with a whole master's size (header and float data).
bool masterOnCard(void *, const char *name)
{
    char path[96];
    long size = 0;
    std::snprintf(path, sizeof(path), "/sd/OAC/DARKS/%s", name);
    return fileSize(path, size) && size >= static_cast<long>(kFitsBlock + static_cast<size_t>(kW) * kH * 4);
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

// Frame k of run `id` in `dir`: Iris's own "<id>_001.fits" (old-form folder: "0001.fits").
void framePath(const char *dir, const char *id, int k, char *out, size_t cap)
{
    runPath("/sd/", nights::RunFile::Frame, dir, id, k, out, cap);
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
    uint32_t n;    // pixels counted
};
// A hot pixel in the frame statistics: kHotAdu or more above the frame's median (8-bit ADU; read noise is about 2.3 ADU
// at x16, so this is far above noise).
constexpr int kHotAdu = 20;
// A binned frame's statistics leave out rows 0-11 and columns 0-63 and 1244+ (core/Calib calibValid: the ISP's border
// lines and the brighter right edge); a full-resolution frame counts every stored pixel.
uint32_t statHist[256];  // the last frameStats' histogram (camera task): the Moon meter's statistic (core/Moon)
Stats frameStats(const uint8_t *fb, const Geo &g)
{
    std::memset(statHist, 0, sizeof(statHist));
    const int y0 = g.binned ? kCalibValidY0 : 0, x0 = g.binned ? kCalibValidX0 : 0, x1 = g.binned ? kCalibValidX1 : g.w;
    for (int y = y0; y < g.h; ++y)
    {
        const uint8_t *row = fb + static_cast<size_t>(y) * g.fbW;
        for (int x = x0; x < x1; ++x)
            ++statHist[row[x]];
    }
    const uint32_t count = static_cast<uint32_t>(x1 - x0) * (g.h - y0);
    const double n       = count;
    double s = 0, q = 0, acc = 0;
    Stats st{0, 0, 0, 255, 0, statHist[0], 0, 0, count};
    bool med = false;
    for (int v = 0; v < 256; ++v)
    {
        if (!statHist[v])
            continue;
        s += static_cast<double>(v) * statHist[v];
        q += static_cast<double>(v) * v * statHist[v];
        st.min = v < st.min ? v : st.min;
        st.max = v;
        acc += statHist[v];
        if (!med && acc * 2 >= n)
        {
            st.median = v;
            med       = true;
        }
        if (v >= 250)
            st.sat += statHist[v];
    }
    for (int v = st.median + kHotAdu; v < 256; ++v)
        st.hot += statHist[v];
    st.mean = static_cast<float>(s / n);
    st.sd   = static_cast<float>(std::sqrt(std::fmax(0.0, q / n - (s / n) * (s / n))));
    return st;
}

// Alignment of one binned frame to the reference stars. Not confident (too few stars, too few agreeing pairs, or a
// shift over a tenth of the frame): zero offset, so noise or a lit scene never shifts a frame by mistake.
void align(const Star *ref, int nRef, const Star *stars, int n, FrameInfo &fi)
{
    int dx = 0, dy = 0;
    fi.aligned = stackAlign(ref, nRef, stars, n, kBinW, kBinH, dx, dy, kCell);
    fi.dx      = static_cast<int16_t>(dx);
    fi.dy      = static_cast<int16_t>(dy);
    fi.stars   = static_cast<uint8_t>(n);
}

// The same from an offset already computed (stackOffset, tolerance 1.5): the live session hands it to the guider too.
void alignFrom(bool found, float fx, float fy, int matches, int nRef, int n, FrameInfo &fi)
{
    fi.aligned = stackConfident(nRef, n, found, fx, fy, matches, kBinW, kBinH);
    fi.dx      = static_cast<int16_t>(fi.aligned ? stackEvenShift(fx, kCell) : 0);
    fi.dy      = static_cast<int16_t>(fi.aligned ? stackEvenShift(fy, kCell) : 0);
    fi.stars   = static_cast<uint8_t>(n);
}

// The star image of a frame in the camera's buffer (g.binW x g.binH, 4x4 sensor pixels each) and its stars.
int binnedStars(const uint8_t *rows, const Geo &g, uint16_t *bin, Star *out)
{
    const int cell = kStackBin / g.bin;
    for (int by = 0; by < g.binH; ++by)
        stackBinRow(rows + static_cast<size_t>(by) * cell * g.fbW, g.fbW, g.w, bin + by * g.binW, cell);
    return g.binned ? stackFindStars(bin, g.binW, g.binH, out, kMaxStars, kStarWin.x0, kStarWin.y0, kStarWin.x1, kStarWin.y1)
                    : stackFindStars(bin, g.binW, g.binH, out, kMaxStars);
}

// The Moon (m23, core/Moon): its disc on a binned frame's plain star image (rows of stride kFbW = kW; no background
// subtraction, which would eat the disc), in the star search's window. A Moon probe's exposure in whole lines (HTS stays
// kOvHtsMin at these lengths).
static_assert(kSessionMoonProbesMax == kMoonProbes, "session.txt keeps every Moon probe");
static_assert(kFbW == kW, "a card frame's rows and the camera's have one stride");
MoonDisc moonDiscOf(const uint8_t *rows, uint16_t *bin)
{
    for (int by = 0; by < kBinH; ++by)
        stackBinRow(rows + static_cast<size_t>(by) * kCell * kFbW, kFbW, kW, bin + by * kBinW, kCell);
    return moonDisc(bin, kBinW, kBinH, kStarWin.x0, kStarWin.y0, kStarWin.x1, kStarWin.y1);
}
double moonExp(int lines) { return lines * static_cast<double>(kOvHtsMin) / 1e7; }
// Binned px to stored-frame px, pixel centres at whole numbers as core/Solve (2c + 0.5: the centre of stored 2c..2c+1).
float moonStored(float c) { return c * kCell + (kCell - 1) / 2.0f; }
constexpr int kMoonLostSkips = 10;  // frames dropped in a row that end a Moon run "moonlost" (the frames so far stacked)

// ---- Sensor setup (camera task) ----
sensor_t *sensor()
{
    return esp_camera_sensor_get();
}

void reg(int r, int v)
{
    sensor()->set_reg(sensor(), r, 0xFF, v);
}

// The RAW setup of geometry `g`. Its internal DMA buffer is the RAW DMA reserve's block (hw/Mem reserveCamera), handed
// to the driver here and taken back by deinitRaw() (every RAW run ends there, its init failed or not).
esp_err_t initRaw(const Geo &g)
{
    mem::reserveCamera();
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
    if (!g.binned && g.fbW == kFull.fbW)
        return esp_camera_init(&c);
    if (!g.binned)  // a window (kGuideWin): the QSXGA init's timing, its frame sized fbW x h, two buffers
    {
        c.fb_count = 2;
        esp_camera_oac_frame_size(static_cast<uint16_t>(g.fbW), static_cast<uint16_t>(g.h), false);
        const esp_err_t e = esp_camera_init(&c);
        esp_camera_oac_frame_size(0, 0, false);
        return e;
    }
    // Binned: the HD init (its 10 MHz SYSCLK, the binning-capable mode), its frame sized to exactly 1280x948 by the
    // driver's override (taken at this init only; a short frame is dropped, bench 2026-12-09: 50/50 complete), two
    // buffers: the sensor fills one while the other is saved.
    c.frame_size = FRAMESIZE_HD;
    c.fb_count   = 2;
    esp_camera_oac_frame_size(static_cast<uint16_t>(g.fbW), static_cast<uint16_t>(g.h), false);
    const esp_err_t e = esp_camera_init(&c);
    esp_camera_oac_frame_size(0, 0, false);
    return e;
}

// The RAW setup off, then the reserve's block back from the driver (it stays allocated: no hole for the run's buffers
// or the live view's init to land in).
void deinitRaw()
{
    esp_camera_deinit();
    mem::reserveCameraBack();
}

// The error token of a failed initRaw: the driver says ESP_FAIL or NO_MEM when it finds no memory for its buffers, any
// other code means the sensor did not answer.
const char *rawError(esp_err_t e)
{
    return e == ESP_FAIL || e == ESP_ERR_NO_MEM ? "lowmem" : "nocam";
}

// initRaw, tried once more after mem::recover as a session does (its loop also takes its buffers again): bench m32: one
// probe in dozens found no sensor. nullptr or the error token; the caller's deinitRaw() follows either way.
const char *startRaw(const Geo &g, const char *what)
{
    esp_err_t e = initRaw(g);
    if (e != ESP_OK)
    {
        blog::printf("%s: RAW init %s: recovering\n", what, esp_err_to_name(e));
        deinitRaw();
        mem::recover(what);
        e = initRaw(g);
    }
    if (e == ESP_OK)
        return nullptr;
    blog::printf("%s: RAW init %s after recovery\n", what, esp_err_to_name(e));
    return rawError(e);
}

// SNR RAW, the window of `g` (kFull: 2560x1920 at (32,16)), manual exposure and gain, no flip or mirror (they would move the Bayer phase), the
// black level calibration off, then the timing. Fills `regs` with what was written (session.txt).
void setupRaw(const SessionTiming &t, int gainReg, char *regs, size_t cap, const Geo &g = kFull)
{
    const int expQ = t.lines * 16;  // 1/16 lines
    const int x1 = g.x0 + g.fbW - 1, y1 = g.y0 + g.h - 1;
    const int seq[][2] = {
        {0x3503, 0x03},  // manual exposure and gain
        {0x4300, 0x00},  // formatter: RAW, BGGR order as read
        {0x501F, 0x04},  // SNR RAW
        {0x3800, g.x0 >> 8}, {0x3801, g.x0 & 0xFF}, {0x3802, g.y0 >> 8}, {0x3803, g.y0 & 0xFF},  // window start: kFull (32,16)
        {0x3804, x1 >> 8}, {0x3805, x1 & 0xFF}, {0x3806, y1 >> 8}, {0x3807, y1 & 0xFF},  // window end: kFull (2591,1935)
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

// Hardware 2x2 binned ISP RAW set B (design §3.2), one table in this order: manual exposure and gain, the 2560x1920
// window at (32,16) as setupRaw, DVP output 1280x960 (948 rows arrive), 2x2 subsampling with vertical and horizontal
// binning (no flip or mirror: they would move the Bayer phase), the binning timing, then the timing, exposure and gain
// (sessionTiming / sessionGainReg as setupRaw), the black level calibration off, then ISP RAW set B: ISP RAW with
// defect pixel correction only (lens, gamma, colour interpolation, white balance and scaler off), the formatter and
// BLC line values of the application note. Fills `regs` with what was written (session.txt).
void setupBin2(const SessionTiming &t, int gainReg, char *regs, size_t cap)
{
    const int expQ = t.lines * 16;  // 1/16 lines
    size_t n       = 0;
    const auto put = [&](int r, int v) {
        reg(r, v);
        n += std::snprintf(regs + n, n < cap ? cap - n : 0, "%04X=%02X ", r, v);
    };
    const int head[][2] = {
        {0x3503, 0x03},  // manual exposure and gain
        {0x3800, 0x00}, {0x3801, 0x20}, {0x3802, 0x00}, {0x3803, 0x10},  // window start (32,16)
        {0x3804, 0x0A}, {0x3805, 0x1F}, {0x3806, 0x07}, {0x3807, 0x8F},  // window end (2591,1935)
        {0x3808, 0x05}, {0x3809, 0x00}, {0x380A, 0x03}, {0x380B, 0xC0},  // DVP output 1280x960
        {0x3814, 0x31}, {0x3815, 0x31},                                  // x/y subsample increments: 2x2
    };
    for (const auto &r : head)
        put(r[0], r[1]);
    put(0x3820, (sensor()->get_reg(sensor(), 0x3820, 0xFF) & 0xB8) | 0x01);  // vertical binning, no flip
    put(0x3821, (sensor()->get_reg(sensor(), 0x3821, 0xFF) & 0xF8) | 0x01);  // horizontal binning, no mirror
    const int tail[][2] = {
        {0x4514, 0xAA}, {0x4520, 0x0B},  // binning timing (the driver's own binned modes)
        {0x380C, t.hts >> 8}, {0x380D, t.hts & 0xFF},
        {0x380E, t.vts >> 8}, {0x380F, t.vts & 0xFF},
        {0x3500, (expQ >> 16) & 0x0F}, {0x3501, (expQ >> 8) & 0xFF}, {0x3502, expQ & 0xF0},
        {0x350A, gainReg >> 8}, {0x350B, gainReg & 0xFF},
    };
    for (const auto &r : tail)
        put(r[0], r[1]);
    put(0x4000, sensor()->get_reg(sensor(), 0x4000, 0xFF) & ~0x01);  // BLC off (setupRaw's reason)
    const int setB[][2] = {
        {0x4300, 0xF8}, {0x501F, 0x03}, {0x5000, 0x06}, {0x5001, 0x00}, {0x4001, 0x02}, {0x4004, 0x06},
    };
    for (const auto &r : setB)
        put(r[0], r[1]);
    if (n > 0 && n <= cap)
        regs[n - 1] = '\0';  // the last separator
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

// The master prep's rows (core/Calib CalibRowFn): the master's float rows as X = D - bias, read kPrepChunk rows per card
// job into a ring of kPrepRing (Calib asks for rows at most 31 below the largest asked; a chunk ahead needs 16 more).
constexpr int kPrepRing = 48, kPrepChunk = 16;
static_assert(kPrepRing >= kPrepChunk + 31, "a chunk ahead keeps the 31 rows Calib may ask for again");
static_assert(kMemRestackPrepRing == static_cast<uint32_t>(kPrepRing), "core/MemBudget kMemRestackPass1's prep ring");
struct PrepRows
{
    const char *path;
    uint8_t *io;    // the session's card buffer
    float *ring;    // kPrepRing rows
    float bias;
    void (*idle)();
    bool (*stop)();  // the session's stop (camera task) or the stack's cancel (a re-stack)
    int next = 0;   // the next row to read
    int n    = 0;   // this job's rows from `next`
    bool ok  = true;
    uint32_t readMs = 0;  // in the card jobs
};
bool prepReadJob(void *p)
{
    auto *j               = static_cast<PrepRows *>(p);
    constexpr size_t kRow = static_cast<size_t>(kW) * 4;
    constexpr int per     = static_cast<int>(kMemCardIo / kRow);
    static_assert(per >= 1, "card buffer holds a master row");
    const int fd = open(j->path, O_RDONLY);
    if (fd < 0)
        return false;
    const off_t at = static_cast<off_t>(kFitsBlock + static_cast<size_t>(j->next) * kRow);
    bool ok        = lseek(fd, at, SEEK_SET) == at;
    for (int y = j->next; ok && y < j->next + j->n; y += per)
    {
        const int rows = j->next + j->n - y < per ? j->next + j->n - y : per;
        ok             = read(fd, j->io, rows * kRow) == static_cast<ssize_t>(rows * kRow);
        for (int r = 0; ok && r < rows; ++r)
            calibMasterRows(j->io + r * kRow, kW, j->bias, j->ring + static_cast<size_t>((y + r) % kPrepRing) * kW);
    }
    close(fd);
    return ok;
}
const float *prepRow(void *ctx, int y)
{
    auto &p = *static_cast<PrepRows *>(ctx);
    while (p.ok && p.next <= y)
    {
        p.n               = kH - p.next < kPrepChunk ? kH - p.next : kPrepChunk;
        const uint32_t r0 = millis();
        p.ok              = !p.stop() && sd::job(prepReadJob, &p);
        p.readMs += millis() - r0;
        p.next += p.n;
        if (p.idle)
            p.idle();  // live view requests (a pass takes seconds)
    }
    return p.ring + static_cast<size_t>(y % kPrepRing) * kW;  // after a failure: stale rows, the caller drops the prep
}

// The master prep (core/Calib calibPrepPass1/2) from the master at darkPath (its rows as X = D - run.bias) into `cb`:
// run.x, run.binX, the free mask and the hot list (kMemStackHotCap). run.work must be there. nullptr, or why not:
// "no memory for", "could not read", "stopped" (nothing of it is left in `cb` then). steps: the prep's step times
// for the log, "reads R, median M, box B ms" (both passes), or nullptr.
const char *prepMaster(BufSet &cb, const char *darkPath, uint8_t *io, uint8_t *freeBits, CalibRun &run, uint32_t *&hot,
                       size_t &nHot, size_t &nx, void (*idle)(), bool (*stop)(), char *steps = nullptr,
                       size_t stepsCap = 0)
{
    const size_t cap = calibSampleCap(kW, kH);
    auto *x          = cb.maybe<int16_t>(cap, MemKind::Psram);
    auto *binX       = cb.maybe<int16_t>(static_cast<size_t>(kBinW) * kBinH, MemKind::Psram);
    auto *ring       = cb.maybe<float>(static_cast<size_t>(kPrepRing) * kW, MemKind::Psram);
    hot              = cb.maybe<uint32_t>(kMemStackHotCap, MemKind::Psram);
    CalibPrep p{kW, kH, freeBits, x, 0, hot, kMemStackHotCap, 0, binX, run.work, 0, 0};
    PrepRows pass1{darkPath, io, ring, run.bias, idle, stop}, pass2 = pass1;
    const bool room = x && binX && ring && hot;
    if (room)
    {
        calibPrepPass1(p, prepRow, &pass1);
        if (pass1.ok)
            calibPrepPass2(p, prepRow, &pass2);
    }
    cb.drop(ring);
    if (steps)
        std::snprintf(steps, stepsCap, "reads %lu, median %lu, box %lu ms",
                      static_cast<unsigned long>(pass1.readMs + pass2.readMs),
                      static_cast<unsigned long>(p.usMedian / 1000), static_cast<unsigned long>(p.usBox / 1000));
    if (room && pass1.ok && pass2.ok)
    {
        run.x    = x;
        run.binX = binX;
        nHot     = p.nHot;
        nx       = p.nx;
        return nullptr;
    }
    cb.drop(x);
    cb.drop(binX);
    cb.drop(hot);
    hot = nullptr;
    return stop() ? "stopped" : room ? "could not read" : "no memory for";
}

bool darkDirJob(void *)
{
    mkdir("/sd/OAC", 0775);
    mkdir("/sd/OAC/DARKS", 0775);
    struct stat st{};
    return stat("/sd/OAC/DARKS", &st) == 0;
}

void queueStack(const StackJob &j)
{
    portENTER_CRITICAL(&lock);
    if (&j != &stackJob)  // a session fills stackJob in place
        stackJob = j;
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
    framePath(s.job.dir, s.job.id, k, path, sizeof(path));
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

// A re-stack takes binned runs only: frame 1 with an OACMODE card and 1280 wide. A full-resolution run made before the
// binned sessions (or an old-form folder, all of them older) is refused "oldrun" before anything is written; no frame 1:
// "frames". nullptr when it is a binned run.
// The stack task's one header buffer (used in turn): a re-stack's frame 1 for notBinnedRun and restackScan's
// fields, then each frame's in its CCD-TEMP loop; the old master's (a dark run) or the master's (a light run); the
// stack's own header, written, then rewritten with the HISTORY cards.
char (&stackHdr)[kFitsHeaderMax] = mem::psramArray<char, kFitsHeaderMax>();
char (&frameHdr)[kFitsHeaderMax] = mem::psramArray<char, kFitsHeaderMax>();  // capture()'s: a light frame's is two blocks (m18)

const char *notBinnedRun(const StackJob &j)
{
    if (nights::legacyLeaf(j.id))
        return "oldrun";
    char path[kRunPathMax], v[72];
    char *hdr = stackHdr;
    framePath(j.dir, j.id, 1, path, sizeof(path));
    ReadJob r{path, 0, 0, nullptr, nullptr, hdr};  // the header only: no card buffer needed
    if (!sd::job(readJob, &r))
        return "frames";
    const bool binned = fitsCard(hdr, kFitsHeaderMax, "OACMODE", v, sizeof(v)) &&
                        fitsCard(hdr, kFitsHeaderMax, "NAXIS1", v, sizeof(v)) && std::atoi(v) == kW;
    return binned ? nullptr : "oldrun";
}

// Re-stack, before pass 1: the frames counted on the card, exposure, gain and the rest from frame 1's header (read by
// notBinnedRun), the frame list. nullptr, or the error: "frames", "lowmem".
const char *restackScan(Stacker &s, BufSet &bufs)
{
    int frames = 0;
    for (int k = 1; k <= kSessionCountMax; ++k)
    {
        char path[kRunPathMax];
        long size = 0;
        framePath(s.job.dir, s.job.id, k, path, sizeof(path));
        if (!fileSize(path, size))
            break;
        frames = k;
    }
    if (frames == 0)
        return "frames";
    s.job.frames = frames;
    s.job.info   = bufs.get<FrameInfo>(frames, MemKind::PsramZero);
    if (!s.job.info)
        return "lowmem";
    const char *hdr = stackHdr;
    char v[72];
    if (fitsCard(hdr, kFitsHeaderMax, "EXPTIME", v, sizeof(v)))
        s.job.exposure = std::atof(v);
    if (fitsCard(hdr, kFitsHeaderMax, "GAIN", v, sizeof(v)))
        s.job.gain = std::atoi(v);
    s.job.vts = fitsCard(hdr, kFitsHeaderMax, "OACVTS", v, sizeof(v)) ? std::atoi(v) : 0;
    if (fitsCard(hdr, kFitsHeaderMax, "OBJECT", v, sizeof(v)))
        nights::nameTarget(v, s.job.req.target, sizeof(s.job.req.target));
    if (!sessionRestackOk(s.job.exposure, s.job.gain))  // a card's header: NaN, zero or out of range
        return "frames";
    // The run's date for the stack FITS (DATE-OBS), a master and its .txt: frame 1's, else none.
    if (!fitsCard(hdr, kFitsHeaderMax, "DATE-OBS", v, sizeof(v)) || !sessionTimeOfFits(v, s.job.req.time, sizeof(s.job.req.time)))
        s.job.req.time[0] = '\0';
    s.job.req.dark = fitsCard(hdr, kFitsHeaderMax, "IMAGETYP", v, sizeof(v)) && std::strcmp(v, "DARK") == 0;
    FitsOptics &o = s.job.optics;  // the optics the frames were taken with, not today's
    o             = FitsOptics{};
    if (fitsCard(hdr, kFitsHeaderMax, "FOCALLEN", v, sizeof(v)))
        o.focalLen = std::atof(v);
    if (fitsCard(hdr, kFitsHeaderMax, "APTDIA", v, sizeof(v)))
        o.aperture = std::atof(v);
    if (fitsCard(hdr, kFitsHeaderMax, "XPIXSZ", v, sizeof(v)))
        o.pixelUm = std::atof(v);
    if (fitsCard(hdr, kFitsHeaderMax, "PIXSCALE", v, sizeof(v)))
        o.scale = std::atof(v);
    fitsCard(hdr, kFitsHeaderMax, "TELESCOP", o.telescope, sizeof(o.telescope));
    fitsComment(hdr, kFitsHeaderMax, "optics: ", o.note, sizeof(o.note));
    // The separate optics (m18; a frame from before has none: TELFOCAL 0, the stack gets none either). The card is
    // untrusted: positive numbers and the three positions only.
    const struct
    {
        const char *key;
        double *to;
    } sep[] = {{"TELFOCAL", &o.telFocal}, {"EYEPFL", &o.eyepFl}, {"EYEPAFOV", &o.eyepAfov}, {"BARLOW", &o.barlow},
               {"CAMLENS", &o.camLens}};
    for (const auto &c : sep)
    {
        const double x = fitsCard(hdr, kFitsHeaderMax, c.key, v, sizeof(v)) ? std::strtod(v, nullptr) : 0;
        if (x > 0 && x < 1e6)
            *c.to = x;
    }
    if (fitsCard(hdr, kFitsHeaderMax, "CAMPOS", v, sizeof(v)) &&
        (!std::strcmp(v, "eyepiece") || !std::strcmp(v, "finder") || !std::strcmp(v, "prime")))
        std::snprintf(o.camPos, sizeof(o.camPos), "%.11s", v);  // one of the three: fits
    // The frames' pointing as written; their site only as far as today's location setting allows (never wider).
    if (!fitsCard(hdr, kFitsHeaderMax, "OBJCTRA", s.job.objRa, sizeof(s.job.objRa)) ||
        !fitsCard(hdr, kFitsHeaderMax, "OBJCTDEC", s.job.objDec, sizeof(s.job.objDec)))
        s.job.objRa[0] = s.job.objDec[0] = '\0';
    double lat = NAN, lon = NAN;
    if (fitsCard(hdr, kFitsHeaderMax, "SITELAT", v, sizeof(v)))
        lat = std::strtod(v, nullptr);
    if (fitsCard(hdr, kFitsHeaderMax, "SITELONG", v, sizeof(v)))
        lon = std::strtod(v, nullptr);
    s.job.site = opticsSite(benchLoc(s.job.req.loc, optics::location()), !std::isnan(lat), lat, !std::isnan(lon), lon);
    // The run's temperature step (frame 1's OACTEMP, rebuilt from its number: the card is untrusted; none: notemp) and
    // every frame's sensor reading (CCD-TEMP; NaN without one): the master pick, a dark's master key, the session text.
    int c = 0;
    if (fitsCard(hdr, kFitsHeaderMax, "OACTEMP", v, sizeof(v)) && std::sscanf(v, "t%d", &c) == 1 && c >= -100 && c <= 100)
        std::snprintf(s.job.tempKey, sizeof(s.job.tempKey), "t%d", c);
    else
        std::snprintf(s.job.tempKey, sizeof(s.job.tempKey), "%s", kTempKeyNone);
    for (int k = 1; k <= frames; ++k)
    {
        if (stackCancelled())
            return "stopped";
        char path[kRunPathMax];
        framePath(s.job.dir, s.job.id, k, path, sizeof(path));
        ReadJob r{path, 0, 0, nullptr, nullptr, stackHdr};  // the header only (frame 1's fields are read above)
        float t = NAN;
        if (!sd::job(readJob, &r) || !fitsCard(stackHdr, kFitsHeaderMax, "CCD-TEMP", v, sizeof(v)) ||
            std::sscanf(v, "%f", &t) != 1 || !(t >= -60 && t <= 200))  // untrusted: a plausible sensor C, else none
            t = NAN;
        s.job.info[k - 1].ccd = t;
    }
    return nullptr;
}

// A re-stack's pass 1 (design §5.7): each frame read once, whole, through the camera task's calibration (core/Calib
// calibFrame): k refitted to the master at darkPath (nullptr: none; the frame header's OACK is only a record), the
// frame sigma, the stars (frame 1's are the reference and the stack rule's mask) and the alignment; the master's hot list
// and the temporal sigma from frames 1-2. Its buffers are its own and gone before the stack takes its (the hot list
// moves to `bufs`). nullptr, or the error: "lowmem", "frames", "stopped".
const char *restackPass1(Stacker &s, BufSet &bufs, const char *darkPath, float bias)
{
    const bool dark = s.job.req.dark;
    const size_t cap = calibSampleCap(kW, kH);
    BufSet p1(mem::port());
    auto *frame    = p1.get<uint8_t>(static_cast<size_t>(kW) * kH, MemKind::Psram);
    auto *img      = p1.get<uint16_t>(static_cast<size_t>(kBinW) * kBinH, MemKind::Psram);
    auto *freeBits = p1.get<uint8_t>(static_cast<size_t>(kW) * kH / 8, MemKind::Psram);
    CalibRun run{kW, kH, freeBits, nullptr, nullptr, darkPath ? bias : static_cast<float>(kAutoBlackAdu), nullptr,
                 nullptr, nullptr, nullptr};
    run.y        = p1.get<int16_t>(cap, MemKind::Psram);
    run.work     = p1.get<int64_t>(calibWorkWords(kW), MemKind::Psram);
    run.starWork = dark ? nullptr : p1.get<float>(calibStarWork(kW, kH), MemKind::Psram);
    run.r1       = s.job.frames > 1 ? p1.get<int16_t>(cap, MemKind::Psram) : nullptr;
    if (!p1.ok())
        return "lowmem";
    uint32_t *hot = nullptr;
    size_t nHot = 0, nx = 0;
    if (darkPath)
    {
        const char *why = prepMaster(p1, darkPath, s.io, freeBits, run, hot, nHot, nx, nullptr, stackCancelled);
        if (why && std::strcmp(why, "stopped") == 0)
            return "stopped";
        if (why)
            logf(s, "re-stack: %s the master %s, frames not calibrated\n", why, darkPath + 4);
    }
    if (!run.x)
        calibFreeMask(kW, kH, nullptr, 0, freeBits);  // the valid pixels
    static Star stars[2 * kMaxStars];  // stack task only
    for (int k = 1; k <= s.job.frames; ++k)
    {
        if (stackCancelled())
            return "stopped";
        if (!readRows(s, k, 0, kH, frame))
            return "frames";
        const CalibFrame cf = calibFrame(run, frame, k, img, stars, 2 * kMaxStars, kStarWin);
        const int ns        = dark ? 0 : cf.stars < kMaxStars ? cf.stars : kMaxStars;
        FrameInfo &fi       = s.job.info[k - 1];
        fi.k                = run.x ? cf.k : 0;
        fi.sigma            = cf.sigma;
        if (k == 1)
        {
            std::memcpy(s.job.ref, stars, sizeof(Star) * ns);
            s.job.nRef = ns;
            fi.stars   = static_cast<uint8_t>(ns);
            fi.aligned = ns >= 3;
        }
        else
            align(s.job.ref, s.job.nRef, stars, ns, fi);
    }
    s.job.temporalSigma = run.temporalSigma;
    if (hot)
    {
        s.job.hot  = p1.take(hot);
        s.job.nHot = nHot;
        if (!bufs.adopt(s.job.hot))  // the set is full: adopt freed it
        {
            s.job.hot  = nullptr;
            s.job.nHot = 0;
            return "lowmem";
        }
    }
    return nullptr;
}

// A Moon re-stack's pass 1 (m23): each card frame binned plainly and aligned by its disc to the first frame that passes
// (core/Moon moonFrameSkip); a frame that fails (a hand-edited card) keeps the zero offset, logged. No calibration, so
// no temporal sigma: the plain mean, as the live Moon stack. nullptr, or "lowmem", "frames", "stopped".
const char *restackMoon(Stacker &s)
{
    BufSet p1(mem::port());
    auto *frame = p1.get<uint8_t>(static_cast<size_t>(kW) * kH, MemKind::Psram);
    auto *img   = p1.get<uint16_t>(static_cast<size_t>(kBinW) * kBinH, MemKind::Psram);
    if (!p1.ok())
        return "lowmem";
    MoonDisc ref{};
    bool have = false;
    for (int k = 1; k <= s.job.frames; ++k)
    {
        if (stackCancelled())
            return "stopped";
        if (!readRows(s, k, 0, kH, frame))
            return "frames";
        const MoonDisc d = moonDiscOf(frame, img);
        const char *why  = moonFrameSkip(have ? ref : d, d, kBinW, kBinH);
        if (!why && !have)
        {
            ref  = d;
            have = true;
        }
        FrameInfo &fi = s.job.info[k - 1];
        fi.stars      = 0;
        fi.aligned    = !why;
        fi.dx         = static_cast<int16_t>(why ? 0 : stackEvenShift(d.cx - ref.cx, kCell));
        fi.dy         = static_cast<int16_t>(why ? 0 : stackEvenShift(d.cy - ref.cy, kCell));
        if (why)
            logf(s, "frame %04d: disc %s, zero offset\n", k, why);
    }
    return nullptr;
}

// ---- The full-size colour JPEG of a stack ----
constexpr int kJpegQuality = 90;
struct OutFile
{
    const char *path;
    FILE *f;
};
// The JPEG part is kept open across jobs (one write job per encoder strip): sd::open binds it to the mount, so after a
// quick card pull and remount a write never reaches a file of the new card (each write asks sd::live first).
bool outOpenJob(void *p)
{
    auto *o = static_cast<OutFile *>(p);
    o->f    = sd::open(o->path, "wb");
    if (!o->f)  // the night's STACKED folder (a stacked JPEG) is made on its first JPEG
    {
        char dir[kRunPathMax];
        const char *slash = std::strrchr(o->path, '/');
        std::snprintf(dir, sizeof(dir), "%.*s", slash ? static_cast<int>(slash - o->path) : 0, o->path);
        mkdir(dir, 0775);
        o->f = sd::open(o->path, "wb");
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
    return sd::live(w->f) && std::fwrite(w->data, 1, w->n, w->f) == w->n;
}
bool outCloseJob(void *p)
{
    return sd::close(static_cast<FILE *>(p));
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

// The stack FITS's rows for core/Stack StackLook (ADU, NaN as 0): one open per pass, then kLookChunk rows per card job
// read in order (no seek: FatFs keeps its place in the cluster chain) through the card buffer (only its first half while
// the encoder writes from the second) into a ring of kPrepRing rows. StackLook asks at most 14 rows below the furthest it asked, so the ring keeps a chunk + 14.
constexpr int kLookChunk = 32;
static_assert(kPrepRing >= kLookChunk + 14, "the ring keeps the rows StackLook may ask for again");
static_assert(kMemCardIoHalf >= static_cast<size_t>(kW) * 4, "half the card buffer holds a stack row");
struct LookRows
{
    const char *path;
    uint8_t *io;
    float *ring;
    FILE *f  = nullptr;  // kept across jobs (sd::open: bound to the mount, each read asks sd::live); read through its fd
    int next = 0;  // the next row to read
    int n    = 0;  // this job's rows
    bool ok  = true;
    uint32_t readMs = 0;
    size_t ioCap    = kMemCardIo;
    size_t head     = kFitsBlock;  // the stack's header bytes, as written (fitsHeader: one or two blocks)
};
bool lookOpenJob(void *p)
{
    auto *j        = static_cast<LookRows *>(p);
    j->f           = sd::open(j->path, "rb");
    const off_t at = static_cast<off_t>(j->head);
    return j->f && lseek(fileno(j->f), at, SEEK_SET) == at;  // POSIX reads, not stdio: big reads go straight to FatFs
}
bool lookReadJob(void *p)
{
    auto *j               = static_cast<LookRows *>(p);
    constexpr size_t kRow = static_cast<size_t>(kW) * 4;
    const int per         = static_cast<int>(j->ioCap / kRow);
    if (!sd::live(j->f))
        return false;
    for (int r = 0; r < j->n; r += per)
    {
        const int rows = j->n - r < per ? j->n - r : per;
        if (read(fileno(j->f), j->io, rows * kRow) != static_cast<ssize_t>(rows * kRow))
            return false;
        for (int i = 0; i < rows; ++i)
            calibMasterRows(j->io + i * kRow, kW, 0, j->ring + static_cast<size_t>((j->next + r + i) % kPrepRing) * kW);
    }
    return true;
}
bool lookCloseJob(void *p)
{
    auto *j = static_cast<LookRows *>(p);
    if (j->f)
        sd::close(j->f);
    j->f = nullptr;
    return true;
}
// nullptr once a read failed or the stack was stopped.
const float *lookRow(void *ctx, int y)
{
    auto &p = *static_cast<LookRows *>(ctx);
    const uint32_t r0 = millis();
    if (p.ok && !p.f && p.next == 0)
        p.ok = sd::job(lookOpenJob, &p);
    while (p.ok && p.next <= y)
    {
        p.n  = kH - p.next < kLookChunk ? kH - p.next : kLookChunk;
        p.ok = !stackCancelled() && sd::job(lookReadJob, &p);
        p.next += p.n;
    }
    p.readMs += millis() - r0;
    return p.ok ? p.ring + static_cast<size_t>(y % kPrepRing) * kW : nullptr;
}
bool lookBand(void *ctx, const uint8_t *rgb, int rows)
{
    return static_cast<JpegWriter *>(ctx)->addRows(rgb, static_cast<size_t>(3) * kW, rows);
}
// StackLook's work block (the sensor's valid area as its window) and its row ring (kPrepRing rows); core/MemBudget
// kMemStackJpeg.
constexpr size_t kLookWords = stackLookWords(kW, kCalibValidX0, kCalibValidY0, kCalibValidX1, kH);
static_assert(kMemStackJpeg == 4 * kLookWords + static_cast<size_t>(kPrepRing) * kW * 4 + kExifMax,
              "core/MemBudget kMemStackJpeg");

// The colour JPEG (core/Stack StackLook, tools/stack_jpeg_proto.py) from the stack FITS at fitsPath, three reads of it:
// the hot-pixel noise and the background model (not for a dark: its hot pixels and gradient are what it shows), the
// medians and the stretch, then the rows, encoded 16 at a time (core/Jpeg, 4:2:0) into the card buffer's second half.
// `gain`: the white balance's (1 for a dark). `moon`: the Moon look (core/Stack StackLook::moon), with the dark's skip of
// the model and the hot fix. Returns nullptr or an error token; `info` gets the log's numbers, `times`
// each pass's time (two session.txt lines: logf cuts at 255 characters).
const char *colourJpeg(Stacker &s, const char *fitsPath, size_t head, const char *jpgPath, bool dark, bool moon,
                       const float gain[3],
                       const FitsHeader &fh, size_t &bytes, char *info, size_t infoCap, char *times, size_t timesCap)
{
    constexpr size_t kOut = kMemCardIo - kMemCardIoHalf;
    BufSet bufs(mem::port());
    auto *work   = bufs.get<uint32_t>(kLookWords, MemKind::Psram);
    auto *ring   = bufs.get<float>(static_cast<size_t>(kPrepRing) * kW, MemKind::Psram);
    auto *app1   = bufs.get<uint8_t>(kExifMax, MemKind::Psram);  // the EXIF block from the stack FITS header (core/Exif)
    const size_t app1Len = app1 ? exifApp1(fh, app1, kExifMax) : 0;
    uint8_t *out = s.io + kMemCardIoHalf;
    const char *error = nullptr;
    StackLook l;
    if (!bufs.ok())
        error = "lowmem";
    else if (!stackLookBegin(l, kW, kH, kCalibValidX0, kCalibValidY0, kCalibValidX1, kH, work))
        error = "window";
    l.moon = moon;
    for (int c = 0; c < 3; ++c)
        l.gain[c] = gain[c];
    LookRows rows{fitsPath, s.io, ring};
    rows.head = head;
    const auto failed = [&](const LookRows &p) { return stackCancelled() ? "stopped" : !p.ok ? "read" : "card"; };
    uint32_t ms[3] = {0, 0, 0}, readMs = 0;
    uint32_t t = millis();
    if (!error && !dark && !moon)
    {
        LookRows p = rows;
        for (int y = 0; y < kH && !error; ++y)
        {
            const float *r = lookRow(&p, y);
            if (r)
                stackLookAdd(l, r, 1);
            else
                error = failed(p);
        }
        stackLookEnd(l);
        sd::job(lookCloseJob, &p);
        readMs += p.readMs;
    }
    ms[0] = millis() - t;
    t     = millis();
    if (!error)
    {
        LookRows p = rows;
        if (!stackLookStats(l, lookRow, &p))
            error = failed(p);
        sd::job(lookCloseJob, &p);
        readMs += p.readMs;
    }
    ms[1] = millis() - t;
    t     = millis();
    OutFile of{jpgPath, nullptr};
    if (!error && !sd::job(outOpenJob, &of))
        error = "card";
    JpegSinkCtx ctx{of.f, 0};
    JpegWriter jw;
    if (!error && !jw.begin(kW, kH, kJpegQuality, out, kOut, jpegSink, &ctx, true,  // 4:2:0: the colour is smooth
                            app1Len ? app1 : nullptr, app1Len))
        error = "card";
    if (!error)
    {
        LookRows p = rows;
        p.ioCap    = kMemCardIoHalf;  // the encoder's output is the second half
        if (!stackLookRows(l, lookRow, &p, lookBand, &jw))
            error = failed(p);
        sd::job(lookCloseJob, &p);
        readMs += p.readMs;
    }
    if (!error && !jw.end())
        error = "card";
    if (of.f && !sd::job(outCloseJob, of.f) && !error)
        error = "card";
    ms[2] = millis() - t;
    bytes = ctx.bytes;
    std::snprintf(info, infoCap,
                  "hot fix %s%lu px (noise %.2f/%.2f/%.2f/%.2f ADU), background model %s, medians %.2f/%.2f/%.2f ADU, "
                  "noise %.3f ADU, white %.1f ADU; stretch black %.2f white %.1f midtone %.3f",
                  l.hot ? "" : "off ", static_cast<unsigned long>(l.hotFixed), l.hotSigma[0], l.hotSigma[1],
                  l.hotSigma[2], l.hotSigma[3], l.bg ? "on" : "off", l.median[0], l.median[1], l.median[2], l.sigma,
                  l.white, l.st.lo, l.st.hi, l.st.m);
    std::snprintf(times, timesCap, "passes %lu/%lu/%lu ms (reads %lu ms)", static_cast<unsigned long>(ms[0]),
                  static_cast<unsigned long>(ms[1]), static_cast<unsigned long>(ms[2]),
                  static_cast<unsigned long>(readMs));
    return error;
}

// The stack's rows out (core/Calib CalibEmit): the level sum, the colour preview, then the FITS (mean ADU / 255,
// big-endian, written in place over the rows) appended through the card buffer.
struct EmitCtx
{
    Stacker *s;
    const char *fitsPath;
    uint16_t *prev;
    double total;      // the stack's level sum (session.txt)
    uint32_t writeMs;
};
bool stackEmit(void *c, int y0, float *rows, int n)
{
    auto &e        = *static_cast<EmitCtx *>(c);
    const size_t m = static_cast<size_t>(n) * kW;
    for (size_t i = 0; i < m; ++i)
        e.total += rows[i];
    for (int g = 0; g < n / kCell; ++g)
        stackPreviewRow(rows + static_cast<size_t>(g) * kCell * kW, kW, kW,
                        e.prev + static_cast<size_t>(y0 / kCell + g) * kBinW * 3, kCell);
    for (size_t i = 0; i < m; ++i)
        rows[i] /= 255.0f;
    fitsRowF32(rows, m, reinterpret_cast<uint8_t *>(rows));  // in place: each value's 4 bytes replace it
    WriteJob w{e.fitsPath, "ab", reinterpret_cast<const uint8_t *>(rows), m * 4, e.s->io, kIoRows * kRowBytes};
    const uint32_t w0 = millis();
    const bool put    = sd::job(writeJob, &w);
    e.writeMs += millis() - w0;
    return put;
}

float secs(uint32_t ms) { return ms / 1000.0f; }

// The sky meter (m18, plans/archive/m18-sky-meter/design.md "Session end"): a light session's last frame, calibrated as the stack
// calibrates it (L - bias - k (D - bias), its own k; no master: raw, the pedestal in), solved and measured in the solve
// task (solve::sky), before the stack, so the stack FITS, the JPEG's EXIF and the text get it in their one pass. A frame
// that does not solve or gives too few stars falls back to the one before it, up to three times, all within
// cfg::kSkyMaxMs (past it: the last reason). Never fails the stack: any failure is a SKYERR reason. Its buffers
// (~1.8 MB PSRAM) are gone before the stack's are taken.
constexpr int kSkyRows = 64;  // stored rows per card read (even)
SkyCards skyMeasure(Stacker &s, bool calib, const char *darkPath, float bias)
{
    const int N = s.job.frames;
    if (const char *e = solve::skyCheck())  // no pixel scale or catalog: no frame read for nothing
    {
        bool fallback = false;
        logf(s, "sky meter: %s, not measured\n", e);
        return skyCardsErr(skyReasonOf(e, fallback));
    }
    BufSet b(mem::port());
    auto *lum = b.get<float>(static_cast<size_t>(kBinW) * kBinH, MemKind::Psram);
    auto *L   = b.get<uint8_t>(static_cast<size_t>(kSkyRows) * kW, MemKind::Psram);
    auto *C   = b.get<float>(static_cast<size_t>(kSkyRows) * kW, MemKind::Psram);
    auto *D   = calib ? b.get<uint16_t>(static_cast<size_t>(kSkyRows) * kW, MemKind::Psram) : nullptr;
    if (!b.ok())
    {
        logf(s, "sky meter: no memory, not measured\n");
        return skyCardsErr("nosolve");
    }
    const uint8_t loc = benchShotLoc(s.job.req.loc, optics::location());  // a sky test's own choice replaces the global
    const bool whole  = skyWholeAlt(loc);  // else only the 10-degree band
    const nights::Site &site = s.job.req.site;  // the real site, for the altitude and flags only: never written
    RaDec hint{};
    const bool hasHint = skyPointing(s.job.objRa, s.job.objDec, hint);
    SkyCards out      = skyCardsErr("nosolve");
    const uint32_t until = millis() + cfg::kSkyMaxMs;  // one budget for every frame tried (wind, a moved mount: nomatch)
    for (int k = N; k >= 1 && k > N - kSkyFrames && !stackCancelled(); --k)
    {
        if (k < N && static_cast<int32_t>(millis() - until) > 0)
        {
            logf(s, "sky meter: %u s spent, frame %04d not tried\n", static_cast<unsigned>(cfg::kSkyMaxMs / 1000), k);
            break;
        }
        Star stars[kMaxStars];
        int ns = 0;
        portENTER_CRITICAL(&lock);
        if (skyStarK[k % kSkyFrames] == k)
        {
            ns = skyStarN[k % kSkyFrames];
            std::memcpy(stars, skyStar[k % kSkyFrames], sizeof(Star) * ns);
        }
        portEXIT_CRITICAL(&lock);
        bool ok = true;
        for (int y0 = 0; ok && y0 < kH; y0 += kSkyRows)
        {
            const int n = kH - y0 < kSkyRows ? kH - y0 : kSkyRows;
            ok          = readRows(s, k, y0, n, L, y0 == 0 ? stackHdr : nullptr);
            DarkReadJob dr{darkPath, y0, n, D, s.io, kIoRows * kRowBytes};
            ok = ok && (!D || sd::job(darkReadJob, &dr));
            if (ok)
                calibApply(L, D, static_cast<size_t>(n) * kW, bias, D ? s.job.info[k - 1].k : 0, C);
            for (int r = 0; ok && r < n; r += 2)
                skyLumRows(L + static_cast<size_t>(r) * kW, C + static_cast<size_t>(r) * kW, kW, y0 + r,
                           lum + static_cast<size_t>((y0 + r) / 2) * kBinW);
        }
        // The frame's own time (Moon, twilight, altitude), from its DATE-OBS.
        char v[72], compact[20];
        double jd = 0;
        if (!ok || !fitsCard(stackHdr, kFitsHeaderMax, "DATE-OBS", v, sizeof(v)) ||
            !sessionTimeOfFits(v, compact, sizeof(compact)) || !solveJd(compact, jd))
            jd = 0;
        bool fallback = false;
        const char *e = ok ? nullptr : "frame";  // an unreadable frame: the one before it
        solve::SkyGot g{};
        if (ok)
        {
            const solve::SkyAsk a{stars, ns, lum, kBinW, kBinH, static_cast<float>(s.job.exposure), D != nullptr,
                                  hasHint, hint, jd, site.known && site.latKnown, site.latNorth, site.lonEast};
            e = solve::sky(a, g, stackCancelled, until);
        }
        if (e && k < N && std::strcmp(e, "stopped") == 0)  // the budget ran out in a fall-back: the reason before it stays
        {
            logf(s, "sky meter: frame %04d: stopped\n", k);
            break;
        }
        if (e)
        {
            out      = skyCardsErr(skyReasonOf(e, fallback));
            fallback = fallback || !ok;
            logf(s, "sky meter: frame %04d: %s%s\n", k, e, hasHint ? "" : " (no pointing in the frames: the mount's)");
        }
        else
        {
            out      = skyCardsOf(g.phot, benchAlt(s.job.req.bench, loc, g.altDeg), whole);
            fallback = !g.phot.ok && std::strcmp(g.phot.reason, "fewstars") == 0;
            logf(s, "sky meter: frame %04d: %d matched pairs %.2f cells rms off the catalog projection, %d catalog "
                    "stars, %d in the zero point%s%s (solve task left %u B)\n",
                 k, g.pairs, static_cast<double>(g.pairRmsCells), g.catStars, g.phot.nStars,
                 g.phot.reason[0] ? ", " : "", g.phot.reason, g.stackLeft);
        }
        if (!fallback)
            break;
    }
    return out;
}

// The stack (design §5.1, §5.3, §5.5): strips of R rows (core/MemBudget memStackRows); per frame and strip its rows
// calibrated (L - bias - k X, the master's hot list repaired) where the session was calibrated against a master that still
// matches, shifted, into the N-frame strip buffer; the strip combined (sigma clip, or the mean for N <= 4 or without a
// temporal sigma; two passes over 50 frames); the stack rule one part behind (core/Calib calibRuleAdd); the FITS, the
// preview and at the end the colour JPEG. A dark run's frames are combined raw (no alignment, calibration or rule): the
// master dark.
// `s.job` is the job as queued (stackRun's one copy); a re-stack's scan fills in its frames, info and hot list.
void stack(Stacker &s)
{
    const StackJob &job = s.job;
    const bool restack  = job.info == nullptr;  // before restackScan gives it a frame list
    if (const char *no = job.info ? nullptr : notBinnedRun(job))
    {
        blog::printf("session %s: re-stack refused: %s (its files stay as they are)\n", job.id, no);
        setState(SessionState::Failed, no);
        return;
    }
    runPath("/sd/", nights::RunFile::Text, job.dir, job.id, 0, s.logPath, sizeof(s.logPath));
    if (job.info == nullptr)
    {
        // A re-stack appends its own block (dark=/master=, frames_kept, frames_dropped, stack=) after the first one: a
        // key=value reader takes the last value of a key. The block starts with restack=<UTC> (Iris's clock, else
        // "none").
        char line[48], iso[24];
        const int64_t ms = sntp::utcMs();
        std::snprintf(line, sizeof(line), "restack=%s\n",
                      ms > 0 && nights::isoOf(static_cast<uint32_t>(ms / 1000), iso, sizeof(iso)) ? iso : "none");
        appendText(s.logPath, line);
        // A sky test run keeps its own location (its last `bench:` line), never wider than today's setting.
        BenchRead br{s.logPath};
        if (sd::job(benchReadJob, &br) && br.found)
        {
            s.job.req.bench      = true;
            s.job.req.loc        = br.info.loc;
            s.job.req.benchAt.ver = br.info.ver;  // its own version (0: none), never today's kBenchVer
        }
        ModeRead mr{s.logPath};
        if (sd::job(modeReadJob, &mr) && mr.found && mr.mode == SessionMode::Moon)
        {
            s.job.req.mode = SessionMode::Moon;  // any other run's re-stack stays as it was
            portENTER_CRITICAL(&lock);
            curMode = SessionMode::Moon;  // Last stack shows it as a Moon run (ms)
            portEXIT_CRITICAL(&lock);
        }
    }
    // A Moon run (m23): no master, sky meter or stack rule, aligned on the disc, the Moon look.
    const bool moon = s.job.req.mode == SessionMode::Moon;
    const uint32_t t0 = millis();
    uint32_t readMs = 0, readBytes = 0, calibMs = 0, combMs = 0, ruleMs = 0;
    // Every buffer of the stack is the set's (freed on every path out); the session's card buffer, frame list and hot list
    // come with the job, adopted before anything else is taken (bench check: DMA largest in `heap stack end` against the
    // session's `heap session start`).
    BufSet bufs(mem::port());
    if (!job.ioReserve)
        bufs.adopt(job.io);
    bufs.adopt(job.info);
    bufs.adopt(job.hot);
    s.io              = job.io ? job.io : bufs.get<uint8_t>(kMemCardIo, MemKind::Dma);
    const char *error = bufs.ok() ? nullptr : "lowmem";
    static char memLine[256];  // stack task only (off its 8 KB stack)
    if (!error && s.job.info == nullptr)
        error = restackScan(s, bufs);
    const int N       = s.job.frames;
    const bool isDark = s.job.req.dark;
    if (!error && restack && isDark)  // the bias the run measured (its text): with it the re-stack makes the master
    {
        BiasJob bj{s.logPath};
        if (sd::job(biasJob, &bj) && bj.bias >= 0)
        {
            s.job.bias = bj.bias;
            logf(s, "re-stack: bias %.2f ADU from the run's text\n", bj.bias);
        }
    }
    bool fitsStarted  = false;
    bool jpgStarted   = false;  // this stack wrote jpgPart (only then may it remove it: a kept one is the only copy)
    // The stack FITS and JPEG are written as <name>.part and renamed once both are whole: a cut, failed or stopped
    // stack never touches the run's earlier ones (core/SdCheck removes a part left by a power cut).
    char fitsFinal[kRunPathMax], fitsPath[kRunPathMax + 8], jpgPath[kRunPathMax], jpgPart[kRunPathMax + 8],
        jpgRel[kRunFileMax], darkFile[40] = "";
    FitsHeader fh{};  // kept: the header is written again at the end with the HISTORY cards
    char fhDate[24];
    char *const hdr = stackHdr;
    size_t hn       = 0;
    runPath("/sd/", nights::RunFile::StackFits, job.dir, job.id, 0, fitsFinal, sizeof(fitsFinal));
    // Master darks: a dark session's stack is the master dark for its exposure and gain (no alignment: the sensor's
    // own pixels); a light stack calibrates against the matching one, per frame at the sensor pixel, before the shift.
    char darkPath[96] = "";
    bool masterNew    = false;  // a dark run whose stack replaces the master (written as <master>.part, swapped at the end)
    bool masterOk     = false;  // a light run's master matches (and was made after the exposure fix)
    float bias        = 0;      // its OACBIAS, ADU
    // The camera temperature (hw/CamTemp): the frames' readings (min / median / max for the session text; a dark run's
    // master is keyed by their median, known only now that every frame is taken) and a light run's master (core/Session
    // pickMaster: the camera task's for a session, whose prep it is; picked here for a re-stack).
    // No reading on any frame (the sensor Off): no buffer, notemp as before. No memory for the copy: notemp too, logged
    // (never a failed stack for it).
    TempStats temps{0, 0, 0, 0};
    bool anyReading = false;
    for (int k = 0; !error && !anyReading && k < N; ++k)
        anyReading = std::isfinite(s.job.info[k].ccd);
    if (anyReading)
    {
        auto *tc = bufs.maybe<float>(N, MemKind::Psram);
        for (int k = 0; tc && k < N; ++k)
            tc[k] = s.job.info[k].ccd;
        if (tc)
            temps = tempStats(tc, N);
        else
            logf(s, "camera temperature: no memory for the readings' median, this stack keyed %s\n", kTempKeyNone);
        bufs.drop(tc);
    }
    char darkKey[12];  // a dark run's master key
    tempKey(temps.n > 0, temps.med, darkKey, sizeof(darkKey));
    const MasterPick pick = isDark || error || moon ? MasterPick{"", 0, false}
                            : restack       ? pickMaster(s.job.exposure, s.job.gain, s.job.tempKey, masterOnCard, nullptr)
                                            : s.job.pick;
    // No pick: darkFile is the own step's name, so `there` below answers as before (a cut file counts as there).
    const bool ownStep = !pick.found || std::strcmp(pick.key, s.job.tempKey) == 0;
    if (!error && (moon || !darkName(s.job.exposure, s.job.gain, isDark ? darkKey : pick.found ? pick.key : s.job.tempKey,
                                     darkFile, sizeof(darkFile))))
        darkFile[0] = '\0';
    if (!error && darkFile[0])
        std::snprintf(darkPath, sizeof(darkPath), "/sd/OAC/DARKS/%s", darkFile);
    if (!error && isDark)
    {
        if (!darkPath[0] || !sd::job(darkDirJob, nullptr))
            error = "card";
        else
        {
            // The master is replaced when this run has at least as many frames as its STACKCNT (none or no count: 0).
            char *const ohdr = stackHdr;  // a master: one block (fitsHasEnd and the cards read only it)
            char cnt[24];
            ReadJob rj{darkPath, 0, 0, nullptr, s.io, ohdr};
            StatJob st{darkPath, -1};
            // Missing only when stat says ENOENT (another error is the card's: the master may be there, so its header
            // is read). Missing with its .part there: a failed swap's part, the only copy until the mount check puts it
            // back; this run's stack must not overwrite it (core/Darks masterSwapOk).
            MasterSeen seen;
            seen.statErr      = !sd::job(statJob, &st) ? EIO : st.size >= 0 ? 0 : st.err;
            const bool absent = seen.statErr == ENOENT;
            char partPath[sizeof(darkPath) + 8];
            std::snprintf(partPath, sizeof(partPath), "%s.part", darkPath);
            StatJob pj{partPath, -1};
            seen.partWaits = absent && (!sd::job(statJob, &pj) || pj.size >= 0 || pj.err != ENOENT);
            // A master of a whole header block that cannot be read is kept (a card error: its count is unknown, never
            // replace it blind). One shorter than a block, or whose header has no END card, is no master (haveMaster
            // calls it missing): it is replaced.
            const bool tooShort   = !absent && st.size >= 0 && st.size < static_cast<long>(kFitsBlock);  // a master is one block
            const bool unreadable = !absent && !tooShort && !sd::job(readJob, &rj);
            const bool noEnd      = !absent && !tooShort && !unreadable && !fitsHasEnd(ohdr, kFitsBlock);
            const int oldN = !absent && !tooShort && !unreadable && !noEnd &&
                                     fitsCard(ohdr, kFitsBlock, "STACKCNT", cnt, sizeof(cnt))
                                 ? std::atoi(cnt)
                                 : 0;
            seen.unreadable = unreadable;
            seen.count      = oldN;
            // A re-stack has only the bias its run's text kept (the bias frames are never saved), makes a master only
            // from a whole run, and replaces one only from a run newer than the one that made it (its DATE-OBS; core/Darks
            // restackMakesMaster): else the master stays and the stack lands in the run folder.
            char made[24] = "", madeC[17] = "";
            const bool masterThere  = !absent && !tooShort && !noEnd;
            const uint32_t madeUtc  = masterThere && fitsCard(ohdr, kFitsBlock, "DATE-OBS", made, sizeof(made)) &&
                                             sessionTimeOfFits(made, madeC, sizeof(madeC))
                                         ? nights::utcOfCompact(madeC)
                                         : 0;
            const bool whole        = restackMakesMaster(s.job.id, N, s.job.bias, false, 0);
            const bool noBias       = restack && !restackMakesMaster(s.job.id, N, s.job.bias, masterThere, madeUtc);
            masterNew               = masterSwapOk(seen, noBias, N);
            if (!unreadable && noBias)
                logf(s, "master kept: %s, OAC/DARKS/%s stays\n",
                     s.job.bias < 0 ? "no bias in the run's text"
                     : !whole       ? "fewer frames than the run's name counts"
                                    : "this run is not newer than the one that made the master",
                     darkFile);
            else if (seen.partWaits)  // fitsPath stays the run's own: the stack lands in the run folder
                logf(s, "master kept: OAC/DARKS/%s.part (a failed swap's, the only copy) waits for the card check at "
                        "the next mount\n",
                     darkFile);
            if (masterNew && (tooShort || noEnd))
                logf(s, "master replaced: OAC/DARKS/%s was %s\n", darkFile,
                     tooShort ? "shorter than a FITS header block" : "a header with no END card");
            if (unreadable)  // fitsPath stays the run's own: the stack lands in the run folder
                logf(s, "master kept: OAC/DARKS/%s could not be read\n", darkFile);
            else if (masterNew)
            {
                std::snprintf(fitsFinal, sizeof(fitsFinal), "%s", darkPath);
                logf(s, "dark session: no alignment; the stack is the master dark OAC/DARKS/%s\n", darkFile);
            }
            else if (!noBias && !seen.partWaits)  // fitsPath stays the run's own: the stack lands in the run folder
                logf(s, "master kept: OAC/DARKS/%s has %d frames\n", darkFile, oldN);
        }
    }
    else if (!error && darkPath[0] && exposureWasCut(s.job.vts, s.job.exposure))
        logf(s, "dark: these frames were made before the exposure fix (their real exposure is shorter than named), OAC/DARKS/%s not subtracted\n",
             darkFile);
    else if (!error && darkPath[0])
    {
        char *const dhdr = stackHdr;  // a master: one block
        ReadJob r{darkPath, 0, 0, nullptr, s.io, dhdr};
        long size = 0;
        char v[24];
        const bool there   = fileSize(darkPath, size);
        const bool readOk = there && size >= static_cast<long>(kFitsBlock + static_cast<size_t>(kW) * kH * 4) &&
                            sd::job(readJob, &r);
        if (!restack)  // the session's own stack: the dark advice reads it (haveMaster's rule, its own step's master)
        {
            portENTER_CRITICAL(&lock);
            curMasterThere = ownStep && there && (!readOk || darkCurrent(dhdr, kFitsBlock));  // a master from before the fix is missing
            portEXIT_CRITICAL(&lock);
        }
        masterOk = pick.found && readOk && darkMatches(dhdr, kFitsBlock, s.job.exposure, s.job.gain, kW, kH, pick.key);
        if (pick.found && !ownStep)
            logf(s, "dark: no master of this run's step %s, OAC/DARKS/%s is %d C away\n", s.job.tempKey, darkFile,
                 pick.gapC);
        if (masterOk && fitsCard(dhdr, kFitsBlock, "OACBIAS", v, sizeof(v)))
            bias = static_cast<float>(std::atof(v));
        else if (masterOk)  // a master with no bias card: the raw black, as the camera task's calibration takes it
        {
            bias = static_cast<float>(kAutoBlackAdu);
            logf(s, "dark: OAC/DARKS/%s has no OACBIAS, bias %.0f ADU assumed\n", darkFile, bias);
        }
        if (!there)
            logf(s, "dark: none (no OAC/DARKS/%s), not calibrated\n", darkFile);
        else if (!masterOk)
            logf(s,
                 "dark: OAC/DARKS/%s does not match this session (size, exposure, gain, type, mode, temperature, or "
                 "made before the exposure fix), not calibrated\n",
                 darkFile);
    }
    if (!restack && !isDark && !masterOk)  // the status names only a master that was subtracted (the advice's "used")
    {
        portENTER_CRITICAL(&lock);
        curUsed[0] = '\0';
        curGap     = 0;
        portEXIT_CRITICAL(&lock);
    }
    if (!error && restack)
    {
        error = moon ? restackMoon(s) : restackPass1(s, bufs, masterOk ? darkPath : nullptr, bias);
        if (!error)
            logf(s, moon ? "re-stack: %d Moon frames found, aligned on the disc from the files\n"
                         : "re-stack: %d frames found, k, sigma and alignment from the files\n",
                 N);
    }
    for (int k = 0; !error && isDark && k < N; ++k)  // a dark run: the sensor's own pixels, never shifted (k, sigma kept)
    {
        s.job.info[k].dx = s.job.info[k].dy = 0;
        s.job.info[k].aligned = false;
    }
    // Calibrated where the session (or pass 1) prepared the master (the hot list is the sign) and it still matches.
    // A matching master left off (offWhy: HISTORY, session.txt dark=off:..., a WARNING line) is never "no master".
    bool calib = !error && !isDark && masterOk && s.job.hot != nullptr;
    char offWhy[32] = "";
    if (!error && !isDark && masterOk && !calib)
    {
        std::snprintf(offWhy, sizeof(offWhy), "no master prep");
        logf(s, "WARNING: dark: the frames were not calibrated (no master prep), OAC/DARKS/%s not applied\n", darkFile);
    }
    int dyMin = 0, dyMax = 0;
    if (calib)
    {
        for (int k = 0; k < N; ++k)
        {
            dyMin = s.job.info[k].dy < dyMin ? s.job.info[k].dy : dyMin;
            dyMax = s.job.info[k].dy > dyMax ? s.job.info[k].dy : dyMax;
        }
        if (dyMax - dyMin + 8 > kMemStackDrift)
        {
            logf(s, "WARNING: dark: frames drift %d rows, more than %d: OAC/DARKS/%s not applied\n", dyMax - dyMin,
                 kMemStackDrift - 8, darkFile);
            std::snprintf(offWhy, sizeof(offWhy), "drift %d rows", dyMax - dyMin);
            calib = false;
        }
    }
    // The sky meter (m18): measured now, before the strip buffers are taken, or a re-stack's copy of the text's line; kept
    // beside fh (the header is written again with the HISTORY cards, the EXIF is built from it).
    SkyCards sky;
    if (!error && !isDark && !restack && !moon)  // a Moon run has none: its moon: line (capture) in its place
    {
        sky = skyMeasure(s, calib, darkPath, bias);
        portENTER_CRITICAL(&lock);
        std::memcpy(curSkyErr, sky.err, sizeof(curSkyErr));
        portEXIT_CRITICAL(&lock);
        char line[200];
        if (skyLine(sky, line, sizeof(line)))
            logf(s, "%s", line);
    }
    else if (!error && !isDark && !moon)
    {
        const uint8_t loc = benchLoc(s.job.req.loc, optics::location());
        SkyRead sr{s.logPath, skyWholeAlt(loc), {}};
        if (sd::job(skyReadJob, &sr) && sr.found)
        {
            sky = sr.cards;
            if (s.job.req.bench && loc == kLocOff)  // a test run with off: no altitude (core/Bench benchAlt; the card is untrusted)
                sky.alt = sky.altBand = kSkyAltNone;
            logf(s, "re-stack: sky values copied from the session text\n");
        }
    }
    // The strip loop's buffers (core/MemBudget memStackPsram); a re-stack's pass 1 is gone by now.
    const int R    = memStackRows(N);
    const bool two = N > 50;
    auto *vbuf     = error ? nullptr : bufs.get<uint8_t>(memStackStrip(N), MemKind::Psram);
    auto *darkBuf  = calib ? bufs.maybe<uint16_t>(static_cast<size_t>(R + kMemStackDrift) * kW, MemKind::Psram) : nullptr;
    auto *C        = bufs.get<float>(static_cast<size_t>(R + 8) * kW, MemKind::Psram);
    auto *L        = bufs.get<uint8_t>(static_cast<size_t>(R + 8) * kW, MemKind::Psram);
    auto *S        = bufs.get<float>(calibRuleCap(R) * kW, MemKind::Psram);
    auto *freeBits = bufs.get<uint8_t>(static_cast<size_t>(kW) * kH / 8, MemKind::Psram);
    auto *work     = bufs.get<int64_t>(calibWorkWords(kW), MemKind::Psram);
    auto *scratch  = bufs.get<float>(std::max(static_cast<size_t>(R) * kW / 5 + 1, static_cast<size_t>(3) * kW), MemKind::Psram);
    auto *mask     = bufs.get<uint8_t>((static_cast<size_t>(R + 4) * kW + 7) / 8, MemKind::Psram);
    auto *flags    = bufs.get<uint8_t>(kMemStackHotCap, MemKind::Psram);
    auto *rep      = bufs.get<uint32_t>(N > 0 ? N : 1, MemKind::PsramZero);  // list repairs per frame
    auto *prev     = bufs.get<uint16_t>(static_cast<size_t>(3) * kBinW * kBinH, MemKind::Psram);
    auto *crops    = bufs.get<uint8_t>(kMemStackCrops, MemKind::PsramZero);
    auto *cropA    = reinterpret_cast<float *>(crops);  // odd frames
    auto *cropB    = cropA + kCrop * kCrop;              // even
    auto *crop1    = reinterpret_cast<uint8_t *>(cropB + kCrop * kCrop);  // frames 1 and 2
    mem::log("stack buffers taken", memLine, sizeof(memLine));
    appendText(s.logPath, memLine);
    if (!error && !bufs.ok())
        error = "lowmem";
    if (calib && !darkBuf)
    {
        logf(s, "WARNING: dark: no memory for OAC/DARKS/%s, not applied\n", darkFile);
        std::snprintf(offWhy, sizeof(offWhy), "no memory");
        calib = false;
    }
    if (!error && calib)
        logf(s, "dark: calibrating with OAC/DARKS/%s (bias %.2f, k per frame, its hot list of %u pixels) at each "
                "frame's sensor pixels\n",
             darkFile, bias, static_cast<unsigned>(s.job.nHot));
    std::snprintf(fitsPath, sizeof(fitsPath), "%s.part", fitsFinal);
    runPath("/sd/", nights::RunFile::StackJpg, job.dir, job.id, 0, jpgPath, sizeof(jpgPath));
    std::snprintf(jpgPart, sizeof(jpgPart), "%s.part", jpgPath);
    runPath("", nights::RunFile::StackJpg, job.dir, job.id, 0, jpgRel, sizeof(jpgRel));
    if (!error)  // a failed swap's part that is the only copy: never written over or removed (core/Session)
    {
        StatJob fp{fitsPath, -1}, ff{fitsFinal, -1}, jp{jpgPart, -1}, jf{jpgPath, -1};
        if (!sd::job(statJob, &fp) || !sd::job(statJob, &ff) || !sd::job(statJob, &jp) || !sd::job(statJob, &jf))
            error = "card";
        else if (stackPartWaits(fp.size, fp.err, ff.size) || stackPartWaits(jp.size, jp.err, jf.size))
        {
            error = "kept";
            logf(s, "stack refused: %s is the only copy of this run's stack (a failed swap kept it); the card check "
                    "at the next mount puts it back, then re-stack\n",
                 stackPartWaits(fp.size, fp.err, ff.size) ? fitsPath + 4 : jpgPart + 4);
        }
    }
    if (!error)
    {
        int aligned = 0, stars0 = s.job.info[0].stars;
        for (int k = 0; k < N; ++k)
            aligned += s.job.info[k].aligned;
        if (isDark)
            logf(s, "stack: %d dark frames, combined raw (no alignment, calibration or stack rule)\n", N);
        else if (moon)
            logf(s, "stack: %d Moon frames aligned on the disc centroid (no dark, no stack rule)\n", N);
        else if (stars0 < 3)
            logf(s, "stack: %d frames; the first frame has %d star(s), fewer than 3: no alignment, zero offsets\n", N,
                 stars0);
        else
            logf(s, "stack: %d frames, %d aligned to frame 1, the rest at zero offset\n", N, aligned);
        for (int k = 0; k < N && !isDark && !moon; ++k)
            if (!s.job.info[k].aligned && stars0 >= 3 && k > 0)
                logf(s, "frame %04d: not aligned (%u stars), zero offset\n", k + 1, s.job.info[k].stars);
        // Header, then strips.
        fh = FitsHeader{-32, kW, kH, s.job.exposure, s.job.gain, nullptr, s.job.req.target, kBayer,
                        isDark ? "DARK" : "LIGHT", N, nullptr, software(), nullptr,
                        s.job.optics.focalLen > 0 && !isDark ? &s.job.optics : nullptr, s.job.vts, kModeKey,
                        isDark ? darkKey : s.job.tempKey};
        // A master's bias is its run's (capture()'s bias frames); a light stack's is the master's it was calibrated with.
        // The die is the frames' mean, or for a re-stack the one at stack time.
        fh.bias = isDark ? s.job.bias : calib ? bias : -1;
        fh.die  = s.job.die >= 0 ? s.job.die : dieNow.load();
        fh.ccd  = temps.n > 0 ? ccdRound(temps.med) : NAN;  // the frames' median reading (m30), as the dark master's key
        fh.binning = kB2.bin;
        if (!isDark)  // a master carries neither
        {
            fh.objRa   = s.job.objRa[0] ? s.job.objRa : nullptr;
            fh.objDec  = s.job.objDec[0] ? s.job.objDec : nullptr;
            fh.hasLat  = s.job.site.hasLat;
            fh.hasLon  = s.job.site.hasLon;
            fh.siteLat = s.job.site.lat;
            fh.siteLon = s.job.site.lon;
        }
        if (s.job.req.time[0] && fitsDate(s.job.req.time, fhDate, sizeof(fhDate)))
            fh.dateObs = fhDate;
        fh.sky = &sky;  // written when it has a measurement (a dark run's never has)
        static char benchVer[24];  // the stack task only; fh is written again at the end (HISTORY), so it must outlive this
        if (s.job.req.bench)  // a sky test's stack (a re-stack: the run's own version, read from its text above)
            fh.benchVer = benchVerText(s.job.req.benchAt.ver, benchVer, sizeof(benchVer));
        hn = fitsHeader(fh, hdr, kFitsHeaderMax);
        WriteJob w{fitsPath, "wb", reinterpret_cast<const uint8_t *>(hdr), hn, s.io, kIoRows * kRowBytes};
        fitsStarted = hn > 0;  // from here a failure leaves a cut part (removed below; the earlier stack stays)
        if (hn == 0 || !sd::job(writeJob, &w))
            error = "card";
    }
    // The combine's floor: the run's temporal sigma; not measured: every value kept (the plain mean, never a clip with
    // a zero floor, which would drop every value off the median of 8-bit data).
    const float ts         = s.job.temporalSigma;
    const StackComb comb   = N <= 4 ? StackComb::Small : ts > 0 ? StackComb::Clip : StackComb::NoSigma;
    const float floorAdu   = ts > 0 ? ts : 1e30f;
    if (!error && comb == StackComb::NoSigma)
        logf(s, "combine: no temporal sigma measured, plain mean\n");
    if (!error)
        calibFreeMask(kW, kH, s.job.ref, s.job.nRef, freeBits);
    CalibRuleRun rr{kW, kH, R, S, freeBits, work, mask, scratch, C};  // out = C: free while the rule runs
    EmitCtx ec{&s, fitsPath, prev, 0, 0};
    // Two passes (N > 50): the sums and one frame's strip carved from the strip buffer.
    const size_t px = static_cast<size_t>(R) * kW;
    auto *mean = reinterpret_cast<float *>(vbuf), *m2 = mean + px, *sum = m2 + px;
    auto *cnt = reinterpret_cast<uint16_t *>(sum + px), *kept = cnt + px;
    auto *one = reinterpret_cast<int16_t *>(kept + px);
    const int cx = (kW - kCrop) / 2 & ~1, cy = (kH - kCrop) / 2 & ~1;
    const int halves = N - N % 2;  // odd/even halves of equal size
    uint64_t values = 0, rejected = 0;
    for (int y0 = 0; !error && y0 < kH; y0 += R)
    {
        const int n    = kH - y0 < R ? kH - y0 : R;
        const size_t m = static_cast<size_t>(n) * kW;
        // The master rows every frame of this strip needs (frame rows y0 + dyMin - 4 .. y0 + n + dyMax + 4).
        const int d0 = y0 + dyMin - 4 < 0 ? 0 : y0 + dyMin - 4;
        const int d1 = y0 + n + dyMax + 4 > kH ? kH : y0 + n + dyMax + 4;
        if (calib)
        {
            DarkReadJob dr{darkPath, d0, d1 - d0, darkBuf, s.io, kIoRows * kRowBytes};
            const uint32_t r0 = millis();
            if (!sd::job(darkReadJob, &dr))
                error = "dark";
            readMs += millis() - r0;
            readBytes += static_cast<uint32_t>(d1 - d0) * kW * 4;
        }
        if (two)
            std::memset(vbuf, 0, px * (3 * 4 + 2 * 2));
        for (int pass = 0; !error && pass < (two ? 2 : 1); ++pass)
            for (int k = 0; !error && k < N; ++k)
            {
                if (stackCancelled())
                {
                    error = "stopped";
                    break;
                }
                const FrameInfo &fi = s.job.info[k];
                int16_t *dst        = two ? one : reinterpret_cast<int16_t *>(vbuf) + k * m;
                std::fill(dst, dst + m, kCalibNone);
                // Reference rows r in [ra, rb) whose frame row r + dy exists; the frame rows read with the list
                // repair's 4 rows on each side.
                int ra = 0, rb = 0;
                if (stackRowRange(y0, n, fi.dy, kH, ra, rb))
                {
                    const int fa = ra + fi.dy - 4 < 0 ? 0 : ra + fi.dy - 4;
                    const int fb = rb + fi.dy + 4 > kH ? kH : rb + fi.dy + 4;
                    const uint32_t r0 = millis();
                    const bool got    = readRows(s, k + 1, fa, fb - fa, L);
                    readMs += millis() - r0;
                    readBytes += static_cast<uint32_t>(fb - fa) * kRowBytes;
                    if (!got)
                    {
                        error = "read";
                        break;
                    }
                    const uint32_t c0 = millis();
                    calibApply(L, calib ? darkBuf + static_cast<size_t>(fa - d0) * kW : nullptr,
                               static_cast<size_t>(fb - fa) * kW, bias, fi.k, C);
                    if (calib)
                    {
                        const int bad = calibListRepair(C, L, kW, kH, fa, ra + fi.dy, rb + fi.dy, s.job.hot, s.job.nHot,
                                                        fi.sigma > 0.3f ? fi.sigma : 0.3f, flags);
                        if (pass == 0)
                            rep[k] += static_cast<uint32_t>(bad);
                    }
                    for (int r = ra; r < rb; ++r)
                    {
                        const int got1 = calibShiftRow(C + static_cast<size_t>(r + fi.dy - fa) * kW, kW, r, fi.dx, fi.dy,
                                                       dst + static_cast<size_t>(r - y0) * kW, true);  // valid area
                        if (pass > 0)
                            continue;
                        values += static_cast<uint64_t>(got1);
                        const uint8_t *row = L + static_cast<size_t>(r + fi.dy - fa) * kW;  // the noise crops: raw rows
                        if (r >= cy && r < cy + kCrop && cx + fi.dx >= 0 && cx + kCrop + fi.dx <= kW)
                        {
                            const uint8_t *c = row + cx + fi.dx;
                            float *cd        = (k % 2 ? cropA : cropB) + (r - cy) * kCrop;
                            if (k < halves)
                                for (int x = 0; x < kCrop; ++x)
                                    cd[x] += c[x];
                            if (k < 2)
                                std::memcpy(crop1 + k * kCrop * kCrop + (r - cy) * kCrop, c, kCrop);
                        }
                    }
                    calibMs += millis() - c0;
                }
                if (two)
                {
                    const uint32_t c0 = millis();
                    if (pass == 0)
                        calibWelford(one, m, mean, m2, cnt);
                    else
                        calibClipAdd(one, m, mean, m2, cnt, floorAdu, sum, kept);
                    combMs += millis() - c0;
                }
            }
        if (error)
            break;
        uint32_t c0 = millis();
        float *out  = isDark || moon ? S : calibRuleNext(rr, n);  // the Moon: no stack rule (crater highlights stay)
        rejected += two ? calibClipEnd(m, mean, cnt, sum, kept, out, y0)  // y0: the valid area's only
                        : calibCombine(reinterpret_cast<int16_t *>(vbuf), N, m, floorAdu, out, y0);
        combMs += millis() - c0;
        calibYield();  // a strip's combine is seconds on core 0 without blocking (the rule paces itself)
        c0                = millis();
        const uint32_t w0 = ec.writeMs;
        const bool put    = isDark || moon ? stackEmit(&ec, y0, S, n) : calibRuleAdd(rr, n, stackEmit, &ec);
        ruleMs += millis() - c0 - (ec.writeMs - w0);
        if (!put)
            error = "card";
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
    // The processing record: session.txt lines, then the two HISTORY cards (core/Session sessionStackHistory).
    const double rejPct = values ? 100.0 * static_cast<double>(rejected) / static_cast<double>(values) : 0;
    StackHistory sh{isDark, calib || offWhy[0] ? darkFile : nullptr, bias, 0, 0, 0, 0, comb, rejPct, rr.hot, rr.cold,
                    !calib && offWhy[0] ? offWhy : nullptr};
    sh.moon        = moon;
    sh.moonFrames  = N;
    sh.moonSkipped = s.job.moonSkipped;
    if (!error && calib)
    {
        std::sort(rep, rep + N);
        float *ks = reinterpret_cast<float *>(scratch);  // R * kW / 5 >= 999 floats
        for (int k = 0; k < N; ++k)
            ks[k] = s.job.info[k].k;
        std::sort(ks, ks + N);
        sh.kMin    = ks[0];
        sh.kMed    = N % 2 ? ks[N / 2] : 0.5f * (ks[N / 2 - 1] + ks[N / 2]);
        sh.kMax    = ks[N - 1];
        sh.listMed = static_cast<int>(N % 2 ? rep[N / 2] : (rep[N / 2 - 1] + rep[N / 2]) / 2);
        logf(s, "calib: OAC/DARKS/%s, bias %.2f ADU, k min %.3f median %.3f max %.3f, list repairs per frame min %u "
                "median %d max %u\n",
             darkFile, bias, sh.kMin, sh.kMed, sh.kMax, static_cast<unsigned>(rep[0]), sh.listMed,
             static_cast<unsigned>(rep[N - 1]));
    }
    if (!error)
    {
        logf(s, "combine: %s, floor %.3f ADU, %.2f %% rejected (%llu of %llu values)%s\n",
             comb == StackComb::Clip ? "sigma-clip kappa 3, 3 rounds" : "plain mean", ts, rejPct,
             static_cast<unsigned long long>(rejected), static_cast<unsigned long long>(values),
             two ? ", two passes (each strip's frames read twice)" : "");
        if (!isDark && !moon)
            logf(s, "stack rule: %d hot, %d cold repaired, sigma %.3f-%.3f ADU per part of up to %d rows\n", rr.hot,
                 rr.cold, rr.sigmaMin, rr.sigmaMax, R);
    }
    char histText[2 * (kFitsHistoryMax + 1) + 1] = "";
    if (!sessionStackHistory(sh, histText, sizeof(histText)))
        histText[0] = '\0';
    for (void *p : {static_cast<void *>(vbuf), static_cast<void *>(darkBuf), static_cast<void *>(C),
                    static_cast<void *>(L), static_cast<void *>(S), static_cast<void *>(freeBits),
                    static_cast<void *>(work), static_cast<void *>(scratch), static_cast<void *>(mask),
                    static_cast<void *>(flags), static_cast<void *>(rep), static_cast<void *>(crops)})
        bufs.drop(p);  // PSRAM for the colour JPEG
    // The colour JPEG at full size (core/Stack StackLook): the white balance's gains from the binned preview, then three
    // reads of the stack FITS (colourJpeg).
    uint32_t jpegMs = 0;
    if (!error)
    {
        // White balance for the JPEG only (the FITS data keeps the sensor's colours): grey world on the binned
        // preview above each channel's black, clipped blocks left out, or the manual gains of the optics settings. The
        // clip on the stack's levels: above the bias where a master was subtracted (a raw 255 lands at 255 - bias).
        const size_t np = static_cast<size_t>(kBinW) * kBinH;
        float wbR = 0, wbB = 0;
        optics::whiteBalance(wbR, wbB);
        WhiteBal wb = kWhiteBalNone;
        const float clipAdu = kWbClipAdu - (calib ? bias : 0);
        if (!isDark)
            wb = stackWhiteBalance(prev, np, static_cast<uint16_t>(std::fmax(1.0f, clipAdu) * 256), wbR, wbB);
        bufs.drop(prev);  // PSRAM for the JPEG's passes
        const bool manual = !isDark && wbR > 0 && wbB > 0;
        char wbText[100];
        if (isDark)
            std::snprintf(wbText, sizeof(wbText), "JPEG white balance: none (dark)");
        else if (!manual && !wb.fromStack)
            std::snprintf(wbText, sizeof(wbText), "JPEG white balance: none (too little signal above black)");
        else
            std::snprintf(wbText, sizeof(wbText), "JPEG white balance R %.3f B %.3f (%s)", wb.gain[0], wb.gain[2],
                          manual ? "manual" : "grey world");  // fits one 72-char HISTORY card
        logf(s, "%s, clip %.1f ADU; the FITS data is unchanged\n", wbText, clipAdu);
        // The FITS header again, same size, with the processing cards, in place: a master's before its swap. (The
        // JPEG's white balance is in the session text only: its HISTORY card made room for the pointing and site.)
        {
            fh.history       = histText[0] ? histText : nullptr;
            const size_t hn2 = fitsHeader(fh, hdr, kFitsHeaderMax);  // the first header's buffer, done with
            WriteJob w{fitsPath, "r+b", reinterpret_cast<const uint8_t *>(hdr), hn2, s.io, kIoRows * kRowBytes};
            if (hn2 != hn || !sd::job(writeJob, &w))
                logf(s, "FITS header: HISTORY cards not written\n");
        }
        size_t jpgBytes  = 0;
        static char lookText[220], lookTimes[64];  // stack task only; each fits one logf line with its prefix
        const uint32_t j0 = millis();
        jpgStarted        = true;
        error  = colourJpeg(s, fitsPath, hn, jpgPart, isDark, moon, wb.gain, fh, jpgBytes, lookText, sizeof(lookText),
                            lookTimes, sizeof(lookTimes));
        jpegMs = millis() - j0;
        if (!error)
        {
            logf(s, "colour JPEG %s: %dx%d, %u bytes, quality %d, %lu s\n", jpgRel, kW, kH,
                 static_cast<unsigned>(jpgBytes), kJpegQuality, static_cast<unsigned long>(jpegMs / 1000));
            logf(s, "colour JPEG look: %s\n", lookText);
            logf(s, "colour JPEG %s\n", lookTimes);
        }
        else
            sd::job(removeJob, jpgPart);  // no cut JPEG (the earlier one stays)
    }
    bufs.release();
    s.io = nullptr;
    {
        char where[80];  // the stack and SD tasks' high-water marks for B4/B7 (8 KB in PSRAM, 10 KB)
        std::snprintf(where, sizeof(where), "stack end (stack task left %u B, SD task left %u B)",
                      static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)), sd::stackLeft());
        mem::log(where, memLine, sizeof(memLine));
    }
    appendText(s.logPath, memLine);
    // Both whole: the FITS, then the JPEG, take their places (a swap that fails after the old file went keeps its part:
    // the only copy, which the mount check puts back; the order is its rule for a JPEG part).
    bool partKept = false, fitsSwapped = false;
    if (!error)
    {
        SwapJob sw{fitsPath, fitsFinal};
        fitsSwapped = sd::job(swapJob, &sw);
        if (!fitsSwapped)
        {
            logf(s, "WARNING: stack swap failed, part kept: %s\n", fitsPath + 4);
            partKept = true;
            error    = "card";
        }
    }
    if (!error)
    {
        SwapJob sw{jpgPart, jpgPath};
        if (!sd::job(swapJob, &sw))
        {
            logf(s, "WARNING: stack JPEG swap failed, part kept: %s\n", jpgPart + 4);
            error = "card";
        }
    }
    if (error)
    {
        // The JPEG part first: while the FITS part is there the mount check never puts a JPEG part back, so a cut
        // between the two removals cannot leave a cut JPEG part it would restore.
        if (jpgStarted && !fitsSwapped)
            sd::job(removeJob, jpgPart);  // (after the FITS swap a failed JPEG swap keeps its part: maybe the only copy)
        if (fitsStarted && !partKept && !fitsSwapped)
            sd::job(removeJob, fitsPath);  // a cut or unswapped part: the run's earlier stack stays as it was
        const bool stopped = std::strcmp(error, "stopped") == 0;
        blog::printf("session %s: stack %s: %s\n", job.id, stopped ? "stopped" : "FAILED", error);
        char line[96];
        if (stopped)
            std::snprintf(line, sizeof(line), "stack stopped on request: no stack written (an earlier one stays)\nstack=stopped\n");
        else
            std::snprintf(line, sizeof(line), "stack FAILED: %s\nstack=failed:%s\n", error, error);
        appendText(s.logPath, line);
        sd::refreshFreeSpace();
        setState(SessionState::Failed, error);
        return;
    }
    logf(s, "stack level: mean %.2f ADU%s\n", ec.total / (static_cast<double>(kW) * kH),
         calib ? " (above the bias, dark subtracted)" : "");
    logf(s, "stack: reads %.1f s, calib %.1f s, combine %.1f s, rule %.1f s, jpeg %.1f s\n", secs(readMs), secs(calibMs),
         secs(combMs), secs(ruleMs), secs(jpegMs));
    logf(s, "stack done: %s and %s in %lu s (frame reads %lu MB in %lu s, stack writes %lu s)\n", jpgRel,
         fitsFinal + 4, static_cast<unsigned long>((millis() - t0) / 1000), static_cast<unsigned long>(readBytes >> 20),
         static_cast<unsigned long>(readMs / 1000), static_cast<unsigned long>(ec.writeMs / 1000));
    {
        // session.txt's end keys; a dark run's master gets its .txt beside it (shared by every night).
        // bias: the one used (a light with none: "none"; a dark re-stack with none in its text leaves the run's own line).
        char kv[kRunFileMax + 320 + kSessionTempTextMax], bv[24] = "", tv[32] = "temporal_sigma=none\n";
        if (fh.bias >= 0)
            std::snprintf(bv, sizeof(bv), "bias=%.2f\n", fh.bias);
        else if (!isDark)
            std::snprintf(bv, sizeof(bv), "bias=none\n");
        if (ts > 0)
            std::snprintf(tv, sizeof(tv), "temporal_sigma=%.3f\n", ts);
        int kn = std::snprintf(kv, sizeof(kv), "%s=%s%s\nframes_kept=%d\nframes_dropped=0\n%s%srejected_pct=%.2f\n",
                               isDark ? "master" : "dark",
                               isDark  ? (masterNew ? "OAC/DARKS/" : "kept:OAC/DARKS/")
                               : calib ? "OAC/DARKS/"
                               : offWhy[0] ? "off:OAC/DARKS/"
                                           : "none",
                               isDark || calib || offWhy[0] ? darkFile : "", N, bv, tv, rejPct);
        if (!isDark && !moon && kn > 0 && static_cast<size_t>(kn) < sizeof(kv))
            kn += std::snprintf(kv + kn, sizeof(kv) - kn, "repair_hot=%d\nrepair_cold=%d\n", rr.hot, rr.cold);
        char tt[kSessionTempTextMax];  // the sensor's min / median / max, the step, a light's gap to its master
        if (kn > 0 && static_cast<size_t>(kn) < sizeof(kv) &&
            sessionTempText(temps, isDark ? darkKey : s.job.tempKey,
                            !isDark && masterOk && !ownStep && std::strcmp(pick.key, kTempKeyNone) != 0 ? pick.gapC : -1,
                            tt, sizeof(tt)))
            kn += std::snprintf(kv + kn, sizeof(kv) - kn, "%s", tt);
        if (kn > 0 && static_cast<size_t>(kn) < sizeof(kv))
            std::snprintf(kv + kn, sizeof(kv) - kn, "stack=done\n");
        appendText(s.logPath, kv);
        if (masterNew)  // a kept master keeps its own .txt
        {
            char txtPath[kRunPathMax], start[24] = "none", exp[16] = "";
            std::snprintf(txtPath, sizeof(txtPath), "%.*s.txt", static_cast<int>(std::strlen(darkPath) - 5), darkPath);
            nights::isoOf(nights::utcOfCompact(s.job.req.time), start, sizeof(start));
            sessionExpText(s.job.exposure, exp, sizeof(exp));
            static char txt[kRunFileMax + 240];  // stack task only
            int tn = std::snprintf(txt, sizeof(txt),
                                   "exposure=%s\ngain=%d\nframes=%d\nrun=%s\nstart_utc=%s\nmode=%s\ntemp=%s\n", exp,
                                   s.job.gain, N, s.job.dir, start, kModeKey, darkKey);
            if (fh.bias >= 0 && tn > 0 && static_cast<size_t>(tn) < sizeof(txt))
                tn += std::snprintf(txt + tn, sizeof(txt) - tn, "bias=%.2f\n", fh.bias);
            if (fh.die >= 0 && tn > 0 && static_cast<size_t>(tn) < sizeof(txt))
                tn += std::snprintf(txt + tn, sizeof(txt) - tn, "die=%.1f\n", fh.die);
            if (tn > 0 && static_cast<size_t>(tn) < sizeof(txt))
                std::snprintf(txt + tn, sizeof(txt) - tn, "iris=%s\n", kIrisVersion);
            TextJob tj{txtPath, txt, "w"};
            sd::job(textJob, &tj);
            darks::masterMade(s.job.exposure, s.job.gain);  // a dark run's pair, or any dark session: its preset mark
        }
    }
    sd::refreshFreeSpace();
    portENTER_CRITICAL(&lock);
    std::snprintf(curStack, sizeof(curStack), "%s", jpgRel);
    std::snprintf(curFits, sizeof(curFits), "%s", fitsFinal + 4);
    curStacked = N;
    state      = SessionState::Done;
    curError   = s.job.ended;
    portEXIT_CRITICAL(&lock);
}

void stackRun(void *)
{
    for (;;)
    {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        Stacker s{};  // holds the task's one copy of the job (920 B)
        portENTER_CRITICAL(&lock);
        const bool have = stackQueued;
        s.job           = stackJob;
        stackQueued     = false;
        portEXIT_CRITICAL(&lock);
        if (!have)
            continue;
        StackJob &j = s.job;
        // A re-stack takes its own card buffer (a session's stack brings the session's): the RAW DMA reserve's block
        // itself when no internal DMA block of its size is free, back once the stack is done (stack() returns on every path).
        if (j.io == nullptr)
        {
            j.io        = static_cast<uint8_t *>(mem::reserveIfShort(kMemStackDmaNeed));
            j.ioReserve = j.io != nullptr;
            if (!j.io)  // its own block; stack() adopts it (a failed malloc: stack()'s lowmem)
                j.io = static_cast<uint8_t *>(mem::port().alloc(kMemCardIo, MemKind::Dma));
        }
        stack(s);
        if (j.ioReserve)
            mem::reserveStackBack();
    }
}

// The autoguider's exposure loop (a session job with `loop`): RAW frames as a session takes them, nothing saved, each
// frame's star-field offset to the loop's reference (its first frame, again after every guider epoch change) to the
// guider. Ends when the guider no longer wants it, on POST /api/cam/session {"stop":true} or without frames.
// With `frame` it is the Frame loop (hw/Frame): it goes on while the Frame loop is asked for (its exposure and gain may
// change: the sensor is set up again), each frame also becomes the preview, its stars the plate solver's (Centre on
// target); the guider takes its frames when it guides from a loop (Keep centred,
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
    // At the finder the guide loop tries its centre window first; a window that does not start (init, or no frame of
    // that size) gives way to the whole frame for this loop. At the eyepiece (a calibration) the field is narrow: the
    // whole frame keeps its stars.
    const Geo *geo = fm || !optics::finder() ? &kFull : &kGuideWin;
    char regs[400] = "";
    BufSet bufs(mem::port());
    uint16_t *bin = nullptr;
    // The star image and (Frame loop) the previews, right after the frame buffers: the Frame loop opens before the two
    // dropped frames (hw/Frame counts a start still opening after its wait as "busy"); a guide window's fallback
    // allocates after the 4.9 MB block, so that block never meets them.
    const auto take = [&]() {
        bin = bufs.get<uint16_t>(static_cast<size_t>(geo->binW) * geo->binH, MemKind::Psram);
        if (!bin)
            error = "lowmem";
        else if (fm && !frame::open())
            error = "lowmem";
    };
    for (;;)
    {
        error = startRaw(*geo, "guide loop RAW");
        if (!error)
        {
            setupRaw(t, sessionGainReg(curGain), regs, sizeof(regs), *geo);
            if (fm)
                take();
            dropTwo();
        }
        if (!error || geo == &kFull || stopRequested())
            break;
        blog::printf("guide loop: the %dx%d window failed (%s), the whole frame instead\n", geo->fbW, geo->h, error);
        deinitRaw();
        error = nullptr;
        geo   = &kFull;
    }
    if (!error && !fm)
        take();
    const Geo &win = *geo;
    blog::printf("%s loop: %.4f s exposures (frame %.3f s), gain x%d, window %dx%d%s%s\n", fm ? "frame" : "guide",
                  t.exposure, t.frame, curGain, win.fbW, win.h, error ? ": " : "", error ? error : "");
    static Star ref[kMaxStars];
    static Star stars[kMaxStars];
    int nRef       = 0;
    uint32_t epoch = 0;
    bool haveRef   = false;
    uint32_t notBefore = lastReturn - frameMs;  // after a polar nudge: frames whose exposure began earlier saw the move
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
                setupRaw(t, sessionGainReg(curGain), regs, sizeof(regs), win);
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
            notBefore  = lastReturn - frameMs;  // two buffers: a second one may hold a frame of the move too
            continue;
        }
        camera_fb_t *fb = nextFrame(millis() + 3 * frameMs + 10000, idle, true);
        if (!fb)
        {
            if (!stopRequested())
                error = "frame";
            break;
        }
        const uint32_t endMs = millis();
        // When its exposure began: the earlier of the last return less a frame (one buffer: the frame came after it) and
        // its timestamp less a frame (two buffers: it may have begun before the return); early keeps the rules safe.
        const uint32_t byStamp = static_cast<uint32_t>(
            (static_cast<int64_t>(fb->timestamp.tv_sec) * 1000000 + fb->timestamp.tv_usec) / 1000 - frameMs);
        const uint32_t byReturn = lastReturn - frameMs;
        const uint32_t startMs  = static_cast<int32_t>(byStamp - byReturn) < 0 ? byStamp : byReturn;
        if (static_cast<int32_t>(byStamp - notBefore) < 0)
        {
            esp_camera_fb_return(fb);
            lastReturn = millis();
            continue;
        }
        const int ns            = binnedStars(fb->buf, win, bin, stars);
        if (fm)
        {
            portENTER_CRITICAL(&lock);  // the plate solver's stars (Centre on target), with when the frame began
            std::memcpy(lastStar, stars, sizeof(Star) * ns);
            lastStarCount = ns;
            lastStarMs    = endMs;
            lastStarStart = startMs;
            lastStarW     = kFull.w * kFull.bin;
            lastStarH     = kFull.h * kFull.bin;
            portEXIT_CRITICAL(&lock);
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
    calibYield = [] { vTaskDelay(1); };  // core/Calib's long loops: one tick for the idle task (task watchdog)
    calibClockUs = [] { return static_cast<int64_t>(esp_timer_get_time()); };  // core/Calib's step times
    return files::begin() &&
           xTaskCreatePinnedToCoreWithCaps(stackRun, "stack", kStackStack, nullptr, tskIDLE_PRIORITY + 1, &stackTask, 0,
                                           MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) == pdPASS;
}

bool active()
{
    portENTER_CRITICAL(&lock);
    const bool a = queued || capturing || hold;  // a dark run's hold: between its pairs too (camera settings wait)
    portEXIT_CRITICAL(&lock);
    return a;
}

bool stacking()
{
    portENTER_CRITICAL(&lock);
    const bool st = stackQueued || state == SessionState::Stacking;
    portEXIT_CRITICAL(&lock);
    return st;
}

bool imagingRun()
{
    return imaging() || stacking() || darks::running();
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

bool unguidedImaging()
{
    portENTER_CRITICAL(&lock);
    const bool i = (queued || capturing) && !loopJob && (curBench || curMode == SessionMode::Moon);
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
    // The Moon (m23): metered as Auto is, by up to kMoonProbes probes on the disc (core/Moon), then its disc checked;
    // never calibrated, guided or dithered, and its frames aligned on the disc centroid.
    const bool moon     = q.mode == SessionMode::Moon;
    const bool metered  = q.mode == SessionMode::Auto || moon;
    int moonLines       = kMoonFirstLines;
    SessionTiming t     = sessionTiming(moon ? moonExp(moonLines) : metered ? kAutoProbeExp : q.exp);
    const int gainReg   = sessionGainReg(q.gain);
    const uint32_t started = millis();
    char dir[kRunPathMax], logPath[kRunPathMax];
    auto paths = [&]() {
        std::snprintf(dir, sizeof(dir), "/sd/%s", job.dir);
        runPath("/sd/", nights::RunFile::Text, job.dir, job.id, 0, logPath, sizeof(logPath));
    };
    paths();
    const uint32_t startUtc = nights::utcOfCompact(q.time);  // 0 = no clock (NODATE)
    if (moon)
        blog::printf("session (moon): %d frames at gain x%d; first probe %d lines after the %lu s settle\n", q.count,
                     q.gain, moonLines, static_cast<unsigned long>(cfg::kSessionSettleMs / 1000));
    else if (metered)
        blog::printf("session (auto): %d frames at gain x%d; probe %.4f s after the %lu s settle\n", q.count, q.gain,
                      t.exposure, static_cast<unsigned long>(cfg::kSessionSettleMs / 1000));
    else
        blog::printf("session %s: %d x %.4f s (lines %d, HTS %d, VTS %d, frame %.3f s), gain x%d\n", job.id, q.count,
                      t.exposure, t.lines, t.hts, t.vts, t.frame, q.gain);
    const char *error = nullptr;
    int done          = 0;
    // A dark run measures its bias first: the RAW setup at kCalibBiasExp, then the real exposure's setup and settle.
    const SessionTiming tFirst = q.dark ? sessionTiming(kCalibBiasExp) : t;
    double bias                = -1;
    double dieSum              = 0;  // the frames' ESP32 die C (OACDIE), for the stack's mean
    int dieN                   = 0;
    float satMax               = 0;  // the most saturated frame, % (session text sat_max_pct)
    int satFrames              = 0;  // frames over 1 % (the page's warning)
    static char memStart[200], memRaw[200];  // camera task only (off its stack: esp_camera_init runs below)
    memRaw[0]          = '\0';
    bool headerWritten = false;  // session.txt exists
    mem::log("session start", memStart, sizeof(memStart));  // the live view still up
    // The folder, and from here the run's name (a clash suffix when it was taken): the stack, the page and the files.
    DirsJob dj{job.dir};
    auto makeDir = [&]() -> const char * {  // nullptr: made; "card", or "full" when every clash suffix is taken
        dj.cardFailed = true;  // stays when the SD job never ran (no card)
        if (!sd::job(dirsJob, &dj))
            return dj.cardFailed ? "card" : "full";
        std::snprintf(job.id, sizeof(job.id), "%s", std::strrchr(job.dir, '/') + 1);
        paths();
        portENTER_CRITICAL(&lock);
        std::memcpy(curId, job.id, sizeof(curId));
        std::memcpy(curDir, job.dir, sizeof(curDir));
        portEXIT_CRITICAL(&lock);
        return nullptr;
    };
    if (!metered)
        error = makeDir();
    esp_camera_deinit();  // the live view setup; the camera task re-inits it after this returns
    // Session buffers after the frame buffers, so they never split the blocks those need. All of them are the set's;
    // the card buffer and the frame list go on to the stack.
    char regs[400] = "";
    BufSet bufs(mem::port());
    uint8_t *io     = nullptr;
    uint8_t *shot   = nullptr;  // the frame being saved (the driver's buffer goes back before the save)
    uint16_t *bin   = nullptr;
    FrameInfo *info = nullptr;
    char *text      = nullptr;
    float *moonVals = nullptr;  // a Moon run's saved frames: sharpness [0, count), lit binned px [count, 2 count)
    int64_t setupUs = 0;  // when the sensor setup was last written, esp_timer us (fb->timestamp's clock)
    if (!error)
    {
        // A failed RAW init or buffer set is tried once more: the camera and the set back to the heap, short-lived
        // blocks waited for (mem::recover; no compaction exists), then the camera, its setup and the set again.
        esp_err_t e = ESP_FAIL;
        for (int attempt = 0; attempt < 2; ++attempt)
        {
            if (attempt)
            {
                blog::printf("session %s: %s %s: recovering\n", job.id[0] ? job.id : "(auto)",
                             e == ESP_OK ? "buffers" : "RAW init", e == ESP_OK ? "lowmem" : esp_err_to_name(e));
                deinitRaw();
                bufs.release();
                io = shot = nullptr;
                bin       = nullptr;
                info      = nullptr;
                text      = nullptr;
                moonVals  = nullptr;
                mem::recover("session RAW");
            }
            e = initRaw(kB2);
            if (e != ESP_OK)
                continue;
            setupBin2(tFirst, gainReg, regs, sizeof(regs));
            setupUs = esp_timer_get_time();
            io      = bufs.get<uint8_t>(kMemCardIo, MemKind::Dma);
            bin     = bufs.get<uint16_t>(static_cast<size_t>(kBinW) * kBinH, MemKind::Psram);
            shot    = bufs.get<uint8_t>(kMemSessionCopy, MemKind::Psram);
            info    = bufs.get<FrameInfo>(q.count, MemKind::PsramZero);
            text    = bufs.get<char>(kTextCap, MemKind::Psram);
            if (moon)
                moonVals = bufs.get<float>(2 * static_cast<size_t>(q.count), MemKind::Psram);
            if (bufs.ok())
                break;
        }
        mem::log("session RAW and buffers", memRaw, sizeof(memRaw));
        if (e != ESP_OK)
        {
            // The driver needs PSRAM for its two frames (kMemSessionRaw) and the internal DMA buffer (kMemRawDma).
            blog::printf("session %s: RAW init %s after recovery (needs %lu PSRAM for two frames and a %lu internal DMA "
                         "block)\n",
                         job.id, esp_err_to_name(e), static_cast<unsigned long>(kMemSessionRaw),
                         static_cast<unsigned long>(kMemRawDma));
            mem::log("RAW init failed");
            error = rawError(e);
        }
        else if (!bufs.ok())
        {
            blog::printf("session %s: buffers failed after recovery: lowmem\n", job.id);
            error = "lowmem";
        }
    }
    // The optics at the start (the phone may switch the eyepiece during a session): FITS cards and session.txt.
    static FitsOptics fo;      // camera task only
    static char objRa[kSessionPointingMax], objDec[kSessionPointingMax];  // camera task only: set with the text head
    static OpticsSite site;
    static bool atFinder;  // the camera position at the start (session text camera=)
    objRa[0] = objDec[0] = '\0';
    site                 = OpticsSite{};
    static char optLine[224];
    {
        static Optics o;  // camera task only (~560 bytes, off its stack)
        optics::get(o);
        opticsFits(o, fo);
        opticsText(o, optLine, sizeof(optLine));
        atFinder = opticsFinder(o);
        fo.pixelUm *= kB2.bin;  // a stored pixel is 2x2 sensor pixels (core/Optics stays per sensor pixel)
        fo.scale *= kB2.bin;
    }
    // Frames are timed by their own timestamp: fb->timestamp is the VSYNC that began the frame's readout (the esp_timer
    // clock, which millis() reads too), so its exposure began one frame period earlier. With two buffers a frame may
    // wait in the queue: when it came says nothing about when it was exposed.
    uint32_t frameMs = static_cast<uint32_t>(tFirst.frame * 1000);
    const auto startUs = [&](const camera_fb_t *fb) {
        return static_cast<int64_t>(fb->timestamp.tv_sec) * 1000000 + fb->timestamp.tv_usec -
               static_cast<int64_t>(frameMs) * 1000;
    };
    int64_t settleEndUs = setupUs + static_cast<int64_t>(cfg::kSessionSettleMs) * 1000;
    camera_fb_t *held   = nullptr;  // the first frame that counted after a settle: the Auto probe or frame 1
    // The settle: a frame counts once two frames that began after the setup have gone (the sensor takes exposure and
    // timing writes at a frame boundary, a frame or two late), its exposure began after the last setup and no sooner
    // than cfg::kSessionSettleMs after the first one (the level above black falls after the setup). It is kept.
    auto settle = [&]() {
        for (int i = 0, gone = 0; !error && !stopRequested(); ++i)
        {
            camera_fb_t *fb = nextFrame(millis() + 3 * frameMs + 10000, idle, true);
            if (!fb)
            {
                error = stopRequested() ? nullptr : "frame";
                break;
            }
            const int64_t began = startUs(fb);
            if (gone >= 2 && began >= setupUs && began >= settleEndUs)
            {
                held = fb;
                break;
            }
            if (i < 3)
                blog::printf("session %s: settle frame %d began %ld ms after the setup\n",
                             metered && !job.id[0] ? "(auto)" : job.id, i + 1,
                             static_cast<long>((began - setupUs) / 1000));
            if (began + static_cast<int64_t>(frameMs) * 1000 >= setupUs)
                ++gone;  // its readout began after the setup
            esp_camera_fb_return(fb);
        }
    };
    if (q.dark && !error)
    {
        // Bias frames (not saved): two frames that began after the setup dropped, then kCalibBiasFrames frames; each
        // one's median over the valid pixels, the run's bias their median (core/Calib). Then the real exposure.
        int med[kCalibBiasFrames];
        int got = 0;
        for (int gone = 0; !error && !stopRequested() && got < kCalibBiasFrames;)
        {
            camera_fb_t *fb = nextFrame(millis() + 3 * frameMs + 10000, idle, true);
            if (!fb)
            {
                error = stopRequested() ? nullptr : "frame";
                break;
            }
            const int64_t began = startUs(fb);
            if (gone >= 2 && began >= setupUs)
                med[got++] = calibFrameMedian(fb->buf, kFbW);
            else if (began + static_cast<int64_t>(frameMs) * 1000 >= setupUs)
                ++gone;
            esp_camera_fb_return(fb);
        }
        if (got == kCalibBiasFrames)
        {
            bias = calibBias(med, got);
            blog::printf("session %s: bias %.2f ADU from %d frames at %.3f s\n", job.id, bias, got, tFirst.exposure);
        }
        else
            blog::printf("session %s: bias: %s after %d of %d frames\n", job.id, error ? error : "stopped", got,
                         kCalibBiasFrames);
        frameMs = static_cast<uint32_t>(t.frame * 1000);
        setupBin2(t, gainReg, regs, sizeof(regs));
        setupUs     = esp_timer_get_time();
        settleEndUs = setupUs + static_cast<int64_t>(cfg::kSessionSettleMs) * 1000;  // the settle as for a light run
    }
    int probeMedian = -1;
    SessionMoonProbe probes[kSessionMoonProbesMax]{};
    int nProbes   = 0;
    MoonDisc disc{};  // the start's disc check: the last unclipped probe's (every probe clipped: the last one's)
    if (moon && !error)
    {
        // The probes (core/Moon moonProbeNext): the first after the settle, each next one after its setup's two frames
        // (settle() again: the settle's end is past). Measured and handed straight back, as Auto's probe.
        int good = 0;  // the last unclipped probe's lines (0: none yet)
        for (;;)
        {
            settle();
            camera_fb_t *fb = held;
            held            = nullptr;
            if (!fb)
            {
                if (!error && !stopRequested())
                    error = "frame";
                break;
            }
            frameStats(fb->buf, kB2);
            const int stat     = moonMeterStat(statHist);
            probes[nProbes++]  = SessionMoonProbe{moonLines, stat};
            if (stat < kAutoSatAdu || !good)
                disc = moonDiscOf(fb->buf, bin);
            esp_camera_fb_return(fb);
            const MoonStep next = moonProbeNext(moonLines, stat, nProbes, good);
            if (stat < kAutoSatAdu)
                good = moonLines;
            blog::printf("session (moon): probe %d: %d lines, %dth brightest pixel %d ADU -> %d lines%s\n", nProbes,
                         moonLines, kMoonMeterPx, stat, next.lines, next.locked ? ", locked" : "");
            moonLines = next.lines;
            if (next.locked)
                break;
            t       = sessionTiming(moonExp(moonLines));
            frameMs = static_cast<uint32_t>(t.frame * 1000);
            setupBin2(t, gainReg, regs, sizeof(regs));
            setupUs = esp_timer_get_time();
        }
        // A refusal is the run's error before anything reaches the card (no folder, no text), as a stop while metering.
        if (!error && !stopRequested())
        {
            blog::printf("session (moon): disc %d px at (%.1f, %.1f) box %d-%d x %d-%d%s%s%s\n", disc.n,
                         static_cast<double>(disc.cx), static_cast<double>(disc.cy), disc.x0, disc.x1, disc.y0, disc.y1,
                         disc.found ? "" : ", not found", disc.edge ? ", at the edge" : "", disc.big ? ", too big" : "");
            error = moonLines ? moonRefusal(disc) : "nomoon";  // 0: every probe clipped, nothing measured to lock
            if (!error)
                q.exp = sessionTiming(moonExp(moonLines)).exposure;
        }
    }
    else if (metered && !error)
    {
        // The probe: the first frame after the settle, measured and handed straight back. It never reaches the stars,
        // the guider (guide::onFrame), the stack's reference or the card.
        settle();
        camera_fb_t *fb = held;
        held            = nullptr;
        if (fb)
        {
            probeMedian = frameStats(fb->buf, kB2).median;
            esp_camera_fb_return(fb);
            sessionAutoLock(q, kAutoProbeExp, probeMedian);
        }
        else if (!error && !stopRequested())
            error = "frame";
    }
    if (metered && !error && q.exp > 0)  // locked: the exposure set, the run named and its folder made
    {
        t       = sessionTiming(q.exp);
        frameMs = static_cast<uint32_t>(t.frame * 1000);
        setupBin2(t, gainReg, regs, sizeof(regs));
        setupUs = esp_timer_get_time();
        char locked[16] = "?";
        sessionExpText(q.exp, locked, sizeof(locked));
        if (moon)
            blog::printf("session (moon): %d probes -> %d lines, %s s locked\n", nProbes, t.lines, locked);
        else
            blog::printf("session (auto): probe %.4f s median %d ADU -> %s s locked\n", kAutoProbeExp, probeMedian,
                         locked);
        if (!sessionId(q, job.seq, job.id, sizeof(job.id)) || !sessionDir(q, job.seq, job.dir, sizeof(job.dir)))
            error = "full";
        else
        {
            error = makeDir();
            portENTER_CRITICAL(&lock);
            std::memcpy(curId, job.id, sizeof(curId));
            std::memcpy(curDir, job.dir, sizeof(curDir));
            curExp = q.exp;  // the page shows it from here on
            state  = SessionState::Exposing;
            portEXIT_CRITICAL(&lock);
        }
    }
    if (!error && q.exp > 0)  // Auto: only once locked (named, its folder made); a stop while metering leaves nothing
    {
        // What is known at the start as key=value lines first (core/Session sessionLogHead), the run's log after.
        char startIso[24] = "", ra[push::kMntPos + 1] = "", dec[push::kMntPos + 1] = "";
        nights::isoOf(startUtc, startIso, sizeof(startIso));
        const netview::Mount m = netview::readMount();  // Iris's last :GR#/:GD# (while a page shows the mount or guiding runs)
        if (m.xuMs && millis() - m.xuMs < 10000 && m.ra[0] && m.dec[0])
        {
            std::snprintf(ra, sizeof(ra), "%.*s", static_cast<int>(std::strcspn(m.ra, "#")), m.ra);
            std::snprintf(dec, sizeof(dec), "%.*s", static_cast<int>(std::strcspn(m.dec, "#")), m.dec);
        }
        // The FITS pointing and site of a light run (core/Session sessionPointing, core/Optics opticsSite), kept for
        // its frames and stack.
        if (q.dark || !sessionPointing(ra, dec, startUtc, objRa, objDec))
            objRa[0] = objDec[0] = '\0';
        site = q.dark ? OpticsSite{}
                      : opticsSite(benchShotLoc(q.loc, optics::location()), q.site.latKnown, q.site.latNorth, q.site.known,
                                   q.site.lonEast);
        SessionLog kv{&q, t.exposure, startIso[0] ? startIso : nullptr, ra[0] ? ra : nullptr,
                      dec[0] ? dec : nullptr, optLine, kIrisVersion};
        kv.probeExp    = kAutoProbeExp;
        kv.probeMedian = probeMedian;
        if (moon)
        {
            kv.lines   = t.lines;
            kv.nProbes = nProbes;
            std::memcpy(kv.probes, probes, sizeof(probes));
            kv.disc   = true;
            kv.discCx = moonStored(disc.cx);
            kv.discCy = moonStored(disc.cy);
            kv.discN  = disc.n;
        }
        kv.site        = &site;
        kv.camera      = atFinder ? "finder" : "eyepiece";
        char motus[24];
        kv.motus = motusfw::motusVersion(motus, sizeof(motus)) ? motus : nullptr;
        if (!sessionLogHead(kv, text, kTextCap))
            text[0] = '\0';
        if (bias >= 0)
            std::snprintf(text + std::strlen(text), kTextCap - std::strlen(text), "bias=%.2f\n", bias);
        if (q.bench)  // a sky test run: its `bench:` line (hw/Bench writes the end one; the last one wins)
        {
            BenchInfo b = q.benchAt;
            b.loc       = q.loc;
            b.finder    = atFinder;
            b.end       = BenchEnd::Run;
            char bl[160];
            if (benchLine(b, bl, sizeof(bl)))
                std::snprintf(text + std::strlen(text), kTextCap - std::strlen(text), "%s", bl);
        }
        const size_t head = std::strlen(text);
        char exp[16];
        sessionExpText(q.exp, exp, sizeof(exp));
        const int hn = std::snprintf(text + head, kTextCap - head,
                      "OAC imaging session %s\n"
                      "OAC Iris %s, OV5640 RAW8 %s, ISP RAW set B (defect pixel correction only; no lens, colour or "
                      "gamma), hardware 2x2 binned, files 1280x948; rows 0-11, columns 0-63 and 1244+ left out of every "
                      "statistic\n"
                      "target: %s\nstart time (UTC; the phone's, else Iris's clock): %s\n"
                      "exposure: %s s %s, %.6f s set (%d lines x HTS %d at 10 MHz), frame period %.4f s\n"
                      "frames: %d, gain: x%d (0x350A/B = 0x%03X), black level calibration off (raw black about 67 ADU)\n"
                      "frame: sensor window 2560x1920 at (32,16), 2x2 binned to 1280x960 of which 1280x948 arrive (the "
                      "ISP keeps 12 border rows); the bus carries 8 of the sensor's 10 bits; sessions keep no "
                      "full-resolution frame (2592x1944 not reached); FITS pixel size and scale are 2x the optics "
                      "line's per sensor pixel\n"
                      "registers: %s\n"
                      "%s%s%s"
                      "per frame: t = ms after start; mean/median/sd/min/max/zero/sat (>=250)/hot (>= median + 20) in ADU over the "
                      "frame (mean = the frame's level: scene light plus black and sensor glow); stars on the 640x474 star image; dx/dy = shift to frame 1 in file pixels; k = dark scale to "
                      "the master, sigma = frame noise (ADU), die = ESP32 C, calib frame = calibration ms "
                      "(its steps: hp(L) at the samples, k fits, star image, star search, near-star drop, sigma; "
                      "stats = the frame statistics above)\n",
                      job.id, kIrisVersion, kBayer, q.target[0] ? q.target : "(none)",
                      q.time[0] ? q.time : "(none: NODATE, folder numbered)", exp,
                      moon ? "locked by the Moon meter" : metered ? "locked by the Auto probe" : "requested", t.exposure, t.lines, t.hts, t.frame, q.count,
                      q.gain, gainReg, regs, optLine, memStart, memRaw);
        if (hn < 0 || static_cast<size_t>(hn) >= kTextCap - head)
            blog::printf("session %s: session.txt head cut at %u bytes\n", job.id, static_cast<unsigned>(kTextCap));
        TextJob tj{logPath, text, "w"};
        headerWritten = sd::job(textJob, &tj);
        if (!headerWritten)
            error = "card";
    }
    // Live calibration (design §5.1-§5.4): the master prep now, inside the settle (the frames meanwhile are judged by their
    // timestamps, so frame 1 always comes after it), then per frame core/Calib calibFrame. Its own set: no memory for it
    // leaves the frames uncalibrated, the session goes on.
    char *const hdr = frameHdr;
    // The run's temperature step, read at its start (hw/CamTemp; the sensor Off: notemp): its frames' OACTEMP and the
    // master a light run takes (core/Session pickMaster: its own step, the nearest within 10 C, notemp, none).
    char tkey[12];
    {
        const camtemp::Reading r = camtemp::read();
        tempKey(r.have, r.celsius, tkey, sizeof(tkey));
    }
    MasterPick pick{"", 0, false};
    BufSet cbufs(mem::port());
    CalibRun run{kW, kH, nullptr, nullptr, nullptr, static_cast<float>(kAutoBlackAdu), nullptr, nullptr, nullptr, nullptr};
    bool calibOn = false, master = false;
    uint32_t *hot = nullptr;
    size_t nHot   = 0;
    if (!error && headerWritten && moon)  // no master dark at milliseconds (design: the dark current is ~0)
    {
        portENTER_CRITICAL(&lock);
        curUsed[0] = '\0';  // no master picked: the notemp one is not busy
        portEXIT_CRITICAL(&lock);
        appendText(logPath, "calib: none (Moon: no master dark, no calibration; frames aligned on the disc centroid)\n");
    }
    else if (!error && headerWritten)  // an Auto run stopped while metering has no folder: nothing to calibrate or log
    {
        const uint32_t p0 = millis();
        const size_t cap  = calibSampleCap(kW, kH);
        auto *freeBits    = cbufs.get<uint8_t>(static_cast<size_t>(kW) * kH / 8, MemKind::Psram);
        run.y             = cbufs.get<int16_t>(cap, MemKind::Psram);
        run.work          = cbufs.get<int64_t>(calibWorkWords(kW), MemKind::Psram);
        run.starWork      = q.dark ? nullptr : cbufs.get<float>(calibStarWork(kW, kH), MemKind::Psram);
        run.r1            = q.count > 1 ? cbufs.get<int16_t>(cap, MemKind::Psram) : nullptr;  // dropped after frame 2
        run.free          = freeBits;
        calibOn           = cbufs.ok();
        char darkFile[40] = "", darkPath[96] = "";
        static char line[256];  // camera task only (off its stack)
        line[0] = '\0';
        if (!q.dark)  // card stats only: picked with no memory for the calibration too (the stack and the advice read it)
        {
            pick = pickMaster(t.exposure, q.gain, tkey, masterOnCard, nullptr);
            portENTER_CRITICAL(&lock);
            std::memcpy(curTempKey, tkey, sizeof(curTempKey));
            if (pick.found)
                std::memcpy(curUsed, pick.key, sizeof(curUsed));
            else
                curUsed[0] = '\0';
            curGap = pick.gapC;
            portEXIT_CRITICAL(&lock);
        }
        if (calibOn && !q.dark && darkName(t.exposure, q.gain, pick.found ? pick.key : tkey, darkFile, sizeof(darkFile)))
        {
            std::snprintf(darkPath, sizeof(darkPath), "/sd/OAC/DARKS/%s", darkFile);
            ReadJob rj{darkPath, 0, 0, nullptr, io, hdr};
            char bias[24];
            master = pick.found && sd::job(readJob, &rj) &&  // pick.found: a whole master's size (masterOnCard)
                     darkMatches(hdr, kFitsBlock, t.exposure, q.gain, kW, kH, pick.key);  // a master: one block
            if (master && fitsCard(hdr, kFitsBlock, "OACBIAS", bias, sizeof(bias)))
                run.bias = static_cast<float>(std::atof(bias));  // none: an old master, which never matches anyway
        }
        if (master)
        {
            size_t nx       = 0;
            char steps[64]  = "";
            const char *why = prepMaster(cbufs, darkPath, io, freeBits, run, hot, nHot, nx, idle, stopRequested, steps,
                                         sizeof(steps));
            if (!why)
                std::snprintf(line, sizeof(line),
                              "calib: master OAC/DARKS/%s, bias %.2f, %u samples, %u hot list pixels, prep %lu ms "
                              "(%s)\n",
                              darkFile, run.bias, static_cast<unsigned>(nx), static_cast<unsigned>(nHot),
                              static_cast<unsigned long>(millis() - p0), steps);
            else
            {
                master = false;
                if (std::strcmp(why, "stopped") == 0)
                    std::snprintf(line, sizeof(line), "calib: stopped\n");
                else
                    std::snprintf(line, sizeof(line), "calib: %s OAC/DARKS/%s, frames not calibrated\n", why,
                                  darkFile);
            }
        }
        if (!calibOn)
        {
            cbufs.release();
            std::snprintf(line, sizeof(line), "calib: no memory, frames not calibrated\n");
        }
        else if (!master)
        {
            calibFreeMask(kW, kH, nullptr, 0, freeBits);  // the valid pixels
            if (!line[0])
                std::snprintf(line, sizeof(line), "calib: %s%s%s, samples over the valid pixels\n",
                              q.dark ? "dark run, no calibration" : "no master dark",
                              darkFile[0] ? " OAC/DARKS/" : "", darkFile);
        }
        blog::printf("session %s: %s", job.id, line);
        appendText(logPath, line);
    }
    // Auto: the settle is long past, so this drops only the two frames around the new exposure.
    // ponytail: two frames, as after any setup (up to 40 s at 20 s); not benched whether the level also needs a fresh
    // settle after an exposure change (then settle again here, or meter at the session's first rung).
    settle();
    static Star ref[kMaxStars];
    static Star stars[2 * kMaxStars];  // calibFrame's search: the master check may drop some, kMaxStars kept
    int nRef = 0;
    int64_t notBeforeUs = 0;  // after a polar nudge or a dither: a frame whose exposure began earlier saw the move
    // Dithering (q.dither, light runs): asked with every cfg::kGuideDitherEvery-th frame, waited for before the next.
    bool ditherWait = false;
    int ditherAsked = 0, ditherMoved = 0, ditherBase = 0;
    MoonDisc moonRef{};  // a Moon run's reference: the first frame that passed (frame 1 on the card)
    int skipped = 0, skipRun = 0;  // a Moon run's dropped frames, and in a row
    int64_t prevUs      = 0;  // the last kept frame's exposure start, and how late it reached this task (lost slots)
    int32_t prevLate = 0, prevWait = 0;
    uint32_t prevGot = 0;  // millis() when this task took it
    for (int k = 1; !error && k <= q.count && !stopRequested(); ++k)
    {
        setState(SessionState::Exposing);
        // A polar nudge goes between frames only: no light frame sees the ALT/AZ move.
        char nudgeLine[200];
        if (!moon && guide::nudgeHold(idle, stopRequested, frameMs, nudgeLine, sizeof(nudgeLine)))
        {
            notBeforeUs = esp_timer_get_time() - static_cast<int64_t>(frameMs) * 1000;  // nudgeHold waits a period after
            if (nudgeLine[0])  // empty when a session stop ended the wait before the nudge did
                appendText(logPath, nudgeLine);
            if (stopRequested())
                break;  // the motors may still move: frame k would show it
        }
        if (ditherWait)  // the dither asked with the last frame: its pulse and settle, then frames that began after
        {
            ditherWait        = false;
            const uint32_t w0 = millis();
            uint32_t endMs    = 0;
            while (guide::dithering(endMs) && !stopRequested() && millis() - w0 < cfg::kGuideDitherWaitMs)
            {
                if (idle)
                    idle();
                vTaskDelay(pdMS_TO_TICKS(20));
            }
            if (guide::dithers() != ditherBase)  // it moved (else the frame went unused or guiding stopped: nothing to drop)
            {
                ++ditherMoved;
                // Frames that began before the move settled are dropped (a timed-out wait: before now).
                const int64_t nowUs = esp_timer_get_time();
                notBeforeUs = std::min<int64_t>(nowUs, nowUs - static_cast<int64_t>(static_cast<int32_t>(millis() - endMs)) * 1000);
            }
            if (stopRequested())
                break;
        }
        const uint32_t askMs = millis();
        camera_fb_t *fb = held ? held : nextFrame(millis() + 3 * frameMs + 10000, idle, true);
        held            = nullptr;
        int nudged      = 0;
        while (fb && startUs(fb) < notBeforeUs)  // exposed during the nudge (two may be queued)
        {
            ++nudged;
            esp_camera_fb_return(fb);
            fb = nextFrame(millis() + 3 * frameMs + 10000, idle, true);
        }
        if (!fb)
        {
            if (!stopRequested())
                error = "frame";
            break;
        }
        const uint32_t startMs = static_cast<uint32_t>(startUs(fb) / 1000);  // millis() of its exposure's start
        const uint32_t endMs   = startMs + frameMs;                          // and its end
        const uint32_t tMs     = startMs + frameMs - started;                // its readout's start (the old "came")
        // A slot no frame came from (the driver drops a short frame or one with no free buffer, silently): said with
        // when this frame and the one before reached this task after their readout began, and how long it waited.
        const int32_t late = static_cast<int32_t>(millis() - endMs), wait = static_cast<int32_t>(millis() - askMs);
        const int lost = k > 1 ? sessionLostSlots(prevUs, startUs(fb), frameMs, askMs - prevGot) : 0;
        if (lost > nudged)  // the frames dropped on purpose (a nudge or a dither) are no news
        {
            char lostLine[240];
            std::snprintf(lostLine, sizeof(lostLine),
                          "frame %d: %d exposure slot(s) lost before it (%d dropped after a polar nudge or a dither); frame %d came "
                          "%ld ms after its readout began (waited %ld ms), frame %d %ld ms (waited %ld ms)\n",
                          k, lost, nudged, k - 1, static_cast<long>(prevLate), static_cast<long>(prevWait), k,
                          static_cast<long>(late), static_cast<long>(wait));
            blog::printf("session %s: %s", job.id, lostLine);
            appendText(logPath, lostLine);
        }
        prevUs   = startUs(fb);
        prevLate = late;
        prevWait = wait;
        prevGot  = millis();
        // The driver's buffer back before the work and the save, from a copy: a slow card save (4.3 s seen) never holds
        // one of the two buffers past the next frame's start (bench 2026-12-09: a lost frame without it).
        std::memcpy(shot, fb->buf, kMemSessionCopy);
        esp_camera_fb_return(fb);
        fb = nullptr;
        // A Moon frame whose disc fails (core/Moon moonFrameSkip; the first against itself) is dropped before its save:
        // logged, not counted, and another one taken. Every saved Moon frame is aligned.
        MoonDisc md{};
        if (moon)
        {
            md              = moonDiscOf(shot, bin);
            const char *why = moonFrameSkip(k == 1 ? md : moonRef, md, kBinW, kBinH);
            if (why)
            {
                ++skipped;
                portENTER_CRITICAL(&lock);
                curSkipped = skipped;
                portEXIT_CRITICAL(&lock);
                char sl[120];
                std::snprintf(sl, sizeof(sl), "frame skipped: %s (disc %d px at %.1f,%.1f)\n", why, md.n,
                              static_cast<double>(moonStored(md.cx)), static_cast<double>(moonStored(md.cy)));
                blog::printf("session %s: %s", job.id, sl);
                appendText(logPath, sl);
                if (++skipRun >= kMoonLostSkips)
                {
                    error = "moonlost";
                    break;
                }
                --k;  // the same frame number again
                continue;
            }
            skipRun = 0;
            if (k == 1)
                moonRef = md;
        }
        // Light frames: the stars of the calibrated star image (master check included); a dark run's as before.
        const uint32_t c0 = millis();
        CalibFrame cf{0, false, 0, 0};
        if (calibOn)
        {
            // At the SD and files tasks' priority (1, core 0), so card jobs share the core by time slices; at the
            // camera task's 2 they got one tick per calibYield and timed out (bench 2026-12-10). The buffer is back.
            const UBaseType_t prio = uxTaskPriorityGet(nullptr);
            vTaskPrioritySet(nullptr, tskIDLE_PRIORITY + 1);
            cf = calibFrame(run, shot, k, bin, stars, 2 * kMaxStars, kStarWin);
            vTaskPrioritySet(nullptr, prio);
        }
        const int ns = moon                 ? 0
                       : calibOn && !q.dark ? (cf.stars < kMaxStars ? cf.stars : kMaxStars)
                                            : binnedStars(shot, kB2, bin, stars);
        const uint32_t calibMs = millis() - c0;
        if (k == 2)
        {
            cbufs.drop(run.r1);  // frame 1's residual: the temporal sigma is measured
            run.r1 = nullptr;
        }
        portENTER_CRITICAL(&lock);
        std::memcpy(lastStar, stars, sizeof(Star) * ns);
        lastStarCount = ns;
        lastStarMs    = millis();
        lastStarStart = 0;  // a session's frame: never a Centre's fresh frame
        lastStarW     = kB2.w * kB2.bin;
        lastStarH     = kB2.h * kB2.bin;
        if (!q.dark)
        {
            std::memcpy(skyStar[k % kSkyFrames], stars, sizeof(Star) * ns);
            skyStarN[k % kSkyFrames] = ns;
            skyStarK[k % kSkyFrames] = k;
        }
        portEXIT_CRITICAL(&lock);
        FrameInfo &fi        = info[k - 1];
        fi.k                 = cf.k;
        fi.sigma             = cf.sigma;
        GuideFrame gf{false, 0, 0, 0, ns, startMs, endMs};
        if (moon)  // the disc centroid's shift to the reference (frame = ref + d), even
        {
            fi.stars   = 0;
            fi.aligned = true;
            fi.dx      = static_cast<int16_t>(stackEvenShift(md.cx - moonRef.cx, kCell));
            fi.dy      = static_cast<int16_t>(stackEvenShift(md.cy - moonRef.cy, kCell));
            moonVals[k - 1]           = md.sharp;
            moonVals[q.count + k - 1] = static_cast<float>(md.n);
        }
        else if (k == 1)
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
            gf = GuideFrame{found, fx * kStackBin, fy * kStackBin, m, ns, startMs, endMs};  // sensor px, as GDE2
        }
        if (q.dither && !q.dark && k < q.count && k % cfg::kGuideDitherEvery == 0)
        {
            ++ditherAsked;
            ditherBase = guide::dithers();
            ditherWait = guide::ditherNext(k / cfg::kGuideDitherEvery);  // carried by this frame's correction
        }
        if (!moon)  // a Moon run is never guided (session::unguidedImaging)
            guide::onFrame(gf, GuideSource::Session);  // before the save: a correction runs while the card writes
        const uint32_t s0 = millis();
        const Stats st    = frameStats(shot, kB2);
        const uint32_t statsMs = millis() - s0;
        portENTER_CRITICAL(&lock);
        curSat = 100.0f * static_cast<float>(st.sat) / st.n;  // the page warns over 1 %
        const float satNow = curSat;
        portEXIT_CRITICAL(&lock);
        satMax = std::max(satMax, satNow);
        satFrames += satNow > 1.0f ? 1 : 0;
        setState(SessionState::Saving);
        char date[24];
        const bool hasDate = q.time[0] && sessionTimeAfter(q.time, tMs / 1000, date, sizeof(date));
        FitsHeader fh{16, kW, kH, t.exposure, q.gain, hasDate ? date : nullptr, q.target, kBayer,
                      q.dark ? "DARK" : "LIGHT", 0, nullptr, software(), nullptr, q.dark ? nullptr : &fo, t.vts,
                      kModeKey, tkey};
        const camtemp::Reading cr = camtemp::read();  // at readout, as the die
        fi.ccd          = cr.have ? ccdRound(cr.celsius) : NAN;  // one value for the stack and the card (a re-stack's median)
        fh.ccd          = fi.ccd;
        fh.binning      = kB2.bin;
        fh.die          = dieNow.load();  // at readout (the loop's last temperatureRead())
        fh.k            = master ? cf.k : -1;
        fh.objRa        = objRa[0] ? objRa : nullptr;
        fh.objDec       = objDec[0] ? objDec : nullptr;
        fh.hasLat       = site.hasLat;
        fh.hasLon       = site.hasLon;
        fh.siteLat      = site.lat;
        fh.siteLon      = site.lon;
        char benchVer[24];
        if (q.bench)
            fh.benchVer = benchVerText(q.benchAt.ver, benchVer, sizeof(benchVer));
        if (fh.die >= 0)
        {
            dieSum += fh.die;
            ++dieN;
        }
        const size_t hn = fitsHeader(fh, hdr, kFitsHeaderMax);
        char path[kRunPathMax], ct[kSessionCalibTextMax] = "";
        static char line[448];  // camera task only (off its 8 KB stack, beside calibFrame's)
        framePath(job.dir, job.id, k, path, sizeof(path));
        if (calibOn && !sessionCalibText(master, cf.k, cf.fallback, cf.sigma, fh.die, ct, sizeof(ct)))
            ct[0] = '\0';
        char mt[64] = "";  // a Moon frame's disc (stored-frame px, lit binned px) and sharpness
        if (moon)
            std::snprintf(mt, sizeof(mt), " disc=%.1f,%.1f,%d sharp=%.4g", static_cast<double>(moonStored(md.cx)),
                          static_cast<double>(moonStored(md.cy)), md.n, static_cast<double>(md.sharp));
        const int ln = std::snprintf(
            line, sizeof(line),
            "%04d t=%lu mean=%.2f median=%d sd=%.2f min=%d max=%d zero=%lu sat=%lu hot=%lu stars=%d dx=%d dy=%d%s%s%s\n",
            k, static_cast<unsigned long>(tMs), st.mean, st.median, st.sd, st.min, st.max,
            static_cast<unsigned long>(st.zero), static_cast<unsigned long>(st.sat), static_cast<unsigned long>(st.hot),
            ns, fi.dx, fi.dy, ct, mt, k == 1 ? " (reference)" : fi.aligned ? "" : " (not aligned: zero offset)");
        if (calibOn && ln > 0 && static_cast<size_t>(ln) < sizeof(line))  // B7 reads the camera task's time per frame
        {
            auto ms = [](uint32_t us) { return static_cast<unsigned long>(us / 1000); };
            std::snprintf(line + ln, sizeof(line) - ln,
                          "calib frame %d: %lu ms (hp %lu, fit %lu, star image %lu, search %lu, drop %lu, sigma %lu, "
                          "stats %lu)\n",
                          k, static_cast<unsigned long>(calibMs), ms(cf.us.hp), ms(cf.us.fit), ms(cf.us.starImage),
                          ms(cf.us.search), ms(cf.us.drop), ms(cf.us.sigma), static_cast<unsigned long>(statsMs));
        }
        FrameJob fj{path, hdr, hn, shot, io, line, logPath};
        const uint32_t w0 = millis();
        const bool ok     = hn > 0 && sd::job(frameJob, &fj);
        if (idle)
            idle();  // live view requests that came during the write
        // Two prints: the log's 256-byte buffer would cut the calibration's step times.
        const int head = ln > 0 && static_cast<size_t>(ln) < sizeof(line) ? ln : static_cast<int>(std::strlen(line));
        blog::printf("session %s: frame %d %s in %lu ms: %.*s", job.id, k, ok ? "saved" : "FAILED",
                      static_cast<unsigned long>(millis() - w0), head, line);
        if (line[head])
            blog::printf("%s", line + head);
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
    if (held)
        esp_camera_fb_return(held);  // a stop right after the settle
    deinitRaw();
    if (q.dither && !q.dark && headerWritten)
    {
        char line[200];
        std::snprintf(line, sizeof(line),
                      "dither: %d of %d moved the guide setpoint (after every %d frames, within +-%.0f sensor px; the "
                      "frame exposed during each move dropped; none without guiding)\n",
                      ditherMoved, ditherAsked, cfg::kGuideDitherEvery, static_cast<double>(cfg::kGuideDitherPx));
        blog::printf("session %s: %s", job.id, line);
        appendText(logPath, line);
    }
    // The guiding RMS for the session text, before session-source guiding ends (only a run going now: its history is
    // this session's corrections, cleared at its start).
    SessionTail tail{0, q.tzMin, 0, 0, 0, 0, satMax, satFrames};
    if (q.dark || !guide::running() || !guide::rms(tail.rmsRa, tail.rmsDec, tail.rmsTotal, tail.guideN))
        tail.guideN = 0;
    char check[128];
    if (!q.dark && headerWritten && guide::mountLine(check, sizeof(check)))
        appendText(logPath, check);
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
        char endIso[24] = "", line[192], ts[32] = "temporal_sigma=none\n";
        nights::isoOf(startUtc ? startUtc + (millis() - started) / 1000 : 0, endIso, sizeof(endIso));
        if (run.temporalSigma > 0)
            std::snprintf(ts, sizeof(ts), "temporal_sigma=%.3f\n", run.temporalSigma);
        std::snprintf(line, sizeof(line), "frames_saved=%d\n%s%s%s%send_reason=%s\n", done, endIso[0] ? "end_utc=" : "",
                      endIso, endIso[0] ? "\n" : "", ts,
                      sessionEndReason(error, stopped ? (why ? why : "cancel") : nullptr));
        appendText(logPath, line);
        tail.endUtc = startUtc ? startUtc + (millis() - started) / 1000 : 0;
        if (sessionLogTail(tail, line, sizeof(line)))
            appendText(logPath, line);
    }
    if (moon && headerWritten)  // in place of the sky meter's line: the saved frames' sharpness and disc size
    {
        float *sh = moonVals, *nv = moonVals + q.count;
        std::sort(sh, sh + done);
        std::sort(nv, nv + done);
        const auto med = [&](const float *v) { return done ? (v[(done - 1) / 2] + v[done / 2]) / 2 : 0.0f; };
        char line[128];
        if (sessionMoonLine(line, sizeof(line), done, skipped, done ? sh[0] : 0, med(sh), done ? sh[done - 1] : 0,
                            static_cast<int>(std::lround(med(nv)))))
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
    // Filled in place (off the camera task's stack, which it would cost 920 B): nothing reads stackJob while a session
    // runs (the stack task copies it only once queued; a re-stack is refused while busy).
    StackJob &sj = stackJob;
    sj           = StackJob{};
    // The card buffer and the frame list move on to the stack (no free and malloc in between); the live view comes back
    // only once the stack has freed them (hw/Cam runSession).
    if (stackIt)
    {
        sj.io   = bufs.take(io);
        sj.info = bufs.take(info);
        sj.hot  = cbufs.take(hot);  // nullptr with no master
        sj.nHot = sj.hot ? nHot : 0;
    }
    bufs.release();  // the rest before the stack starts
    cbufs.release();
    {
        char line[200];
        char where[72];  // the camera task's high-water mark for B7
        std::snprintf(where, sizeof(where), "session end (RAW released, camera task left %u B)",
                      static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
        mem::log(where, line, sizeof(line));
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
        sj.vts      = t.vts;
        sj.optics   = fo;
        std::memcpy(sj.objRa, objRa, sizeof(sj.objRa));
        std::memcpy(sj.objDec, objDec, sizeof(sj.objDec));
        sj.site     = site;
        sj.bias     = bias;
        sj.die      = dieN ? dieSum / dieN : -1;
        sj.temporalSigma = run.temporalSigma;
        std::memcpy(sj.tempKey, tkey, sizeof(sj.tempKey));
        sj.pick = pick;
        sj.moonSkipped = moon ? skipped : -1;
        sj.ended       = error;
        if (!q.dark)
        {
            std::memcpy(sj.ref, ref, sizeof(Star) * nRef);
            sj.nRef = nRef;
        }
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
    *error = startRaw(kFull, "solve RAW");
    if (*error)
    {
        deinitRaw();
        return -1;
    }
    char regs[400];
    setupRaw(t, sessionGainReg(gain), regs, sizeof(regs));
    BufSet bufs(mem::port());
    auto *bin = bufs.get<uint16_t>(static_cast<size_t>(kFull.binW) * kFull.binH, MemKind::Psram);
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
            const int ns = binnedStars(fb->buf, kFull, bin, s);
            n            = ns < max ? ns : max;
            std::memcpy(out, s, sizeof(Star) * n);
            const Stats st = frameStats(fb->buf, kFull);
            *satPct        = 100.0 * static_cast<double>(st.sat) / st.n;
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

// Measure sky (m27): one light frame in the session mode for hw/Solve's zenith run, kept in memory only (no file, no
// pointing, no DATE-OBS anywhere): the light session's master pick (pickMaster, the run's temperature step), its prep
// and k fit (prepMaster, calibFrame), then the frame calibrated as skyMeasure calibrates a stored one (calibApply with
// the master's rows) into luminance cells (skyLumRows). The sensor's settle as a session's (two frames after the setup,
// its exposure beginning cfg::kSessionSettleMs after it).
int skyShot(double exp, int gain, float *&lum, Star *out, int max, void (*idle)(), bool (*stopped)(), const char **error)
{
    static_assert(kSkyLumW == kBinW && kSkyLumH == kBinH, "the luminance cells are the star image's grid");
    const SessionTiming t = sessionTiming(exp);
    lum                   = nullptr;
    *error                = nullptr;
    esp_camera_deinit();  // the live view setup, on every path: the camera task re-inits it after this returns
    char tkey[12], darkFile[40] = "", darkPath[96] = "";
    {
        const camtemp::Reading r = camtemp::read();
        tempKey(r.have, r.celsius, tkey, sizeof(tkey));
    }
    const MasterPick pick = pickMaster(t.exposure, gain, tkey, masterOnCard, nullptr);
    CalibRun run{kW, kH, nullptr, nullptr, nullptr, static_cast<float>(kAutoBlackAdu), nullptr, nullptr, nullptr, nullptr};
    bool master = false;
    {
        BufSet hb(mem::port());  // the master's header in a card buffer of its own, given back before the RAW init
        auto *hdr = reinterpret_cast<char *>(hb.get<uint8_t>(kMemCardIo, MemKind::Dma));
        if (!hdr)
            *error = "lowmem";
        else if (pick.found && darkName(t.exposure, gain, pick.key, darkFile, sizeof(darkFile)))
        {
            std::snprintf(darkPath, sizeof(darkPath), "/sd/OAC/DARKS/%s", darkFile);
            ReadJob rj{darkPath, 0, 0, nullptr, nullptr, hdr};  // the header only
            char b[24];
            master = sd::job(readJob, &rj) && darkMatches(hdr, kFitsBlock, t.exposure, gain, kW, kH, pick.key);
            if (master && fitsCard(hdr, kFitsBlock, "OACBIAS", b, sizeof(b)))
                run.bias = static_cast<float>(std::atof(b));
        }
    }
    if (!*error && !master)
        *error = "nodark";  // no master: no frame (m18: no sky value without one)
    blog::printf("zenith: %.3f s x%d, master %s%s\n", t.exposure, gain, master ? "OAC/DARKS/" : "none for ",
                 master ? darkFile : tkey);
    if (*error)
        return -1;
    mem::log("zenith exposure start");
    *error = startRaw(kB2, "zenith RAW");
    if (*error)
    {
        deinitRaw();
        return -1;
    }
    char regs[400];
    setupBin2(t, sessionGainReg(gain), regs, sizeof(regs));
    const int64_t setupUs = esp_timer_get_time();
    BufSet bufs(mem::port());  // after the RAW init, as a session's: they never split the blocks it needs
    auto *io              = bufs.get<uint8_t>(kMemCardIo, MemKind::Dma);
    auto *shot            = bufs.get<uint8_t>(kMemSessionCopy, MemKind::Psram);
    auto *bin             = bufs.get<uint16_t>(static_cast<size_t>(kBinW) * kBinH, MemKind::Psram);
    BufSet cb(mem::port());
    auto *freeBits = cb.get<uint8_t>(static_cast<size_t>(kW) * kH / 8, MemKind::Psram);
    run.y          = cb.get<int16_t>(calibSampleCap(kW, kH), MemKind::Psram);
    run.work       = cb.get<int64_t>(calibWorkWords(kW), MemKind::Psram);
    run.starWork   = cb.get<float>(calibStarWork(kW, kH), MemKind::Psram);
    run.free       = freeBits;
    uint32_t *hot  = nullptr;
    size_t nHot = 0, nx = 0;
    const char *why = !bufs.ok() || !cb.ok() ? "no memory for"
                                             : prepMaster(cb, darkPath, io, freeBits, run, hot, nHot, nx, idle, stopped);
    if (why)
        *error = stopped() ? "stopped" : std::strcmp(why, "could not read") == 0 ? "card" : "lowmem";
    static Star stars[2 * kMaxStars];  // calibFrame's search (camera task only)
    CalibFrame cf{0, false, 0, 0};
    int ns                 = -1;
    const uint32_t frameMs = static_cast<uint32_t>(t.frame * 1000);
    for (int gone = 0; !*error;)
    {
        camera_fb_t *fb = nullptr;
        for (const uint32_t deadline = millis() + 3 * frameMs + 10000; !fb;)
        {
            if (idle)
                idle();
            if (stopped())
                break;
            fb = esp_camera_fb_get();
            if (!fb && static_cast<int32_t>(millis() - deadline) > 0)
                break;
        }
        if (!fb)
        {
            *error = stopped() ? "stopped" : "frame";
            break;
        }
        const int64_t began = static_cast<int64_t>(fb->timestamp.tv_sec) * 1000000 + fb->timestamp.tv_usec -
                              static_cast<int64_t>(frameMs) * 1000;
        if (gone >= 2 && began >= setupUs + static_cast<int64_t>(cfg::kSessionSettleMs) * 1000)
        {
            std::memcpy(shot, fb->buf, kMemSessionCopy);
            esp_camera_fb_return(fb);
            const UBaseType_t prio = uxTaskPriorityGet(nullptr);
            vTaskPrioritySet(nullptr, tskIDLE_PRIORITY + 1);  // as the session's calibFrame: card jobs share the core
            cf = calibFrame(run, shot, 1, bin, stars, 2 * kMaxStars, kStarWin);
            vTaskPrioritySet(nullptr, prio);
            ns = std::min(std::min(cf.stars, kMaxStars), max);
            std::memcpy(out, stars, sizeof(Star) * ns);
            break;
        }
        if (began + static_cast<int64_t>(frameMs) * 1000 >= setupUs)
            ++gone;  // its readout began after the setup
        esp_camera_fb_return(fb);
    }
    deinitRaw();
    cb.release();  // the prep's buffers before the strips and the cells
    auto *D = *error ? nullptr : bufs.get<uint16_t>(static_cast<size_t>(kSkyRows) * kW, MemKind::Psram);
    auto *C = *error ? nullptr : bufs.get<float>(static_cast<size_t>(kSkyRows) * kW, MemKind::Psram);
    lum     = *error ? nullptr : static_cast<float *>(heap_caps_malloc(sizeof(float) * kBinW * kBinH, MALLOC_CAP_SPIRAM));
    if (!*error && !(D && C && lum))
        *error = "lowmem";
    for (int y0 = 0; !*error && y0 < kH; y0 += kSkyRows)
    {
        const int n = kH - y0 < kSkyRows ? kH - y0 : kSkyRows;
        DarkReadJob dr{darkPath, y0, n, D, io, kIoRows * kRowBytes};
        if (!sd::job(darkReadJob, &dr))
        {
            *error = "card";
            break;
        }
        calibApply(shot + static_cast<size_t>(y0) * kW, D, static_cast<size_t>(n) * kW, run.bias, cf.k, C);
        for (int r = 0; r < n; r += 2)
            skyLumRows(shot + static_cast<size_t>(y0 + r) * kW, C + static_cast<size_t>(r) * kW, kW, y0 + r,
                       lum + static_cast<size_t>((y0 + r) / 2) * kBinW);
    }
    if (*error)
    {
        heap_caps_free(lum);
        lum = nullptr;
    }
    bufs.release();
    mem::log("zenith exposure end (RAW released)");
    blog::printf("zenith: frame %s: %d stars, k %.3f\n", *error ? *error : "calibrated", ns, static_cast<double>(cf.k));
    return *error ? -1 : ns;
}

bool cameraTaken()
{
    // imaging() and darks: a session or a dark hold may begin while the finder loop's flag is still set (it ends at its
    // next frame), so busy() && !autoLoop alone would miss them.
    return imaging() || darks::running() || (busy() && !guide::autoLoop()) || autofocus::running();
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

int lastStars(Star *out, int max, uint32_t &ageMs, int &sensorW, int &sensorH)
{
    portENTER_CRITICAL(&lock);
    const int n = lastStarCount < max ? lastStarCount : max;
    std::memcpy(out, lastStar, sizeof(Star) * n);
    ageMs   = lastStarMs ? millis() - lastStarMs : 0xFFFFFFFFu;
    sensorW = lastStarW;
    sensorH = lastStarH;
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
    s.skipped    = curSkipped;
    s.darkAdvice = sessionDarkAdvice(curMode, curListed, curDark, state, curCount, curDone, curStacked, curMasterThere);
    s.adviceGain = curGain;
    char tk[sizeof(curTempKey)], used[sizeof(curUsed)];
    std::memcpy(tk, curTempKey, sizeof(tk));
    std::memcpy(used, curUsed, sizeof(used));
    s.adviceGap = curGap;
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
    s.adviceKey  = tk;
    s.adviceUsed = used;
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
    if (held || sd::formatting() || autofocus::running() || solve::busy() ||
        catalog::uploading() ||  // it writes the card
        files::deleting())       // net/Files removes files meanwhile
        return StartResult::Busy;
    if (!cam::readySoon())
        return StartResult::NoCam;
    if (!sd::writable())
        return StartResult::NoCard;
    if (!sessionFitsCard(q.count, kFrameFileBytes, kStackFileBytes, sd::freeSpaceMB()))
        return StartResult::Space;
    // A loose PSRAM total (the live view's buffers come back first); the RAW init and the session's buffers are the exact check (internal RAM too)
    // and end the session with "lowmem".
    if (mem::refusal("session", memNeedRaw(kMemSessionPsram + static_cast<uint32_t>(q.count * sizeof(FrameInfo)),
                                           kMemSessionRaw)) ||
        mem::refusal("session stack", memNeedStack(false, q.count)))
        return StartResult::LowMem;
    Job j{};
    j.req = q;
    j.req.dither = q.dither && !q.bench;  // a sky test is shot unguided (m21)
    if (!q.nightUtc)  // the night is decided here, once: a later site change (or Auto's lock) keeps it
        j.req.site = netview::readSite();  // a dark batch brings its own (hw/Darks: its first pair's)
    if (!j.req.time[0])  // no phone time (a dark run, a page that sends none): Iris's clock from SNTP, else NODATE
    {
        const int64_t ms = sntp::utcMs();
        if (ms > 0)
            nights::compactOf(static_cast<uint32_t>(ms / 1000), j.req.time, sizeof(j.req.time));
    }
    const uint32_t seq = j.req.time[0] ? 0 : sd::reserveSessionSeq();
    const bool metered = q.mode == SessionMode::Auto || q.mode == SessionMode::Moon;  // named by capture() once locked
    if ((!j.req.time[0] && seq == 0) ||
        (!metered && (!sessionId(j.req, seq, j.id, sizeof(j.id)) || !sessionDir(j.req, seq, j.dir, sizeof(j.dir)))))
        return StartResult::Full;
    j.seq = seq;
    const bool inList = q.mode == SessionMode::Preset && darks::listed(q.exp, q.gain);
    portENTER_CRITICAL(&lock);
    if (working() || (hold && !chain) || solve::busy())  // another task started one since the check above (solve's lock inside ours: never the other way)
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
    curBench   = q.bench;
    curListed  = inList;
    curMasterThere = true;
    curTempKey[0]  = '\0';
    std::strcpy(curUsed, kTempKeyNone);  // until the camera task's pick: the notemp name is busy, as before
    curGap = 0;
    curDone    = 0;
    curSkipped = 0;
    curSat     = 0;
    curStacked = 0;
    curStack[0] = '\0';
    curFits[0]  = '\0';
    curSkyErr[0] = '\0';
    std::memcpy(curId, j.id, sizeof(curId));
    std::memcpy(curDir, j.dir, sizeof(curDir));
    portEXIT_CRITICAL(&lock);
    cam::wake();
    std::snprintf(id, idCap, "%s", j.id);
    return StartResult::Ok;
}

bool masterFor(double exp, int gain)
{
    char tkey[12];
    const camtemp::Reading r = camtemp::read();
    tempKey(r.have, r.celsius, tkey, sizeof(tkey));
    return exp > 0 && pickMaster(sessionTiming(exp).exposure, gain, tkey, masterOnCard, nullptr).found;
}

void lastRun(LastRun &out)
{
    static_assert(sizeof(out.skyErr) == sizeof(curSkyErr), "one SKYERR size");
    portENTER_CRITICAL(&lock);
    std::memcpy(out.id, curId, sizeof(out.id));
    std::memcpy(out.dir, curDir, sizeof(out.dir));
    std::memcpy(out.skyErr, curSkyErr, sizeof(out.skyErr));
    portEXIT_CRITICAL(&lock);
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
        return http::sendJson(req, "503 Service Unavailable", sd::cardErrorJson());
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
    if (busy() || sd::formatting() || catalog::uploading() || files::deleting())
        return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"busy\"}");
    if (!sd::writable())
        return http::sendJson(req, "503 Service Unavailable", sd::cardErrorJson());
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
    curBench    = false;
    curMasterThere = true;
    portEXIT_CRITICAL(&lock);
    queueStack(sj);
    return http::sendJson(req, "202 Accepted", "{\"ok\":true}");
}

bool fileBusy() { return files::busy(); }

void noteDie(float c) { dieNow.store(c); }

bool writingTo(char *dir, size_t cap, bool &exposing, bool &stacking, char *dark, size_t darkCap)
{
    char cur[sizeof(curDir)];
    portENTER_CRITICAL(&lock);
    exposing         = (queued || capturing) && !loopJob;
    stacking         = stackQueued || state == SessionState::Stacking;
    const bool light = exposing && !curDark && curExp > 0;
    const double exp = curExp;
    const int gain   = curGain;
    char used[sizeof(curUsed)], tk[sizeof(curTempKey)];
    std::memcpy(used, curUsed, sizeof(used));
    std::memcpy(tk, curTempKey, sizeof(tk));
    std::memcpy(cur, curDir, sizeof(cur));
    portEXIT_CRITICAL(&lock);
    cur[sizeof(cur) - 1] = '\0';
    std::snprintf(dir, cap, "%s", exposing || stacking ? cur : "");
    if (dark && darkCap)
    {
        char name[40];
        dark[0] = '\0';
        // The master the camera task picked; none on the card: its own step's name (the sensor Off: the notemp one, as before).
        if (light && (used[0] || tk[0]) && darkName(exp, gain, used[0] ? used : tk, name, sizeof(name)))
            std::snprintf(dark, darkCap, "OAC/DARKS/%s", name);
    }
    return exposing || stacking;
}
}  // namespace iris::session
