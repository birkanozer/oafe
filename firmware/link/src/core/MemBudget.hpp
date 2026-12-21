#pragma once

#include <cstddef>
#include <cstdint>

// Memory for the imaging runs (hw/Session, hw/Solve, hw/Guide): the big buffers' sizes, the loose check before a run
// is queued ("lowmem" instead of a run that fails half way), the heap line for the logs, and BufSet, the one owner of
// a run's buffers (every path out of a run frees what it took; a buffer handed on moves with take()/adopt()).
// Internal RAM runs out first and fragments (firmware/link/CLAUDE.md "Internal RAM and TLS"): the RAW setup's ~30 KB
// internal DMA buffer is the RAW DMA reserve's block (lent to the driver), the card transfers need a 10 KB one.
namespace bridge
{
// Heap numbers at one moment. int* = MALLOC_CAP_INTERNAL, dmaLargest = the largest internal DMA-capable block (what
// the camera driver and the card buffers take), ps* = PSRAM.
struct HeapView
{
    uint32_t intFree;
    uint32_t intLargest;
    uint32_t dmaLargest;
    uint32_t psFree;
    uint32_t psLargest;
};

// ---- Sizes (bytes) ----
// Two RAW geometries (hw/Session): full resolution (the guide loop, Frame loop and solve exposure: 2560x1920, one
// buffer) and hardware 2x2 binned (sessions, single shots, dark runs and their stacks: 1280x948, two buffers).
// The full RAW frame buffer: the driver's GRAYSCALE 2560x1920, one PSRAM block (4.9 MB: it fits the PSRAM once).
constexpr uint32_t kMemRawFrame = 2560u * 1920u;
// A binned run's two RAW frame buffers (the driver's size override 1280x948, two buffers: frame cadence = exposure).
constexpr uint32_t kMemSessionRaw = 2u * 1280u * 948u;
// The driver's internal DMA buffer for either: 2 x 6 lines of 2560 or 2 x 12 lines of 1280 (esp32-camera ll_cam on the
// S3 with CONFIG_CAMERA_DMA_BUFFER_SIZE_MAX 32768: the largest whole-line half buffer under 16 KB whose line count
// divides the height, twice; bench 2026-12-09: the 1280x948 init's "dma buffer 30720").
constexpr uint32_t kMemRawDma = 2u * 6u * 2560u;
// What the live view setup (hw/Cam: JPEG, two buffers of 2592 x 1944 / 5 in PSRAM, a 16 KB internal DMA buffer) gives
// back when a RAW run deinits it.
constexpr uint32_t kMemLiveFrames = 2u * (2592u * 1944u / 5u);
constexpr uint32_t kMemLiveDma    = 16384;
// The card transfer buffer (internal DMA): 4 stored rows of 1280 16-bit pixels (only binned runs write frames). A
// session takes it after the RAW init and hands it to its stack; the stack's colour JPEG splits it (one float row read
// + the encoder's output).
constexpr uint32_t kMemCardIo = 4u * 1280u * 2u;
constexpr uint32_t kMemCardIoHalf = kMemCardIo / 2;  // = one 32-bit stack row (1280 x 4)
// The full-resolution star image (639 x 480 16-bit, 4x4 cells), PSRAM: a solve exposure, the guide and Frame loops.
constexpr uint32_t kMemBinned = 639u * 480u * 2u;
// A binned run's star image (640 x 474 16-bit, 2x2 cells of the binned frame: 4x4 sensor pixels as above).
constexpr uint32_t kMemSessionBinned = 640u * 474u * 2u;
// A binned session's copy of the frame it saves: the driver's buffer goes back at once, so a slow card save never
// holds one of the two and costs a frame.
constexpr uint32_t kMemSessionCopy = 1280u * 948u;
// A session besides the frames: its star image, the save copy and its session.txt header text (+ 16 bytes per frame:
// alignment, k, sigma). The live calibration's buffers (1.5-2.2 MB, hw/Session) are optional and not counted.
constexpr uint32_t kMemSessionPsram = kMemSessionBinned + kMemSessionCopy + 3072u;
// A stack (hw/Session stack(), binned 1280x948, design §5.5, §5.8). Strip rows R = clamp(2 MiB / (N x 1280 x 2), 8,
// kMemStackRowsMax), even (the preview takes row pairs); more than 50 frames (two passes, no N-frame buffer): the most.
// The upper clamp is 40, not the design's 64: at 64 frames counts of 12-13 took ~6.1 MB, more than N = 20 (bench B4
// may lower it to 16).
constexpr int kMemStackRowsMax = 40;
constexpr int memStackRows(int n)
{
    const int r = n > 50 ? kMemStackRowsMax : static_cast<int>((2u << 20) / (static_cast<uint32_t>(n < 1 ? 1 : n) * 2560u));
    return (r < 8 ? 8 : r > kMemStackRowsMax ? kMemStackRowsMax : r) & ~1;
}
// Master rows beyond a strip: the frames' vertical drift plus the list repair's 4 rows on each side.
constexpr int kMemStackDrift = 64;
constexpr uint32_t kMemStackHotCap = 1280u * 948u / 100u + 1u;  // the master hot list (top 1 %), uint32 each
constexpr uint32_t kMemStackPreview = 3u * 640u * 474u * 2u;   // colour preview 640x474 RGB 16-bit, the largest block
constexpr uint32_t kMemStackCrops   = 2u * 256u * 256u * 4u + 2u * 256u * 256u;  // noise crops: 2 float sums, 2 frames
// The colour JPEG after the strip loop (its buffers and the preview freed): core/Stack StackLook's work block over the
// sensor's valid area (stackLookWords(1280, 64, 12, 1244, 948) words), the 48-row float ring it reads the FITS through
// and the EXIF block (core/Exif kExifMax).
constexpr uint32_t kMemStackJpeg = 4u * 78512u + 48u * 1280u * 4u + 1536u;
// The N-frame strip buffer (int16 ADU x 16), or for more than 50 frames the two-pass sums (mean, M2, sum float; count,
// kept uint16) plus one frame's strip.
constexpr uint32_t memStackStrip(int n)
{
    const uint32_t px = static_cast<uint32_t>(memStackRows(n)) * 1280u;
    return n > 50 ? px * (3u * 4u + 2u * 2u + 2u) : static_cast<uint32_t>(n) * px * 2u;
}
// Everything a stack of n frames holds at its peak (the strip loop): the strip buffer, the master rows (uint16), one
// frame's calibrated (float) and raw rows (R + 8), the combined rows (float, R + 36: core/Calib calibRuleCap), the rule's
// free mask, work (calibWorkWords), scratch, mask and list flags, the per-frame repair counts and frame list (16 B), the
// hot list, the preview and the noise crops.
constexpr uint32_t memStackPsram(int n)
{
    const uint32_t r = static_cast<uint32_t>(memStackRows(n)), w = 1280u;
    const uint32_t scratch = r * w / 5u + 1u > 3u * w ? r * w / 5u + 1u : 3u * w;
    return memStackStrip(n) + (r + kMemStackDrift) * w * 2u + (r + 8u) * w * 5u + (r + 36u) * w * 4u + w * 948u / 8u +
           4u * w * 8u + scratch * 4u + ((r + 4u) * w + 7u) / 8u + kMemStackHotCap + static_cast<uint32_t>(n) * 20u +
           kMemStackHotCap * 4u + kMemStackPreview + kMemStackCrops;
}
constexpr uint32_t memStackPeak()
{
    uint32_t m = 0;
    for (int n = 1; n <= 999; ++n)  // kSessionCountMax
        m = memStackPsram(n) > m ? memStackPsram(n) : m;
    return m;
}
constexpr uint32_t kMemStackPsram = memStackPeak();
// The largest single block a stack takes: the N-frame strip buffer (up to 2 MiB) or the preview.
constexpr uint32_t memStackBlock(int n)
{
    return memStackStrip(n) > kMemStackPreview ? memStackStrip(n) : kMemStackPreview;
}
constexpr uint32_t memStackBlockPeak()
{
    uint32_t m = 0;
    for (int n = 1; n <= 999; ++n)  // kSessionCountMax
        m = memStackBlock(n) > m ? memStackBlock(n) : m;
    return m;
}
// A re-stack's pass 1 (before the stack's buffers): a whole frame, its star image, the free mask, the samples hp(X), hp(L)
// and frame 1's residual (core/Calib calibSampleCap each), the binned X, the master prep's row ring (hw/Session
// kPrepRing float rows), the hot list and work.
constexpr uint32_t kMemRestackPrepRing = 48;
constexpr uint32_t kMemRestackPass1 = 1280u * 948u + 640u * 474u * 2u * 2u + 1280u * 948u / 8u +
                                      3u * (1280u * 948u / 7u + 1u) * 2u + kMemRestackPrepRing * 1280u * 4u +
                                      kMemStackHotCap * 4u +
                                      4u * 1280u * 8u + 8192u;
// Internal RAM left for the rest of the Link (WiFi, httpd, FatFs file objects) while a run holds its blocks.
constexpr uint32_t kMemInternalSpare = 4096;

// What a run needs at the moment it is queued, before it frees anything.
struct MemNeed
{
    uint32_t psFree;    // PSRAM free
    uint32_t psBlock;   // one PSRAM block of this
    uint32_t intFree;   // internal free
    uint32_t dmaBlock;  // one internal DMA block of this
};
// A RAW run from the live view (session, solve exposure, guide loop) with `extraPsram` of its own buffers and `frames`
// of RAW frame buffers (kMemRawFrame full resolution, kMemSessionRaw a binned run): the live view's buffers come back
// first, so this is a PSRAM total only. Internal RAM is left to the RAW init and the run's
// own allocations (they end the run with "lowmem"): what is free internally when the request comes is no guide (a
// catalog build or a download gives its blocks back when a session starts, the live view its DMA buffer).
MemNeed memNeedRaw(uint32_t extraPsram, uint32_t frames = kMemRawFrame);
// A stack of `frames` (its memStackPsram and memStackBlock; 0: not known yet, a re-stack: the peaks over every count).
// restack: POST /api/cam/stack, which also takes its own card buffer.
MemNeed memNeedStack(bool restack, int frames = 0);
// A plate solve's catalog read: the catalog stars in PSRAM and one internal DMA block for its card buffer, nothing
// more internal (a "source":"session" solve runs beside a session, which leaves ~12 KB internal).
constexpr uint32_t kMemCatalogIo = 4096;  // hw/Solve kIoBytes
MemNeed memNeedCatalog(uint32_t catalogBytes);

// nullptr when `h` covers `need`, else "lowmem".
const char *memRefusal(const HeapView &h, const MemNeed &need);
// `h` as it would be with the RAW DMA reserve (`reserved` bytes held) lent: its internal RAM free and its DMA block.
HeapView withReserve(const HeapView &h, uint32_t reserved);

// "internal free 63252 largest 31732 DMA 31732, PSRAM free 6259748 largest 4194304" (cap >= 96; cut to fit).
void memText(const HeapView &h, char *out, size_t cap);

// ---- Buffer ownership ----
enum class MemKind : uint8_t
{
    Psram,      // PSRAM, uninitialised
    PsramZero,  // PSRAM, zeroed
    Dma,        // internal, DMA-capable (card transfers)
};
// The allocator: heap_caps on the board (hw/Mem), a counting fake in the native tests.
struct MemPort
{
    void *(*alloc)(size_t bytes, MemKind kind);
    void (*free)(void *p);
};

// A run's buffers, freed together by release() or the destructor, on every path out. Not thread-safe: one task.
class BufSet
{
public:
    explicit BufSet(const MemPort &port) : port_(port) {}
    ~BufSet() { release(); }
    BufSet(const BufSet &)            = delete;
    BufSet &operator=(const BufSet &) = delete;

    // A buffer the run needs: nullptr when there is no memory (ok() is false until release()) or the set is full.
    template <class T> T *get(size_t count, MemKind kind) { return static_cast<T *>(raw(count * sizeof(T), kind, true)); }
    // A buffer the run can do without (ok() stays as it was).
    template <class T> T *maybe(size_t count, MemKind kind) { return static_cast<T *>(raw(count * sizeof(T), kind, false)); }
    // Hands `p` out of the set (the caller owns it now). nullptr or a pointer the set does not hold: nullptr.
    template <class T> T *take(T *p) { return static_cast<T *>(takeRaw(p)); }
    // Takes ownership of `p` (allocated through the same port). nullptr: nothing; false when the set is full (`p` is
    // freed then, so it never leaks).
    bool adopt(void *p);
    // Frees one buffer early (nullptr or one the set does not hold: nothing).
    void drop(void *p);
    void release();  // frees every buffer; the set starts over (ok() again: a run's one retry)
    bool ok() const { return !failed_; }
    int held() const;

private:
    static constexpr int kMax = 20;  // a stack holds 16
    void *raw(size_t bytes, MemKind kind, bool required);
    void *takeRaw(void *p);
    const MemPort &port_;
    void *p_[kMax] = {};
    bool failed_   = false;
};

// ---- The RAW DMA reserve ----
// One internal DMA block for the RAW init's DMA buffer, taken at boot before WiFi, httpd and the tasks fragment the heap.
// A RAW init uses the block itself (lendBlock: the patched driver's esp_camera_oafe_dma_buffer, never freed meanwhile),
// and so does the live view setup whenever the block is idle (lendBlock(Live): a 16 KB buffer of its own beside the idle
// block left ~1-3 KB of DMA-capable RAM, bench t02) and a re-stack's card buffer when it finds no block of its own
// (lendIfShort): freed for them instead, their long-lived buffer and whatever else lands beside it split the hole for
// good (bench t10: the live view's lend, then every session "lowmem" until a reboot). It goes back to the heap only while an outbound TLS
// session needs internal RAM (lend), for minutes at most. Taken again once
// nobody has it out: kMemRawReserve (1 KB for the driver's small allocations or another task landing in the hole first),
// else kMemRawDma alone (a long-lived block in that 1 KB tail); a failed take is tried again at the next back()
// and by the loop every kMemReserveRetryMs (take() with nobody holding it).
// Not thread-safe: hw/Mem holds it under a mutex.
constexpr uint32_t kMemRawReserve = kMemRawDma + 1024u;
constexpr uint32_t kMemReserveRetryMs = 10000u;  // a failed try costs one heap_caps_malloc
// A camera init while an HTTPS session has the block out waits up to this for it to come back (hw/Mem reserveCamera,
// reserveLive): an init meanwhile would put its DMA buffer, then the live view's, in the hole (bench t10 step 5).
constexpr uint32_t kMemReserveTlsWaitMs = 30000u;
// An HTTPS session's lend while a live view init claims the reserve waits up to this for the init to place its DMA
// buffer (hw/Mem reserveLend): freed meanwhile, that buffer could land in the hole for the live view's lifetime.
constexpr uint32_t kMemLiveInitWaitMs = 10000u;
// A RAW init waits up to this after a failed take-back for the block (hw/Mem reserveCamera): bench 2026-12-10, the
// closed connection's state left the hole 2-10 s after a check.
constexpr uint32_t kMemReserveRetakeWaitMs = 15000u;
// A re-stack's own card buffer (kMemCardIo) as the largest-block number must show it: the allocator's size-class
// rounding (up to 512 bytes here) and heap poisoning's 12.
constexpr uint32_t kMemStackDmaNeed = kMemCardIo + 1024u;
class DmaReserve
{
public:
    enum Owner : uint8_t
    {
        Raw   = 1,  // a RAW run's camera (lendBlock), from initRaw() until the RAW camera is deinitialised
        Tls   = 2,  // an outbound HTTPS session (net/Update open() until its client is cleaned up)
        Live  = 4,  // the live view setup's DMA buffer whenever the block is idle (until its deinit)
        Stack = 8,  // a re-stack's card buffer (hw/Session stackRun), when it found no DMA block of its own
    };
    explicit DmaReserve(const MemPort &port) : port_(port) {}
    // Takes the block unless it is held or out. The bytes held afterwards (0: no block was free).
    uint32_t take();
    // `who` (an HTTPS session) needs the memory: the block goes back to the heap. True when it was held (freed now);
    // never while someone uses it in place (lendBlock): `who` is out then, with nothing freed.
    bool lend(uint8_t who);
    // `who` uses the block itself in place (a RAW init's camera DMA buffer, ...): `who` is out, the block stays held and
    // is never freed until back(who). The block (held() bytes), or nullptr when none is held or another owner than a
    // live view uses it: the driver mallocs its own.
    void *lendBlock(uint8_t who = Raw);
    // `who` is done: once nobody else has it out the block is taken again. True when this call tried (held() tells).
    bool back(uint8_t who);
    // An init or buffer that needs one internal DMA block of `block`: the block itself (lendBlock) when `h` (taken with
    // the reserve held) has none and nobody uses it in place; else nullptr.
    void *lendIfShort(const HeapView &h, uint32_t block, uint8_t who);
    // `who` allocates a block of its own next (lendIfShort gave nothing): out with nothing lent, so a lost block is not
    // taken again under its allocation (the loop's retry, a back()) until back(who). Held only over that allocation.
    void claim(uint8_t who) { out_ |= who; }
    uint32_t held() const { return bytes_; }
    uint32_t spare() const { return inPlace_ ? 0 : bytes_; }  // held and not in use: what a lend would free
    uint8_t out() const { return out_; }
    // Where the last block taken was and its size (hw/Mem names what pins that hole after a failed take-back).
    const void *lastAt() const { return last_; }
    uint32_t lastBytes() const { return lastBytes_; }
    // A block was taken once and is neither held nor out now: lost to whatever sits in its hole (not: never taken).
    bool lost() const { return !p_ && !out_ && last_; }

private:
    const MemPort &port_;
    void *p_         = nullptr;
    const void *last_ = nullptr;
    uint32_t lastBytes_ = 0;
    uint32_t bytes_  = 0;
    uint8_t out_     = 0;
    uint8_t inPlace_ = 0;  // the owners using p_ itself (lendBlock)
};
}  // namespace bridge
