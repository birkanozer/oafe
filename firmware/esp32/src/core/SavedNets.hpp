#pragma once

#include <cstddef>
#include <cstdint>

#include "BridgeConfig.hpp"

// The saved phone hotspots (up to cfg::kMaxSavedNets), in the user's order: the join priority while the access point is
// down; while it is up the strongest goes first and the order only breaks ties.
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

    static constexpr int16_t kNotSeen = -32768;  // rssi[] entry of a saved network the scan did not see

    // Saved networks the scan saw, as list indexes in list order (signal strength plays no part).
    // seen(ssid) says whether the scan saw that SSID. Returns how many indexes went to out (holds kMaxSavedNets).
    template <class Seen> uint8_t seenInOrder(Seen seen, uint8_t *out) const
    {
        uint8_t k = 0;
        for (uint8_t i = 0; i < n_; ++i)
            if (seen(static_cast<const char *>(nets_[i].ssid)))
                out[k++] = i;
        return k;
    }
    // Saved networks seen at minRssi or stronger, as list indexes, strongest first (ties in list order). rssi[i] is the
    // strongest record of entry i (kNotSeen when not seen), for i < count(). Returns how many went to out.
    uint8_t byRssi(const int16_t *rssi, int16_t minRssi, uint8_t *out) const;

  private:
    SavedNet nets_[cfg::kMaxSavedNets]{};
    uint8_t n_ = 0;
};

// The installer's home network (OAFE_HOME_WIFI_SSID / _PASS), seeded into the list at boot. NVS "seed" remembers a tag
// of the name and password last applied ("h" + 8 hex of FNV-1a over ssid NUL pass), so a delete in the app sticks while
// the build's values stay the same, and a new name or a corrected password from a later install is applied.
constexpr size_t kSeedTagLen = 10;  // "h" + 8 hex + NUL
void homeSeedTag(const char *ssid, const char *pass, char out[kSeedTagLen]);
// Skip: already applied. Apply: put ssid/pass into the list (updates a saved entry's password), then store the tag.
// stored is the "seed" key ("" when none; a bare SSID from an earlier test build counts as different: applied once).
enum class SeedStep : uint8_t { Skip, Apply };
SeedStep homeSeedStep(const char *stored, const char *tag);
}  // namespace bridge
