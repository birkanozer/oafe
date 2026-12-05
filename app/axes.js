// Adjust page wire rules, no DOM (checked by tools/axes_check.html): the angle step lists (:XCI), their labels, the
// position from home (:GX# RA/DEC steps, :XGAA# AZ|ALT steps, over :XCA's steps per degree) and the commands a held pad
// button or a step move sends. Axis ids are the firmware's (docs/lx200-extensions.md): 0 RA, 1 DEC, 2 AZ, 3 Focus, 4 ALT.

export const RATE_CODES = ["RG", "RC", "RM", "RS"]; // the speed bar: Guide, Centre, Find, Max (the :XCM/:XCR rate 0..3)

// :XCI<id># -> {fitted, def, sizes} (arc-seconds; Focus micrometres), null for "" (a v0.19 Drive's "#") or junk.
export function parseXci(s) {
  const m = /^([01]),(\d)\|(\d+(?:,\d+)*)$/.exec(s || "");
  return m && { fitted: m[1] === "1", def: +m[2], sizes: m[3].split(",").map(Number) };
}

// A size as the LCD shows it: 5″ 30″ 2′ 10′ 1° 10°; Focus 0.1 mm.
export function sizeText(id, s) {
  if (id === 3) return s / 1000 + " mm";
  return s < 60 ? s + "″" : s < 3600 ? s / 60 + "′" : s / 3600 + "°";
}

// Degrees from home -> "+1.25°", "−12.5′", "+3″", "0″"; "-" when unknown.
export function offText(d) {
  if (d == null || !isFinite(d)) return "-";
  const a = Math.abs(d), sec = Math.round(a * 3600);
  if (sec === 0) return "0″";
  const sg = d < 0 ? "−" : "+";
  return sg + (a >= 1 ? a.toFixed(2) + "°" : a * 60 >= 1 ? (a * 60).toFixed(1) + "′" : sec + "″");
}

// :GX# "Idle,------,<ra>,<dec>,<trk>,..." -> {0: ra, 1: dec} steps; :XGAA# "<az>|<alt>" -> {2: az, 4: alt}.
export function parseGx(s) {
  const f = (s || "").split(",");
  return f.length > 3 && /^-?\d+$/.test(f[2]) && /^-?\d+$/.test(f[3]) ? { 0: +f[2], 1: +f[3] } : null;
}
export function parseAa(s) {
  const m = /^(-?\d+)\|(-?\d+)$/.exec(s || "");
  return m && { 2: +m[1], 4: +m[2] };
}
// RA + is east, as :Me# (the Drive's core::raCounterSign): the RA counter goes down for it at northern sites, so the RA
// position from home is the counter times this sign (lat: the site's latitude; unknown: north). The Drive counts a site
// as northern only above 0 (Mount configureHemisphere(latitude > 0)), so the equator is southern here too.
export const raCounterSign = (lat) => (lat != null && lat <= 0 ? 1 : -1);
// Steps -> degrees with :XCA's slew steps per degree (0: unknown).
export const stepsToDeg = (steps, spd) => (steps == null || !spd ? null : steps / spd);

// One step move by an angle: :XCM<id>,<±size>,<rate>#.
export const stepCmd = (id, size, sign, rate) => ":XCM" + id + "," + (sign < 0 ? "-" : "") + size + "," + rate + "#";

// A held pad button: {start: commands in order, stops: the STOP-class commands that end it, after: sent after the stops}.
// RA/DEC: today's jog at the bar's rate (RA + = east :Me#, DEC + = toward the pole :Mn#), back to the full rate after.
// AZ/ALT: the v0.20 hold run (:XCR / :XSQ). Focus (3): :F+# runs in, :F-# out (the firmware's), at the bar's rate, then
// the motor's full rate again (Go to and autofocus run at whatever rate was set last).
export function holdPlan(id, sign, rate) {
  if (id === 0 || id === 1) {
    const dir = id === 0 ? (sign > 0 ? "e" : "w") : sign > 0 ? "n" : "s";
    return { start: [":" + RATE_CODES[rate] + "#", ":M" + dir + "#"], stops: [":Q" + dir + "#"], after: [":RS#"] };
  }
  if (id === 2 || id === 4) return { start: [":XCR" + id + (sign > 0 ? "+" : "-") + rate + "#"], stops: [":XSQ" + id + "#"], after: [] };
  return { start: [":F" + (rate + 1) + "#", sign > 0 ? ":F-#" : ":F+#"], stops: [":FQ#"], after: [":F4#"] };
}

// The Hold pad, row by row: ALT + | DEC + | AZ + / RA − | centre | RA + / ALT − | DEC − | AZ − ([axis, sign]; null: centre).
export const PAD = [[4, 1], [1, 1], [2, 1], [0, -1], null, [0, 1], [4, -1], [1, -1], [2, -1]];
