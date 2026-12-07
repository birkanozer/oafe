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
// the build steps aside for a session, stack or solve and gives its PSRAM back. `reserveLendable`: the caller lends the
// RAW DMA reserve when it finds no block of its own (reserveIfShort), so the parked reserve counts as free.
const char *refusal(const char *what, const MemNeed &need, bool reserveLendable = false);

// The RAW DMA reserve (core/MemBudget DmaReserve) under one mutex: the camera task (RAW runs, the live view setup) and
// the HTTPS tasks (oafe_gh, oafe_cat, oafe_rfw through net/Update open()) use it. Each take, lend and failed take is a
// `heap reserve ...` line.
void reserveBegin();  // setup(), before WiFi: the block, while the heap is still in one piece
void reserveLend(uint8_t who);
void reserveBack(uint8_t who);  // best effort: a failed take is logged and tried again at the next back
// A camera init or buffer that needs one internal DMA block of `block` (hw/Cam startCamera: kMemLiveDmaNeed, hw/Session
// stackRun: kMemStackDmaNeed): lends the reserve when none is free besides it, then reserveBack(`who`) once the block is
// freed (or the init done). True when lent.
bool reserveIfShort(uint32_t block, uint8_t who);
// The loop, every kMemReserveRetryMs: takes the block again when nobody has it out and the last back() failed (a closed
// connection's TCP state or another short-lived block sat in the hole then).
void reserveRetry();
uint32_t reserved();  // bytes held now: memory an HTTPS session gets back at its open (the catalog's checks count it)
}  // namespace bridge::mem
