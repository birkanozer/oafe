#include "core/Push.hpp"

#include <cstdio>
#include <cstring>

#include "core/JsonLite.hpp"

namespace iris::push
{
const char *const kNames[kTopics] = {"info", "nets", "cam", "ses", "guide", "solve", "focus", "af", "sd", "cat", "mnt", "jobs", "prm", "mchk"};

bool parseSubscribe(const char *p, size_t n, uint16_t &mask)
{
    if (n == 0 || p[0] != '{')
        return false;
    mask = 0;
    static const char kHead[] = "{push";
    if (n < sizeof(kHead) || std::memcmp(p, kHead, sizeof(kHead) - 1) != 0 || p[n - 1] != '}')
        return true;  // ours (starts with '{'), but not a subscription we read: nothing
    // Names between "{push" and "}", separated by spaces or commas.
    size_t i = sizeof(kHead) - 1;
    while (i < n - 1)
    {
        while (i < n - 1 && (p[i] == ' ' || p[i] == ','))
            ++i;
        const size_t start = i;
        while (i < n - 1 && p[i] != ' ' && p[i] != ',')
            ++i;
        const size_t len = i - start;
        if (len == 0)
            continue;
        for (uint8_t t = 0; t < kTopics; ++t)
            if (std::strlen(kNames[t]) == len && std::memcmp(kNames[t], p + start, len) == 0)
                mask = static_cast<uint16_t>(mask | (1u << t));
    }
    return true;
}

uint32_t hash(const char *p, size_t n)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; ++i)
    {
        h ^= static_cast<uint8_t>(p[i]);
        h *= 16777619u;
    }
    return h ? h : 1;
}

uint32_t topicHash(Topic t, const char *p, size_t n)
{
    // info: "staRssi" jitters; mnt: "age" grows. Their value never counts.
    const char *key = t == Info ? "\"staRssi\":" : t == Mnt ? "\"age\":" : nullptr;
    const size_t k  = key ? std::strlen(key) : 0;
    if (key)
        for (size_t i = 0; i + k <= n; ++i)
            if (std::memcmp(p + i, key, k) == 0)
            {
                size_t j = i + k;
                while (j < n && p[j] != ',' && p[j] != '}')
                    ++j;
                // hash(before) folded with hash(after): the value itself never counts
                const uint32_t a = hash(p, i + k), b = hash(p + j, n - j);
                const uint32_t v = a * 16777619u ^ b;
                return v ? v : 1;
            }
    return hash(p, n);
}

bool mntBody(const char *xu, const char *ra, const char *dec, int32_t ageMs, char *out, size_t cap)
{
    // Escaped straight into out (the httpd task's stack is small): key, value, ... then the age.
    static const char *const kKeys[3] = {"{\"xu\":\"", "\",\"ra\":\"", "\",\"dec\":\""};
    const char *in[3]                 = {xu, ra, dec};
    size_t n                          = 0;
    for (int i = 0; i < 3; ++i)
    {
        const size_t k = std::strlen(kKeys[i]);
        if (n + k >= cap)
            return false;
        std::memcpy(out + n, kKeys[i], k);
        n += k;
        char raw[kMntXu + 1];
        std::snprintf(raw, i == 0 ? kMntXu + 1 : kMntPos + 1, "%s", in[i] ? in[i] : "");  // cut to kMntXu / kMntPos
        const size_t r = std::strlen(raw);
        if (r && raw[r - 1] == '#')
            raw[r - 1] = '\0';
        if (!jsonEscape(raw, out + n, cap - n))
            return false;
        n += std::strlen(out + n);
    }
    const int m = std::snprintf(out + n, cap - n, "\",\"age\":%ld}", static_cast<long>(ageMs));
    return m > 0 && static_cast<size_t>(m) < cap - n;
}

SendResult sendResult(int n, size_t want)
{
    if (n <= 0)
        return SendResult::Skip;
    return static_cast<size_t>(n) == want ? SendResult::Sent : SendResult::Cut;
}

size_t frameHeader(size_t payload, uint8_t *out)
{
    out[0] = 0x82;  // FIN + binary
    if (payload < 126)
    {
        out[1] = static_cast<uint8_t>(payload);
        return 2;
    }
    out[1] = 126;
    out[2] = static_cast<uint8_t>(payload >> 8);
    out[3] = static_cast<uint8_t>(payload & 0xFF);
    return 4;
}
}  // namespace iris::push
