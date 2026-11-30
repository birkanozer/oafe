#include "core/SdApi.hpp"

#include <cctype>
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

SdFormatVerdict sdFormatVerdict(const char *body, size_t n, bool present, bool busy, bool captureActive)
{
    char confirm[8];
    bool found = false;
    if (!jsonFlatString(body, n, "confirm", confirm, sizeof(confirm), found) || !found ||
        std::strcmp(confirm, "format") != 0)
        return SdFormatVerdict::BadRequest;
    if (busy || captureActive)
        return SdFormatVerdict::Busy;
    return present ? SdFormatVerdict::Start : SdFormatVerdict::NoCard;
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
const char *captureStateName(CaptureState s)
{
    switch (s)
    {
    case CaptureState::Busy:
        return "busy";
    case CaptureState::Saved:
        return "saved";
    case CaptureState::Failed:
        return "failed";
    case CaptureState::Idle:
        break;
    }
    return "idle";
}

CaptureVerdict sdCaptureVerdict(bool present, bool mounted, bool busy, bool captureActive, uint32_t nextIndex)
{
    if (busy || captureActive)
        return CaptureVerdict::Busy;
    if (!present || !mounted || nextIndex == 0)
        return CaptureVerdict::NoCard;
    return nextIndex > kCaptureMaxIndex ? CaptureVerdict::Full : CaptureVerdict::Start;
}

bool captureFileName(uint32_t index, char *out, size_t cap)
{
    const int n = std::snprintf(out, cap, "DCIM/OAE_%04lu.jpg", static_cast<unsigned long>(index));
    return n > 0 && static_cast<size_t>(n) < cap;
}

uint32_t captureIndexOf(const char *name)
{
    // exactly "OAE_" + 4 digits + ".jpg", case-insensitive
    if (name == nullptr || std::strlen(name) != 12)
        return 0;
    static const char kPattern[] = "oae_####.jpg";
    uint32_t index               = 0;
    for (size_t i = 0; i < 12; ++i)
    {
        const char c = static_cast<char>(std::tolower(static_cast<unsigned char>(name[i])));
        if (kPattern[i] == '#')
        {
            if (c < '0' || c > '9')
                return 0;
            index = index * 10 + static_cast<uint32_t>(c - '0');
        }
        else if (c != kPattern[i])
            return 0;
    }
    return index;
}
}  // namespace bridge
