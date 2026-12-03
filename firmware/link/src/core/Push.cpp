#include "core/Push.hpp"

#include <cstring>

namespace bridge::push
{
const char *const kNames[kTopics] = {"info", "nets", "cam", "ses", "guide", "solve", "focus", "af", "sd", "cat"};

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
    static const char kRssi[] = "\"staRssi\":";
    const size_t k            = sizeof(kRssi) - 1;
    if (t == Info)
        for (size_t i = 0; i + k <= n; ++i)
            if (std::memcmp(p + i, kRssi, k) == 0)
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
}  // namespace bridge::push
