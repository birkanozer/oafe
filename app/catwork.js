// The catalog builder (m29, plans/m29-phone-catalogs/design.md): downloads Tycho-2 (VizieR) or OpenNGC, builds the same
// bytes as firmware/iris/tools/make_catalog.py and make_objects.py (change both together) and hands the files to the
// page, which uploads them (net.js). It runs in a Worker of the page's own bundle (measwork.js startWorker), so the docked
// STOP stays live. Every parsed part is kept in IndexedDB until the files are on the card: a retry, a reload or a later
// visit goes on from there. Every reply is checked: header line, row shape, value ranges, a whole end.
const FORMAT = 1; // of the stored parts (IndexedDB version): a change of JOBS or of a part's bytes raises it, old parts go
const SPLIT = 300, TYC1_MAX = 9537; // the main catalogue in 32 requests by TYC1
const TRIES = 5, TIMEOUT_MS = 120000, AT_ONCE = 3;
const MIN = { stars: 1500000, objects: 10000 }; // a whole build keeps 2 008 703 stars and 14 023 objects; fewer: a source was cut

const bad = (what) => Object.assign(new Error(what), { code: "srcbad" });

// ---- stars.bin and stars.ids ----
const EPOCH = 2027, MAG = 12, BAND = 2, REC = 16; // a part's record: u32 tile, i16 mag, u16 x, u16 y, i16 colour, u32 Tycho ID
const IDS = ["TYC1", "TYC2", "TYC3"], PHOT = ["pmRA", "pmDE", "BTmag", "VTmag"], ICRS = ["RA(ICRS)", "DE(ICRS)"];
const MAIN = [...IDS, "RAmdeg", "DEmdeg", ...PHOT];
const X = [...IDS, ...ICRS, ...PHOT]; // stars without a mean position: the observed one, taken as it is
const RAD = Math.PI / 180, BANDS = [];
let tiles = 0;
for (let b = 0; b < 180 / BAND; b++) {
  const d0 = -90 + b * BAND, d1 = d0 + BAND, edge = d0 * d1 > 0 ? Math.min(Math.abs(d0), Math.abs(d1)) : 0;
  const cells = Math.max(1, Math.ceil(360 * Math.cos(edge * RAD) / BAND));
  BANDS.push([tiles, cells]);
  tiles += cells;
}
const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v));
const even = (v) => { // Python's round: halves to the even neighbour
  const f = Math.floor(v), d = v - f;
  return d < 0.5 ? f : d > 0.5 ? f + 1 : f % 2 ? f + 1 : f;
};
function val(s, lo, hi) { // null when blank
  s = s.trim();
  if (!s) return null;
  const v = +s;
  if (!(v >= lo && v <= hi)) throw bad("value " + s.slice(0, 20));
  return v;
}

// One VizieR TSV reply (#-comments, the header line, units, dashes, the rows, one empty line and nothing after it) -> its
// records. kind: "main" (rows without a mean position are left to the "x" query), "x", "suppl". asked(TYC1, VT): the row is
// one the query asked for. A reply cut at a row limit ends just like a whole one (tried 2026-12-22): only the part's
// `least` tells them apart.
function parseStars(text, cols, kind, asked) {
  const h = text.indexOf("\n" + cols.join("\t") + "\n"); // the service silently drops a column it does not know
  const dash = h < 0 ? -1 : text.indexOf("\n--", h), end = dash < 0 ? -1 : text.indexOf("\n\n", dash);
  if (h < 0) throw bad("header");
  if (end < 0 || end !== text.length - 2 || text.includes("\n#INFO\tError")) throw bad("cut reply");
  const rows = text.slice(text.indexOf("\n", dash + 1) + 1, end).split("\n");
  const v = new DataView(new ArrayBuffer(REC * rows.length));
  const years = kind === "main" ? EPOCH - 2000 : kind === "x" ? 0 : EPOCH - 1991.25;
  let o = 0;
  for (const row of rows) {
    const p = row.split("\t");
    if (p.length !== cols.length) throw bad("row " + row.slice(0, 40));
    const t1 = val(p[0], 1, 16383), t2 = val(p[1], 1, 16383), t3 = val(p[2], 1, 7);
    if (t1 !== (t1 | 0) || t2 !== (t2 | 0) || t3 !== (t3 | 0)) throw bad("id " + row.slice(0, 12));
    const ra = val(p[3], 0, 360), dec = val(p[4], -90, 90);
    const pmRa = val(p[5], -20000, 20000) || 0, pmDec = val(p[6], -20000, 20000) || 0;
    const bt = val(p[7], -5, 30), vt = val(p[8], -5, 30);
    if (asked && !asked(t1, vt)) throw bad("not asked for " + row.slice(0, 12)); // a filter the service ignored
    if (ra === null || dec === null) {
      if (kind === "main") continue;
      throw bad("no position " + row.slice(0, 12));
    }
    const mag = vt !== null ? vt : bt;
    if (mag === null || mag > MAG) continue;
    const c = Math.cos(dec * RAD), d = clamp(dec + pmDec * years / 3.6e6, -90, 90);
    let r = (ra + (c > 1e-6 ? pmRa * years / 3.6e6 / c : 0)) % 360;
    if (r < 0) r += 360;
    const b = Math.min(BANDS.length - 1, Math.trunc((d + 90) / BAND)), [first, cells] = BANDS[b], w = 360 / cells;
    const k = Math.min(cells - 1, Math.trunc(r / w));
    v.setUint32(o, first + k, true);
    v.setInt16(o + 4, even(mag * 1000), true);
    v.setUint16(o + 6, clamp(even((r - k * w) / w * 65535), 0, 65535), true);
    v.setUint16(o + 8, clamp(even((d - (-90 + b * BAND)) / BAND * 65535), 0, 65535), true);
    v.setInt16(o + 10, bt !== null && vt !== null ? clamp(even((bt - vt) * 1000), -32767, 32767) : -32768, true);
    v.setUint32(o + 12, t1 << 17 | t2 << 3 | t3, true);
    o += REC;
  }
  return v.buffer.slice(0, o);
}

const ascii = (a, at, s) => { for (let i = 0; i < s.length; i++) a[at + i] = s.charCodeAt(i); };
function join(parts, head) { // the parts one after the other, `head` bytes free in front; empties `parts` (a phone's memory)
  const all = new Uint8Array(parts.reduce((n, p) => n + p.byteLength, head));
  let o = head;
  for (let p; (p = parts.shift()); ) {
    all.set(new Uint8Array(p), o);
    o += p.byteLength;
  }
  return all;
}

const countStars = (rec) => (rec.byteLength % REC ? -1 : rec.byteLength / REC);
function assembleStars(parts) {
  const v = new DataView(join(parts, 0).buffer), n = v.byteLength / REC;
  const start = new Uint32Array(tiles + 1), order = new Uint32Array(n); // order: the records' offsets, tile by tile
  for (let o = 0; o < v.byteLength; o += REC) start[v.getUint32(o, true) + 1]++;
  for (let t = 0; t < tiles; t++) start[t + 1] += start[t];
  const at = start.slice();
  for (let o = 0; o < v.byteLength; o += REC) order[at[v.getUint32(o, true)]++] = o;
  const cmp = (a, b) => v.getInt16(a + 4, true) - v.getInt16(b + 4, true) || v.getUint16(a + 6, true) - v.getUint16(b + 6, true)
    || v.getUint16(a + 8, true) - v.getUint16(b + 8, true) || v.getInt16(a + 10, true) - v.getInt16(b + 10, true)
    || v.getUint32(a + 12, true) - v.getUint32(b + 12, true);
  for (let t = 0; t < tiles; t++) order.subarray(start[t], start[t + 1]).sort(cmp);
  const starts = 64 + 8 * BANDS.length, head = starts + 4 * (tiles + 1);
  const bin = new Uint8Array(head + 8 * n), ids = new Uint8Array(16 + 4 * n), d = new DataView(bin.buffer), e = new DataView(ids.buffer);
  ascii(bin, 0, "OACSTAR1");
  [1, n, BANDS.length, tiles].forEach((x, i) => d.setUint32(8 + 4 * i, x, true));
  d.setFloat32(24, BAND, true);
  d.setFloat32(28, MAG, true);
  ascii(bin, 32, "Tycho-2 (Hog+ 2000), CDS I/259");
  BANDS.forEach((b, i) => b.forEach((x, k) => d.setUint32(64 + 8 * i + 4 * k, x, true)));
  start.forEach((x, i) => d.setUint32(starts + 4 * i, x, true));
  ascii(ids, 0, "OACTYCID");
  e.setUint32(8, 1, true);
  e.setUint32(12, n, true);
  for (let i = 0; i < n; i++) {
    const s = order[i], o = head + 8 * i;
    d.setUint16(o, v.getUint16(s + 6, true), true);
    d.setUint16(o + 2, v.getUint16(s + 8, true), true);
    d.setInt16(o + 4, v.getInt16(s + 4, true), true);
    d.setInt16(o + 6, v.getInt16(s + 10, true), true);
    e.setUint32(16 + 4 * i, v.getUint32(s + 12, true), true);
  }
  return { count: n, files: [{ file: "stars", buf: bin.buffer }, { file: "ids", buf: ids.buffer }] };
}

// ---- objects.bin (format: firmware/iris/src/core/Objects.hpp), the rules of make_objects.py one by one ----
const NGC = "v20260501"; // the pinned OpenNGC release (make_objects.py): a bump changes both
const NGC_FILES = [["NGC.csv", 3876288, 13000], ["addendum.csv", 17484, 60]]; // of that release: bytes, fewest records
const NGC_HEAD = "Name;Type;RA;Dec;Const;MajAx;MinAx;PosAng;B-Mag;V-Mag;J-Mag;H-Mag;K-Mag;SurfBr;Hubble;Pax;Pm-RA;Pm-Dec;RadVel;"
  + "Redshift;Cstar U-Mag;Cstar B-Mag;Cstar V-Mag;M;NGC;IC;Cstar Names;Identifiers;Common names;NED notes;OpenNGC notes;Sources";
const TYPES = ["Other", "*", "**", "*Ass", "OCl", "GCl", "Cl+N", "G", "GPair", "GTrpl", "GGroup", "PN", "HII", "DrkN", "EmN",
  "Neb", "RfN", "SNR", "Nova", "NonEx", "Dup"];
const MAX_LINE = 640, FIXED = 19, ID_MAX = 23, NAMES_MAX = 255 - FIXED - 2, NO_MAG = 32767, OBJ_HEAD = 40;

const FIELD = /(?:"((?:[^"]|"")*)"?)?([^;]*)(;|$)/y;
function csvFields(line) { // the ";" fields, unquoted ("" in quotes is a quote)
  const out = [];
  FIELD.lastIndex = 0;
  for (;;) {
    const m = FIELD.exec(line);
    out.push(m[1] === undefined ? m[2] : m[1].replace(/""/g, '"'));
    if (!m[3]) return out;
  }
}
function decimal(s, n) { // "[-]digits[.digits]" times 10^n, the first dropped digit rounding half up; null when invalid
  const m = /^(-?)(\d*)(?:\.(\d*))?$/.exec(s ?? "");
  if (!m || m[2].length + n > 9) return null;
  const frac = m[3] || "", digits = m[2] + frac.slice(0, n);
  if (!digits) return null;
  const v = +digits.padEnd(m[2].length + n, "0") + (frac[n] >= "5" ? 1 : 0);
  return m[1] ? -v : v;
}
function sexagesimal(s, n, sign) {
  const m = /^([+-]?)(\d{1,3}):(\d{1,2}):([^:]*)$/.exec(s);
  if (!m || (m[1] && !sign) || m[4].startsWith("-")) return null;
  const sec = decimal(m[4], n), unit = 10 ** n;
  if (sec === null || +m[3] >= 60 || sec >= 60 * unit) return null;
  const v = (+m[2] * 3600 + +m[3] * 60) * unit + sec;
  return m[1] === "-" ? -v : v;
}
const clean = (s) => s.replace(/[^ -~]|["\\]/g, "?");
// One CSV line -> its record {u8 length, u32 RA, i32 Dec, i16 mag, u16 major, u16 minor, i16 SurfBr, u8 type, u8 M, id, 0, names}, or null.
function objRecord(line) {
  const all = csvFields(line.replace(/\r$/, "")), f = (i, cap = 24) => (all[i] !== undefined && all[i].length < cap ? all[i] : null);
  const name = f(0, 48), typ = f(1, 16), raText = f(2), decText = f(3);
  if (!name || name === "Name" || typ === null || raText === null || decText === null || typ === "NonEx") return null;
  const ra = sexagesimal(raText, 2, false), dec = sexagesimal(decText, 1, true);
  if (ra === null || ra >= 8640000 || dec === null || Math.abs(dec) > 3240000) return null;
  const id = clean(name).replace(/^([A-Za-z]+)0*(\d)/, "$1 $2"); // "NGC0007" -> "NGC 7"
  if (id.length > ID_MAX) return null;
  const size = (i) => { const v = decimal(f(i), 1); return v > 0 && v <= 65535 ? v : 0; };
  const mag = (i) => { const v = decimal(f(i), 2); return v !== null && v > -32767 && v < NO_MAG ? v : null; };
  const m = typ === "Dup" ? null : decimal(f(23), 0);
  let names = clean(f(28, 400) ?? "");
  const room = NAMES_MAX - id.length;
  if (names.length > room) names = names.slice(0, names.lastIndexOf(",", room) > 0 ? names.lastIndexOf(",", room) : room);
  const rec = new Uint8Array(FIXED + id.length + 1 + names.length), v = new DataView(rec.buffer);
  rec[0] = rec.length;
  v.setUint32(1, ra, true);
  v.setInt32(5, dec, true);
  v.setInt16(9, mag(9) ?? mag(8) ?? NO_MAG, true);
  v.setUint16(11, size(5), true);
  v.setUint16(13, size(6), true);
  v.setInt16(15, mag(13) ?? NO_MAG, true);
  rec[17] = Math.max(0, TYPES.indexOf(typ));
  rec[18] = m > 0 && m <= 110 ? m : 0;
  ascii(rec, FIXED, id);
  ascii(rec, FIXED + id.length + 1, names);
  return rec;
}
// One OpenNGC file (one character per byte) of `size` bytes -> its records. A row the rules do not take is left out, as in
// the script.
export function parseObjects(text, size) {
  const lines = text.split("\n");
  if (lines[0].replace(/\r$/, "") !== NGC_HEAD) throw bad("header");
  if (text.length !== size) throw bad("size " + text.length);
  return join(lines.map((l) => objRecord(l.slice(0, MAX_LINE))).filter(Boolean), 0).buffer;
}
function countObjects(rec) { // -1 when the records' lengths do not add up
  const a = new Uint8Array(rec);
  let n = 0, o = 0;
  for (; o < a.length && a[o] > FIXED; o += a[o]) n++;
  return o === a.length ? n : -1;
}
function assembleObjects(parts) {
  const n = parts.reduce((sum, p) => sum + countObjects(p), 0), all = join(parts, OBJ_HEAD), v = new DataView(all.buffer);
  ascii(all, 0, "OACNOBJ1");
  [2, n, all.length].forEach((x, i) => v.setUint32(8 + 4 * i, x, true));
  ascii(all, 20, "OpenNGC " + NGC);
  return { count: n, files: [{ file: "objects", buf: all.buffer }] };
}

// ---- what is downloaded: k names the stored part, parse turns the reply's text into its bytes, count its records (-1:
// damaged). least: the fewest records a whole part has; both sources are fixed releases, so it is the real count rounded
// down (stars: to the thousand), and 3 % + 1000 more is too many (a filter the service ignored) ----
const query = (table, cols, cond) => "https://vizier.cfa.harvard.edu/viz-bin/asu-tsv?-source=I/259/" + table
  + cols.map((c) => "&-out=" + encodeURIComponent(c)).join("") + cond + "&-out.max=unlimited";
const star = (k, least, table, cols, kind, cond, asked) => ({ k, least, count: countStars, url: query(table, cols, cond),
  parse: (text) => parseStars(text, cols, kind, asked) });
const vtmag = (c) => "&VTmag=" + encodeURIComponent(c);
const RANGES = [54, 47, 52, 55, 50, 57, 50, 60, 70, 60, 71, 57, 64, 65, 55, 49, 47, 54, 44, 63, 51, 67, 49, 62, 58, 64, 63, 92, 87,
  82, 78, 35]; // least of each SPLIT of TYC1, in thousands
export const JOBS = {
  stars: [
    ...RANGES.map((n, i) => {
      const lo = i * SPLIT + 1, hi = Math.min(TYC1_MAX, lo + SPLIT - 1);
      return star("tyc" + i, n * 1000, "tyc2", MAIN, "main", "&TYC1=" + lo + ".." + hi + vtmag("<=12"),
        (t1, vt) => t1 >= lo && t1 <= hi && vt !== null);
    }),
    star("tycblank", 1, "tyc2", MAIN, "main", vtmag("="), (t1, vt) => vt === null), // no VT: BT decides
    star("tycx", 62000, "tyc2", X, "x", "&pflag=X"),
    star("suppl", 15000, "suppl_1", X, "suppl", ""),
  ],
  objects: NGC_FILES.map(([f, size, least]) => ({ k: NGC + "/" + f, least, count: countObjects,
    url: "https://raw.githubusercontent.com/mattiaverga/OpenNGC/" + NGC + "/database_files/" + f, parse: (text) => parseObjects(text, size) })),
};
function whole(j, rec) { // a part just parsed, or one read back from the phone
  const n = rec instanceof ArrayBuffer ? j.count(rec) : -1;
  return n >= j.least && n <= j.least * 1.03 + 1000;
}
const ASSEMBLE = { stars: assembleStars, objects: assembleObjects };

// ---- the stored parts: {k, rec}; every failure (private mode, a full phone) only means nothing is kept ----
const done = (r) => new Promise((ok, no) => {
  r.onsuccess = () => ok(r.result);
  r.onerror = r.onblocked = () => no(r.error);
});
async function store(mode, fn) {
  const o = indexedDB.open("oac-cat", FORMAT);
  o.onupgradeneeded = () => {
    for (const s of [...o.result.objectStoreNames]) o.result.deleteObjectStore(s);
    o.result.createObjectStore("parts", { keyPath: "k" });
  };
  const db = await done(o);
  try {
    const tx = db.transaction("parts", mode), r = fn(tx.objectStore("parts"));
    await new Promise((ok, no) => { // the whole transaction: a write can still fail after its request
      tx.oncomplete = ok;
      tx.onerror = tx.onabort = () => no(tx.error);
    });
    return r.result;
  } finally {
    db.close();
  }
}
const own = (kind) => new Set(JOBS[kind].map((j) => j.k));
export async function keptParts(kind) { // how many parts of this catalog are on the phone
  const mine = own(kind);
  return (await store("readonly", (s) => s.getAllKeys()).catch(() => [])).filter((k) => mine.has(k)).length;
}
export async function dropParts(kind) {
  await store("readwrite", (s) => [...own(kind)].map((k) => s.delete(k)).pop()).catch(() => {});
}

// ---- the build: say({done, of, mb}), say({retry}), say({making}) on the way -> {count, files} ----
const wait = (ms) => new Promise((r) => setTimeout(r, ms));
async function fetchText(url) {
  const c = new AbortController(), timer = setTimeout(() => c.abort(), TIMEOUT_MS);
  try {
    const r = await fetch(url, { signal: c.signal, credentials: "omit", referrerPolicy: "no-referrer", cache: "no-store" });
    if (!r.ok) throw Object.assign(new Error("HTTP " + r.status), { code: "server" });
    return new TextDecoder("latin1").decode(await r.arrayBuffer()); // one character per byte
  } finally {
    clearTimeout(timer);
  }
}
export async function build(kind, say, min = MIN[kind], pause = 2000) {
  const jobs = JOBS[kind], parts = new Map();
  for (const p of await store("readonly", (s) => s.getAll()).catch(() => [])) { // a damaged part is downloaded again
    if (jobs.some((j) => j.k === p.k && whole(j, p.rec))) parts.set(p.k, p.rec);
  }
  const todo = jobs.filter((j) => !parts.has(j.k));
  let bytes = 0;
  const tell = () => say({ done: parts.size, of: jobs.length, mb: bytes / 1e6 });
  tell();
  const line = async () => {
    for (let j; (j = todo.shift());) {
      for (let n = 1; ; n++) {
        try {
          const text = await fetchText(j.url), rec = j.parse(text);
          if (!whole(j, rec)) throw bad("rows " + j.count(rec));
          bytes += text.length;
          parts.set(j.k, rec);
          await store("readwrite", (s) => s.put({ k: j.k, rec })).catch(() => {});
          break;
        } catch (e) {
          if (n >= TRIES) throw e;
          say({ retry: n });
          await wait(pause * n);
        }
      }
      tell();
    }
  };
  await Promise.all(Array.from({ length: AT_ONCE }, line));
  say({ making: true });
  const all = jobs.map((j) => parts.get(j.k));
  parts.clear();
  const out = ASSEMBLE[kind](all);
  if (out.count < min) {
    await dropParts(kind);
    throw Object.assign(new Error(out.count + " " + kind), { code: "srcfew" });
  }
  return out;
}

// One catalog file (a Blob or File; kind "stars", "ids" or "objects") to Iris's card: one piece per request, in order. post:
// fetchApi. tick(bytes sent) shows it. signal (an AbortSignal or none) stops it, also inside a piece, which ends Iris's
// upload too; the last piece always goes through, as Iris puts the file in place with it. -> null, or Iris's error code, the
// HTTP status, "network" or "cancelled".
export async function sendFile(kind, f, piece, post, tick, signal) {
  for (let off = 0, waits = 0; off < f.size;) {
    if (signal && signal.aborted) return "cancelled";
    tick(off);
    const body = f.slice(off, Math.min(off + piece, f.size)), last = off + body.size === f.size;
    try {
      const r = await post("/api/catalog/upload?offset=" + off + "&total=" + f.size + "&file=" + kind,
        { method: "POST", headers: { "Content-Type": "application/octet-stream" }, body, signal: last ? undefined : signal });
      const j = await r.json().catch((e) => { // a reply that was cut or cancelled is no answer
        if (r.ok) throw e;
        return {};
      });
      if (j.error === "busy" && !off && waits++ < 12) { // the first piece only: a release check or a solve ends soon
        await wait(2000);
        continue;
      }
      if (!r.ok || !j.ok) return j.error ?? r.status;
    } catch (e) {
      return !last && signal && signal.aborted ? "cancelled" : "network";
    }
    off += body.size;
  }
  tick(f.size);
  return null;
}

if (typeof WorkerGlobalScope !== "undefined") {
  // "stars" or "objects" -> the say() messages above, then {files, count} or {error: code}
  self.onmessage = async ({ data: kind }) => {
    try {
      const out = await build(kind, (m) => self.postMessage(m));
      self.postMessage(out, out.files.map((f) => f.buf));
    } catch (e) {
      self.postMessage({ error: e instanceof RangeError ? "memory" : typeof e.code === "string" ? e.code : "srcnet" }); // fetch throws no code of ours
    }
  };
}
