#include "net/TlsMem.hpp"

#include <esp_heap_caps.h>
#include <esp_heap_caps_init.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <mbedtls/platform.h>
#include <multi_heap.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "IrisConfig.hpp"
#include "core/TlsFails.hpp"
#include "net/Log.hpp"

namespace iris::tlsmem
{
namespace
{
TlsFails failCount;  // per task and in total, under failLock (any task allocates)
portMUX_TYPE failLock = portMUX_INITIALIZER_UNLOCKED;
std::atomic<uint32_t> lowWater{UINT32_MAX};

uintptr_t thisTask()
{
    return reinterpret_cast<uintptr_t>(xTaskGetCurrentTaskHandle());
}

constexpr uint32_t kPsram    = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
constexpr uint32_t kInternal = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;

// The sessions' own piece of PSRAM (cfg::kTlsArena), a small heap of its own: a page keeps its sessions open for hours,
// and blocks of theirs in the common heap would split the 4.9 MB one a full RAW frame needs.
uint8_t *arenaMem         = nullptr;
multi_heap_handle_t arena = nullptr;
portMUX_TYPE arenaLock    = portMUX_INITIALIZER_UNLOCKED;

// A PSRAM heap of its own, which the IDF asks before the big one (a new region goes first in its list): small objects
// that live long (lwIP's connections, a page keeps up to 5 open) stay in here, whatever free pieces the camera's buffers
// leave between them. In the big heap they left less than the 4.9 MB in one piece a full frame needs. Taken at boot, so
// it lies low; opened after setup's own blocks, which stay for good and would fill it.
void *smallMem = nullptr;

// mbedTLS's calloc: the arena, else other PSRAM, internal RAM as fallback. Never called with the cache off (mbedTLS
// runs in ordinary tasks), so PSRAM is always reachable here.
void *tlsCalloc(size_t n, size_t size)
{
    const size_t bytes = n * size;
    if (size != 0 && bytes / size != n)
        return nullptr;
    void *p = arena && bytes ? multi_heap_malloc(arena, bytes) : nullptr;
    if (p)
        std::memset(p, 0, bytes);
    else
        p = heap_caps_calloc_prefer(n, size, 2, kPsram, kInternal);
    if (p == nullptr && bytes != 0)
    {
        const uintptr_t task = thisTask();
        portENTER_CRITICAL(&failLock);
        failCount.note(task);
        portEXIT_CRITICAL(&failLock);
    }
    const uint32_t f = static_cast<uint32_t>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL));  // a few heaps summed
    for (uint32_t w = lowWater.load(std::memory_order_relaxed); f < w && !lowWater.compare_exchange_weak(w, f);)
    {
    }
    return p;
}

void tlsFree(void *p)
{
    if (arena && p >= arenaMem && p < arenaMem + cfg::kTlsArena)
        return multi_heap_free(arena, p);
    heap_caps_free(p);  // either region; also blocks the stock allocator gave before begin()
}
}  // namespace

void begin()
{
    arenaMem = static_cast<uint8_t *>(heap_caps_malloc(cfg::kTlsArena, kPsram));
    arena    = arenaMem ? multi_heap_register(arenaMem, cfg::kTlsArena) : nullptr;
    if (arena)
        multi_heap_set_lock(arena, &arenaLock);
    smallMem = heap_caps_malloc(cfg::kPsramSmall, kPsram);
    mbedtls_platform_set_calloc_free(tlsCalloc, tlsFree);
}

void openSmall()
{
    const intptr_t s = reinterpret_cast<intptr_t>(smallMem);
    if (smallMem && heap_caps_add_region(s, s + cfg::kPsramSmall) != ESP_OK)
        heap_caps_free(smallMem);
}

uint32_t fails()
{
    portENTER_CRITICAL(&failLock);
    const uint32_t n = failCount.total();
    portEXIT_CRITICAL(&failLock);
    return n;
}

uint32_t taskFails()
{
    const uintptr_t task = thisTask();
    portENTER_CRITICAL(&failLock);
    const uint32_t n = failCount.of(task);
    portEXIT_CRITICAL(&failLock);
    return n;
}

void lowReset()
{
    lowWater = static_cast<uint32_t>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
}

uint32_t low()
{
    return lowWater.load(std::memory_order_relaxed);
}

Heap heap()
{
    Heap h{};
    h.free      = static_cast<uint32_t>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    h.largest   = static_cast<uint32_t>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    h.dma       = static_cast<uint32_t>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
    h.minEver   = static_cast<uint32_t>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
    h.psFree    = static_cast<uint32_t>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    h.psLargest = static_cast<uint32_t>(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
    return h;
}

void describe(char *out, size_t cap)
{
    const Heap h = heap();
    std::snprintf(out, cap, "internal free %lu largest %lu DMA %lu min %lu, PSRAM free %lu largest %lu, TLS arena low %lu, "
                  "alloc fails %lu",
                  static_cast<unsigned long>(h.free), static_cast<unsigned long>(h.largest),
                  static_cast<unsigned long>(h.dma), static_cast<unsigned long>(h.minEver), static_cast<unsigned long>(h.psFree),
                  static_cast<unsigned long>(h.psLargest),
                  static_cast<unsigned long>(arena ? multi_heap_minimum_free_size(arena) : 0), static_cast<unsigned long>(fails()));
}

void log(const char *where)
{
    char d[192];
    describe(d, sizeof d);
    blog::printf("heap %s: %s\n", where, d);
}
}  // namespace iris::tlsmem
