#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>

#include "core/Exif.hpp"
#include "core/MemBudget.hpp"
#include "core/Stack.hpp"

using namespace bridge;

namespace
{
// ---- A counting heap with two pools (internal DMA, PSRAM), no fragmentation, and one allocation that fails ----
struct FakeHeap
{
    uint32_t intCap = 0, psCap = 0;
    uint32_t intUsed = 0, psUsed = 0, peakInt = 0, peakPs = 0;
    int calls  = 0;
    int failAt = -1;  // this allocation (0-based count since reset) returns nullptr
    std::map<void *, std::pair<uint32_t, bool>> live;  // bytes, internal

    HeapView view() const
    {
        return HeapView{intCap - intUsed, intCap - intUsed, intCap - intUsed, psCap - psUsed, psCap - psUsed};
    }
};
FakeHeap *heap = nullptr;

void *fakeAlloc(size_t bytes, MemKind kind)
{
    const bool internal = kind == MemKind::Dma;
    const uint32_t n    = static_cast<uint32_t>(bytes);
    if (heap->calls++ == heap->failAt || (internal ? heap->intUsed + n > heap->intCap : heap->psUsed + n > heap->psCap))
        return nullptr;
    void *p = kind == MemKind::PsramZero ? std::calloc(1, bytes) : std::malloc(bytes);
    heap->live[p] = {n, internal};
    (internal ? heap->intUsed : heap->psUsed) += n;
    heap->peakInt = std::max(heap->peakInt, heap->intUsed);
    heap->peakPs  = std::max(heap->peakPs, heap->psUsed);
    return p;
}

void fakeFree(void *p)
{
    if (!p)
        return;
    auto it = heap->live.find(p);
    ASSERT_NE(it, heap->live.end()) << "free of a pointer the heap never gave";
    (it->second.second ? heap->intUsed : heap->psUsed) -= it->second.first;
    heap->live.erase(it);
    std::free(p);
}

const MemPort kFake{fakeAlloc, fakeFree};

// The field Link at idle (v0.17.0 USB console status, camera ready): internal free 63252, PSRAM free 6259748, with
// the live view's buffers on top of that.
constexpr uint32_t kFieldIntFree = 63252;
constexpr uint32_t kFieldPsFree  = 6259748;

// The camera driver's buffers (hw/Cam live view, hw/Session RAW), through the same heap; an init that fails releases
// what it took, as esp_camera_init does.
struct FakeCam
{
    BufSet set{kFake};
    bool init(uint32_t frame, uint32_t dma)
    {
        set.release();
        BufSet fresh(kFake);
        void *f = fresh.get<uint8_t>(frame, MemKind::Psram);
        void *d = fresh.get<uint8_t>(dma, MemKind::Dma);
        if (!fresh.ok())
            return false;
        set.adopt(fresh.take(f));
        set.adopt(fresh.take(d));
        return true;
    }
    bool liveView() { return init(kMemLiveFrames, kMemLiveDma); }
    bool raw() { return init(kMemRawFrame, kMemRawDma); }
    // A binned session's two frame buffers (one block here: this heap does not fragment).
    bool rawBinned() { return init(kMemSessionRaw, kMemRawDma); }
    void deinit() { set.release(); }
};

struct SessionRun
{
    const char *error = nullptr;  // as hw/Session reports it
    bool stacked      = false;
    bool liveBack     = false;
};

struct FrameInfo20  // hw/Session FrameInfo's size
{
    uint8_t b[20];
};

// hw/Session stack() on binned frames (1280x948), buffer for buffer: the card buffer, frame list and master hot list
// handed on by the session (or its own, a re-stack's pass 1 in a set of its own first), the strip loop's buffers
// (core/MemBudget memStackPsram: the optional master rows third), then the colour JPEG.
const char *stackRun(uint8_t *io, FrameInfo20 *info, int frames)
{
    BufSet bufs(kFake);
    bufs.adopt(io);
    bufs.adopt(info);
    bufs.get<uint32_t>(kMemStackHotCap, MemKind::Psram);  // the session's hot list (a re-stack: pass 1's, moved)
    if (!io)
        io = bufs.get<uint8_t>(kMemCardIo, MemKind::Dma);
    if (!bufs.ok())
        return "lowmem";
    if (!info)  // re-stack: the frame list, then pass 1 (kMemRestackPass1 less the hot list), freed before the strips
    {
        info = bufs.get<FrameInfo20>(frames, MemKind::PsramZero);
        BufSet p1(kFake);
        const size_t cap = 1280 * 948 / 7 + 1;
        p1.get<uint8_t>(1280 * 948, MemKind::Psram);
        p1.get<uint16_t>(640 * 474, MemKind::Psram);
        p1.get<uint8_t>(1280 * 948 / 8, MemKind::Psram);
        for (int i = 0; i < 3; ++i)
            p1.get<int16_t>(cap, MemKind::Psram);
        p1.get<int64_t>(4 * 1280, MemKind::Psram);
        p1.get<uint8_t>(8192, MemKind::Psram);
        p1.get<int16_t>(640 * 474, MemKind::Psram);
        p1.get<float>(48 * 1280, MemKind::Psram);
        if (!bufs.ok() || !p1.ok())
            return "lowmem";
    }
    const size_t r = static_cast<size_t>(memStackRows(frames)), w = 1280;
    void *p[13]    = {bufs.get<uint8_t>(memStackStrip(frames), MemKind::Psram),
                      bufs.maybe<uint16_t>((r + kMemStackDrift) * w, MemKind::Psram),
                      bufs.get<float>((r + 8) * w, MemKind::Psram),
                      bufs.get<uint8_t>((r + 8) * w, MemKind::Psram),
                      bufs.get<float>((r + 36) * w, MemKind::Psram),
                      bufs.get<uint8_t>(w * 948 / 8, MemKind::Psram),
                      bufs.get<int64_t>(4 * w, MemKind::Psram),
                      bufs.get<float>(std::max(r * w / 5 + 1, 3 * w), MemKind::Psram),
                      bufs.get<uint8_t>(((r + 4) * w + 7) / 8, MemKind::Psram),
                      bufs.get<uint8_t>(kMemStackHotCap, MemKind::Psram),
                      bufs.get<uint32_t>(static_cast<size_t>(frames), MemKind::PsramZero),
                      bufs.get<uint16_t>(3 * 640 * 474, MemKind::Psram),  // the preview, until the white balance
                      bufs.get<uint8_t>(kMemStackCrops, MemKind::PsramZero)};
    if (!bufs.ok())
        return "lowmem";
    for (int i = 0; i < 13; ++i)
        bufs.drop(p[i]);  // the preview after the white balance
    BufSet jpeg(kFake);  // colourJpeg(): StackLook's block and the row ring; its output is the card buffer's second half
    jpeg.get<uint32_t>(stackLookWords(1280, 64, 12, 1244, 948), MemKind::Psram);
    jpeg.get<float>(48 * 1280, MemKind::Psram);
    return jpeg.ok() ? nullptr : "lowmem";
}

// One imaging session as hw/Session capture() and hw/Cam runSession run it: the live view off, RAW on, the session's
// set, the frames, RAW off, the card buffer and frame list handed to the stack, the rest freed, the live view back,
// then the stack.
SessionRun session(FakeCam &cam, int frames, bool stack)
{
    SessionRun r;
    cam.deinit();
    if (!cam.rawBinned())
        r.error = "lowmem";
    BufSet bufs(kFake);
    uint8_t *io      = nullptr;
    FrameInfo20 *info = nullptr;
    if (!r.error)
    {
        io = bufs.get<uint8_t>(kMemCardIo, MemKind::Dma);
        bufs.get<uint16_t>(640 * 474, MemKind::Psram);
        bufs.get<uint8_t>(1280 * 948, MemKind::Psram);  // the save copy
        info = bufs.get<FrameInfo20>(frames, MemKind::PsramZero);
        bufs.get<char>(3072, MemKind::Psram);
        if (!bufs.ok())
            r.error = "lowmem";
    }
    const int done = r.error ? 0 : frames;
    cam.deinit();
    const bool stackIt = done >= 1 && stack;
    uint8_t *sio       = nullptr;
    FrameInfo20 *sinfo  = nullptr;
    if (stackIt)
    {
        sio   = bufs.take(io);
        sinfo = bufs.take(info);
    }
    bufs.release();
    r.liveBack = cam.liveView();
    if (stackIt)
    {
        r.error   = stackRun(sio, sinfo, done);
        r.stacked = r.error == nullptr;
    }
    return r;
}

// The field Link's heap: its free memory at idle with the live view's buffers on top.
void fieldHeap(FakeHeap &h)
{
    h        = FakeHeap{};
    h.intCap = kFieldIntFree + kMemLiveDma;
    h.psCap  = kFieldPsFree + kMemLiveFrames;
    heap     = &h;
}
}  // namespace

// ---- MemBudget ----

TEST(MemBudget, SizesAreTheBuffers)
{
    EXPECT_EQ(kMemRawFrame, 4915200u);  // full resolution: the guide loop, Frame loop and solve exposure
    EXPECT_EQ(kMemBinned, 639u * 480u * 2u);
    EXPECT_EQ(kMemRawDma, 30720u);      // fits the field's largest internal block (31732) with 1 KB to spare
    EXPECT_EQ(kMemRawReserve, 31744u);
    // Binned runs (sessions, single shots, dark runs, stacks).
    EXPECT_EQ(kMemSessionRaw, 2u * 1280u * 948u);  // two 1.2 MB buffers
    EXPECT_EQ(kMemSessionBinned, 606720u);         // 640 x 474 16-bit
    EXPECT_EQ(kMemSessionCopy, 1280u * 948u);
    EXPECT_EQ(kMemSessionPsram, 606720u + 1213440u + 3072u);
    EXPECT_EQ(kMemCardIo, 10240u);  // 4 rows x 1280 x 2 (was 20448 at 2556)
    EXPECT_EQ(kMemCardIoHalf, 1280u * 4u);
    EXPECT_GE(kMemCardIo - kMemCardIoHalf, 4096u);  // the JPEG encoder's output half
    EXPECT_EQ(kMemStackPreview, 1820160u);
    // The stack (design §5.8): the peak over every frame count is N = 20 (R = 40), ~5.8 MB of the field's 6.26 MB.
    EXPECT_EQ(memStackRows(20), 40);
    EXPECT_EQ(memStackStrip(20), 20u * 40u * 1280u * 2u);
    EXPECT_EQ(kMemStackPsram, memStackPsram(20));
    EXPECT_EQ(kMemStackPsram, 5787799u);
    EXPECT_LT(kMemStackPsram + 300000u, kFieldPsFree);
    for (int n : {1, 4, 5, 12, 13, 50, 51, 999})
        EXPECT_LT(memStackPsram(n), kMemStackPsram) << n;
    EXPECT_LT(kMemRestackPass1, kMemStackPsram);  // a re-stack's pass 1 is freed before the strips: the stack decides
    EXPECT_EQ(kMemStackJpeg, 4u * stackLookWords(1280, 64, 12, 1244, 948) + 48u * 1280u * 4u + bridge::kExifMax);
    EXPECT_LT(kMemStackJpeg, kMemStackPreview);  // the JPEG's passes fit where the preview was
}

TEST(MemBudget, BinnedSessionNeedsLessThanAFullFrame)
{
    const MemNeed b = memNeedRaw(kMemSessionPsram + 100 * 8, kMemSessionRaw);
    EXPECT_EQ(b.psFree, kMemSessionRaw + kMemSessionPsram + 800 - kMemLiveFrames);
    EXPECT_LT(b.psFree, memNeedRaw(kMemSessionPsram + 100 * 8).psFree);
    // A PSRAM that refuses a full-resolution run still takes a binned session.
    HeapView h{kFieldIntFree, 31732, 31732, kMemSessionRaw + kMemSessionPsram + 800 - kMemLiveFrames, 4194304};
    EXPECT_EQ(memRefusal(h, b), nullptr);
    EXPECT_STREQ(memRefusal(h, memNeedRaw(kMemBinned)), "lowmem");
    h.psFree -= 1;
    EXPECT_STREQ(memRefusal(h, b), "lowmem");
    EXPECT_EQ(memNeedStack(true).psFree, kMemStackPsram);
    EXPECT_EQ(memNeedStack(false).psFree, kMemStackPsram);
    // One block for the N-frame strip buffer (2,048,000 B at N = 20), not only the preview's 1.82 MB.
    EXPECT_EQ(memNeedStack(false, 20).psBlock, 20u * 40u * 1280u * 2u);
    EXPECT_EQ(memNeedStack(false, 4).psBlock, kMemStackPreview);  // 4 x 40 rows: the preview is larger
    EXPECT_EQ(memNeedStack(true).psBlock, memStackBlockPeak());
    EXPECT_GE(memStackBlockPeak(), 20u * 40u * 1280u * 2u);
    EXPECT_LE(memStackBlockPeak(), 2u << 20);
    // A single shot is checked for its own stack (~3.9 MB), not the peak over every count.
    EXPECT_EQ(memNeedStack(false, 1).psFree, memStackPsram(1));
    EXPECT_LT(memStackPsram(1), 4000000u);
    EXPECT_EQ(memNeedStack(true, 1).psFree, std::max(memStackPsram(1), kMemRestackPass1));
    HeapView small{kFieldIntFree, 31732, 31732, 4500000, 4194304};
    EXPECT_EQ(memRefusal(small, memNeedStack(false, 1)), nullptr);
    EXPECT_STREQ(memRefusal(small, memNeedStack(false, 20)), "lowmem");
    HeapView blk{kFieldIntFree, 31732, 31732, kFieldPsFree, 2000000};
    EXPECT_STREQ(memRefusal(blk, memNeedStack(false, 20)), "lowmem");
    EXPECT_EQ(memRefusal(blk, memNeedStack(false, 4)), nullptr);
}

TEST(MemBudget, FieldLinkPassesEveryCheck)
{
    const HeapView idle{kFieldIntFree, 31732, 31732, kFieldPsFree, 4194304};
    EXPECT_EQ(memRefusal(idle, memNeedRaw(kMemSessionPsram + 100 * 8, kMemSessionRaw)), nullptr);
    EXPECT_EQ(memRefusal(idle, memNeedStack(false)), nullptr);
    EXPECT_EQ(memRefusal(idle, memNeedStack(true)), nullptr);
    EXPECT_EQ(memRefusal(idle, memNeedRaw(kMemBinned)), nullptr);
    EXPECT_EQ(memRefusal(idle, memNeedCatalog(12 * 40000)), nullptr);
}

TEST(MemBudget, RefusesEachShortfall)
{
    const HeapView ok{kFieldIntFree, 31732, 31732, kFieldPsFree, 4194304};
    const MemNeed raw = memNeedRaw(kMemSessionPsram);
    HeapView h        = ok;
    h.psFree          = raw.psFree - 1;
    EXPECT_STREQ(memRefusal(h, raw), "lowmem");
    const MemNeed cat = memNeedCatalog(480000);
    h                 = ok;
    h.psLargest       = cat.psBlock - 1;
    EXPECT_STREQ(memRefusal(h, cat), "lowmem");
    h            = ok;
    h.dmaLargest = kMemCatalogIo - 1;
    EXPECT_STREQ(memRefusal(h, cat), "lowmem");
    const MemNeed st = memNeedStack(true);
    h                = ok;
    h.psLargest      = kMemStackPreview - 1;
    EXPECT_STREQ(memRefusal(h, st), "lowmem");
    h            = ok;
    h.dmaLargest = kMemCardIo - 1;
    EXPECT_STREQ(memRefusal(h, st), "lowmem");
    EXPECT_EQ(memRefusal(h, memNeedStack(false)), nullptr);  // a session's stack gets its card buffer handed on
}

// A session running: RAW frame and card buffer held, the live view off (internal free ~12 KB, PSRAM ~2.7 MB).
TEST(MemBudget, MidSession)
{
    const HeapView mid{12288, 9000, 8192, 2700000, 2600000};
    // A "source":"session" solve beside it: PSRAM for the catalog stars and one 4 KB DMA block, nothing more internal.
    EXPECT_EQ(memNeedCatalog(12 * 40000).intFree, 0u);
    EXPECT_EQ(memRefusal(mid, memNeedCatalog(12 * 40000)), nullptr);
    HeapView noDma   = mid;
    noDma.dmaLargest = kMemCatalogIo - 1;
    EXPECT_STREQ(memRefusal(noDma, memNeedCatalog(12 * 40000)), "lowmem");
    // A re-stack needs ~5.8 MB PSRAM: refused (busy() refuses it during a session anyway).
    EXPECT_STREQ(memRefusal(mid, memNeedStack(true)), "lowmem");
    // With the PSRAM back after the session (live view up again), the same internal numbers pass it.
    HeapView after = mid;
    after.psFree    = kFieldPsFree;
    after.psLargest = 4194304;
    after.dmaLargest = kMemCardIo;
    after.intFree    = kMemCardIo + kMemInternalSpare;
    EXPECT_EQ(memRefusal(after, memNeedStack(true)), nullptr);
}

// ---- DmaReserve ----

struct ReserveTest : ::testing::Test
{
    FakeHeap h;
    void SetUp() override
    {
        h        = FakeHeap{};
        h.intCap = 64 * 1024;
        h.psCap  = 1024 * 1024;
        heap     = &h;
    }
};

TEST_F(ReserveTest, TakesTheBlockWithItsMarginAtBoot)
{
    DmaReserve r(kFake);
    EXPECT_EQ(r.take(), kMemRawReserve);
    EXPECT_EQ(h.intUsed, kMemRawReserve);
    EXPECT_EQ(r.take(), kMemRawReserve);  // held: no second block
    EXPECT_EQ(h.live.size(), 1u);
    EXPECT_GE(kMemRawReserve, kMemRawDma);  // the driver's DMA buffer fits the freed block
}

TEST_F(ReserveTest, FallsBackToTheDriversSizeWhenTheMarginIsTaken)
{
    h.intCap = kMemRawDma + 100;
    DmaReserve r(kFake);
    EXPECT_EQ(r.take(), kMemRawDma);
    h.intCap = kMemRawDma - 1;
    DmaReserve none(kFake);
    EXPECT_EQ(none.take(), 0u);
}

TEST_F(ReserveTest, ARawRunUsesTheBlockItselfAndNobodyFreesItMeanwhile)
{
    DmaReserve r(kFake);
    r.take();
    void *block = r.lendBlock();  // the driver's DMA buffer: still allocated, still the reserve's
    ASSERT_NE(block, nullptr);
    EXPECT_EQ(h.live.count(block), 1u);
    EXPECT_EQ(r.held(), kMemRawReserve);
    EXPECT_EQ(r.spare(), 0u);  // nothing an HTTPS session could get back now
    EXPECT_EQ(r.out(), DmaReserve::Raw);
    EXPECT_FALSE(r.lend(DmaReserve::Tls));  // an HTTPS session meanwhile: out, nothing freed under the camera
    EXPECT_EQ(h.live.count(block), 1u);
    const HeapView aged{40000, 9000, 9000, kFieldPsFree, 4194304};
    EXPECT_EQ(r.lendIfShort(aged, kMemStackDmaNeed, DmaReserve::Stack), nullptr);  // nor for a re-stack
    EXPECT_EQ(r.out(), DmaReserve::Raw | DmaReserve::Tls);
    EXPECT_FALSE(r.back(DmaReserve::Raw));  // camera off: the block stays held, nothing to take
    EXPECT_EQ(r.spare(), kMemRawReserve);
    EXPECT_FALSE(r.back(DmaReserve::Tls));
    EXPECT_EQ(r.out(), 0);
    EXPECT_TRUE(r.lend(DmaReserve::Tls));  // the camera is done: lendable again
    EXPECT_TRUE(r.back(DmaReserve::Tls));
    EXPECT_EQ(r.held(), kMemRawReserve);
    EXPECT_EQ(h.live.size(), 1u);
}

TEST_F(ReserveTest, ARawInitWithTheBlockOutGetsNoneAndTakesItAfter)
{
    DmaReserve r(kFake);
    r.take();
    EXPECT_TRUE(r.lend(DmaReserve::Tls));
    EXPECT_EQ(r.lendBlock(), nullptr);  // the driver mallocs its own, as without a reserve
    EXPECT_FALSE(r.back(DmaReserve::Tls));  // the camera is still up
    EXPECT_EQ(r.held(), 0u);
    EXPECT_TRUE(r.back(DmaReserve::Raw));
    EXPECT_EQ(r.held(), kMemRawReserve);
    EXPECT_EQ(r.spare(), kMemRawReserve);
}

TEST_F(ReserveTest, OverlappingOwnersTakeItBackOnlyWhenBothAreDone)
{
    DmaReserve r(kFake);
    r.take();
    EXPECT_TRUE(r.lend(DmaReserve::Raw));
    EXPECT_FALSE(r.lend(DmaReserve::Tls));  // already out
    EXPECT_FALSE(r.back(DmaReserve::Tls));  // the RAW run still has it
    EXPECT_EQ(r.held(), 0u);
    EXPECT_EQ(h.intUsed, 0u);
    EXPECT_TRUE(r.back(DmaReserve::Raw));
    EXPECT_EQ(r.held(), kMemRawReserve);
    EXPECT_EQ(r.out(), 0);
}

TEST_F(ReserveTest, LendingTwiceIsOneLend)
{
    DmaReserve r(kFake);
    r.take();
    EXPECT_TRUE(r.lend(DmaReserve::Tls));
    EXPECT_FALSE(r.lend(DmaReserve::Tls));  // open()'s retry
    EXPECT_TRUE(r.back(DmaReserve::Tls));
    EXPECT_EQ(r.held(), kMemRawReserve);
    EXPECT_FALSE(r.back(DmaReserve::Tls));  // a second Req's destructor: nothing out
    EXPECT_EQ(h.live.size(), 1u);
}

TEST_F(ReserveTest, AFailedTakeIsTriedAgainAtTheNextBack)
{
    DmaReserve r(kFake);
    r.take();
    r.lend(DmaReserve::Tls);
    void *pin = fakeAlloc(h.intCap - kMemRawDma + 1, MemKind::Dma);  // something long-lived landed in the hole
    ASSERT_NE(pin, nullptr);
    EXPECT_TRUE(r.back(DmaReserve::Tls));
    EXPECT_EQ(r.held(), 0u);  // lost for now; the next RAW init tries as it would without one
    fakeFree(pin);
    r.lend(DmaReserve::Raw);  // nothing to free
    EXPECT_EQ(h.intUsed, 0u);
    EXPECT_TRUE(r.back(DmaReserve::Raw));
    EXPECT_EQ(r.held(), kMemRawReserve);
}

TEST_F(ReserveTest, ALostReserveIsTakenAgainLaterWhileNobodyHasItOut)
{
    DmaReserve r(kFake);
    r.take();
    r.lend(DmaReserve::Tls);
    void *pin = fakeAlloc(h.intCap - kMemRawDma + 1, MemKind::Dma);  // a closed connection's TCP state in the hole
    ASSERT_NE(pin, nullptr);
    r.back(DmaReserve::Tls);
    EXPECT_EQ(r.held(), 0u);
    EXPECT_EQ(r.take(), 0u);  // the loop's retry: still in the hole
    fakeFree(pin);
    r.lend(DmaReserve::Raw);
    EXPECT_EQ(r.take(), 0u);  // out to a RAW run: the retry leaves the memory to it
    EXPECT_EQ(h.intUsed, 0u);
    r.back(DmaReserve::Raw);
    EXPECT_EQ(r.held(), kMemRawReserve);
    r.lend(DmaReserve::Tls);
    pin = fakeAlloc(h.intCap - kMemRawDma + 1, MemKind::Dma);
    r.back(DmaReserve::Tls);
    fakeFree(pin);
    EXPECT_EQ(r.take(), kMemRawReserve);  // the hole is whole again: taken by the retry
}

TEST_F(ReserveTest, BackWithoutALendTakesNothing)
{
    DmaReserve r(kFake);
    h.intCap = 0;
    r.take();  // none at boot
    h.intCap = 64 * 1024;
    const int calls = h.calls;
    EXPECT_FALSE(r.back(DmaReserve::Raw));  // a session that failed before its RAW init still deinits
    EXPECT_EQ(h.calls, calls);
    EXPECT_EQ(r.held(), 0u);
}

TEST_F(ReserveTest, ALostBlockIsToldFromOneNeverTaken)
{
    DmaReserve r(kFake);
    h.intCap = 0;
    EXPECT_EQ(r.take(), 0u);  // none at boot: never taken, not lost
    EXPECT_FALSE(r.lost());
    EXPECT_EQ(r.lastAt(), nullptr);
    h.intCap = 64 * 1024;
    ASSERT_EQ(r.take(), kMemRawReserve);
    const void *at = r.lastAt();
    EXPECT_NE(at, nullptr);
    EXPECT_EQ(r.lastBytes(), kMemRawReserve);
    EXPECT_TRUE(r.lend(DmaReserve::Tls));
    EXPECT_FALSE(r.lost());  // out to the session
    void *pin = fakeAlloc(h.intCap - kMemRawDma + 1, MemKind::Dma);  // something stays in the hole
    r.back(DmaReserve::Tls);
    EXPECT_TRUE(r.lost());
    EXPECT_EQ(r.lastAt(), at);  // where the hole was, for the pin walk
    fakeFree(pin);
    EXPECT_EQ(r.take(), kMemRawReserve);
    EXPECT_FALSE(r.lost());
}

TEST_F(ReserveTest, TheLiveViewUsesTheIdleBlockInPlace)
{
    DmaReserve r(kFake);
    r.take();
    const HeapView v{40000, 20000, kMemStackDmaNeed - 1, kFieldPsFree, 4194304};
    void *block = r.lendBlock(DmaReserve::Live);  // hw/Mem reserveLive: always, a big DMA block free or not
    ASSERT_NE(block, nullptr);
    EXPECT_EQ(h.live.count(block), 1u);  // still allocated: nothing else can land in it (bench t10)
    EXPECT_EQ(r.held(), kMemRawReserve);
    EXPECT_EQ(r.spare(), 0u);
    EXPECT_EQ(r.lendIfShort(v, kMemStackDmaNeed, DmaReserve::Stack), nullptr);  // in use: nothing to give
    EXPECT_FALSE(r.lend(DmaReserve::Tls));  // an HTTPS session meanwhile frees nothing under the live view
    EXPECT_FALSE(r.back(DmaReserve::Tls));
    // The session's RAW init after the live view's deinit: the live view's turn ends, the camera keeps the same block.
    EXPECT_FALSE(r.back(DmaReserve::Live));
    EXPECT_EQ(r.lendBlock(DmaReserve::Raw), block);
    EXPECT_FALSE(r.back(DmaReserve::Raw));
    EXPECT_EQ(r.out(), 0);
    EXPECT_EQ(r.spare(), kMemRawReserve);
    EXPECT_EQ(h.live.size(), 1u);
    EXPECT_GE(kMemRawReserve, kMemLiveDma);  // the driver takes the app's block only when its DMA buffer fits
}

TEST_F(ReserveTest, AReStackUsesTheBlockInPlaceOnlyWithNoBlockOfItsOwn)
{
    DmaReserve r(kFake);
    r.take();
    HeapView v{40000, 20000, kMemStackDmaNeed, kFieldPsFree, 4194304};
    EXPECT_EQ(r.lendIfShort(v, kMemStackDmaNeed, DmaReserve::Stack), nullptr);  // a block of its own is free
    v.dmaLargest = kMemStackDmaNeed - 1;
    void *io     = r.lendIfShort(v, kMemStackDmaNeed, DmaReserve::Stack);  // the card buffer is the block itself
    ASSERT_NE(io, nullptr);
    EXPECT_EQ(r.out(), DmaReserve::Stack);
    EXPECT_EQ(r.lendBlock(DmaReserve::Raw), nullptr);  // the stack's buffer: the driver mallocs its own
    EXPECT_FALSE(r.back(DmaReserve::Raw));
    EXPECT_FALSE(r.lend(DmaReserve::Tls));  // an HTTPS session meanwhile: nothing freed under the stack
    EXPECT_EQ(h.live.count(io), 1u);
    EXPECT_FALSE(r.back(DmaReserve::Stack));  // still held: nothing to take (the HTTPS session still has it out)
    EXPECT_TRUE(r.lend(DmaReserve::Tls));  // the stack is done: lendable again
    EXPECT_TRUE(r.back(DmaReserve::Tls));
    EXPECT_EQ(r.held(), kMemRawReserve);
    EXPECT_FALSE(r.back(DmaReserve::Stack));  // never lent twice
    EXPECT_GT(kMemStackDmaNeed, kMemCardIo);
}

TEST_F(ReserveTest, ALiveInitsClaimKeepsALostBlockOutOfItsWayUntilItsBuffersArePlaced)
{
    DmaReserve r(kFake);
    r.take();
    r.lend(DmaReserve::Tls);
    void *pin = fakeAlloc(h.intCap - kMemRawDma + 1, MemKind::Dma);  // a closed connection's TCP state in the hole
    r.back(DmaReserve::Tls);
    ASSERT_EQ(r.held(), 0u);
    fakeFree(pin);
    EXPECT_EQ(r.lendBlock(DmaReserve::Live), nullptr);  // nothing held: its own block
    r.claim(DmaReserve::Live);
    EXPECT_EQ(r.take(), 0u);  // the loop's retry meanwhile takes nothing the init may need
    EXPECT_EQ(h.intUsed, 0u);
    EXPECT_FALSE(r.back(DmaReserve::Tls));  // nor a late back of another owner
    EXPECT_TRUE(r.back(DmaReserve::Live));  // the init placed its buffer: the block is taken again
    EXPECT_EQ(r.held(), kMemRawReserve);
    EXPECT_EQ(r.out(), 0);
    r.claim(DmaReserve::Live);  // a held block: the claim frees nothing and keeps it lendable
    EXPECT_EQ(r.spare(), kMemRawReserve);
    EXPECT_FALSE(r.back(DmaReserve::Live));
    EXPECT_EQ(h.live.size(), 1u);
}

TEST_F(ReserveTest, AReStacksClaimKeepsALostBlockOutOfItsCardBufferUntilBack)
{
    DmaReserve r(kFake);
    r.take();
    r.lend(DmaReserve::Tls);
    void *pin = fakeAlloc(h.intCap - kMemRawDma + 1, MemKind::Dma);  // a closed connection's TCP state in the hole
    r.back(DmaReserve::Tls);
    ASSERT_EQ(r.held(), 0u);
    const HeapView v{40000, 20000, kMemStackDmaNeed, kFieldPsFree, 4194304};
    EXPECT_EQ(r.lendIfShort(v, kMemStackDmaNeed, DmaReserve::Stack), nullptr);  // nothing held: its own buffer
    r.claim(DmaReserve::Stack);  // hw/Mem reserveIfShort
    fakeFree(pin);               // the hole clears before the stack's malloc
    EXPECT_EQ(r.take(), 0u);     // the loop's retry meanwhile takes nothing
    EXPECT_EQ(h.intUsed, 0u);
    EXPECT_TRUE(r.back(DmaReserve::Stack));  // stackRun, right after its malloc: the block is taken again
    EXPECT_EQ(r.held(), kMemRawReserve);
    EXPECT_EQ(r.out(), 0);
}

TEST(MemBudget, TheParkedReserveCountsForAReStack)
{
    const MemNeed n = memNeedStack(true);
    // An aged heap: 20 KB internal free in blocks under the card buffer's size, the reserve parked besides it.
    const HeapView aged{20000, 9000, 9000, kFieldPsFree, 4194304};
    EXPECT_STREQ(memRefusal(aged, n), "lowmem");
    EXPECT_EQ(memRefusal(withReserve(aged, kMemRawReserve), n), nullptr);
    const HeapView w = withReserve(aged, 0);  // no reserve held: nothing changes
    EXPECT_EQ(w.intFree, aged.intFree);
    EXPECT_EQ(w.dmaLargest, aged.dmaLargest);
    const HeapView big{50000, 30000, 25000, kFieldPsFree, 4194304};
    EXPECT_EQ(withReserve(big, kMemRawReserve).dmaLargest, kMemRawReserve);
    EXPECT_EQ(withReserve(big, 1000).dmaLargest, big.dmaLargest);  // a block of its own is the larger one
}

TEST(MemBudget, RawCountsWhatTheLiveViewGivesBack)
{
    const MemNeed n = memNeedRaw(kMemSessionPsram);
    EXPECT_EQ(n.psFree, kMemRawFrame + kMemSessionPsram - kMemLiveFrames);
    EXPECT_EQ(n.psBlock, 0u);  // blocks are the RAW init's own check
    EXPECT_EQ(memNeedRaw(0).psFree, kMemRawFrame - kMemLiveFrames);
    // Internal RAM is the RAW init's check too: a catalog build or a download holding internal blocks at the request
    // gives them back when the session starts, so a low number then never refuses a session v0.17 would run.
    EXPECT_EQ(n.intFree, 0u);
    EXPECT_EQ(n.dmaBlock, 0u);
    EXPECT_EQ(memRefusal(HeapView{10000, 4000, 4000, kFieldPsFree, 4194304}, n), nullptr);
}

TEST(MemBudget, Text)
{
    char t[128];
    memText(HeapView{63252, 31732, 30000, 6259748, 4194304}, t, sizeof(t));
    EXPECT_STREQ(t, "internal free 63252 largest 31732 DMA 30000, PSRAM free 6259748 largest 4194304");
    char small[16];
    memText(HeapView{1, 2, 3, 4, 5}, small, sizeof(small));
    EXPECT_EQ(std::strlen(small), sizeof(small) - 1);  // cut, terminated
}

// ---- BufSet ----

struct BufSetTest : ::testing::Test
{
    FakeHeap h;
    void SetUp() override
    {
        h.intCap = 100000;
        h.psCap  = 100000;
        heap     = &h;
    }
    void TearDown() override
    {
        EXPECT_TRUE(h.live.empty());
        heap = nullptr;
    }
};

TEST_F(BufSetTest, FreesEverythingOnTheWayOut)
{
    {
        BufSet s(kFake);
        EXPECT_NE(s.get<uint16_t>(100, MemKind::Psram), nullptr);
        EXPECT_NE(s.get<uint8_t>(64, MemKind::Dma), nullptr);
        EXPECT_EQ(s.held(), 2);
        EXPECT_TRUE(s.ok());
        EXPECT_EQ(h.psUsed, 200u);
        EXPECT_EQ(h.intUsed, 64u);
    }
    EXPECT_EQ(h.psUsed, 0u);
    EXPECT_EQ(h.intUsed, 0u);
}

TEST_F(BufSetTest, ZeroedKind)
{
    BufSet s(kFake);
    auto *p = s.get<uint32_t>(16, MemKind::PsramZero);
    ASSERT_NE(p, nullptr);
    for (int i = 0; i < 16; ++i)
        EXPECT_EQ(p[i], 0u);
}

TEST_F(BufSetTest, AFailedNeedMarksTheSetAnOptionalOneDoesNot)
{
    BufSet s(kFake);
    EXPECT_EQ(s.maybe<uint8_t>(200000, MemKind::Psram), nullptr);
    EXPECT_TRUE(s.ok());
    EXPECT_EQ(s.get<uint8_t>(200000, MemKind::Psram), nullptr);
    EXPECT_FALSE(s.ok());
    EXPECT_NE(s.get<uint8_t>(10, MemKind::Psram), nullptr);  // later ones still work (all freed together)
    EXPECT_FALSE(s.ok());
    EXPECT_EQ(s.get<uint8_t>(0, MemKind::Psram), nullptr);  // nothing asked, nothing given: a failure
}

TEST_F(BufSetTest, ReleaseStartsOverForTheRetry)
{
    BufSet s(kFake);
    EXPECT_EQ(s.get<uint8_t>(200000, MemKind::Psram), nullptr);
    EXPECT_FALSE(s.ok());
    s.release();  // a run's recovery: everything back, then the same set again
    EXPECT_TRUE(s.ok());
    EXPECT_NE(s.get<uint8_t>(10, MemKind::Psram), nullptr);
    EXPECT_TRUE(s.ok());
}

TEST_F(BufSetTest, HandOverMovesOwnership)
{
    uint8_t *io = nullptr;
    {
        BufSet capture(kFake);
        io = capture.get<uint8_t>(kMemCardIo / 4, MemKind::Dma);
        capture.get<uint8_t>(500, MemKind::Psram);
        EXPECT_EQ(capture.take(io), io);
        EXPECT_EQ(capture.take(io), nullptr);  // not held any more
        EXPECT_EQ(capture.take<uint8_t>(nullptr), nullptr);
    }
    EXPECT_EQ(h.live.size(), 1u);  // only the handed-on buffer
    {
        BufSet stack(kFake);
        EXPECT_TRUE(stack.adopt(io));
        EXPECT_TRUE(stack.adopt(nullptr));
        EXPECT_EQ(stack.held(), 1);
    }
    EXPECT_TRUE(h.live.empty());
}

TEST_F(BufSetTest, DropFreesOneEarly)
{
    BufSet s(kFake);
    auto *a = s.get<uint8_t>(100, MemKind::Psram);
    auto *b = s.get<uint8_t>(50, MemKind::Psram);
    s.drop(a);
    EXPECT_EQ(h.psUsed, 50u);
    s.drop(a);        // twice: nothing
    s.drop(nullptr);  // nothing
    int foreign = 0;
    s.drop(&foreign);  // not the set's: nothing
    EXPECT_EQ(s.held(), 1);
    EXPECT_NE(b, nullptr);
}

TEST_F(BufSetTest, AFullSetRefusesAndNeverLeaks)
{
    BufSet s(kFake);
    for (int i = 0; i < 20; ++i)
        EXPECT_NE(s.get<uint8_t>(8, MemKind::Psram), nullptr);
    EXPECT_EQ(s.get<uint8_t>(8, MemKind::Psram), nullptr);
    EXPECT_FALSE(s.ok());
    BufSet other(kFake);
    void *p = other.get<uint8_t>(8, MemKind::Psram);
    EXPECT_EQ(h.live.size(), 21u);
    EXPECT_FALSE(s.adopt(other.take(p)));  // 20 live slots: the adopted one is freed, not lost
    EXPECT_EQ(h.live.size(), 20u);
    EXPECT_EQ(h.live.count(p), 0u);
    EXPECT_EQ(s.held(), 20);
    EXPECT_EQ(other.held(), 0);
    s.release();
    EXPECT_TRUE(h.live.empty());
}

// ---- Sessions back to back (the allocator's counters return to where they started) ----

struct SessionsTest : ::testing::Test
{
    FakeHeap h;
    void SetUp() override { fieldHeap(h); }
    void TearDown() override { heap = nullptr; }
};

TEST_F(SessionsTest, TenInARowEachLikeTheFirst)
{
    FakeCam cam;
    ASSERT_TRUE(cam.liveView());
    const uint32_t int0 = h.intUsed, ps0 = h.psUsed;
    uint32_t peakInt = 0, peakPs = 0;
    for (int i = 0; i < 10; ++i)
    {
        const MemNeed raw = memNeedRaw(kMemSessionPsram + 50 * 8, kMemSessionRaw);
        ASSERT_EQ(memRefusal(h.view(), raw), nullptr) << i;
        ASSERT_EQ(memRefusal(h.view(), memNeedStack(false, 50)), nullptr) << i;
        h.peakInt = h.peakPs = 0;
        const SessionRun r = session(cam, 50, true);
        EXPECT_EQ(r.error, nullptr) << i;
        EXPECT_TRUE(r.stacked) << i;
        EXPECT_TRUE(r.liveBack) << i;
        EXPECT_EQ(h.intUsed, int0) << i;
        EXPECT_EQ(h.psUsed, ps0) << i;
        EXPECT_EQ(h.live.size(), 2u) << i;  // the live view's two buffers, nothing else
        if (i == 0)
        {
            peakInt = h.peakInt;
            peakPs  = h.peakPs;
            EXPECT_EQ(peakInt, kMemRawDma + kMemCardIo);  // RAW and the card buffer: the session's internal peak
        }
        EXPECT_EQ(h.peakInt, peakInt) << i;
        EXPECT_EQ(h.peakPs, peakPs) << i;
    }
    EXPECT_EQ(stackRun(nullptr, nullptr, 50), nullptr);  // a re-stack after them too
    EXPECT_EQ(h.intUsed, int0);
    EXPECT_EQ(h.psUsed, ps0);
    cam.deinit();
    EXPECT_TRUE(h.live.empty());
}

TEST_F(SessionsTest, StoppedAndUnstackedSessionsLeaveNothing)
{
    FakeCam cam;
    ASSERT_TRUE(cam.liveView());
    const size_t live0 = h.live.size();
    EXPECT_EQ(session(cam, 1, false).error, nullptr);
    EXPECT_EQ(h.live.size(), live0);
    EXPECT_TRUE(session(cam, 3, true).stacked);
    EXPECT_EQ(h.live.size(), live0);
    cam.deinit();
}

// Every allocation of a session failing in turn (RAW init, the session's buffers, the live view's re-init, the stack,
// the JPEG): the run ends with "lowmem" or without the live view, nothing else stays allocated, and the next session
// works like the first.
TEST_F(SessionsTest, AnyFailedAllocationCleansUpAndTheNextSessionWorks)
{
    FakeCam probe;
    ASSERT_TRUE(probe.liveView());
    h.calls = 0;
    session(probe, 10, true);
    const int total = h.calls;  // allocations in one whole session
    probe.deinit();
    // RAW 2, session 5, live view 2, stack 13 (the hot list, the strip buffer, the master rows (optional: no dark
    // subtracted) and 11 more), colour JPEG 2 (StackLook's block, the row ring).
    ASSERT_EQ(total, 25);
    constexpr int kDarkRows = 11;
    for (int k = 0; k < total; ++k)
    {
        fieldHeap(h);
        FakeCam cam;
        ASSERT_TRUE(cam.liveView());
        const uint32_t int0 = h.intUsed, ps0 = h.psUsed;
        h.calls  = 0;
        h.failAt = k;
        const SessionRun r = session(cam, 10, true);
        EXPECT_EQ(r.error != nullptr || !r.liveBack || !r.stacked, k != kDarkRows) << k;
        if (r.error)
        {
            EXPECT_STREQ(r.error, "lowmem") << k;
        }
        EXPECT_EQ(h.live.size(), static_cast<size_t>(cam.set.held())) << k;  // only the camera's own buffers
        h.failAt = -1;
        if (!r.liveBack)
        {
            ASSERT_TRUE(cam.liveView()) << k;  // POST /api/cam {"init":true}
        }
        EXPECT_EQ(h.intUsed, int0) << k;
        EXPECT_EQ(h.psUsed, ps0) << k;
        const SessionRun again = session(cam, 10, true);
        EXPECT_EQ(again.error, nullptr) << k;
        EXPECT_TRUE(again.stacked && again.liveBack) << k;
        EXPECT_EQ(h.intUsed, int0) << k;
        EXPECT_EQ(h.psUsed, ps0) << k;
        cam.deinit();
        EXPECT_TRUE(h.live.empty()) << k;
    }
}

// The loose PSRAM check before a session is queued is never looser than the run's PSRAM totals: whenever it passes, a
// session and its stack fit (this heap does not fragment; on the board the RAW init is the exact check, and the only
// one for internal RAM).
TEST_F(SessionsTest, PassingTheCheckMeansThePsramTotalsFit)
{
    int passed = 0, refused = 0;
    for (const int frames : {1, 4, 5, 12, 13, 20, 50, 51, 999})
    {
        for (uint32_t psCut = 0; psCut <= 3000000; psCut += 50000)
        {
            fieldHeap(h);
            h.psCap -= psCut;
            FakeCam cam;
            if (!cam.liveView())
                continue;
            const MemNeed raw = memNeedRaw(kMemSessionPsram + frames * 16, kMemSessionRaw);
            if (memRefusal(h.view(), raw) || memRefusal(h.view(), memNeedStack(false, frames)))
            {
                ++refused;
                cam.deinit();
                continue;
            }
            ++passed;
            const SessionRun r = session(cam, frames, true);
            EXPECT_EQ(r.error, nullptr) << frames << " " << psCut;
            EXPECT_TRUE(r.stacked && r.liveBack) << frames << " " << psCut;
            cam.deinit();
        }
    }
    EXPECT_GT(passed, 0);
    EXPECT_GT(refused, 0);
}
