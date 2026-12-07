#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>
#include <map>
#include <string>

#include "core/MemBudget.hpp"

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
    void deinit() { set.release(); }
};

struct SessionRun
{
    const char *error = nullptr;  // as hw/Session reports it
    bool stacked      = false;
    bool liveBack     = false;
};

struct FrameInfo8  // hw/Session FrameInfo's size
{
    uint8_t b[8];
};

// hw/Session stack(), buffer for buffer: the card buffer and frame list handed on by the session (or its own), the
// strip buffers, the re-stack's binned frame and frame list, the optional master dark rows, then the colour JPEG.
const char *stackRun(uint8_t *io, FrameInfo8 *info, int frames)
{
    BufSet bufs(kFake);
    bufs.adopt(io);
    bufs.adopt(info);
    if (!io)
        io = bufs.get<uint8_t>(kMemCardIo, MemKind::Dma);
    auto *sum   = bufs.get<float>(128 * 2556, MemKind::Psram);
    auto *cnt   = bufs.get<uint16_t>(128 * 2556, MemKind::Psram);
    auto *strip = bufs.get<uint8_t>(128 * 2556, MemKind::Psram);
    bufs.get<uint16_t>(3 * 639 * 480, MemKind::Psram);
    auto *cropA = bufs.get<float>(256 * 256, MemKind::PsramZero);
    auto *cropB = bufs.get<float>(256 * 256, MemKind::PsramZero);
    auto *crop1 = bufs.get<uint8_t>(256 * 256 * 2, MemKind::PsramZero);
    if (!bufs.ok())
        return "lowmem";
    if (!info)  // re-stack
    {
        auto *bin = bufs.get<uint16_t>(639 * 480, MemKind::Psram);
        info      = bufs.get<FrameInfo8>(frames, MemKind::PsramZero);
        if (!bufs.ok())
            return "lowmem";
        bufs.drop(bin);
    }
    auto *dark = bufs.maybe<uint16_t>(2556 * (128 + 12), MemKind::Psram);
    for (void *p : {static_cast<void *>(sum), static_cast<void *>(cnt), static_cast<void *>(strip),
                    static_cast<void *>(cropA), static_cast<void *>(cropB), static_cast<void *>(crop1),
                    static_cast<void *>(dark)})
        bufs.drop(p);
    BufSet jpeg(kFake);  // colourJpeg(): its output is the card buffer's second half
    jpeg.get<uint16_t>(2556 * 130, MemKind::Psram);
    jpeg.get<uint16_t>(3 * 2556, MemKind::Psram);
    jpeg.get<uint8_t>(3 * 2556 * 8, MemKind::Psram);
    jpeg.get<uint8_t>(3 * 65536, MemKind::Psram);
    return jpeg.ok() ? nullptr : "lowmem";
}

// One imaging session as hw/Session capture() and hw/Cam runSession run it: the live view off, RAW on, the session's
// set, the frames, RAW off, the card buffer and frame list handed to the stack, the rest freed, the live view back,
// then the stack.
SessionRun session(FakeCam &cam, int frames, bool stack)
{
    SessionRun r;
    cam.deinit();
    if (!cam.raw())
        r.error = "lowmem";
    BufSet bufs(kFake);
    uint8_t *io      = nullptr;
    FrameInfo8 *info = nullptr;
    if (!r.error)
    {
        io = bufs.get<uint8_t>(kMemCardIo, MemKind::Dma);
        bufs.get<uint16_t>(639 * 480, MemKind::Psram);
        info = bufs.get<FrameInfo8>(frames, MemKind::PsramZero);
        bufs.get<char>(3072, MemKind::Psram);
        if (!bufs.ok())
            r.error = "lowmem";
    }
    const int done = r.error ? 0 : frames;
    cam.deinit();
    const bool stackIt = done >= 1 && stack;
    uint8_t *sio       = nullptr;
    FrameInfo8 *sinfo  = nullptr;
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
    EXPECT_EQ(kMemRawFrame, 4915200u);
    EXPECT_EQ(kMemRawDma, 30720u);   // fits the field's largest internal block (31732) with 1 KB to spare
    EXPECT_EQ(kMemCardIo, 20448u);
    EXPECT_EQ(kMemCardIoHalf, 2556u * 4u);
    EXPECT_GE(kMemCardIo - kMemCardIoHalf, 8192u);  // the JPEG encoder's output half: as big as the old 8 KB buffer
    EXPECT_EQ(kMemStackPreview, 1840320u);
    EXPECT_EQ(kMemStackPsram, 4785856u);
}

TEST(MemBudget, FieldLinkPassesEveryCheck)
{
    const HeapView idle{kFieldIntFree, 31732, 31732, kFieldPsFree, 4194304};
    EXPECT_EQ(memRefusal(idle, memNeedRaw(kMemSessionPsram + 100 * 8)), nullptr);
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
    // A re-stack needs ~5.4 MB PSRAM: refused (busy() refuses it during a session anyway).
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

TEST_F(ReserveTest, ARawRunGetsItAndGivesItBack)
{
    DmaReserve r(kFake);
    r.take();
    EXPECT_TRUE(r.lend(DmaReserve::Raw));
    EXPECT_EQ(h.intUsed, 0u);  // free for the RAW init's DMA buffer
    EXPECT_EQ(r.held(), 0u);
    EXPECT_TRUE(r.back(DmaReserve::Raw));
    EXPECT_EQ(r.held(), kMemRawReserve);
    EXPECT_EQ(h.intUsed, kMemRawReserve);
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

TEST_F(ReserveTest, TheLiveViewGetsItOnlyWithNoBlockOfItsOwn)
{
    DmaReserve r(kFake);
    r.take();
    HeapView v{40000, 20000, kMemLiveDmaNeed, kFieldPsFree, 4194304};
    EXPECT_FALSE(r.lendIfShort(v, kMemLiveDmaNeed, DmaReserve::Live));
    EXPECT_EQ(r.held(), kMemRawReserve);
    v.dmaLargest = kMemLiveDmaNeed - 1;  // an aged heap after a session: its card buffer sits in the old hole
    EXPECT_TRUE(r.lendIfShort(v, kMemLiveDmaNeed, DmaReserve::Live));
    EXPECT_EQ(r.held(), 0u);
    EXPECT_FALSE(r.lendIfShort(v, kMemLiveDmaNeed, DmaReserve::Live));  // nothing held: nothing to give
    EXPECT_TRUE(r.back(DmaReserve::Live));
    EXPECT_EQ(r.held(), kMemRawReserve);
    EXPECT_GT(kMemLiveDmaNeed, kMemLiveDma);
}

TEST_F(ReserveTest, AReStackGetsItOnlyWithNoBlockOfItsOwnAndGivesItBackAfterItsBuffer)
{
    DmaReserve r(kFake);
    r.take();
    HeapView v{40000, 20000, kMemStackDmaNeed, kFieldPsFree, 4194304};
    EXPECT_FALSE(r.lendIfShort(v, kMemStackDmaNeed, DmaReserve::Stack));  // a block of its own is free
    EXPECT_EQ(r.held(), kMemRawReserve);
    v.dmaLargest = kMemStackDmaNeed - 1;
    EXPECT_TRUE(r.lendIfShort(v, kMemStackDmaNeed, DmaReserve::Stack));
    EXPECT_EQ(r.held(), 0u);
    EXPECT_EQ(r.out(), DmaReserve::Stack);
    void *io = fakeAlloc(kMemCardIo, MemKind::Dma);  // the stack's card buffer lands in the freed block
    ASSERT_NE(io, nullptr);
    EXPECT_FALSE(r.lend(DmaReserve::Tls));  // an HTTPS session meanwhile: already out, nothing to free
    EXPECT_FALSE(r.back(DmaReserve::Stack));  // the session still has it
    fakeFree(io);
    EXPECT_TRUE(r.back(DmaReserve::Tls));
    EXPECT_EQ(r.held(), kMemRawReserve);
    EXPECT_EQ(r.out(), 0);
    EXPECT_FALSE(r.back(DmaReserve::Stack));  // never lent twice
    EXPECT_GT(kMemStackDmaNeed, kMemCardIo);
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
    for (int i = 0; i < 12; ++i)
        EXPECT_NE(s.get<uint8_t>(8, MemKind::Psram), nullptr);
    EXPECT_EQ(s.get<uint8_t>(8, MemKind::Psram), nullptr);
    EXPECT_FALSE(s.ok());
    BufSet other(kFake);
    void *p = other.get<uint8_t>(8, MemKind::Psram);
    EXPECT_EQ(h.live.size(), 13u);
    EXPECT_FALSE(s.adopt(other.take(p)));  // 12 live slots: the adopted one is freed, not lost
    EXPECT_EQ(h.live.size(), 12u);
    EXPECT_EQ(h.live.count(p), 0u);
    EXPECT_EQ(s.held(), 12);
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
        const MemNeed raw = memNeedRaw(kMemSessionPsram + 50 * 8);
        ASSERT_EQ(memRefusal(h.view(), raw), nullptr) << i;
        ASSERT_EQ(memRefusal(h.view(), memNeedStack(false)), nullptr) << i;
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
    // RAW 2, session 4, live view 2, stack 7, master dark rows 1 (optional: no dark subtracted), colour JPEG 4.
    ASSERT_EQ(total, 20);
    constexpr int kDarkRows = 15;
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
    for (uint32_t psCut = 0; psCut <= 3000000; psCut += 50000)
    {
        fieldHeap(h);
        h.psCap -= psCut;
        FakeCam cam;
        if (!cam.liveView())
            continue;
        const MemNeed raw = memNeedRaw(kMemSessionPsram + 20 * 8);
        if (memRefusal(h.view(), raw) || memRefusal(h.view(), memNeedStack(false)))
        {
            ++refused;
            cam.deinit();
            continue;
        }
        ++passed;
        const SessionRun r = session(cam, 20, true);
        EXPECT_EQ(r.error, nullptr) << psCut;
        EXPECT_TRUE(r.stacked && r.liveBack) << psCut;
        cam.deinit();
    }
    EXPECT_GT(passed, 0);
    EXPECT_GT(refused, 0);
}
