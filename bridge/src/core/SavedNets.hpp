#pragma once

#include <cstddef>
#include <cstdint>

#include "BridgeConfig.hpp"

// The saved phone hotspots (up to cfg::kMaxSavedNets), in the user's order: the order is the join priority.
namespace bridge
{
struct SavedNet
{
    char ssid[33];  // 1..32 bytes, NUL-terminated
    char pass[64];  // empty (open hotspot) or 8..63 printable ASCII
};

// Ok, or why a list change was refused. Last: removing the only entry with keepOne. Store is the glue's: the NVS
// write failed, nothing changed.
enum class NetEdit : uint8_t { Ok, Invalid, Full, Unknown, Last, Store };

class SavedNets
{
  public:
    // Blob layout (NVS): one version byte, then count() packed SavedNet entries.
    static constexpr size_t kBlobMax = 1 + cfg::kMaxSavedNets * sizeof(SavedNet);

    uint8_t count() const { return n_; }
    const SavedNet &operator[](uint8_t i) const { return nets_[i]; }
    int find(const char *ssid) const;  // index, or -1
    bool operator==(const SavedNets &o) const;  // same SSIDs and passes in the same order (an edit that changed nothing)

    NetEdit put(const char *ssid, const char *pass);  // updates the pass in place, else appends (Full when the list is)
    // Unknown when not saved; Last when keepOne and it is the only entry (Own WiFi Off: no network left = no radio).
    NetEdit remove(const char *ssid, bool keepOne = false);
    NetEdit up(const char *ssid);                     // one place up; the first stays first; Unknown when not saved

    // The pre-list single hotspot becomes entry 0 when the list is empty and the creds are valid; true when added.
    bool adoptLegacy(const char *ssid, const char *pass);

    size_t toBlob(uint8_t *out) const;  // out holds kBlobMax; returns the length (1 for an empty list)
    // Replaces the list; false (list empty) on a bad header. Entries that are invalid, duplicate or past the cap drop.
    bool fromBlob(const uint8_t *blob, size_t n);

    // Saved networks the scan saw, as list indexes in list order (the priority; signal strength plays no part).
    // seen(ssid) says whether the scan saw that SSID. Returns how many indexes went to out (holds kMaxSavedNets).
    template <class Seen> uint8_t seenInOrder(Seen seen, uint8_t *out) const
    {
        uint8_t k = 0;
        for (uint8_t i = 0; i < n_; ++i)
            if (seen(static_cast<const char *>(nets_[i].ssid)))
                out[k++] = i;
        return k;
    }

  private:
    SavedNet nets_[cfg::kMaxSavedNets]{};
    uint8_t n_ = 0;
};
}  // namespace bridge
