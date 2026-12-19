// The compare page's Worker: holds every open image (parsed off the page's thread) and answers render and probe
// requests. Messages are { id, op, ... }; replies { id, ok: true, ... } or { id, ok: false, error }. The page's
// compare.js is the only caller; handle() is exported so the tests can drive it in node.
import { parseFits, FitsError } from "./fits.js";
import { parseJpegExif } from "./exif.js";
import { unitOf, bottomUp, weight, prepare, stats, autoStretch, toRGBA, probe } from "./imgcore.js";
import { measure } from "./measure.js";

const imgs = new Map();
let next = 1;
const AS_STORED = { black: 0, mid: 0.5, white: 255 }; // mtf(0.5, x) = x: a JPEG's 0-255 values drawn unchanged
const SITE = /^SITE(LAT|LONG)$/i; // the user's location: dropped at the door, never sent to the page

// The pixel count from the JPEG's SOF marker, read before the decode so a huge photo is refused undecoded; null when
// none comes before the image data.
function jpegPixels(b) {
  for (let p = 2; p + 9 <= b.length && b[p] === 0xFF;) {
    const m = b[p + 1];
    if (m === 0xFF) { p++; continue; } // fill byte
    if (m === 0xD8 || m === 0x01 || (m >= 0xD0 && m <= 0xD7)) { p += 2; continue; } // no length
    if (m === 0xD9 || m === 0xDA) return null;
    if (m >= 0xC0 && m <= 0xCF && m !== 0xC4 && m !== 0xC8 && m !== 0xCC) {
      return ((b[p + 5] << 8) | b[p + 6]) * ((b[p + 7] << 8) | b[p + 8]);
    }
    p += 2 + ((b[p + 2] << 8) | b[p + 3]);
  }
  return null;
}

// A JPEG as 8-bit planar RGB (the same layout as a prepared FITS, so render and probe need no second path).
async function decodeJpeg(buf, maxPixels) {
  if (jpegPixels(new Uint8Array(buf)) > maxPixels) throw new FitsError("toobig");
  let bmp;
  try {
    bmp = await createImageBitmap(new Blob([buf], { type: "image/jpeg" }));
  } catch (e) {
    throw new FitsError("jpeg");
  }
  const w = bmp.width, h = bmp.height, n = w * h;
  if (n > maxPixels) {
    bmp.close();
    throw new FitsError("toobig");
  }
  const cx = new OffscreenCanvas(w, h).getContext("2d");
  cx.drawImage(bmp, 0, 0);
  bmp.close();
  const px = cx.getImageData(0, 0, w, h).data, data = new Uint8Array(3 * n);
  for (let i = 0; i < n; i++) {
    data[i] = px[i * 4];
    data[n + i] = px[i * 4 + 1];
    data[2 * n + i] = px[i * 4 + 2];
  }
  return { w, h, ch: 3, data };
}

function view(im) {
  if (im.kind === "fits") {
    im.prep = prepare(im.image, im.cards, { bayer: im.bayer, flip: im.flip });
    im.stats = stats(im.prep);
    im.auto = autoStretch(im.stats);
  }
  const { w, h, ch } = im.prep;
  return { w, h, ch, stats: im.stats, auto: im.auto, flip: im.flip,
    cost: w * h * (im.kind === "fits" ? weight(im.image, im.cards, im.bayer) : 1) };
}

// The view window `crop` (image pixels, may reach past the image) drawn as exactly outW x outH RGBA; the part
// outside the image stays transparent.
function render(im, crop, outW, outH, stretch) {
  const { w, h } = im.prep, scale = outW / crop.w, out = new Uint8ClampedArray(outW * outH * 4);
  const x0 = Math.max(0, Math.floor(crop.x)), x1 = Math.min(w, Math.ceil(crop.x + crop.w));
  const y0 = Math.max(0, Math.floor(crop.y)), y1 = Math.min(h, Math.ceil(crop.y + outH / scale));
  if (x1 > x0 && y1 > y0) {
    const s = im.kind === "fits" ? stretch : AS_STORED;
    const part = toRGBA(im.prep, s, { x: x0, y: y0, w: x1 - x0, h: y1 - y0 }, scale);
    const pw = Math.max(1, Math.round((x1 - x0) * scale)), ph = part.length / 4 / pw;
    const dx = Math.round((x0 - crop.x) * scale), dy = Math.round((y0 - crop.y) * scale);
    const a = Math.max(0, -dx), b = Math.min(pw, outW - dx);
    for (let r = Math.max(0, -dy); r < ph && dy + r < outH && b > a; r++) {
      out.set(part.subarray((r * pw + a) * 4, (r * pw + b) * 4), ((dy + r) * outW + dx + a) * 4);
    }
  }
  return new ImageData(out, outW, outH);
}

async function run(msg) {
  const im = imgs.get(msg.img);
  if (msg.op !== "add" && msg.op !== "probe" && !im) throw new FitsError("noimg");
  switch (msg.op) {
    case "add": {
      const head = new Uint8Array(msg.buf, 0, Math.min(2, msg.buf.byteLength));
      let add;
      if (head[0] === 0xFF && head[1] === 0xD8) {
        const { fields } = parseJpegExif(msg.buf);
        add = { kind: "jpeg", fields, unit: "display", cls: null, flip: false,
          prep: await decodeJpeg(msg.buf, msg.maxPixels), stats: null, auto: null };
      } else {
        const { cards, image } = parseFits(msg.buf, { maxPixels: msg.maxPixels });
        const kept = cards.filter((c) => !SITE.test(c.key)), u = unitOf(kept);
        // refused before prepare() allocates the debayered copy
        if (image.w * image.h * weight(image, kept) > (msg.maxCost ?? Infinity)) throw new FitsError("toobig");
        add = { kind: "fits", cards: kept, image, unit: u.unit, cls: u.cls, bayer: "auto", flip: bottomUp(kept) };
      }
      const v = view(add), img = next++;
      imgs.set(img, add);
      return { img, kind: add.kind, ...v, unit: add.unit, cls: add.cls,
        ...(add.kind === "fits" ? { cards: add.cards } : { fields: add.fields }) };
    }
    case "set":
      if (msg.bayer !== undefined) im.bayer = msg.bayer;
      if (msg.flip !== undefined) im.flip = msg.flip;
      return view(im);
    case "render": {
      const rgba = render(im, msg.crop, msg.outW, msg.outH, msg.stretch);
      return [{ rgba }, [rgba.data.buffer]];
    }
    case "probe": {
      const per = [];
      for (const [img, it] of imgs) {
        const { w, h } = it.prep, at = (r, n) => Math.min(n - 1, Math.max(0, Math.floor(r * n)));
        per.push({ img, ...probe(it.prep, at(msg.x, w), at(msg.y, h)), unit: it.unit });
      }
      return { per };
    }
    case "measure": { // the star measures (measure.js) on the file's own mosaic; a JPEG (stretched) gets none
      if (im.kind !== "fits") return { meas: null };
      const num = (k) => { const v = im.cards.find((c) => c.key === k)?.value; return typeof v === "number" ? v : null; };
      const u = unitOf(im.cards), bias = num("BITPIX") === -32 ? Math.max(0, num("OAFEBIAS") ?? 0) : 0;
      const bayer = weight(im.image, im.cards, im.bayer) === 2;
      return { meas: measure(im.image, {
        bayer, unit: u.scale, scale: num("PIXSCALE"), exp: num("EXPTIME"),
        // the Link's rule: a raw level of 250 is saturated (a calibrated stack has its bias taken off); else the top 2 %
        satLevel: u.unit === "adu" ? 250 - bias : 0.98 * im.stats.max,
        // SKYZP is per 2x2 cell sum: no magnitude on a mosaic shown as mono
        zp: bayer && String(im.cards.find((c) => c.key === "SKYMETH")?.value ?? "").trim() === "oafe-sky 1" ? num("SKYZP") : null,
      }) };
    }
    case "drop":
      imgs.delete(msg.img);
      return {};
    default:
      throw new FitsError("op");
  }
}

export async function handle(msg) {
  try {
    const r = await run(msg), [body, transfer] = Array.isArray(r) ? r : [r, []];
    postMessage({ id: msg.id, ok: true, ...body }, transfer);
  } catch (e) {
    postMessage({ id: msg.id, ok: false, error: typeof e.code === "string" ? e.code : "read" });
  }
}

if (typeof WorkerGlobalScope !== "undefined") {
  onmessage = (e) => handle(e.data);
  postMessage({ ready: typeof OffscreenCanvas === "function" && typeof createImageBitmap === "function" });
}
