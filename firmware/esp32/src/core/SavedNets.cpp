#include "core/SavedNets.hpp"

#include <cstring>

#include "core/WifiPolicy.hpp"

namespace bridge
{
namespace
{
constexpr uint8_t kBlobVersion = 1;
}

int SavedNets::find(const char *ssid) const
{
    for (uint8_t i = 0; i < n_; ++i)
        if (std::strcmp(nets_[i].ssid, ssid) == 0)
            return i;
    return -1;
}

bool SavedNets::operator==(const SavedNets &o) const
{
    if (n_ != o.n_)
        return false;
    for (uint8_t i = 0; i < n_; ++i)
        if (std::strcmp(nets_[i].ssid, o.nets_[i].ssid) != 0 || std::strcmp(nets_[i].pass, o.nets_[i].pass) != 0)
            return false;
    return true;
}

NetEdit SavedNets::put(const char *ssid, const char *pass)
{
    if (!validStaCreds(ssid, pass))
        return NetEdit::Invalid;
    int i = find(ssid);
    if (i < 0)
    {
        if (n_ == cfg::kMaxSavedNets)
            return NetEdit::Full;
        i = n_++;
        std::strcpy(nets_[i].ssid, ssid);
    }
    std::strcpy(nets_[i].pass, pass);
    return NetEdit::Ok;
}

NetEdit SavedNets::remove(const char *ssid, bool keepOne)
{
    const int i = find(ssid);
    if (i < 0)
        return NetEdit::Unknown;
    if (keepOne && n_ == 1)
        return NetEdit::Last;
    std::memmove(&nets_[i], &nets_[i + 1], (n_ - i - 1) * sizeof(SavedNet));
    nets_[--n_] = SavedNet{};
    return NetEdit::Ok;
}

NetEdit SavedNets::up(const char *ssid)
{
    const int i = find(ssid);
    if (i < 0)
        return NetEdit::Unknown;
    if (i > 0)
    {
        const SavedNet t = nets_[i - 1];
        nets_[i - 1]     = nets_[i];
        nets_[i]         = t;
    }
    return NetEdit::Ok;
}

bool SavedNets::adoptLegacy(const char *ssid, const char *pass)
{
    return n_ == 0 && put(ssid, pass) == NetEdit::Ok;
}

size_t SavedNets::toBlob(uint8_t *out) const
{
    out[0] = kBlobVersion;
    std::memcpy(out + 1, nets_, n_ * sizeof(SavedNet));
    return 1 + n_ * sizeof(SavedNet);
}

bool SavedNets::fromBlob(const uint8_t *blob, size_t n)
{
    *this = SavedNets{};
    if (!blob || n < 1 || blob[0] != kBlobVersion || (n - 1) % sizeof(SavedNet) != 0)
        return false;
    for (size_t off = 1; off < n; off += sizeof(SavedNet))
    {
        SavedNet e;
        std::memcpy(&e, blob + off, sizeof(e));
        // unterminated fields, duplicates and invalid creds drop; past the cap put() says Full and it drops too
        if (std::memchr(e.ssid, '\0', sizeof(e.ssid)) && std::memchr(e.pass, '\0', sizeof(e.pass)) && find(e.ssid) < 0)
            put(e.ssid, e.pass);
    }
    return true;
}

uint8_t SavedNets::byRssi(const int16_t *rssi, int16_t minRssi, uint8_t *out) const
{
    uint8_t k = 0;
    for (uint8_t i = 0; i < n_; ++i)
    {
        if (rssi[i] == kNotSeen || rssi[i] < minRssi)
            continue;
        uint8_t j = k++;
        for (; j > 0 && rssi[out[j - 1]] < rssi[i]; --j)  // insertion sort, stable: list order breaks ties
            out[j] = out[j - 1];
        out[j] = i;
    }
    return k;
}
}  // namespace bridge

namespace bridge
{
void homeSeedTag(const char *ssid, const char *pass, char out[kSeedTagLen])
{
    uint32_t h = 2166136261u;  // FNV-1a over ssid, NUL, pass
    auto mix = [&h](const char *s, bool withNul) {
        for (; *s; ++s) h = (h ^ static_cast<uint8_t>(*s)) * 16777619u;
        if (withNul) h *= 16777619u;  // (h ^ 0) * prime
    };
    mix(ssid, true);
    mix(pass, false);
    static const char kHex[] = "0123456789abcdef";
    out[0] = 'h';
    for (int i = 0; i < 8; ++i) out[1 + i] = kHex[(h >> (28 - 4 * i)) & 0xF];
    out[9] = 0;
}

SeedStep homeSeedStep(const char *stored, const char *tag)
{
    return std::strcmp(stored, tag) == 0 ? SeedStep::Skip : SeedStep::Apply;
}
}  // namespace bridge
