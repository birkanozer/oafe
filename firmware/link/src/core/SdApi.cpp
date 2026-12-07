#include "core/SdApi.hpp"

#include <cstdio>
#include <cstring>

#include "core/JsonLite.hpp"

namespace bridge
{
bool sdStatusJson(const SdStatus &s, char *out, size_t cap)
{
    char error[48] = "";
    if (s.error)
        std::snprintf(error, sizeof(error), ",\"error\":\"%s\"", s.error);
    const char *check = s.present && s.error && !s.busy ? "{\"state\":\"unreadable\"}" : s.check;
    const int n       = std::snprintf(out, cap, "{\"present\":%s,\"sizeMB\":%lu,\"freeMB\":%lu,\"busy\":%s%s%s%s}",
                                      s.present ? "true" : "false", static_cast<unsigned long>(s.sizeMB),
                                      static_cast<unsigned long>(s.freeMB), s.busy ? "true" : "false", error,
                                      check ? ",\"check\":" : "", check ? check : "");
    return n > 0 && static_cast<size_t>(n) < cap;
}

SdFormatVerdict sdFormatVerdict(const char *body, size_t n, bool present, bool busy, bool writing)
{
    char confirm[8];
    bool found = false;
    if (!jsonFlatString(body, n, "confirm", confirm, sizeof(confirm), found) || !found ||
        std::strcmp(confirm, "format") != 0)
        return SdFormatVerdict::BadRequest;
    if (busy || writing)
        return SdFormatVerdict::Busy;
    return present ? SdFormatVerdict::Start : SdFormatVerdict::NoCard;
}

SdLayoutVerdict sdLayoutVerdict(const char *body, size_t n, bool present, bool busy, bool pending)
{
    char confirm[8];
    bool found = false;
    if (!jsonFlatString(body, n, "confirm", confirm, sizeof(confirm), found) || !found || std::strcmp(confirm, "use") != 0)
        return SdLayoutVerdict::BadRequest;
    if (!present)
        return SdLayoutVerdict::NoCard;
    if (busy)
        return SdLayoutVerdict::Busy;
    return pending ? SdLayoutVerdict::Start : SdLayoutVerdict::NotPending;
}

uint32_t bytesToMB(uint64_t bytes)
{
    return static_cast<uint32_t>(bytes >> 20);
}

uint32_t sdAllocUnit(uint64_t cardBytes, uint32_t maxAu)
{
    // Under 65526 clusters FatFs (FM_ANY) makes FAT16; ~10 % headroom for the partition offset, reserved sectors and
    // FATs, which come off the card size before the clusters.
    constexpr uint64_t kMinClusters = 72000;
    uint32_t au                     = maxAu;
    while (au > 512 && cardBytes / au < kMinClusters)
        au /= 2;
    return au;
}
}  // namespace bridge
