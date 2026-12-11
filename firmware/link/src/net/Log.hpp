#pragma once

#include <cstddef>

// The bridge's log lines: printed on the USB serial port as always, and kept in a small ring (core/Console LogRing)
// for the USB console's `log [n]`. Any task.
namespace bridge::blog
{
void printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
// Bench builds that send data on the port (OAFE_CARDDUMP's get): lines go to the ring only while muted.
void mute(bool on);
// Line i of the last count() lines (0 = oldest) copied into out; false outside.
size_t count();
bool line(size_t i, char *out, size_t cap);
}  // namespace bridge::blog
