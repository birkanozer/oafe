#pragma once

#include <esp_http_server.h>

#include "core/Bench.hpp"

// The sky test (m21, plans/m21-sky-benchmark/design.md "Run"): a held batch of test sessions at the field NPS1, run by
// the Link alone from the first exposure (the phone did the GoTo and the Centre). It never moves the mount. The batch
// task (PSRAM stack, as hw/Darks' run) checks the masters on the card (session::masterFor, the session's own pick; any
// missing: "failed" with "nodark" and the pairs, before any exposure), then starts one session per pair
// (session::start with chain = true between session::holdBegin and holdEnd, target BENCH-NPS1, `bench`, its `loc`,
// guiding and dither off) and appends each run's `bench:` end line (end=ok|tracking|cancel|error|retried). Tracking lost
// (core/Bench benchTrackingLost: the loop's last :XU# poll after the start shows the mount not tracking, or a client move
// or STOP since) ends the batch: a run still exposing is stopped through the session's own stop with its frames stacked,
// no further pair starts. A short test whose stack ends SKYERR fewstars is shot once more at once (try 2); its first
// run's line then says end=retried. Cancel is the session's {"stop":true}.
// - POST /api/cam/bench (core/Bench benchPostVerdict; controlling phone only, 512 B body):
//   {"test":"short"|"long","loc":"off"|"fuzzy"|"lat"|"exact"[,"time","tz"]} -> 202 {"ok":true} | 409 {"error":"busy"}
//   (a batch, a dark run, a session, a stack or a solve) | 409 {"error":"notpointed"} (core/Bench benchPointed on
//   solve::lastFix, the last :XU# poll shows the mount tracking, and the Drive's target is the one at the fix:
//   benchTargetMoved) | 503 nocam | nocard | layout | lowmem | 400 invalid;
//   {"result":{"night","id","meas":{...}}} -> 202 {"ok":true,"queued":true}: the body checked here, the line "bench
//   result: ..." (core/Bench benchResultLine) appended to that run's text later by a short task of its own through one
//   sd::job (the httpd task never waits on the card: a STOP never queues behind it); a run that is not there, has no
//   `bench:` line, or says end=run or end=retried gets nothing (logged); the page reads GET /api/images?group=bench
//   again. 409 {"error":"busy"} with four results waiting, 503 card errors | lowmem, 400 invalid.
// - GET /api/cam/bench -> core/Bench benchStatusJson (the batch now, or the last one).
namespace bridge::bench
{
bool running();  // any task: a batch is checking or shooting
esp_err_t getBench(httpd_req_t *req);
esp_err_t postBench(httpd_req_t *req);
}  // namespace bridge::bench
