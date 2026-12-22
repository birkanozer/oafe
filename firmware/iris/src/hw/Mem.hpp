#pragma once

#include <esp_heap_caps.h>

#include <cstddef>

#include "core/MemBudget.hpp"

// The board side of core/MemBudget: heap_caps as BufSet's allocator, the heap numbers now, the heap line for the logs.
namespace iris::mem
{
// A zeroed array for the whole uptime, in PSRAM: `char (&buf)[N] = mem::psramArray<char, N>();` at namespace scope (made
// by the static constructors, before any big PSRAM block exists). For buffers of ordinary tasks: never read or written
// while the flash cache is off, never handed to a DMA as they are (the SD driver and esp_flash bounce them). Not
// EXT_RAM_BSS_ATTR: its sdkconfig option turns CONFIG_SPIRAM_IGNORE_NOTFOUND off, and with it the WiFi TX buffers become
// static ones (~26 KB internal).
template <class T, size_t N> T (&psramArray())[N]
{
    return *static_cast<T(*)[N]>(heap_caps_calloc_prefer(N, sizeof(T), 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT,
                                                         MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
}

const MemPort &port();  // heap_caps_malloc/calloc by MemKind, heap_caps_free
HeapView view();
// blog line "heap <where>: <memText>"; also into `line` (cap >= 160) when given, ending in '\n' (for session.txt).
void log(const char *where, char *line = nullptr, size_t cap = 0);
// memRefusal against the heap now; a refusal is logged with `what`. While a catalog build runs, PSRAM is not checked:
// the build steps aside for a session, stack or solve and gives its PSRAM back. `reserveToo`: the caller takes the RAW
// DMA reserve when it finds no block of its own (reserveIfShort), so the idle reserve counts as free.
const char *refusal(const char *what, const MemNeed &need, bool reserveToo = false);

// The RAW DMA reserve (core/MemBudget DmaReserve) under one mutex (the camera and stack tasks use it). Never freed: an
// outbound HTTPS session fits beside it (net/TlsMem; the live view holds its frames meanwhile, hw/Cam streamFrame).
void reserveBegin();  // setup(), before WiFi: the block, while the heap is still in one piece
// Every RAW init (initRaw, full and binned) and every live view init: the block is the camera driver's DMA buffer
// (esp_camera_oac_dma_buffer, "heap reserve camera <bytes>"). None (a re-stack's card buffer has it, or boot found
// none): logged, and the driver's own malloc either finds a block or the init fails ("lowmem"). reserveCameraBack()
// after esp_camera_deinit() or a failed init (an init right after another setup's deinit just keeps it).
void reserveCamera();
void reserveCameraBack();
// A re-stack's card buffer (hw/Session stackRun: kMemStackDmaNeed): the reserve's block when no internal DMA block of
// that size is free besides it, until reserveStackBack(); else nullptr (the caller allocates its own).
void *reserveIfShort(uint32_t block);
void reserveStackBack();
// A failed RAW init or buffer set (hw/Session capture): the caller has released the camera and its buffers; logs the
// heap, waits for short-lived blocks (a closed socket, a card job) and logs it again before the one retry.
void recover(const char *what);
}  // namespace iris::mem
