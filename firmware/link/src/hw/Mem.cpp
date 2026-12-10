#include "hw/Mem.hpp"

#include <esp_camera.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <atomic>
#include <cstdio>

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

const char *ownerName(uint8_t who)
{
    return who == DmaReserve::Raw ? "raw" : who == DmaReserve::Tls ? "tls" : who == DmaReserve::Live ? "live" : "stack";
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
    const bool freed = reserve.lend(who);
    reserveBytes     = reserve.spare();
    xSemaphoreGive(reserveMutex);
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
    char where[48];  // FAILED: something long-lived sits in the hole; the next RAW init tries as without one
    if (n)
        std::snprintf(where, sizeof(where), "reserve back (%s) %lu", ownerName(who), static_cast<unsigned long>(n));
    else
        std::snprintf(where, sizeof(where), "reserve back (%s) FAILED", ownerName(who));
    log(where);
}

void *reserveIfShort(uint32_t block, uint8_t who)
{
    if (!reserveMutex)
        return nullptr;
    xSemaphoreTake(reserveMutex, portMAX_DELAY);
    void *p      = reserve.lendIfShort(view(), block, who);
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

// A camera init (RAW or live view) while an HTTPS session has the block out: its DMA buffer would land in the hole, the
// live view's after it, and the take-back would fail for good (bench t10 step 5: a session 1 s after a check). Waits for
// the loan to come back and the block to be taken again, at most kMemReserveTlsWaitMs or until stop() says so; logged
// when it waited. A loan that freed nothing (the block in use in place) is no reason to wait.
static void waitTlsLoan(bool (*stop)())
{
    if (!reserveMutex)
        return;
    uint32_t ms = 0;
    bool held   = false;
    for (;; ms += 250)
    {
        xSemaphoreTake(reserveMutex, portMAX_DELAY);
        const bool lent = (reserve.out() & DmaReserve::Tls) && !reserve.held();
        if (!lent && !reserve.held() && !reserve.out())
            reserve.take();  // the loop's retry, sooner (a closed connection's TCP state may still sit in the hole)
        held         = reserve.held() != 0;
        reserveBytes = reserve.spare();
        xSemaphoreGive(reserveMutex);
        if ((ms == 0 && !lent) || (!lent && held) || ms >= kMemReserveTlsWaitMs || (stop && stop()))
            break;
        vTaskDelay(pdMS_TO_TICKS(250));
    }
    if (ms == 0)
        return;
    char where[64];
    std::snprintf(where, sizeof(where), "reserve wait (tls) %lu ms%s", static_cast<unsigned long>(ms),
                  held ? "" : ": not back, the camera init goes on");
    log(where);
}

bool reserveLive()
{
    waitTlsLoan(nullptr);
    void *block = nullptr;
    uint32_t n  = 0;
    if (reserveMutex)
    {
        xSemaphoreTake(reserveMutex, portMAX_DELAY);
        reserve.back(DmaReserve::Live);  // a live view that ended without reserveLiveBack (a session that failed early)
        block        = reserve.lendIfShort(view(), kMemLiveDmaNeed, DmaReserve::Live);
        n            = reserve.held();
        reserveBytes = reserve.spare();
        xSemaphoreGive(reserveMutex);
    }
    esp_camera_oafe_dma_buffer(block, n);  // nullptr: the driver mallocs its own
    if (block)
    {
        char where[64];
        std::snprintf(where, sizeof(where), "reserve camera %lu (live: no DMA block of its own)", static_cast<unsigned long>(n));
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
    const bool tried = !reserve.held() && !reserve.out();
    const uint32_t n = tried ? reserve.take() : reserve.held();
    reserveBytes     = reserve.spare();
    xSemaphoreGive(reserveMutex);
    if (tried && n)
    {
        char where[40];
        std::snprintf(where, sizeof(where), "reserve taken again %lu", static_cast<unsigned long>(n));
        log(where);
    }
}

void reserveCamera(bool (*stop)())
{
    waitTlsLoan(stop);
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
