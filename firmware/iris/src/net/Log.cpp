#include "net/Log.hpp"

#include <Arduino.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "core/Console.hpp"
#include "hw/Mem.hpp"

namespace iris::blog
{
namespace
{
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
console::LogRing &ring = mem::psramArray<console::LogRing, 1>()[0];  // ~6 KB; all zero is its empty state
volatile bool muted = false;
}  // namespace

void printf(const char *fmt, ...)
{
    char b[256];
    va_list ap;
    va_start(ap, fmt);
    const int n = vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (n <= 0)
        return;
    const size_t len = static_cast<size_t>(n) < sizeof b ? static_cast<size_t>(n) : sizeof b - 1;
    if (!muted)
        Serial.write(reinterpret_cast<const uint8_t *>(b), len);
    portENTER_CRITICAL(&lock);
    ring.add(b, len);
    portEXIT_CRITICAL(&lock);
}

void mute(bool on) { muted = on; }

size_t count()
{
    portENTER_CRITICAL(&lock);
    const size_t n = ring.count();
    portEXIT_CRITICAL(&lock);
    return n;
}

bool line(size_t i, char *out, size_t cap)
{
    if (cap == 0)
        return false;
    portENTER_CRITICAL(&lock);
    const bool ok = i < ring.count();
    std::snprintf(out, cap, "%s", ok ? ring.at(i) : "");
    portEXIT_CRITICAL(&lock);
    return ok;
}
}  // namespace iris::blog
