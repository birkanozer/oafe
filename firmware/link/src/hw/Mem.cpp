#include "hw/Mem.hpp"

#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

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
    reserveBytes     = 0;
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
    reserveBytes     = n;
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

bool reserveIfShort(uint32_t block, uint8_t who)
{
    if (!reserveMutex)
        return false;
    xSemaphoreTake(reserveMutex, portMAX_DELAY);
    const bool lent = reserve.lendIfShort(view(), block, who);
    reserveBytes    = reserve.held();
    xSemaphoreGive(reserveMutex);
    if (lent)
    {
        char where[56];
        std::snprintf(where, sizeof(where), "reserve lent (%s: no DMA block of its own)", ownerName(who));
        log(where);
    }
    return lent;
}

void reserveRetry()
{
    if (!reserveMutex)
        return;
    xSemaphoreTake(reserveMutex, portMAX_DELAY);
    const bool tried = !reserve.held() && !reserve.out();
    const uint32_t n = tried ? reserve.take() : reserve.held();
    reserveBytes     = n;
    xSemaphoreGive(reserveMutex);
    if (tried && n)
    {
        char where[40];
        std::snprintf(where, sizeof(where), "reserve taken again %lu", static_cast<unsigned long>(n));
        log(where);
    }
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
