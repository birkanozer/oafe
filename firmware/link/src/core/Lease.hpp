#pragma once

#include <cstdint>

// A run's lease (a solve or autofocus POST with "lease":true): every GET of its status renews it; the loop ends the run
// once none came for cfg::kRunLeaseMs (a phone that locks or leaves the page stops polling, so its run stops). Times are
// millis(), compared by unsigned difference, so the 49-day wrap does not matter.
namespace bridge
{
struct RunLease
{
    bool on         = false;
    uint32_t lastMs = 0;
    void start(bool want, uint32_t now)
    {
        on     = want;
        lastMs = now;
    }
    void renew(uint32_t now) { lastMs = now; }
    void end() { on = false; }
    bool expired(uint32_t now, uint32_t limitMs) const { return on && now - lastMs > limitMs; }
};
}  // namespace bridge
