#include "net/TlsMem.hpp"

#include <esp_heap_caps.h>
#include <mbedtls/platform.h>

#include <atomic>
#include <cstdint>
#include <cstdio>

#include "BridgeConfig.hpp"
#include "net/Log.hpp"

namespace bridge::tlsmem
{
namespace
{
std::atomic<uint32_t> failCount{0};
std::atomic<uint32_t> lowWater{UINT32_MAX};

constexpr uint32_t kPsram    = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
constexpr uint32_t kInternal = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;

// mbedTLS's calloc: big blocks to PSRAM, small ones internal, each with the other as fallback. Never called with the
// cache off (mbedTLS runs in ordinary tasks), so PSRAM is always reachable here.
void *tlsCalloc(size_t n, size_t size)
{
    const size_t bytes = n * size;
    if (size != 0 && bytes / size != n)
        return nullptr;
    const bool big = bytes >= cfg::kTlsPsramFrom;
    void *p        = heap_caps_calloc_prefer(n, size, 2, big ? kPsram : kInternal, big ? kInternal : kPsram);
    if (p == nullptr && bytes != 0)
        failCount.fetch_add(1, std::memory_order_relaxed);
    const uint32_t f = static_cast<uint32_t>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL));  // a few heaps summed
    for (uint32_t w = lowWater.load(std::memory_order_relaxed); f < w && !lowWater.compare_exchange_weak(w, f);)
    {
    }
    return p;
}

void tlsFree(void *p)
{
    heap_caps_free(p);  // either region; also blocks the stock allocator gave before begin()
}
}  // namespace

void begin()
{
    mbedtls_platform_set_calloc_free(tlsCalloc, tlsFree);
}

uint32_t fails()
{
    return failCount.load(std::memory_order_relaxed);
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
    h.minEver   = static_cast<uint32_t>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
    h.psFree    = static_cast<uint32_t>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    h.psLargest = static_cast<uint32_t>(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
    return h;
}

void describe(char *out, size_t cap)
{
    const Heap h = heap();
    std::snprintf(out, cap, "internal free %lu largest %lu min %lu, PSRAM free %lu largest %lu, TLS alloc fails %lu",
                  static_cast<unsigned long>(h.free), static_cast<unsigned long>(h.largest),
                  static_cast<unsigned long>(h.minEver), static_cast<unsigned long>(h.psFree),
                  static_cast<unsigned long>(h.psLargest), static_cast<unsigned long>(fails()));
}

void log(const char *where)
{
    char d[160];
    describe(d, sizeof d);
    blog::printf("heap %s: %s\n", where, d);
}
}  // namespace bridge::tlsmem
