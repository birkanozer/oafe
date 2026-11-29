# Bridge + web UI: findings before the design (2026-11-28)

Working notes for the brainstorm. Not the design yet; `design.md` follows once the open decisions are settled.

## 1. Polar altitude from GPS and elevation

- The firmware stores latitude and longitude only (OAT `EEPROMStore` addr 12-15, set by `:St`/`:Sg` or the LCD
  Setup screen). Nothing in `firmware/src` mentions elevation or refraction. No LX200 command carries elevation
  (Meade has none; OAT added none).
- Polar-axis altitude = |latitude| geometrically. The firmware can compute and show it with no new input.
- Refraction lifts the apparent pole by about 1.0' at 45 deg latitude (Bennett: R ~ 1.02' / tan(h + 10.3/(h+5.11))),
  ~1.2' at 40 deg, ~2' at 25 deg. Elevation only scales it through pressure: ~12 % less per 1000 m, i.e. about
  0.1' (6 arcsec) per 1000 m. Honest answer: elevation does not matter for polar alignment at OAE precision; the
  refraction term itself (~1') is below what a 28BYJ-48 ALT plus manual star alignment resolves in practice.
- The firmware cannot drive ALT to that angle: ALT has no absolute zero. `setAZALTHome()` just declares the current
  position 0 (stored in EEPROM); there is no ALT switch or inclinometer (MPU-6050 auto-levelling is a backlog idea).
- The LCD settings table (`UiSettings`) is five int8 preference rows (language, min alt, beep, supply, Own WiFi).
  Latitude/longitude live on the Setup screen, not in that table. Polar altitude is derived, not a setting.
- There is **no `:XC` command** yet (only `:XN`, `:XS/:XG` upstream extras, `:XF`). "Settings page generated from
  the firmware table" needs a firmware slice that adds a table dump/get/set over LX200 first.

## 2. Location and time over LX200

- Existing setters: `:SC` date, `:SL` local time, `:SG` UTC offset, `:StsDD*MM#` latitude (signed, minutes),
  `:Sg[s]DDD*MM#` longitude (west-positive on the wire, the parser maps it to east-positive). Minute resolution
  (~1.8 km) is plenty.
- LCD rule: after a Sync, a date, time, UTC offset or longitude change asks "Clears Sync. Sure?". The app must not
  silently push time/site on every connect: read the board's values first and push only when unset or off by more
  than a threshold, asking when the mount is synced or tracking.
- Browser Geolocation `coords.altitude` is often null (Firefox, some Android) and is ellipsoid height on some
  platforms. Use it for display and the phone's own refraction math only.

## 3. Hosting: GitHub Pages page talking to the bridge

> Outcome (brainstorm, 2026-11-28): the user wants zero preparation (no PC, no CA install), so certificates are
> dropped. The bridge serves the app over plain HTTP and GPS comes through a GitHub Pages hop (design.md D1, D2).
> The conclusion below ("a trusted certificate is required") holds only for an HTTPS-served app and no longer drives
> the design.

- GitHub Pages' certificate covers only `*.github.io` (or a custom domain on Pages). It does nothing for the
  bridge's WSS endpoint. Private keys never go in a public repo.
- Chrome: Local Network Access (LNA) asks the user once ("wants to connect to devices on your local network") when a
  public page opens a connection to a private IP; WebSockets included (secondary sources say Chrome 147, 2026; not
  confirmed from a Chrome release note). Chrome also exempts `ws://<private-ip>` from mixed-content blocking behind
  that prompt.
- Firefox: LNA prompt rolling out from Firefox 151, but `ws://` / `http://` to a private address from an HTTPS page is
  still blocked as mixed content (open bug 2081728). So Firefox needs `wss://` with a trusted certificate.
- Safari/iOS: blocks `ws://` from HTTPS pages (mixed content); no LNA prompt. `wss://` to a LAN IP works only with a
  certificate the phone trusts (installed profile + "full trust" for the CA). No primary source found that settles
  it for iOS 26; verify in the bridge spike.
- Hardest case: iPhone on the bridge's own access point, no internet. No public DNS, no renewals, Safari mixed
  content, and the very first app load needs either the bridge or a cached PWA.
- Consequence: every option that keeps Safari and Firefox needs `wss://` with a phone-trusted certificate. Only a
  publicly trusted certificate (own domain) removes the project CA install; GitHub Pages alone does not.
- Origin note: if the bridge serves the app, the origin is its address. Hotspot (`172.20.10.x` on iPhone, random on
  Android) and own AP (`192.168.4.1`) are different origins with separate storage and installs, unless `oae.local`
  works everywhere (iOS yes; Android Chrome `.local` is a known risk). Pages gives one fixed origin.

## 4. Camera and stacking

- The camera spike in BACKLOG (max exposure on OV5640 via esp32-camera, RAW noise, WiFi throughput over TLS) has not
  run. Stacking design stays provisional until it has.
- OAE is an equatorial mount: field rotation is nil while tracking, so alignment can be translation-only.
- PSRAM 8 MB: a uint16 RGB accumulator fits up to ~800x600; mono uint16 fits ~1280x960. Full 5 MP stacking does not
  fit on the ESP32; full RAWs go to SD and to Siril later (BACKLOG).
- Phone stacking stops when the phone locks (PWAs are suspended); ESP32 stacking keeps going.

## Sources

- Chrome LNA guide: https://developer.chrome.com/docs/modern-web-guidance/guides/security/local-network-access
- Chrome LNA for WebSockets (intent to ship): https://groups.google.com/a/chromium.org/g/Blink-dev/c/O6GMKt44Ups
- Firefox LNA: https://support.mozilla.org/en-US/kb/control-personal-device-local-network-permissions-firefox
- Firefox mixed-content bug: https://bugzilla.mozilla.org/show_bug.cgi?id=2081728
- Safari ws:// from HTTPS blocked: https://discussions.apple.com/thread/254087609 ; https://bugs.webkit.org/show_bug.cgi?id=279249
