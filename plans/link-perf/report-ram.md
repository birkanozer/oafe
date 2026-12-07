# Report R (RAW DMA reserve) — saved by the main loop from the agent's message
- Fragmenter (fits log): on-demand `oafe_gh` 12 KB internal stack + something outliving the TLS session (likely
  crypto handles set up on first use) splits the 31.7 KB block (18.4 KB at `tls open`, 17.4 KB after).
- kTlsPsramFrom stays 256.
- DmaReserve in core/MemBudget (owners Raw/Tls/Live), hw/Mem reserveBegin/Lend/Back/ForLive/reserved() under a mutex,
  `heap reserve ...` log lines; taken in main.cpp right after tlsmem::begin(); lent in initRaw(), back in deinitRaw()
  (4 RAW deinits); lent in net/Update openOnce, back in ~Req; Cam startCamera takes it only with no >=17 KB DMA block;
  Catalog kTlsMinInternal checks add mem::reserved(). 8 ReserveTest cases. CLAUDE.md rule added.
- Size 31744 (30720 + 1 KB), fallback 30720 (prebuilt cam_config: heap_caps_malloc(dma_buffer_size, MALLOC_CAP_DMA)).
- Stacks to PSRAM: `stack`, `af` (16 KB internal freed). Net steady internal ~ -15.4 KB.
- Native: 785 cases, 784 ok, 1 skipped.
- Bench: reserve lines; TLS alloc fails 0; full session (20448 B card DMA buffer outside the reserve); stack after a
  session + autofocus sweep (PSRAM stacks, cache-disabled panic risk); restack lowmem risk.
