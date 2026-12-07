# link-perf ledger

- 2026-12-07 03:10 branch feature/link-perf off dev (47265d8). Design: design.md. Bench notes: scratchpad progress.md.
- Ruling: user asleep and pre-approved "fix, flash, commit to branch, no push/tag/release" -> no design review wait.
- Ruling (advisor): camera idle-off (B) dropped: live view costs ~18 KB internal, not 50; the lowmem happened with
  the camera already deinitialised; latency camera-off ~= camera-on over 60 pings. RAW reserve moved into this round.
- Dispatched: R (opus/high, brief-ram.md) RAW reserve + TLS leftovers + af/stack stacks to PSRAM;
  N (sonnet/high, brief-net.md) page fetch limiter + send timeouts.
- Batch of preset stacks runs on the official beta.3 meanwhile (no flashing until BATCH_DONE).
- N done (report in chat; subagent could not write report file): ui.js FIFO 2 + urgent lane (stop/cancel body,
  ?run=/?centre=), http::SendTimeout RAII: Files run() 10 s, Frame txRun 10 s, getStatic 4 s. unittest 135 OK,
  check_app_text OK. Not compiled yet. Main-loop read of diff: OK. Review pending (combined with R).
- Review (sonnet): no critical bug. Findings: re-stack lowmem risk vs parked reserve; getStatic holds httpd task for a
  slow page; SO_SNDTIMEO restore after trigger_close; STOP POST queued behind lease GETs; Tls owner a bit (no overlap
  today, Planes off: ruled acceptable, noted). F1 (sonnet/high, brief-fix1.md) dispatched for fixes 1-4.
