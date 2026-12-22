// The image database's contribution (m26): the export of a stack FITS, its JPEG and a manifest without the site, and the
// checker. Pure: the compare page runs it before the download, the image repo's CI runs the same file in node on files
// it does not trust. No exact latitude, longitude, altitude or time of day survives an export: a FITS card is written
// new from its parsed value and only when RULES lists it, a JPEG keeps only what decodes the picture.
// The export is canonical (an exported file exports to itself), so the checker runs it again and wants the same bytes:
// a comment, CONTINUE, a second card of a key, text after END or data after the image fails without a rule of its own.
// The checker cannot find what somebody hides on purpose (in the pixels, a JPEG table, words): the maintainer looks too.
import { card, header } from "./fits.js";
import { HIDDEN_KEYS, SITE_KEYS } from "./labels.js";

export const CLA_VERSION = "1";
export const MIN_IRIS = "0.24.0-beta.4"; // the first release with every required card (t00); the release step sets it
export const RAW = "https://raw.githubusercontent.com/birkanozer/openastrocam-images/";
export const MAX = { fits: 6e6, jpg: 4e6, json: 4096 }; // bytes
const FORMAT = "oac-contrib 1", LICENCE = "CC BY-NC 4.0";
const BLOCK = 2880, SEGMENTS = 200, ERRORS = 50;

const fail = (code) => { throw Object.assign(new Error(code), { code }); };
const bytesOf = (b) => (b instanceof Uint8Array ? b : new Uint8Array(b instanceof ArrayBuffer ? b : 0));
const padded = (n) => Math.ceil(n / BLOCK) * BLOCK;
function same(a, b) { // 5 MB: a loop, not every()
  let i = a.length === b.length ? 0 : -1;
  while (i >= 0 && i < a.length && a[i] === b[i]) i++;
  return i === a.length;
}
const plain = (v) => v !== null && typeof v === "object" && !Array.isArray(v);

// ---- text that gives the site or the time away ----
// shortcut: patterns, not understanding: a town's name or "half past nine" passes; the maintainer reads every note.
const KEYS = ["site", new RegExp([...HIDDEN_KEYS, "GPS"].join("|") + `|(?:^|[^A-Za-z])(?:${[...SITE_KEYS].join("|")})(?![A-Za-z])`, "i")];
const LEAKS = [
  KEYS,
  ["site", /\d\.\d{3}|\d,\d{4}/], // 41.008; 1,200 is a count
  ["site", /\d[.,]\d+\s?°?\s?[A-Z]?(?:\s*[,;/]\s*|\s+)(?:[A-Z]\s?)?[-+]?\d{1,3}[.,]\d+(?!\d*\s*mm)/], // 41.0, 28.9; not 2.5 - 3.5
  // N41, 41 N, 41° N, 41 deg N, 41 north, 41.0E28.9: a number, its sign or unit or none, a hemisphere; or the letter first
  ["site", /(?:^|[^A-Za-z])(?:[NSEW]|[Nn]orth|[Ss]outh|[Ee]ast|[Ww]est)[\s:=]*[-+]?\d/],
  ["site", /\d\s*(?:['"’”′]{1,2}|[°\u030Aodm]|min|sec|deg(?:rees?|\.)?|derece|grad)?\s*(?:[NSEW]|[Nn]orth|[Ss]outh|[Ee]ast|[Ww]est)(?![A-Za-z])/],
  ["site", /\d\s*(?:['’′"”]{1,2}|[°\u030A]|deg(?:rees?|\.)?)\s*[nsew](?![a-z])|\d\s?[ns]\W+\d{1,3}\s?[ew](?![a-z])|(?:^|[^a-z])[ns]\s?\d+\W+[ew]\s?\d/i],
  ["site", /(?:^|[^a-z])[nsew]\s?\d+[.,]\d|\d[.,]\d+\s?[new](?![a-z])/i], // n41.0; 2.5 s is an exposure
  ["site", /\d\s*(?:[°\u030A]|deg|grad|derece)(?!\w*\s*[CF]\b)|\d[.,]\d+\s*[do](?![a-z])|\d\s*(?:°|deg\w*|d)\s*\d/i], // 41.3°, 41 deg 18; not 10.5 °C
  ["site", /(?:^|[^a-z])(?:lat|latitude?|lon|long|longitude?|lng|enlem|boylam|breite|länge|alt|altitude|elevation)\W{0,6}\d/i],
  ["time", /\d\s*:\s*\d\d|\d\s*[ap]\.?m\b|\dh\d\d|(?:^|\D)(?:[01]\d|2[0-4])\s*h(?![a-z])|\d\s*(?:z|o'?clock)\b|\bsaat\s*\d/i],
  ["time", /\d\s*(?:utc?|gmt|uhr|local)\b|\b(?:utc|gmt)\s*[-+]?\d|\dT\d\d|\d{8}[ -]?\d{4}/i],
  ["time", /(?:^|\D)(?:[01]?\d|2[0-3])\s[0-5]\d\s[0-5]\d(?!\d)/], // 21 30 00
];
// A bare 2130 or 213000 is a time, not 1200 mm, 102/1300, EOS 2000D or 2026-12-22. Only this pattern skips a catalogue
// number (NGC 2130), and not one that a time or place unit follows. "HR 2130" alone passes: it is a real star's number too.
const CLOCK = /(?:^|[^\w/.,-])(?:[01]\d|2[0-3])[0-5]\d(?:[0-5]\d)?(?:h\b|(?!\w|-\d\d-\d\d|\s*(?:[mcnuμ]?m|m?s|sec|px|x|adu|frames?|subs?|images?)\b))/i;
const NOT_UNIT = String.raw`(?!\d|[.,:]\d|\s*(?:[°\u030A]|deg|[NSEWnsew](?![A-Za-z])|[AaPp]\.?[Mm]\b|[Hh]\b|[Zz]\b|[Uu][Tt][Cc]?\b|UHR\b|[Uu]hr\b|GMT\b|gmt\b|[Ll]ocal\b))`;
const CATALOGUE = [new RegExp(String.raw`\b(?:NGC|UGC|PGC|LBN|LDN|SAO|HIP|TYC|Abell|Barnard|Caldwell|Messier|Melotte|Collinder)[ -]?\d{4,}` + NOT_UNIT, "gi"),
  new RegExp(String.raw`\b(?:HR|HD|IC|PK|Cr|Mel|Arp|Gum|RCW|vdB)[ -]?\d{4,}` + NOT_UNIT, "g")]; // short ones as astronomers write them
// A target has only letters, digits and "-" (Iris's file names turn 41.0082 into 41-0082), and W5 or N44 can be one.
const NAME_LEAKS = [
  KEYS,
  ["site", /(?:^|[^A-Za-z\d])[NSEW]?\d{1,3}-(?:\d{4}|\d+-+\d{1,3}-\d)|(?:^|[^A-Za-z])(?:LAT|LONG?|LNG)-?\d/i],
  ["site", /(?:^|-)\d{1,3}(?:-\d+)?-?[NSEW](?![A-Za-z])|(?:^|[^A-Za-z])[NS]-?\d{1,3}(?:-\d+)?-?[EW]-?\d|\d[NS]-?\d{1,3}(?:-\d+)?[EW](?![A-Za-z])/i], // 41N; not M31N
  ["time", /\d{8}[T-]?\d{4}|\dT\d\d-?\d\d|\dh\d\d/i],
  // 9pm, 21UTC, 21h, 2130Z; not the supernovae SN2004am or SN2011h
  ["time", /(?:^|\D)(?:0?\d|1[0-2])(?:[0-5]\d)?-?[ap]m(?![a-z])|(?:^|\D)(?:[01]?\d|2[0-4])(?:-?h(?![a-z])|(?:[0-5]\d)?-?(?:utc|gmt|uhr|local)(?![a-z]))|(?:^|-)\d\d(?:\d\d)?Z(?![a-z])/i],
  // M42-21-30-00, M42-2130; not NGC-2130, the chart star TYC5949-2130-1 or the pulsar J0534-2200
  ["time", /(?:^|-)(?:[01]\d|2[0-3])-[0-5]\d-[0-5]\d(?!\d)|(?:^|[^\dJ])\d+-(?:[01]\d|2[0-3])[0-5]\d(?:[0-5]\d)?(?:$|-(?!\d$))/i],
];
const find = (s, list) => list.find(([, re]) => re.test(s))?.[0] ?? null;
function leak(v) {
  const s = v.normalize("NFKC").replaceAll("_", " "); // stack_2130
  return find(s, LEAKS) ?? (CLOCK.test(CATALOGUE.reduce((t, re) => t.replace(re, "*"), s)) ? "time" : null);
}

// ---- the checks: null, or a code. "format", "site" and "time" are never written to a card. ----
const number = (lo, hi, int) => (v) => (typeof v !== "number" || !Number.isFinite(v) ? "format"
  : v < lo || v > hi || (int && !Number.isInteger(v)) ? "range" : null);
const fixed = (re) => (v) => (typeof v === "string" && re.test(v) ? null : "format"); // the format leaves no room for a leak
// Free text. The leak patterns run on this only: "21 30 00" is a time in a note and a right ascension in OBJCTRA.
const text = (re) => (v) => fixed(re)(v) ?? leak(v);
const printable = (max) => text(new RegExp(`^[ -&(-~]{1,${max}}$`)); // no quote: Iris writes none, and it would end the value early
// Iris prints TELESCOP from the same two values as APTDIA and TELFOCAL (core/Optics opticsFits); anything else is free text.
const telescope = (v, cards) => {
  const f = card(cards, "TELFOCAL"), pre = `${card(cards, "APTDIA")}/${f} mm `;
  return [`finder ${f} mm`, `${pre}Newtonian`, `${pre}refractor`, `${pre}catadioptric`].includes(v) ? null : printable(60)(v);
};
const only = (want) => (v) => (v === want ? null : "format");
const target = (v) => (typeof v === "string" && /^(?!nt$)[a-z\d-]{1,40}$/i.test(v) ? find(v, NAME_LEAKS) : "format"); // Iris's nights::targetOk
const zeroOr = (rule) => (v, cards) => { // an eyepiece or a camera lens: 0 = none, as prime focus has it
  const pos = card(cards, "CAMPOS");
  return v === 0 ? (pos === "eyepiece" ? "range" : null) : rule(v) ?? (pos === "prime" ? "range" : null);
};
const free = (max) => (v) => (typeof v !== "string" || !v || v !== v.trim() || [...v].length > max || /[\p{C}\p{Zl}\p{Zp}]/u.test(v)
  ? "format" : leak(v));

const date = (v) => {
  if (typeof v !== "string" || !/^\d{4}-\d\d-\d\d/.test(v)) return "format";
  if (v.length > 10) return "time";
  const t = Date.parse(v);
  return Number.isFinite(t) && new Date(t).toISOString().slice(0, 10) === v ? null : "format";
};
const semver = (s) => /^(\d{1,4})\.(\d{1,4})\.(\d{1,4})(?:-(alpha|beta|rc)\.(\d{1,4}))?$/.exec(s)?.slice(1);
const release = (v) => {
  const a = typeof v === "string" && v.startsWith("OAC Iris ") && semver(v.slice(9)), b = semver(MIN_IRIS);
  if (!a) return "format";
  const key = (p) => [+p[0], +p[1], +p[2], p[3] ?? "~", +(p[4] ?? 0)]; // no pre-release sorts last: "~" is after any letter
  const x = key(a), y = key(b), i = x.findIndex((n, k) => n !== y[k]);
  return i >= 0 && x[i] < y[i] ? "old" : null;
};
const note = (v) => {
  const bad = free(200)(v);
  if (bad === "format") return bad;
  return v.includes("@") ? "email" : /:\/\/|www\.|\.(?:com|org|net)\b/i.test(v) || /[A-Za-z\d-]\.(?:[a-z]{2,}|[A-Z]{2,})\b/.test(v)
    ? "url" : bad; // not "25 mm.Seeing"
};
const keysIn = (o, keys) => plain(o) && Object.keys(o).every((k) => keys.includes(k));
const fileOk = (f) => keysIn(f, ["sha256", "bytes"]) && /^[\da-f]{64}$/.test(f.sha256) && Number.isInteger(f.bytes);

// ---- the one table: every card the export writes, in its order, and every manifest key, in its order ----
// need: "always", or (cards) => bool. check: (value, cards) => null or a code.
const optional = () => false;
const withFocal = (cards) => card(cards, "FOCALLEN") !== undefined; // Iris writes the three together
const c = (key, need, check) => ({ key, where: "card", need, check });
const m = (key, need, check) => ({ key, where: "manifest", need, check });
export const RULES = [
  c("SIMPLE", "always", only(true)),
  c("BITPIX", "always", number(-32, -32)),
  c("NAXIS", "always", number(2, 2)),
  c("NAXIS1", "always", number(1280, 1280)),
  c("NAXIS2", "always", number(948, 948)),
  c("EXPTIME", "always", (v) => (v === 0 ? "range" : number(0, 26.8)(v))),
  c("GAIN", "always", number(1, 8, true)),
  c("DATE-OBS", "always", date),
  c("OBJECT", "always", target), // FIELD: a session with no target
  c("OBJCTRA", optional, fixed(/^([01]\d|2[0-3]) [0-5]\d [0-5]\d(\.\d)?$/)),
  c("OBJCTDEC", optional, fixed(/^[+-]([0-8]\d [0-5]\d [0-5]\d|90 00 00)$/)),
  c("BAYERPAT", optional, fixed(/^(RGGB|BGGR|GRBG|GBRG)$/)),
  c("ROWORDER", optional, fixed(/^(TOP-DOWN|BOTTOM-UP)$/)),
  c("IMAGETYP", "always", (v) => (v === "LIGHT" ? null : v === "DARK" ? "range" : "format")),
  c("OACVTS", optional, number(1, 65535, true)),
  c("XBINNING", optional, number(1, 8, true)),
  c("YBINNING", optional, number(1, 8, true)),
  c("OACMODE", optional, fixed(/^[a-z\d]{1,16}$/i)),
  c("OACTEMP", "always", (v) => (v === "notemp" ? null : /^t-?\d{1,2}$/.test(v) ? number(-25, 60)(+v.slice(1)) : "format")),
  c("OACBIAS", optional, number(0, 255)),
  c("OACDIE", optional, number(0, 150)),
  c("STACKCNT", "always", number(1, 999, true)),
  c("TELESCOP", optional, telescope),
  // The optics: what Iris accepts (core/Optics.cpp opticsValid, the finder's limits too) and what follows from it.
  c("APTDIA", "always", number(20, 1000)),
  c("FOCALLEN", "always", number(0.1, 1.5e6)),
  c("XPIXSZ", withFocal, number(1, 40)), // per stored pixel: the 0.5..20 um pitch, binned 2x2 (hw/Session)
  c("YPIXSZ", optional, number(1, 40)),
  c("PIXSCALE", withFocal, number(1e-5, 1e5)),
  c("TELFOCAL", "always", number(30, 5000)),
  c("EYEPFL", "always", zeroOr(number(2, 60))),
  c("EYEPAFOV", optional, number(0, 180)),
  c("BARLOW", "always", number(0.2, 6)),
  c("CAMLENS", "always", zeroOr(number(1, 100))),
  c("CAMPOS", "always", fixed(/^(eyepiece|finder|prime)$/)),
  c("SKYMAG", optional, number(14, 23)), // absent: "SQM not measured"
  c("SKYZP", optional, number(-10, 40)),
  c("SKYNSTAR", optional, number(1, 999, true)),
  c("SKYRMS", optional, number(0, 10)),
  c("SKYALTB", optional, (v) => number(-90, 80)(v) ?? (v % 10 ? "range" : null)),
  c("SKYFLAG", optional, fixed(/^((moon|twilight|floor)(,(?!$)|$)){0,3}$/)),
  c("SKYERR", optional, fixed(/^[a-z]{1,11}$/)),
  c("SKYMETH", (cards) => card(cards, "SKYMAG") !== undefined, fixed(/^oac-sky 1$/)),
  c("INSTRUME", "always", printable(40)),
  c("SWCREATE", "always", release),
  c("BENCHVER", optional, fixed(/^oac-bench \d{1,3}$/)),
  m("format", "always", only(FORMAT)),
  m("github", "always", (v) => (typeof v === "string" && /^[a-z\d](?:[a-z\d]|-(?=[a-z\d])){0,38}$/i.test(v) ? null : "format")),
  m("credit", "always", free(60)),
  m("cla", "always", (v) => (v === CLA_VERSION ? null : "old")),
  m("consent", "always", (v) => (v === true ? null : "consent")),
  m("licence", "always", only(LICENCE)),
  m("latBand", "always", (v) => number(-90, 90)(v) ?? (v % 5 ? "range" : null)),
  m("typed", "always", (v) => (keysIn(v, ["target"]) ? (v.target === undefined ? null : target(v.target)) : "format")),
  m("note", optional, note),
  m("files", "always", (v) => (keysIn(v, ["fits", "jpg"]) && fileOk(v.fits) && fileOk(v.jpg) ? null : "format")),
];
const CARDS = RULES.filter((r) => r.where === "card"), MANIFEST = RULES.filter((r) => r.where === "manifest");
export const ALLOW = CARDS.map((r) => r.key);

// ---- FITS ----
export const latBandOf = (lat) => Math.round(lat / 5) * 5 + 0; // as record.js; + 0: no -0

// Header and image of a float stack: { cards, data }, every size checked. Throws an error with a code: notfits | short |
// header (too long) | bitpix | naxis | scale.
function open(buf) {
  const b = bytesOf(buf);
  if (String.fromCharCode(...b.subarray(0, 8)) !== "SIMPLE  ") fail("notfits");
  const [cards, start] = header(b), get = (k) => card(cards, k);
  const w = get("NAXIS1"), h = get("NAXIS2");
  if (get("SIMPLE") !== true) fail("notfits");
  if (get("BITPIX") !== -32) fail("bitpix");
  if (get("NAXIS") !== 2 || ![w, h].every((n) => Number.isInteger(n) && n > 0 && n < 1e5)) fail("naxis");
  if ((get("BSCALE") ?? 1) !== 1 || (get("BZERO") ?? 0) !== 0) fail("scale"); // the export drops both cards
  const end = start + w * h * 4;
  if (end > b.length) fail("short");
  return { cards, data: b.subarray(start, end) };
}

// The 5 degree band of the file's latitude, or null. The only read of SITELAT; the exact value stays in here.
export function latFrom(buf) {
  const lat = card(open(buf).cards, "SITELAT");
  return number(-90, 90)(lat) ? null : latBandOf(lat);
}

function line(key, v) {
  const s = v === true ? "T".padStart(20) : typeof v === "number" ? String(v).toUpperCase().padStart(20) : `'${v.padEnd(8)}'`;
  return `${key.padEnd(8)}= ${s}`.padEnd(80);
}

// The shared copy: the allowed cards only, each written from its value, and the image unchanged. A card whose value may not
// be written (codes format, site, time) is left out and named in `errors`, as the checker's errors are: the caller must
// show them, because the checker sees only the copy. A number out of range stays, for the checker to name.
// -> { buf: ArrayBuffer, cards: [{ key, value }], errors: [{ key, code }] }. Throws as open().
export function exportFits(buf, { typed = {} } = {}) {
  const { cards: from, data } = open(buf), all = [];
  for (const key of ALLOW) {
    let value = card(from, key);
    if (key === "DATE-OBS") value = /^(\d{4}-\d\d-\d\d)(T[\d:.]+Z?)?$/.exec(value)?.[1] ?? value;
    if (key === "OBJECT" && typed.target) value = typed.target;
    if (key === "SKYALTB") {
      const alt = value ?? card(from, "SKYALT");
      value = Number.isFinite(alt) ? Math.min(80, Math.floor(alt / 10) * 10) + 0 : alt; // as Iris's core/Sky bandOf
    }
    if (value !== undefined) all.push({ key, value });
  }
  const cards = [], errors = [];
  for (const x of all) {
    const code = CARDS.find((r) => r.key === x.key).check(x.value, all);
    if (["format", "site", "time"].includes(code)) errors.push({ key: x.key, code }); else cards.push(x);
  }
  const head = cards.map((x) => line(x.key, x.value)).join("") + "END", at = padded(head.length);
  const out = new Uint8Array(at + padded(data.length));
  out.set(new TextEncoder().encode(head.padEnd(at)));
  out.set(data, at);
  return { buf: out.buffer, cards, errors };
}

// ---- JPEG ----
const TABLE_MAX = { 0xDB: 4 * 129, 0xC4: 8 * 273, 0xDD: 2 }; // DQT, DHT, DRI: the most bytes a decoder can use

// Segment by segment to EOI -> { buf, w, h }. Kept: one plain JFIF APP0, the tables, one frame header, the scans as
// they are. Dropped: every other APPn, COM, fill bytes, what follows EOI. Anything else, a cut file or one
// that cannot hold a picture (no tables, not 1 or 3 components, an empty scan) throws "jpeg".
function jpegParts(buf) {
  const b = bytesOf(buf), keep = [b.subarray(0, 2)];
  if (b[0] !== 0xFF || b[1] !== 0xD8) fail("jpeg");
  const seen = new Set(), monoOrColour = (n) => n === 1 || n === 3;
  let p = 2, dims = null, jfif = false, scan = false;
  for (let n = 0; n < SEGMENTS; n++) {
    if (b[p] !== 0xFF) fail("jpeg");
    while (b[p + 1] === 0xFF) p++; // fill bytes
    const mark = b[p + 1];
    if (mark === 0xD9 && scan) {
      keep.push(b.subarray(p, p + 2));
      const out = new Uint8Array(keep.reduce((s, k) => s + k.length, 0));
      let at = 0;
      for (const k of keep) { out.set(k, at); at += k.length; }
      return { buf: out.buffer, ...dims };
    }
    const len = (b[p + 2] << 8) | b[p + 3];
    let end = p + 2 + len;
    if (len < 2 || end > b.length) fail("jpeg");
    let use = true;
    if (mark === 0xFE || (mark >= 0xE0 && mark <= 0xEF)) {
      // 16 bytes: no thumbnail and no room for anything else
      use = mark === 0xE0 && !jfif && len === 16 &&
        String.fromCharCode(...b.subarray(p + 4, p + 9)) === "JFIF\0" && !b[p + 16] && !b[p + 17];
      jfif ||= use;
    } else if (mark >= 0xC0 && mark <= 0xC2) { // baseline, extended, progressive: what a browser decodes
      if (dims || !monoOrColour(b[p + 9]) || len !== 8 + 3 * b[p + 9]) fail("jpeg");
      dims = { h: (b[p + 5] << 8) | b[p + 6], w: (b[p + 7] << 8) | b[p + 8] };
    } else if (mark === 0xDA) {
      if (!dims || !seen.has(0xDB) || !seen.has(0xC4) || !monoOrColour(b[p + 4]) || len !== 6 + 2 * b[p + 4]) fail("jpeg");
      const from = end;
      for (;;) { // the scan ends at the first marker that is not a stuffed 0xFF or a restart
        end = b.indexOf(0xFF, end);
        const x = end < 0 ? undefined : b[end + 1];
        if (x === undefined) fail("jpeg");
        if (x !== 0 && !(x >= 0xD0 && x <= 0xD7)) break;
        end += 2;
      }
      if (end === from) fail("jpeg");
      scan = true;
    } else if (!(len - 2 <= TABLE_MAX[mark])) {
      fail("jpeg");
    }
    seen.add(mark);
    if (use) keep.push(b.subarray(p, end));
    p = end;
  }
  return fail("jpeg");
}
export const stripJpeg = (buf) => jpegParts(buf).buf;

// ---- the name, the manifest, the attribution ----
export async function sha256(buf) {
  const d = new Uint8Array(await crypto.subtle.digest("SHA-256", bytesOf(buf)));
  return Array.from(d, (x) => x.toString(16).padStart(2, "0")).join("");
}

// The files' base name, from exportFits's cards and the exported FITS's SHA-256: no time, nothing of the card's name.
export function nameOf(cards, login, sha) {
  const get = (k) => card(cards, k);
  const day = String(get("DATE-OBS")).replaceAll("-", "");
  return `${login}_${get("OBJECT")}_${+Number(get("EXPTIME")).toPrecision(3)}x${get("GAIN")}_n${get("STACKCNT")}_${day}_${sha.slice(0, 4)}`;
}

const pick = (o, keys) => Object.fromEntries(keys.filter((k) => o[k] !== undefined).map((k) => [k, o[k]]));
// The manifest's one spelling: the table's key order, so a repeated or nested extra key shows as a difference.
const manifestText = (v) => JSON.stringify({ ...pick(v, MANIFEST.map((r) => r.key)), typed: pick(v.typed, ["target"]),
  files: { fits: pick(v.files.fits, ["sha256", "bytes"]), jpg: pick(v.files.jpg, ["sha256", "bytes"]) } }, null, 2) + "\n";

// The manifest file's bytes (Uint8Array) for the exported fits and jpg. consent: the checkbox, as it is.
export async function manifestOf({ github, credit, consent, latBand, typed = {}, note = "", fits, jpg }) {
  const file = async (b) => ({ sha256: await sha256(b), bytes: bytesOf(b).length });
  return new TextEncoder().encode(manifestText({
    format: FORMAT, github, credit: String(credit ?? "").trim(), cla: CLA_VERSION, consent, licence: LICENCE, latBand,
    typed: { target: typed.target || undefined }, note: note.trim() || undefined, files: { fits: await file(fits), jpg: await file(jpg) },
  }));
}

export const attribution = (credit, modified = false) =>
  `Photo: ${credit} / OpenAstroCam Images (github.com/birkanozer/openastrocam-images), ${LICENCE}${modified ? ", modified" : ""}`;

// ---- the checker ----
function checkRows(rows, get, cards, add) {
  for (const { key, need, check } of rows) {
    const v = get(key);
    if (v !== undefined) add(key, check(v, cards));
    else if (need === "always" || need(cards)) add(key, "missing");
  }
}

const near = (v, want) => Math.abs(v / want - 1) <= 0.01;
const numbers = (get, keys) => keys.every((k) => typeof get(k) === "number");
// FOCALLEN from the parts, as Iris's opticsDerivePreset (both 0: the camera at the focus).
function opticsOk(get) {
  const eye = get("EYEPFL"), lens = get("CAMLENS"), f = get("TELFOCAL") * get("BARLOW");
  const want = eye === 0 && lens === 0 ? f : (f / eye) * lens;
  return near(get("FOCALLEN"), want);
}
// PIXSCALE from the pixel and FOCALLEN, as opticsDerivePreset. XPIXSZ already holds the binning: XBINNING is no factor.
const scaleOk = (get) => near(get("PIXSCALE"), (206.264806 * get("XPIXSZ")) / get("FOCALLEN"));

function checkFits(buf, add) {
  const b = bytesOf(buf);
  if (b.length > MAX.fits) return add("fits", "size");
  const { cards } = open(b), get = (k) => card(cards, k), before = add.count();
  for (const x of cards) if (!ALLOW.includes(x.key)) add(x.key, "forbidden");
  checkRows(CARDS, get, cards, add);
  if (numbers(get, ["FOCALLEN", "TELFOCAL", "BARLOW", "EYEPFL", "CAMLENS"]) && !opticsOk(get)) add("FOCALLEN", "optics");
  if (numbers(get, ["PIXSCALE", "XPIXSZ", "FOCALLEN"]) && !scaleOk(get)) add("PIXSCALE", "optics");
  if (add.count() === before && !same(new Uint8Array(exportFits(b).buf), b)) add("fits", "format");
  return cards;
}

function checkJpeg(buf, add) {
  const b = bytesOf(buf);
  if (b.length > MAX.jpg) return add("jpg", "size");
  const j = jpegParts(b);
  if (j.w !== 1280 || j.h !== 948) add("jpg", "dims");
  if (!same(new Uint8Array(j.buf), b)) add("jpg", "metadata");
}

function checkManifest(buf, cards, add) {
  const b = bytesOf(buf);
  if (b.length > MAX.json) return add("json", "size");
  let v, s;
  try { // 4 KB at most, so the depth is bounded too; the rows below read two levels
    s = new TextDecoder("utf-8", { fatal: true, ignoreBOM: true }).decode(b);
    v = JSON.parse(s);
  } catch {
    return add("json", "format");
  }
  if (!plain(v)) return add("json", "format");
  const before = add.count();
  for (const k of Object.keys(v)) if (!MANIFEST.some((r) => r.key === k)) add(k, "forbidden");
  checkRows(MANIFEST, (k) => (Object.hasOwn(v, k) ? v[k] : undefined), cards, add);
  if (add.count() !== before) return undefined;
  if (manifestText(v) !== s) return add("json", "format");
  return v;
}

// fits, jpg, json: ArrayBuffer or Uint8Array, untrusted. author: the PR author from the event (the page: the login typed).
// name: the files' base name, required (the page: nameOf). The name they should have is returned (null when it cannot be built).
// Resolves to { ok, errors: [{ key, code }], name }, never rejects. key: a card, a manifest key, or fits | jpg | json | name.
// Codes: missing range format site time forbidden old optics | notfits short header bitpix naxis scale | jpeg metadata dims |
// size hash target author consent url email name.
export async function checkContribution(files, who) {
  const { fits, jpg, json, name } = files ?? {}, { author } = who ?? {};
  const errors = [];
  const add = (key, code) => { // a key can be an untrusted text: printable and short, for a log or a page
    if (code) errors.push({ key: key.slice(0, 40).replace(/[^ -~]/g, "?"), code });
  };
  add.count = () => errors.length;
  const guard = (key, run) => { try { return run(); } catch (e) { return add(key, e.code ?? "format"); } };
  const cards = guard("fits", () => checkFits(fits, add));
  const cardsOk = cards && !errors.length;
  guard("jpg", () => checkJpeg(jpg, add));
  const v = guard("json", () => checkManifest(json, cards ?? [], add));
  let made = null;
  if (v) {
    if (typeof author !== "string" || v.github.toLowerCase() !== author.toLowerCase()) add("github", "author");
    if (cards && v.typed.target !== undefined && v.typed.target !== card(cards, "OBJECT")) add("typed", "target");
    for (const [key, buf] of [["fits", fits], ["jpg", jpg]]) {
      const b = bytesOf(buf), f = v.files[key];
      if (b.length <= MAX[key] && (f.bytes !== b.length || f.sha256 !== await sha256(b))) add(key, "hash");
    }
    if (cardsOk) made = nameOf(cards, v.github, v.files.fits.sha256);
  }
  if (name === undefined) add("name", "missing");
  else if (made !== null && name !== made) add("name", "name"); // null: an error above says why
  return { ok: !errors.length, errors: errors.slice(0, ERRORS), name: made };
}
