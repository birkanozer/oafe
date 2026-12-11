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
// Every RAW init (initRaw, full and binned): the block is the camera driver's DMA buffer for that init
// (esp_camera_oafe_dma_buffer, "heap reserve camera <bytes>"), never freed meanwhile; a block lost to a failed
// take-back is taken again first. None held (out to TLS, or no hole): logged, and the driver's own malloc either
// finds a block or the init fails ("lowmem"). reserveCameraBack() after esp_camera_deinit() (deinitRaw).
// Both reserveCamera() and reserveLive() first wait (kMemReserveTlsWaitMs at most; a RAW run's stop() ends it) for a
// loan to an HTTPS session that freed the block.
void reserveCamera(bool (*stop)() = nullptr);
void reserveCameraBack();
// A failed RAW init or buffer set (hw/Session capture): the caller has released the camera and its buffers; logs the
// heap, waits for short-lived blocks (a closed socket, a card job) and logs it again before the one retry.
void recover(const char *what);
void reserveLend(uint8_t who);
void reserveBack(uint8_t who);  // best effort: a failed take is logged and tried again at the next back
// A re-stack's card buffer (hw/Session stackRun: kMemStackDmaNeed): the reserve's block itself when no internal DMA
// block of that size is free besides it (never freed: reserveBack(Stack) once the stack is done); else nullptr, with the
// reserve claimed (core/MemBudget DmaReserve::claim) until the caller's reserveBack(Stack) right after its own malloc.
// First waits for a loan to an HTTPS session (as reserveLive) and takes a lost block again.
void *reserveIfShort(uint32_t block, uint8_t who);
// The live view setup (hw/Cam startCamera), before esp_camera_init: the block becomes the driver's DMA buffer when no
// block of kMemLiveDmaNeed is free besides it ("heap reserve camera <bytes> (live: ...)"), kept until that live view's
// deinit: reserveLiveBack() then (cam off, a failed init), or the next RAW init takes it over (reserveCamera).
// True when it has it. False: the live view claims the reserve over its init (nothing is taken into the hole the
// driver's own DMA buffer may need) and calls reserveLiveBack() right after esp_camera_init; an HTTPS session's
// reserveLend() meanwhile waits for that (kMemLiveInitWaitMs at most) instead of freeing the block under the init.
bool reserveLive();
void reserveLiveBack();
// The loop, every kMemReserveRetryMs: takes the block again when nobody has it out and the last back() failed (a closed
// connection's TCP state or another short-lived block sat in the hole then).
void reserveRetry();
uint32_t reserved();  // bytes held now: memory an HTTPS session gets back at its open (the catalog's checks count it)
}  // namespace bridge::mem
