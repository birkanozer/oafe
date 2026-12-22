#include "hw/Mem.hpp"

#include <esp_camera.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <cstdio>

#include "hw/Catalog.hpp"
#include "net/Log.hpp"

namespace iris::mem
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

struct ReserveLock
{
    ReserveLock() { xSemaphoreTake(reserveMutex, portMAX_DELAY); }
    ~ReserveLock() { xSemaphoreGive(reserveMutex); }
};
}  // namespace

void reserveBegin()
{
    reserveMutex = xSemaphoreCreateMutex();
    if (!reserveMutex)
        return;
    char where[40];
    std::snprintf(where, sizeof(where), "reserve taken %lu", static_cast<unsigned long>(reserve.take()));  // 0: none free
    log(where);
}

void reserveCamera()
{
    void *block = nullptr;
    uint32_t n  = 0;
    if (reserveMutex)
    {
        ReserveLock l;
        block = reserve.use(DmaReserve::Cam);
        n     = reserve.held();
    }
    esp_camera_oac_dma_buffer(block, n);
    char where[72];
    std::snprintf(where, sizeof(where), block ? "reserve camera %lu" : "reserve camera none (%lu held): the driver mallocs its own",
                  static_cast<unsigned long>(n));
    log(where);
}

void reserveCameraBack()
{
    esp_camera_oac_dma_buffer(nullptr, 0);
    if (!reserveMutex)
        return;
    ReserveLock l;
    reserve.back(DmaReserve::Cam);
}

void *reserveIfShort(uint32_t block)
{
    if (!reserveMutex)
        return nullptr;
    void *p;
    {
        ReserveLock l;
        p = reserve.useIfShort(view(), block, DmaReserve::Stack);
    }
    if (p)
        log("reserve used (stack: no DMA block of its own)");
    return p;
}

void reserveStackBack()
{
    ReserveLock l;
    reserve.back(DmaReserve::Stack);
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

const char *refusal(const char *what, const MemNeed &asked, bool reserveToo)
{
    MemNeed need = asked;
    if (catalog::busy() && !catalog::uploading())  // a build: it steps aside and its PSRAM comes back
        need.psFree = need.psBlock = 0;
    HeapView h = view();
    if (reserveToo && reserveMutex)
    {
        ReserveLock l;
        h = withReserve(h, reserve.spare());
    }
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
}  // namespace iris::mem
