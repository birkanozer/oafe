#include "core/MemBudget.hpp"

#include <cstdio>
#include <initializer_list>

namespace iris
{
namespace
{
uint32_t less(uint32_t a, uint32_t b)
{
    return a > b ? a - b : 0;
}
}  // namespace

MemNeed memNeedRaw(uint32_t extraPsram, uint32_t frames)
{
    return MemNeed{less(frames + extraPsram, kMemLiveFrames), 0, 0, 0};
}

MemNeed memNeedStack(bool restack, int frames)
{
    // The run's own count (a single shot needs ~3.9 MB, not the 5.8 MB peak); a re-stack's pass 1 is freed before the
    // stack's buffers are taken: the larger of the two.
    const uint32_t st = frames > 0 ? memStackPsram(frames) : kMemStackPsram;
    const uint32_t ps = restack && kMemRestackPass1 > st ? kMemRestackPass1 : st;
    return MemNeed{ps, frames > 0 ? memStackBlock(frames) : memStackBlockPeak(),
                   restack ? kMemCardIo + kMemInternalSpare : 0, restack ? kMemCardIo : 0};
}

MemNeed memNeedCatalog(uint32_t catalogBytes)
{
    return MemNeed{catalogBytes, catalogBytes, 0, kMemCatalogIo};
}

const char *memRefusal(const HeapView &h, const MemNeed &need)
{
    const bool ok = h.psFree >= need.psFree && h.psLargest >= need.psBlock && h.intFree >= need.intFree &&
                    h.dmaLargest >= need.dmaBlock;
    return ok ? nullptr : "lowmem";
}

HeapView withReserve(const HeapView &h, uint32_t reserved)
{
    HeapView r = h;
    r.intFree += reserved;
    r.dmaLargest = reserved > r.dmaLargest ? reserved : r.dmaLargest;
    return r;
}

void memText(const HeapView &h, char *out, size_t cap)
{
    if (cap == 0)
        return;
    std::snprintf(out, cap, "internal free %lu largest %lu DMA %lu, PSRAM free %lu largest %lu",
                  static_cast<unsigned long>(h.intFree), static_cast<unsigned long>(h.intLargest),
                  static_cast<unsigned long>(h.dmaLargest), static_cast<unsigned long>(h.psFree),
                  static_cast<unsigned long>(h.psLargest));
}

// ---- BufSet ----
void *BufSet::raw(size_t bytes, MemKind kind, bool required)
{
    int slot = -1;
    for (int i = 0; i < kMax && slot < 0; ++i)
        if (!p_[i])
            slot = i;
    void *p = slot >= 0 && bytes > 0 ? port_.alloc(bytes, kind) : nullptr;
    if (p)
        p_[slot] = p;
    else if (required)
        failed_ = true;
    return p;
}

void *BufSet::takeRaw(void *p)
{
    for (int i = 0; p && i < kMax; ++i)
        if (p_[i] == p)
        {
            p_[i] = nullptr;
            return p;
        }
    return nullptr;
}

bool BufSet::adopt(void *p)
{
    if (!p)
        return true;
    for (int i = 0; i < kMax; ++i)
        if (!p_[i])
        {
            p_[i] = p;
            return true;
        }
    port_.free(p);
    failed_ = true;
    return false;
}

void BufSet::drop(void *p)
{
    if (takeRaw(p))
        port_.free(p);
}

void BufSet::release()
{
    for (int i = 0; i < kMax; ++i)
        if (p_[i])
        {
            port_.free(p_[i]);
            p_[i] = nullptr;
        }
    failed_ = false;
}

int BufSet::held() const
{
    int n = 0;
    for (int i = 0; i < kMax; ++i)
        n += p_[i] != nullptr;
    return n;
}

// ---- DmaReserve ----
uint32_t DmaReserve::take()
{
    for (const uint32_t n : {kMemRawReserve, kMemRawDma})
        if (!p_ && (p_ = port_.alloc(n, MemKind::Dma)) != nullptr)
            bytes_ = n;
    return bytes_;
}

void *DmaReserve::use(uint8_t who)
{
    if (!p_ || (owner_ && owner_ != who))
        return nullptr;
    owner_ = who;
    return p_;
}

void *DmaReserve::useIfShort(const HeapView &h, uint32_t block, uint8_t who)
{
    return h.dmaLargest < block ? use(who) : nullptr;
}

void DmaReserve::back(uint8_t who)
{
    if (owner_ == who)
        owner_ = 0;
}
}  // namespace iris
