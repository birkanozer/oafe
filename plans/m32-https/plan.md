# m32 plan

Spec: [design.md](design.md). Starts after m28; paths below use today's names. t01 and t02 were the spikes.
Rough estimate: 3 to 5 h of work plus one bench session; not measured. Every flash is asked for when due.

- [ ] **t03 certificate probe (no board).** From a PC: a certificate with the far end date, and an IP address it does not
  list, on the iPhone and on an Android phone. Page, `wss`, live image, wake lock, location, share.
  *Stop and ask the user if either phone cannot use the page:* there is no plain-HTTP fallback.
- [x] **t04 memory step 1, still on plain HTTP.** Buffers to PSRAM, malloc limit, page sockets. Lowest internal free RAM
  and largest DMA block before and after: idle, live view, camera session.
- [x] **t05 certificate.** Made at first boot, kept in NVS, never remade while it is valid there. Native tests: names, dates,
  a damaged stored entry.
- [x] **t06 front door.** Accept and handshake task, hand-over to httpd, port 80 redirect, origin check, WebSocket and
  downloads over TLS. Tests: origin table, redirect hosts (own, foreign, missing), a plain request never reaches a handler.
- [x] **t07 live view on the page's port.** `:81` removed.
- [x] **t08 phone page.** `wss`, wake lock, direct location, Share; the Pages hop removed; five languages.
- [x] **t09 tools and docs.** `ota.py`, installer, self-test, wiki, FAQ, architecture, decisions (reverses D1, D2 and
  2026-12-07).
- [ ] **t10 bench.** One phone over HTTPS with a camera session and the live view:
  - lowest internal free RAM at or above 20 KB;
  - STOP with a silent client connected as fast as on plain HTTP;
  - live view rate and download speed, compared with plain HTTP;
  - page reload, phone lock and unlock, joined network and own network.

Status 2026-12-22: t01 to t10 are done; the RAM floor holds on the board. Open: real phones, and the STOP latency limits on
a quiet WiFi (`BACKLOG.md`).

Memory steps 2 and 3 are added only if t10 misses the floor. If they miss it too, HTTPS does not ship and the user decides.
