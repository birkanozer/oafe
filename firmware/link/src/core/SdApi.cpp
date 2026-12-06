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

CaptureVerdict sdCaptureVerdict(bool present, bool mounted, bool busy, bool captureActive, uint32_t nextSeq, bool dated)
{
    if (busy || captureActive)
        return CaptureVerdict::Busy;
    if (!present || !mounted || nextSeq == 0)
        return CaptureVerdict::NoCard;
    return !dated && nextSeq > nights::kSeqMax ? CaptureVerdict::Full : CaptureVerdict::Start;
}

bool captureBody(const char *body, size_t n, char *time, size_t cap, char *target, size_t tcap)
{
    bool found = false, hasTarget = false;
    if (cap)
        time[0] = '\0';
    if (tcap)
        target[0] = '\0';
    if (n == 0 || body[0] != '{' || !jsonFlatString(body, n, "time", time, cap, found) ||
        !jsonFlatString(body, n, "target", target, tcap, hasTarget) || !nights::targetOk(target))
        return false;
    return !found || nights::phoneUtc(time) != 0;
}

bool capturePath(const nights::Stamp &st, const char *target, char *out, size_t cap, const char *ext)
{
    char name[40];
    if (!nights::shotName(st, target, ext, name, sizeof(name)))
        return false;
    const int n = std::snprintf(out, cap, "OAFE/NIGHTS/%s/SHOTS/%s", st.night, name);
    return n > 0 && static_cast<size_t>(n) < cap;
}

bool clashName(const char *name, int k, bool file, char *out, size_t cap)
{
    const char *dot = file ? std::strrchr(name, '.') : nullptr;
    const int base  = dot ? static_cast<int>(dot - name) : static_cast<int>(std::strlen(name));
    const int n     = std::snprintf(out, cap, "%.*s-%d%s", base, name, k, dot ? dot : "");
    return n > 0 && static_cast<size_t>(n) < cap;
}

bool shotLine(const char *utc, const char *file, const char *exposure, const char *gain, const char *target, char *out,
              size_t cap)
{
    const int n = std::snprintf(out, cap, "time=%s file=%s exposure=%s gain=%s target=%s\n", utc ? utc : "none", file,
                                exposure, gain, target ? target : "");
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
