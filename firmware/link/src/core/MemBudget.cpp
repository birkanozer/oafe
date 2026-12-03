#include "core/MemBudget.hpp"

#include <cstdio>

namespace bridge
{
namespace
{
uint32_t less(uint32_t a, uint32_t b)
{
    return a > b ? a - b : 0;
}
}  // namespace

MemNeed memNeedRaw(uint32_t extraPsram)
{
    return MemNeed{less(kMemRawFrame + extraPsram, kMemLiveFrames), 0, 0, 0};
}

MemNeed memNeedStack(bool restack)
{
    return MemNeed{kMemStackPsram + (restack ? kMemBinned : 0), kMemStackPreview,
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
}

int BufSet::held() const
{
    int n = 0;
    for (int i = 0; i < kMax; ++i)
        n += p_[i] != nullptr;
    return n;
}
}  // namespace bridge
