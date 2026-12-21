#include "hw/Mem.hpp"

#include <esp_camera.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <atomic>
#include <cstdio>

#include "hw/Cam.hpp"
#include "hw/Catalog.hpp"
#include "net/Log.hpp"

namespace bridge::mem
{
namespace
{
void *alloc(size_t bytes, MemKind kind)
{
    switch (kind)
    {
    case MemKind::Psram:
        return heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
    case MemKind::PsramZero:
        return heap_caps_calloc(1, bytes, MALLOC_CAP_SPIRAM);
    case MemKind::Dma:
        return heap_caps_malloc(bytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    }
    return nullptr;
}

void release(void *p)
{
    heap_caps_free(p);
}

const MemPort kPort{alloc, release};

DmaReserve reserve(kPort);  // under reserveMutex
SemaphoreHandle_t reserveMutex = nullptr;
std::atomic<uint32_t> reserveBytes{0};
std::atomic<uint32_t> lostMs{0};  // when a back() last failed to take the block (0: held, or never lost)

const char *ownerName(uint8_t who)
{
    return who == DmaReserve::Raw ? "raw" : who == DmaReserve::Tls ? "tls" : who == DmaReserve::Live ? "live" : "stack";
}
// The used blocks inside the lost block's old range, by offset and size (heap_caps_walk, no hooks needed): 92 B is a
// lazily made lock, a few hundred bytes newlib's FILE glue, ~350 B a task's TCB. Collected under the heap lock, printed after.
struct Pins
{
    uintptr_t from = 0, to = 0;
    uint32_t off[8] = {}, size[8] = {};
    int n = 0, more = 0;
};

bool pinWalk(walker_heap_into_t, walker_block_info_t b, void *user)
{
    auto *p             = static_cast<Pins *>(user);
    const uintptr_t at  = reinterpret_cast<uintptr_t>(b.ptr);
    if (b.used && at < p->to && at + b.size > p->from)
    {
        if (p->n < 8)
        {
            p->off[p->n]  = static_cast<uint32_t>(at - p->from);
            p->size[p->n] = static_cast<uint32_t>(b.size);
            ++p->n;
        }
        else
            ++p->more;
    }
    return true;
}

void logPins(bool tls)
{
    Pins p;
    xSemaphoreTake(reserveMutex, portMAX_DELAY);
    p.from = reinterpret_cast<uintptr_t>(reserve.lastAt());
    p.to   = p.from + reserve.lastBytes();
    xSemaphoreGive(reserveMutex);
    if (!p.from)
        return;
    heap_caps_walk(MALLOC_CAP_INTERNAL, pinWalk, &p);
    char line[240];
    // tls: the session's task still runs; its own objects (freed when it ends) show here too
    int len = std::snprintf(line, sizeof(line), "heap reserve lost%s: %d used block(s)%s in its old %lu B:",
                            tls ? " (https task still up)" : "", p.n, p.more ? " (and more)" : "",
                            static_cast<unsigned long>(p.to - p.from));
    for (int i = 0; i < p.n && len > 0 && len < static_cast<int>(sizeof(line)); ++i)
        len += std::snprintf(line + len, sizeof(line) - len, " +%lu %lu B", static_cast<unsigned long>(p.off[i]),
                             static_cast<unsigned long>(p.size[i]));
    blog::printf("%s\n", line);
}
}  // namespace

void reserveBegin()
{
    reserveMutex = xSemaphoreCreateMutex();
    if (!reserveMutex)
        return;
    const uint32_t n = reserve.take();
    reserveBytes     = n;
    char where[40];
    std::snprintf(where, sizeof(where), "reserve taken %lu", static_cast<unsigned long>(n));  // 0: none free
    log(where);
}

void reserveLend(uint8_t who)
{
    if (!reserveMutex)
        return;
    xSemaphoreTake(reserveMutex, portMAX_DELAY);
    const uint8_t out = reserve.out();
    const bool live   = (out & DmaReserve::Live) && !(out & DmaReserve::Stack) && reserve.held() && !reserve.spare();
    xSemaphoreGive(reserveMutex);
    // The live view has the block in place (its usual state): it goes down for the session, else the lend frees nothing
    // and the session starves the card and lwIP too (bench t02: TLS 0x8006, the card failing meanwhile).
    if (live && who == DmaReserve::Tls)
        log(cam::tlsPause(kMemLiveInitWaitMs) ? "reserve: live view down for tls" : "reserve: live view kept, tls without the block");
    bool freed  = false;
    uint32_t ms = 0;
    for (;; ms += 50)
    {
        xSemaphoreTake(reserveMutex, portMAX_DELAY);
        // A live view init claims it (reserveLive) and the lend would free it: wait until the init placed its buffer.
        const bool wait = (reserve.out() & DmaReserve::Live) && reserve.spare() && ms < kMemLiveInitWaitMs;
        if (!wait)
        {
            freed        = reserve.lend(who);
            reserveBytes = reserve.spare();
        }
        xSemaphoreGive(reserveMutex);
        if (!wait)
            break;
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    if (ms)
    {
        char where[56];
        std::snprintf(where, sizeof(where), "reserve lend waited %lu ms (live view init)", static_cast<unsigned long>(ms));
        log(where);
    }
    if (freed)
    {
        char where[32];
        std::snprintf(where, sizeof(where), "reserve lent (%s)", ownerName(who));
        log(where);
    }
}

void reserveBack(uint8_t who)
{
    if (!reserveMutex)
        return;
    xSemaphoreTake(reserveMutex, portMAX_DELAY);
    const bool tried = reserve.back(who);
    const uint32_t n = reserve.held();
    reserveBytes     = reserve.spare();
    xSemaphoreGive(reserveMutex);
    if (!tried)
        return;
    if (n)
        lostMs = 0;
    else if (!lostMs.load())  // the first failure dates the loss (a failed RAW deinit's back must not renew it)
    {
        lostMs = pdTICKS_TO_MS(xTaskGetTickCount()) | 1u;
        logPins(who == DmaReserve::Tls);
    }
    char where[48];  // FAILED: something long-lived sits in the hole; the next RAW init tries as without one
    if (n)
        std::snprintf(where, sizeof(where), "reserve back (%s) %lu", ownerName(who), static_cast<unsigned long>(n));
    else
        std::snprintf(where, sizeof(where), "reserve back (%s) FAILED", ownerName(who));
    log(where);
}

static uint32_t waitTlsLoan(bool (*stop)(), bool retake);

void *reserveIfShort(uint32_t block, uint8_t who)
{
    if (!reserveMutex)
        return nullptr;
    // A loan out (the re-stack's 202 counted the block) comes back first, and a lost block is taken again here; when
    // the caller gets nothing it claims the reserve over its own malloc, so neither the loop's retry nor a back() takes
    // a lost block into the hole that buffer needs (a hole that clears meanwhile).
    waitTlsLoan(nullptr, false);
    xSemaphoreTake(reserveMutex, portMAX_DELAY);
    void *p      = reserve.lendIfShort(view(), block, who);
    if (!p)
        reserve.claim(who);  // ended by the caller's reserveBack(who) right after its malloc
    reserveBytes = reserve.spare();
    xSemaphoreGive(reserveMutex);
    if (p)
    {
        char where[56];
        std::snprintf(where, sizeof(where), "reserve lent (%s: no DMA block of its own)", ownerName(who));
        log(where);
    }
    return p;
}

// A camera init (RAW or live view) or a re-stack while an HTTPS session has the block out: its DMA buffer would land in
// the hole, the live view's after it, and the take-back would fail for good (bench t10 step 5: a session 1 s after a
// check). Waits for
// the loan to come back and the block to be taken again, at most kMemReserveTlsWaitMs or until stop() says so; logged
// when it waited. A loan that freed nothing (the block in use in place) is no reason to wait. `retake` (a RAW init): a
// block lost at a back() less than kMemReserveRetakeWaitMs ago is also waited for, tried every 250 ms (the closed
// connection's state leaves the hole within seconds; a RAW init meanwhile would fail "lowmem"). The ms it waited.
static uint32_t waitTlsLoan(bool (*stop)(), bool retake)
{
    if (!reserveMutex)
        return 0;
    uint32_t ms = 0;
    bool held = false, loaned = false;
    for (;; ms += 250)
    {
        xSemaphoreTake(reserveMutex, portMAX_DELAY);
        const bool lent = (reserve.out() & DmaReserve::Tls) && !reserve.held();
        loaned          = loaned || lent;
        if (!lent && !reserve.held() && !reserve.out())
            reserve.take();  // the loop's retry, sooner (a closed connection's TCP state may still sit in the hole)
        held         = reserve.held() != 0;
        const bool lost = !held && !reserve.out();
        reserveBytes = reserve.spare();
        xSemaphoreGive(reserveMutex);
        if (held)
            lostMs = 0;
        const uint32_t since = pdTICKS_TO_MS(xTaskGetTickCount()) - lostMs.load();
        // a loan still out, or one waited for whose block is not taken yet: up to the TLS wait (both paths)
        const bool loan = loaned && !held && ms < kMemReserveTlsWaitMs;
        const bool wait = loan || (retake && lost && lostMs.load() && since < kMemReserveRetakeWaitMs);
        if (!wait || (stop && stop()))
            break;
        vTaskDelay(pdMS_TO_TICKS(250));
    }
    if (ms == 0)
        return 0;
    char where[64];
    std::snprintf(where, sizeof(where), "reserve wait %lu ms%s", static_cast<unsigned long>(ms),
                  held ? "" : ": not back, going on without it");
    log(where);
    return ms;
}

bool reserveLive()
{
    void *block = nullptr;
    uint32_t n  = 0;
    for (int pass = 0; pass < 2 && reserveMutex; ++pass)
    {
        // A block lost at a recent back() (an HTTPS session's TCP state in the hole) is waited for as a RAW init does:
        // a 16 KB buffer of its own beside it would leave the camera-on heap with ~1-3 KB of DMA RAM again.
        const uint32_t waited = waitTlsLoan(nullptr, true);
        xSemaphoreTake(reserveMutex, portMAX_DELAY);
        // A lend between the wait and this take freed the block: wait for it once more (the claim below holds off the
        // next). A loan the wait gave up on is not waited for twice.
        if (pass == 0 && waited < kMemReserveTlsWaitMs && (reserve.out() & DmaReserve::Tls) && !reserve.held())
        {
            xSemaphoreGive(reserveMutex);
            continue;
        }
        reserve.back(DmaReserve::Live);  // a live view that ended without reserveLiveBack (a session that failed early)
        // Always the block itself when it is held and idle: a 16 KB buffer of its own beside the idle ~31 KB block left
        // ~1-3 KB of DMA-capable RAM with the camera on, and the card's bounce buffer and lwIP's sends starved (t02).
        block        = reserve.lendBlock(DmaReserve::Live);
        if (!block)
            reserve.claim(DmaReserve::Live);  // its own DMA buffer next: ended by reserveLiveBack() once the init placed it
        n            = reserve.held();
        reserveBytes = reserve.spare();
        xSemaphoreGive(reserveMutex);
        break;
    }
    esp_camera_oafe_dma_buffer(block, n);  // nullptr: the driver mallocs its own
    if (block)
    {
        char where[64];
        std::snprintf(where, sizeof(where), "reserve camera %lu (live)", static_cast<unsigned long>(n));
        log(where);
    }
    return block != nullptr;
}

void reserveLiveBack()
{
    esp_camera_oafe_dma_buffer(nullptr, 0);
    reserveBack(DmaReserve::Live);
}

void reserveRetry()
{
    if (!reserveMutex)
        return;
    xSemaphoreTake(reserveMutex, portMAX_DELAY);
    const void *was  = reserve.lastAt();
    const bool tried = !reserve.held() && !reserve.out();
    const uint32_t n = tried ? reserve.take() : reserve.held();
    const bool same  = reserve.lastAt() == was;
    reserveBytes     = reserve.spare();
    xSemaphoreGive(reserveMutex);
    if (n)
        lostMs = 0;
    if (tried && n)
    {
        char where[56];
        std::snprintf(where, sizeof(where), "reserve taken again %lu (%s)", static_cast<unsigned long>(n),
                      same ? "same place" : "moved");
        log(where);
    }
}

bool tlsOut()
{
    if (!reserveMutex)
        return false;
    xSemaphoreTake(reserveMutex, portMAX_DELAY);
    const bool out = reserve.out() & DmaReserve::Tls;
    xSemaphoreGive(reserveMutex);
    return out;
}

bool reserveWaitHeld(uint32_t ms)
{
    if (!reserveMutex)
        return true;
    for (uint32_t t = 0;; t += 250)
    {
        xSemaphoreTake(reserveMutex, portMAX_DELAY);
        const void *was = reserve.lastAt();
        if (!reserve.held() && !reserve.out())
            reserve.take();
        const bool held = reserve.held() != 0, never = !reserve.lastAt();
        const bool same = reserve.lastAt() == was;
        reserveBytes    = reserve.spare();
        xSemaphoreGive(reserveMutex);
        if (held || never)  // never taken at boot: nothing to wait for (the live view mallocs its own as before)
        {
            if (held)
                lostMs = 0;
            if (held && t)  // the same place: what pinned it was short-lived (a task's own objects); moved: it stays
            {
                char where[64];
                std::snprintf(where, sizeof(where), "reserve taken again after %lu ms (%s)", static_cast<unsigned long>(t),
                              same ? "same place" : "moved");
                log(where);
            }
            return true;
        }
        if (t >= ms)
            return false;
        vTaskDelay(pdMS_TO_TICKS(250));
    }
}

void reserveCamera(bool (*stop)())
{
    waitTlsLoan(stop, true);
    void *block = nullptr;
    uint32_t n  = 0;
    bool again = false, out = false;
    if (reserveMutex)
    {
        xSemaphoreTake(reserveMutex, portMAX_DELAY);
        reserve.back(DmaReserve::Live);  // the live view is down at every RAW init: its block (if it had it) is the camera's now
        again = !reserve.held() && !reserve.out() && reserve.take();  // the loop's retry, now: before the driver mallocs
        out   = reserve.out() != 0;
        block = reserve.lendBlock();
        n     = reserve.held();
        reserveBytes = reserve.spare();
        xSemaphoreGive(reserveMutex);
    }
    esp_camera_oafe_dma_buffer(block, n);
    char where[72];
    if (block)
        std::snprintf(where, sizeof(where), "reserve camera %lu%s", static_cast<unsigned long>(n), again ? " (taken again)" : "");
    else
        std::snprintf(where, sizeof(where), "reserve camera none (%s): the driver mallocs its own",
                      out ? "lent out" : "no block");
    log(where);
}

void reserveCameraBack()
{
    esp_camera_oafe_dma_buffer(nullptr, 0);
    reserveBack(DmaReserve::Raw);
}

void recover(const char *what)
{
    char where[64];
    std::snprintf(where, sizeof(where), "%s failed, recovering", what);
    log(where);
    vTaskDelay(pdMS_TO_TICKS(500));
    std::snprintf(where, sizeof(where), "%s retry", what);
    log(where);
}

uint32_t reserved()
{
    return reserveBytes.load();
}

uint32_t lendable()
{
    if (!reserveMutex)
        return 0;
    xSemaphoreTake(reserveMutex, portMAX_DELAY);
    // idle, or in place for the live view only: reserveLend frees it then (the live view goes down for the session)
    const uint32_t n = reserve.out() & ~DmaReserve::Live ? 0 : reserve.held();
    xSemaphoreGive(reserveMutex);
    return n;
}

const MemPort &port()
{
    return kPort;
}

HeapView view()
{
    HeapView h{};
    h.intFree    = static_cast<uint32_t>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    h.intLargest = static_cast<uint32_t>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    h.dmaLargest = static_cast<uint32_t>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
    h.psFree     = static_cast<uint32_t>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    h.psLargest  = static_cast<uint32_t>(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
    return h;
}

void log(const char *where, char *line, size_t cap)
{
    char t[128];
    memText(view(), t, sizeof(t));
    blog::printf("heap %s: %s\n", where, t);
    if (line && cap)
        std::snprintf(line, cap, "memory %s: %s\n", where, t);
}

const char *refusal(const char *what, const MemNeed &asked, bool reserveLendable)
{
    MemNeed need = asked;
    if (catalog::busy() && !catalog::uploading())  // a build: it steps aside and its PSRAM comes back
        need.psFree = need.psBlock = 0;
    const HeapView h = reserveLendable ? withReserve(view(), reserved()) : view();
    const char *why  = memRefusal(h, need);
    if (why)
    {
        char t[128];
        memText(h, t, sizeof(t));
        blog::printf("%s refused (lowmem): %s; needs PSRAM %lu (block %lu), internal %lu (DMA block %lu)\n", what, t,
                     static_cast<unsigned long>(need.psFree), static_cast<unsigned long>(need.psBlock),
                     static_cast<unsigned long>(need.intFree), static_cast<unsigned long>(need.dmaBlock));
    }
    return why;
}
}  // namespace bridge::mem
