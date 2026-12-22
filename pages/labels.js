// What the compare page says about an image, as keys and values (the page translates): the label line, the grouping
// order, and the header table with its Copy as text. `meta` = { name, kind: "fits"|"jpeg", cards?, fields?, w, h }
// as pages/fits.js and pages/exif.js return them. Location (SITELAT, SITELONG, GPS*) never leaves this module; the one exception is contrib.js, which reads SITELAT once to round it to 5 degrees for a shared image.

// The header table's first rows, in this order (the label line, labelOf, names the same keys).
export const LABEL_KEYS = ["OBJECT", "EXPTIME", "GAIN", "STACKCNT", "IMAGETYP", "FOCALLEN", "TELFOCAL", "EYEPFL", "BARLOW",
  "CAMPOS", "OACTEMP", "SWCREATE", "SKYMAG"];
// Hidden (any case, anywhere in a key or a value) with GPS: our own site and sky-altitude keys.
export const HIDDEN_KEYS = ["SITELAT", "SITELONG", "SKYALT", "SKYALTB"]; // the sky altitude hints at the latitude
const HIDDEN_RE = new RegExp([...HIDDEN_KEYS, "GPS"].join("|"), "i");
// Other software's site keys (a whole key each: a word like LATITUDE would drop unrelated values if matched anywhere).
export const SITE_KEYS = new Set(["OBSGEO-X", "OBSGEO-Y", "OBSGEO-Z", "OBSGEO-B", "OBSGEO-L", "OBSGEO-H", "LAT-OBS", "LONG-OBS",
  "LATITUDE", "LONGITUD", "SITEELEV", "ALT-OBS", "ELEVATIO", "OBS-LAT", "OBS-LONG", "SITE-LAT", "SITE-LON"]);
const hidden = (k) => SITE_KEYS.has(k.toUpperCase()) || HIDDEN_RE.test(k); // "SITELAT=41" (no space) is a key too
// A card without "= " (HIERARCH SITELAT = 41) and a UserComment pair that "SITELAT =41" ran into carry the site in
// their value, so the value is checked too.
const SITE_PAIR = new RegExp(`(?:^|[^\\w-])(?:${[...SITE_KEYS].join("|")})\\s*=`, "i"); // OBS-LAT = 41, not the word alone
const leaks = (r) => hidden(r.key) || HIDDEN_RE.test(String(r.value)) || SITE_PAIR.test(String(r.value));
const num = (v) => (v === "" || typeof v === "boolean" ? NaN : +v);
const text = (v) => (v == null ? "" : typeof v === "boolean" ? (v ? "T" : "F") : String(v));
const REPEATED = new Set(["HISTORY", "COMMENT", "END", ""]); // many cards with one key: no table row
// A JPEG without the FITS key in its UserComment still has these EXIF tags (core/Exif.cpp writes both).
const EXIF_TAG = { EXPTIME: "ExposureTime", SWCREATE: "Software", "DATE-OBS": "DateTimeOriginal" };

function get(m, key) {
  const rows = m.cards ?? m.fields ?? [];
  const find = (k) => rows.find((r) => r.key.toUpperCase() === k.toUpperCase() && !leaks(r))?.value ?? undefined;
  const v = find(key);
  if (v !== undefined || m.kind !== "jpeg") return v;
  if (key === "GAIN") return find("ISOSpeedRatings") / 100 || undefined; // Iris writes ISO = 100 x gain
  if (key === "OBJECT" && String(find("Software") ?? "").startsWith("OAC Iris")) { // not a phone photo's caption
    const d = String(find("ImageDescription") ?? "").split(",")[0]; // "<target|no target>, stack of 5, RA ..."
    return d && d !== "no target" ? d : undefined;
  }
  return find(EXIF_TAG[key] ?? "");
}
// Iris writes OBJECT = FIELD for a light with no target (m26), so that card is no target too.
export const noField = (v) => (String(v).trim() === "FIELD" ? "" : String(v));
const targetOf = (m) => {
  const v = get(m, "OBJECT");
  return v && typeof v !== "boolean" ? noField(v) : ""; // 0 and "" are no target
};

// parts: [{ key, text }] for the page's label line; group: one string per target and exposure x gain; head: the parts
// that name the group (its header).
export function labelOf(m) {
  const parts = [], add = (key, text = "") => parts.push({ key, text: String(text) });
  const object = targetOf(m), exp = num(get(m, "EXPTIME")), gain = num(get(m, "GAIN"));
  const expGain = [Number.isFinite(exp) && `${exp} s`, Number.isFinite(gain) && `x${gain}`].filter(Boolean).join(" ");
  if (object) add("lblTarget", object); else add("lblNoTarget");
  if (expGain) add("lblExpGain", expGain);
  const n = num(get(m, "STACKCNT")) || 0, dark = get(m, "IMAGETYP") === "DARK";
  if (n > 1) add(dark ? "lblDarkMaster" : "lblFrames", n); else add(dark ? "lblDarkFrame" : "lblOneFrame");
  const pos = get(m, "CAMPOS");
  if (["eyepiece", "finder", "prime"].includes(pos)) add("lblPos", pos);
  const tel = num(get(m, "TELFOCAL")), eye = num(get(m, "EYEPFL")), barlow = num(get(m, "BARLOW"));
  if (tel > 0) add("lblTelFocal", `${tel} mm`);
  if (eye > 0) add("lblEyepiece", `${eye} mm`);
  if (barlow > 1) add("lblBarlow", `x${barlow}`); // 1 = none
  const focal = num(get(m, "FOCALLEN"));
  if (focal > 0) add("lblFocal", `${focal} mm`);
  const temp = get(m, "OACTEMP");
  if (temp === "notemp") add("lblNoTemp"); else if (temp !== undefined) add("lblTemp", String(temp).replace(/^t/, ""));
  const sky = num(get(m, "SKYMAG"));
  if (sky > 0) add("lblSky", sky.toFixed(1));
  const sw = String(get(m, "SWCREATE") ?? "");
  if (sw.startsWith("OAC Iris") && sw.length > 8) add("lblVersion", sw.slice(8).trim());
  if (m.name) add("lblFile", m.name);
  const head = parts.filter((x) => /^lbl(Target|NoTarget|ExpGain)$/.test(x.key));
  return { parts, group: `${object}|${expGain}`, head };
}

// Indices of metas by target (no target last), exposure x gain, then time; equal ones keep their file order.
export function sortOrder(metas) {
  const k = metas.map((m) => ({
    t: targetOf(m), e: num(get(m, "EXPTIME")) || 0, g: num(get(m, "GAIN")) || 0,
    time: String(get(m, "DATE-OBS") ?? "").replace(/\D/g, ""), // "2026-11-29T21:03:04" and "2026:11:29 21:03:04" alike
  }));
  const text = (a, b) => a.localeCompare(b, undefined, { numeric: true });
  return metas.map((_, i) => i).sort((a, b) => (!k[a].t - !k[b].t) || text(k[a].t, k[b].t) || k[a].e - k[b].e ||
    k[a].g - k[b].g || k[a].time.localeCompare(k[b].time) || a - b);
}

// One row per header key, any case (LABEL_KEYS first, then the rest in header order, first card of a key wins), one
// value per image ("" when it has none, or null or a boolean).
export function tableOf(metas) {
  const shown = new Map(LABEL_KEYS.map((k) => [k, k])); // upper-case key -> the spelling the first file used
  const maps = metas.map((m) => {
    const row = new Map();
    for (const r of m.cards ?? m.fields ?? []) {
      const k = r.key.toUpperCase();
      if (REPEATED.has(k) || leaks(r) || row.has(k)) continue;
      row.set(k, text(r.value));
      if (!shown.has(k)) shown.set(k, r.key);
    }
    return row;
  });
  return [...shown].filter(([k]) => maps.some((m) => m.has(k))).map(([k, key]) => {
    const values = maps.map((m) => m.get(k) ?? "");
    return { key, values, differs: new Set(values.filter((v) => v !== "")).size > 1 }; // a file without the key is no difference
  });
}

// Tab-separated, first row the file names; a hand-built table gets the location filter too. A cell that starts like a
// spreadsheet formula gets a leading quote (the values come from untrusted files).
export function tableTsv(table, names) {
  const cell = (s) => String(s).replace(/[\t\r\n]+/g, " ").replace(/^(?=[=+\-@])/, "'");
  return [["", ...names], ...table.filter((r) => !leaks({ key: r.key, value: r.values.join(" ") }))
    .map((r) => [r.key, ...r.values])].map((row) => row.map(cell).join("\t")).join("\n");
}
