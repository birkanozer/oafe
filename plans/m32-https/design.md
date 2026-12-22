# m32: the phone page over HTTPS

Status: design complete, waiting for the user's review. H1 to H6 are the user's rulings; the rest are defaults.
Starts after m28.
Names are the ones after m28 (Iris = today's Link).

## Rulings (user, 2026-12-22)

- **H1** Everything moves to HTTPS: page, `/ws`, live view, downloads, uploads. There is no optional mode and no
  plain-HTTP copy of the app; port 80 only redirects. Reverses D1 (2026-11-29) and the 2026-12-07 "no HTTPS" decision.
- **H2** One phone is the target. The measured speed is acceptable.
- **H3** Internal RAM use is cut first (steps below), with a floor of 20 KB. HTTPS does not ship if the floor is missed.

Unchanged: Stellarium (TCP :4030) and the USB console stay plain.

## What the spikes showed

See BACKLOG m32 t01 and t02. In short: iPhone Safari and Brave work after one warning; software AES is needed (hardware
AES finds no DMA RAM with the camera on); internal RAM fell to 32 bytes free with one phone; a client that connects and
stays silent blocks every request, STOP included, for about 4 s.
Not measured: live view rate, RAM during a camera session, Android.

## Memory plan

Inventory of the spike build (v0.22.0 base, ELF and sdkconfig, 2026-12-22):

- Static internal data: `.dram0.bss` 107 624 + `.dram0.data` 43 296 bytes, about 150 KB.
- Task stacks in internal RAM: cam 8 KB, sd 10 KB, solve 12 KB, guide 6 KB, focus 4 KB, httpd 10 KB, about 50 KB.
- `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=4096`: a plain malloc up to 4 KB comes from internal RAM first.
- `net/TlsMem` sends only mbedTLS blocks of 256 bytes and more to PSRAM.
- `CONFIG_BT_ENABLED=y`, never used.

| Step | Change | Expected gain | Condition |
|---|---|---|---|
| 1a | Large fixed buffers to PSRAM: log ring 5 944; three FITS headers 5 760 each (`session` x2, `sdcheck`); optics reply 4 096; update buffer 4 096; `files` and `darks` headers 2 880 each | about 36 KB (37 176 bytes) | none may be used while the flash cache is off, or handed to a DMA that needs internal RAM |
| 1b | Lower the malloc limit; server TLS blocks of every size to PSRAM | to measure | drivers that need internal RAM ask for it by capability: check the camera, SD and WiFi paths |
| 1c | Fewer page sockets, sized for one phone | per session, to measure | the page still loads, and STOP always has a socket |
| 2 | `solve` (12 KB) and `sd` (10 KB) stacks to PSRAM | up to 22 KB | neither task writes flash or NVS (a PSRAM stack is unusable then); solve time measured before and after |
| 3 | Bluetooth out of the build; some FreeRTOS code to flash | to measure | only if 1 and 2 miss the floor: it can change timing |

**Acceptance:** the lowest internal free RAM since boot stays at or above **20 KB** with a camera session, the live view
and one phone over HTTPS at the same time. 20 KB is a chosen margin, not a measured need. The largest free DMA block is
logged with it, because a fragmented heap can fail with free RAM left.

**Order:** step 1 on the plain-HTTP firmware first, measured before and after; then HTTPS; then the acceptance run. Step 2
or 3 only as needed. Android is tried before the HTTPS code is written, since no plain-HTTP fallback remains.

## Certificate

- **H4** (user, 2026-12-22) One fixed, self-signed certificate per device: ECDSA P-256, key and certificate made at first
  boot and kept in NVS. The key never leaves the device. Names: `oac.local` and the own network's fixed address.
- It is never remade when the IP address changes or the firmware is updated; only an erased NVS makes a new one (one
  more warning). The page, the LCD and the wiki show `https://oac.local` as the address.
- Dates are fixed in the firmware (the clock may be unset at first boot), with a far end date.
- Not chosen: remaking it per IP address (a new warning each time), a certificate installed on the phone (may come later
  as an option).
- To try from a PC before coding, on iPhone and Android: the long lifetime, and opening an IP address the certificate does
  not list. The spike certificate ran one year and listed the address.

## Connections

- **H5** (user, 2026-12-22) A small front-door task owns ports 443 and 80. It accepts, runs the TLS handshake with a short
  limit, and gives only a ready connection to httpd. Today the handshake runs in the httpd task: a silent client holds
  every request for about 4 s, a normal handshake for about 0.5 s. A stalled client now delays only new connections.
  - httpd has no public call to take over a socket. The hand-over queues work into the httpd task and calls the internal
    `httpd_sess_new`; the component version is pinned, and an ESP-IDF upgrade must recheck this. httpd's own listener
    must not serve the app: its open hook refuses every socket the front door did not hand over.
  - The task's stack counts against the 20 KB floor.
- **Port 80** answers every request with a temporary redirect (302) to `https://` and the same host, if that host is the
  device's own (`oac.local`, own network or joined address), else to its own address. It serves nothing else.
- No `Strict-Transport-Security` header, ever: with it browsers no longer let the user pass a certificate warning.
- **H6** (user, 2026-12-22) The live view moves from `:81` to the page's port and origin. Its own task still sends the
  frames, so it never holds httpd. It takes one place in the page's socket pool; the pool size of step 1c counts it.
  The separate server, its host check and `streamPort` go away.
- TLS 1.2, software AES, session tickets on (a resumed handshake took about 45 ms, a full one about 0.46 s).
- Code that uses the raw socket and so bypasses TLS (`shutdown(fd)`, direct sends) moves to the session's own calls.
- **Origin check:** the same strict host list, scheme `https://`, default port only. `http://` origins are refused. The rule
  for tools without `Origin` does not change.

## Phone page

- `wss://` and same-origin image and download addresses.
- Screen wake lock during long jobs, released at their end and asked again when the page becomes visible.
- Location read directly by the page. The Pages hop (`pages/loc.html`, the `loc` message) is removed; typing the site stays.
- Images: Share, which offers Photos on the iPhone; Download stays where file sharing is missing.
- The address shown everywhere is `https://oac.local`, with `https://192.168.4.1` as the second one (some Android phones do
  not resolve `.local`). A short wiki text explains the warning before the user meets it.

## Tools

- `tools/ota.py`, the installer's texts, the self-test and the bench scripts move to HTTPS. A tool accepts the
  self-signed certificate without checking it; firmware images stay protected by their release signature.

## Not in this milestone

A certificate installed on the phone, an installable app (PWA), HTTPS for Stellarium.
