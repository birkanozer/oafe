#pragma once

#include <cstddef>

#include "core/MemBudget.hpp"

// The board side of core/MemBudget: heap_caps as BufSet's allocator, the heap numbers now, the heap line for the logs.
namespace bridge::mem
{
const MemPort &port();  // heap_caps_malloc/calloc by MemKind, heap_caps_free
HeapView view();
// blog line "heap <where>: <memText>"; also into `line` (cap >= 160) when given, ending in '\n' (for session.txt).
void log(const char *where, char *line = nullptr, size_t cap = 0);
// memRefusal against the heap now; a refusal is logged with `what`. While a catalog build runs, PSRAM is not checked:
// the build steps aside for a session, stack or solve and gives its PSRAM back.
const char *refusal(const char *what, const MemNeed &need);
}  // namespace bridge::mem
