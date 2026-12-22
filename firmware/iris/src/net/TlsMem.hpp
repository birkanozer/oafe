#pragma once

#include <cstddef>
#include <cstdint>

// Where outbound HTTPS takes its memory (firmware/iris/CLAUDE.md "Internal RAM and TLS"). The prebuilt core's mbedTLS
// is built with CONFIG_MBEDTLS_INTERNAL_MEM_ALLOC: every TLS buffer from internal RAM, ~40 KB per session with two
// ~17 KB blocks, which a running Iris (camera DMA, task stacks, WiFi, lwIP, httpd) could not give (field report
// 2026-12-01: mbedtls_ssl_setup -0x7F00). begin() replaces that allocator through mbedtls_platform_set_calloc_free:
// every block from an own piece of PSRAM (cfg::kTlsArena), then other PSRAM, internal RAM as the last fallback. It covers every mbedTLS user (esp_http_client sessions, the WiFi supplicant, SHA-512 of the signature
// check).
namespace iris::tlsmem
{
void begin();      // setup(), before wifi::begin()
void openSmall();  // the end of setup(): PSRAM's own heap for small objects (cfg::kPsramSmall)

// mbedTLS allocations that found no memory anywhere since boot, in any task (the console's `status`, the logs).
uint32_t fails();
// The same, made by the calling task only (core/TlsFails): a session that fails while its own task's count grew failed
// for memory. mbedTLS runs in the task that opened the esp_http_client session (blocking calls), so the handshake's
// allocations are counted there.
uint32_t taskFails();

struct Heap
{
    uint32_t free;      // internal RAM (MALLOC_CAP_INTERNAL) free now
    uint32_t largest;   // its largest free block
    uint32_t dma;       // the largest DMA-capable internal block (the RTC heap is internal but not DMA: the card's bounce, lwIP)
    uint32_t minEver;   // its lowest free since boot
    uint32_t psFree;    // PSRAM free now
    uint32_t psLargest; // its largest free block
};
Heap heap();

// The lowest internal free heap seen right after an mbedTLS allocation since lowReset() (net/Update's open() resets it
// per session, one outbound session at a time): the handshake's real margin.
void lowReset();
uint32_t low();

// "internal free 123456 largest 45056 min 98304, PSRAM free 6123456 largest 4194304, TLS arena low
// 204800, alloc fails 0" (cap >= 192). The arena's low is its least free since boot.
void describe(char *out, size_t cap);
// blog line "heap <where>: " + describe().
void log(const char *where);
}  // namespace iris::tlsmem
