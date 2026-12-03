#include "hw/Mem.hpp"

#include <esp_heap_caps.h>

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
}  // namespace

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

const char *refusal(const char *what, const MemNeed &asked)
{
    MemNeed need = asked;
    if (catalog::busy() && !catalog::uploading())  // a build: it steps aside and its PSRAM comes back
        need.psFree = need.psBlock = 0;
    const HeapView h = view();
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
