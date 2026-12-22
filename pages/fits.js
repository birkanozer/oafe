// FITS reader for the compare page: the header cards in order and the primary image as Float32Array (BZERO/BSCALE
// applied, NaN kept). The files are untrusted: every size is checked against the buffer before anything is allocated.
// shortcut: BLANK, CONTINUE cards, extensions and NAXIS3 other than 3 are not read; add them if a tool needs them.

export class FitsError extends Error {
  constructor(code) {
    super(code);
    this.code = code; // notfits | bitpix | naxis | short | toobig | header
  }
}

const BLOCK = 2880, CARD = 80, HEADER_BLOCKS = 40; // Iris writes 2; 1440 cards leave room for other tools
const NUMBER = /^[+-]?(\d+\.?\d*|\.\d+)([eE][+-]?\d+)?$/;
const TEXT_KEYS = new Set(["", "HISTORY", "COMMENT"]); // their text is free-form, never a value card

// Columns 11-80 of a value card -> [value, comment]: 'text' (right-trimmed, '' is a quote), T/F, a number, else the
// raw text.
function value(rest) {
  let v, tail;
  if (rest.trimStart()[0] === "'") {
    const s = rest.trimStart();
    let i = 1, text = "";
    for (; i < s.length; i++) {
      if (s[i] !== "'") text += s[i];
      else if (s[i + 1] === "'") text += s[i++];
      else break;
    }
    v = text.trimEnd();
    tail = s.slice(i + 1);
  } else {
    const at = rest.indexOf("/");
    const raw = (at < 0 ? rest : rest.slice(0, at)).trim();
    tail = at < 0 ? "" : rest.slice(at);
    v = raw === "" ? null : raw === "T" ? true : raw === "F" ? false : NUMBER.test(raw) ? Number(raw) : raw;
  }
  const slash = tail.indexOf("/");
  return [v, slash < 0 ? "" : tail.slice(slash + 1).trim()];
}

// Cards up to END -> [cards, byte length of the header]; no END in the buffer is `short`, none in
// HEADER_BLOCKS is `header`.
export function header(bytes) {
  const cards = [], text = new TextDecoder("latin1");
  for (let off = 0; off + BLOCK <= bytes.length; off += BLOCK) {
    if (off >= HEADER_BLOCKS * BLOCK) throw new FitsError("header");
    const block = text.decode(bytes.subarray(off, off + BLOCK));
    for (let i = 0; i < BLOCK; i += CARD) {
      const line = block.slice(i, i + CARD), key = line.slice(0, 8).trim();
      if (key === "END") return [cards, off + BLOCK];
      if (!TEXT_KEYS.has(key) && line.slice(8, 10) === "= ") {
        const [v, comment] = value(line.slice(10));
        cards.push({ key, value: v, comment });
      } else if (key || line.trim()) {
        cards.push({ key, value: line.slice(8).trim(), comment: "" });
      }
    }
  }
  throw new FitsError("short");
}

export function card(cards, key) {
  return cards.find((c) => c.key === key)?.value;
}

const READ = { 8: "getUint8", 16: "getInt16", 32: "getInt32", "-32": "getFloat32", "-64": "getFloat64" };

export function parseFits(buf, { maxPixels = Infinity } = {}) {
  const bytes = new Uint8Array(buf);
  if (bytes.length < CARD || String.fromCharCode(...bytes.subarray(0, 8)) !== "SIMPLE  ") {
    throw new FitsError("notfits");
  }
  const [cards, start] = header(bytes);
  const get = (k) => card(cards, k), num = (k, d) => (typeof get(k) === "number" ? get(k) : d);
  const bitpix = get("BITPIX"), read = typeof bitpix === "number" ? READ[bitpix] : undefined;
  if (!read) throw new FitsError("bitpix");
  const w = get("NAXIS1"), h = get("NAXIS2"), planes = get("NAXIS") === 3 && get("NAXIS3") === 3 ? 3 : 1;
  if (!(get("NAXIS") === 2 || planes === 3) || !Number.isInteger(w) || !Number.isInteger(h) || w < 1 || h < 1) {
    throw new FitsError("naxis");
  }
  if (w * h > maxPixels) throw new FitsError("toobig");
  const n = w * h * planes, size = Math.abs(bitpix) / 8;
  if (start + n * size > bytes.length) throw new FitsError("short");
  const dv = new DataView(buf), data = new Float32Array(n), bzero = num("BZERO", 0), bscale = num("BSCALE", 1);
  for (let i = 0; i < n; i++) data[i] = dv[read](start + i * size) * bscale + bzero;
  return { cards, image: planes === 3 ? { w, h, data, planes } : { w, h, data } };
}
