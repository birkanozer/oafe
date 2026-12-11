#pragma once

#include <cstdint>

// A run's lease (a solve or autofocus POST with "lease":true): every GET of its status renews it; the loop ends the run
// once none came for cfg::kRunLeaseMs (a phone that locks or leaves the page stops polling, so its run stops). Times are
// millis(), compared by signed difference, so the 49-day wrap does not matter and a renewal stamped after the loop
// read its `now` (the httpd task renews while the loop runs) counts as fresh, not as ~49 days old.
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
    // The next expired() is true (a handover ends the old prime's leased runs, as if its phone left).
    void lapse(uint32_t now, uint32_t limitMs) { lastMs = now - limitMs - 1; }
    bool expired(uint32_t now, uint32_t limitMs) const { return on && static_cast<int32_t>(now - lastMs) > static_cast<int32_t>(limitMs); }
};
}  // namespace bridge
