#pragma once

#include <cstddef>
#include <cstdint>

// Memory for the imaging runs (hw/Session, hw/Solve, hw/Guide): the big buffers' sizes, the loose check before a run
// is queued ("lowmem" instead of a run that fails half way), the heap line for the logs, and BufSet, the one owner of
// a run's buffers (every path out of a run frees what it took; a buffer handed on moves with take()/adopt()).
// Internal RAM runs out first and fragments (firmware/link/CLAUDE.md "Internal RAM and TLS"): the RAW setup needs one
// ~30 KB internal DMA block of its own, the card transfers a 20 KB one.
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
// The RAW frame buffer: the driver's GRAYSCALE 2560x1920 (hw/Session), one PSRAM block.
constexpr uint32_t kMemRawFrame = 2560u * 1920u;
// The driver's internal DMA buffer for that frame: 2 x 6 lines of 2560 (esp32-camera ll_cam on the S3 with
// CONFIG_CAMERA_DMA_BUFFER_SIZE_MAX 32768: the largest whole-line half buffer under 16 KB, twice).
constexpr uint32_t kMemRawDma = 2u * 6u * 2560u;
// What the live view setup (hw/Cam: JPEG, two buffers of 2592 x 1944 / 5 in PSRAM, a 16 KB internal DMA buffer) gives
// back when a RAW run deinits it.
constexpr uint32_t kMemLiveFrames = 2u * (2592u * 1944u / 5u);
constexpr uint32_t kMemLiveDma    = 16384;
// The card transfer buffer (internal DMA): 4 stored rows of 2556 16-bit pixels. A session takes it after the RAW init
// and hands it to its stack; the stack's colour JPEG splits it (one float row read + the encoder's output).
constexpr uint32_t kMemCardIo = 4u * 2556u * 2u;
constexpr uint32_t kMemCardIoHalf = kMemCardIo / 2;  // = one 32-bit stack row (2556 x 4)
// The binned luminance for the star search (639 x 480 16-bit), PSRAM: a session, a solve exposure, the guide loop.
constexpr uint32_t kMemBinned = 639u * 480u * 2u;
// A session besides the frame: the binned frame and its session.txt header text (+ 8 bytes per frame of alignment).
constexpr uint32_t kMemSessionPsram = kMemBinned + 3072u;
// A stack (hw/Session stack()): the strip sum (float), count and bytes (128 rows), the colour preview (3 x 639 x 480
// 16-bit, the largest single block) and the noise crops (2 x 256^2 floats, 2 x 256^2 bytes); a re-stack also bins
// each frame once (kMemBinned) while all of them are held.
constexpr uint32_t kMemStackPreview = 3u * 639u * 480u * 2u;
constexpr uint32_t kMemStackPsram =
    128u * 2556u * (4u + 2u + 1u) + kMemStackPreview + 2u * 256u * 256u * 4u + 2u * 256u * 256u;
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
// A RAW run from the live view (session, solve exposure, guide loop) with `extraPsram` of its own buffers: the live
// view's buffers come back first, so this is a PSRAM total only. Internal RAM is left to the RAW init and the run's
// own allocations (they end the run with "lowmem"): what is free internally when the request comes is no guide (a
// catalog build or a download gives its blocks back when a session starts, the live view its DMA buffer).
MemNeed memNeedRaw(uint32_t extraPsram);
// A stack (restack: POST /api/cam/stack, which also takes its own card buffer and bins every frame).
MemNeed memNeedStack(bool restack);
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

    // A buffer the run needs: nullptr when there is no memory (ok() is false from then on) or the set is full.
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
    void release();
    bool ok() const { return !failed_; }
    int held() const;

private:
    static constexpr int kMax = 12;
    void *raw(size_t bytes, MemKind kind, bool required);
    void *takeRaw(void *p);
    const MemPort &port_;
    void *p_[kMax] = {};
    bool failed_   = false;
};

// ---- The RAW DMA reserve ----
// One internal DMA block for the RAW init's DMA buffer (the driver's plain heap_caps_malloc(kMemRawDma, MALLOC_CAP_DMA)),
// taken at boot before WiFi, httpd and the tasks fragment the heap, and handed back to the heap while a RAW init needs
// it, an outbound TLS session needs internal RAM, or the live view setup or a re-stack finds no block of its own. Taken again once
// nobody has it out: kMemRawReserve (1 KB for the driver's small allocations or another task landing in the hole first),
// else kMemRawDma alone (a long-lived block in that 1 KB tail); a failed take is tried again at the next back()
// and by the loop every kMemReserveRetryMs (take() with nobody holding it).
// Not thread-safe: hw/Mem holds it under a mutex.
constexpr uint32_t kMemRawReserve = kMemRawDma + 1024u;
constexpr uint32_t kMemReserveRetryMs = 10000u;  // a failed try costs one heap_caps_malloc
// The live view setup's DMA block as the largest-block number must show it: kMemLiveDma, the allocator's size-class
// rounding (up to 512 bytes here) and heap poisoning's 12.
constexpr uint32_t kMemLiveDmaNeed = kMemLiveDma + 1024u;
// The same for a re-stack's own card buffer (kMemCardIo).
constexpr uint32_t kMemStackDmaNeed = kMemCardIo + 1024u;
class DmaReserve
{
public:
    enum Owner : uint8_t
    {
        Raw   = 1,  // a RAW run, from initRaw() until the RAW camera is deinitialised
        Tls   = 2,  // an outbound HTTPS session (net/Update open() until its client is cleaned up)
        Live  = 4,  // the live view setup's init, when it found no DMA block of its own
        Stack = 8,  // a re-stack's card buffer (hw/Session stackRun), when it found no DMA block of its own
    };
    explicit DmaReserve(const MemPort &port) : port_(port) {}
    // Takes the block unless it is held or out. The bytes held afterwards (0: no block was free).
    uint32_t take();
    // `who` needs the memory: the block goes back to the heap. True when it was held (freed now).
    bool lend(uint8_t who);
    // `who` is done: once nobody else has it out the block is taken again. True when this call tried (held() tells).
    bool back(uint8_t who);
    // An init or buffer that needs one internal DMA block of `block`: the reserve is lent to `who` when `h` (taken with
    // the reserve held) has none. True when it was lent.
    bool lendIfShort(const HeapView &h, uint32_t block, uint8_t who);
    uint32_t held() const { return bytes_; }
    uint8_t out() const { return out_; }

private:
    const MemPort &port_;
    void *p_        = nullptr;
    uint32_t bytes_ = 0;
    uint8_t out_    = 0;
};
}  // namespace bridge
