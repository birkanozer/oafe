#pragma once

#include <cstdint>

// SNTP (IDF esp_sntp through Arduino's configTime) for the Robin's clock when no phone sets it (core/ClockSync).
// poll() in the loop task only; nothing here blocks.
namespace bridge::sntp
{
void poll(bool staUp);  // loop task: starts SNTP once, the first time the station has an address
int64_t utcMs();        // any task (not under a spinlock): UTC in ms since 1970 once SNTP has synced this boot, else 0
}  // namespace bridge::sntp
