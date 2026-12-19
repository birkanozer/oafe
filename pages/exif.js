// JPEG EXIF reader for the compare page: the fields the OAFE Link writes (firmware/link/src/core/Exif.cpp) and the
// KEY=value pairs in its UserComment. The GPS IFD is never read and SITELAT/SITELONG never returned. The file is
// untrusted: every read stays inside the TIFF block (a DataView over it), and a read past it stops the parse with the
// fields read so far; parseJpegExif never throws.

const IFD0 = { 0x010E: "ImageDescription", 0x010F: "Make", 0x0110: "Model", 0x0131: "Software", 0x0132: "DateTime" };
const EXIF = {
  0x829A: "ExposureTime", 0x8827: "ISOSpeedRatings", 0x9003: "DateTimeOriginal", 0x920A: "FocalLength",
  0xA002: "PixelXDimension", 0xA003: "PixelYDimension",
};
const SIZE = { 1: 1, 2: 1, 3: 2, 4: 4, 5: 8, 7: 1 }; // TIFF type -> bytes per item
const NUMBER = /^[+-]?(\d+\.?\d*|\.\d+)([eE][+-]?\d+)?$/;
const HIDDEN = new Set(["SITELAT", "SITELONG"]);

// The APP1 "Exif" segment's TIFF block as a DataView, or null (needs the 6-byte header and the 8-byte TIFF header).
function tiffBlock(buf) {
  const b = new Uint8Array(buf);
  if (b[0] !== 0xFF || b[1] !== 0xD8) return null;
  for (let p = 2; p + 4 <= b.length && b[p] === 0xFF;) {
    const marker = b[p + 1];
    if (marker === 0xFF) {
      p++; // fill byte
    } else if (marker === 0xD8 || marker === 0x01 || (marker >= 0xD0 && marker <= 0xD7)) {
      p += 2; // no length
    } else if (marker === 0xDA || marker === 0xD9) {
      return null; // the image data: no Exif before it
    } else {
      const len = (b[p + 2] << 8) | b[p + 3], end = Math.min(p + 2 + len, b.length);
      if (len < 2) return null;
      if (marker === 0xE1 && end - (p + 10) >= 8 && String.fromCharCode(...b.subarray(p + 4, p + 10)) === "Exif\0\0") {
        return new DataView(buf, p + 10, end - (p + 10));
      }
      p += 2 + len;
    }
  }
  return null;
}

// "KEY=value KEY=value": a value runs to the next KEY= (after a space, comma or any non-name character), so
// "OBJCTRA=05 35 17.3" keeps its spaces and "GAIN=4,SITELAT=41.0" never carries the site.
function pairs(raw) {
  const comment = raw.replace(/\0/g, ""), out = [];
  const marks = [...comment.matchAll(/(?:^|[^A-Za-z0-9_-])([A-Za-z][A-Za-z0-9_-]*)=/g)];
  marks.forEach((m, i) => {
    const v = comment.slice(m.index + m[0].length, marks[i + 1]?.index).trim();
    if (v && !HIDDEN.has(m[1].toUpperCase())) out.push({ key: m[1], value: NUMBER.test(v) ? Number(v) : v });
  });
  return out;
}

export function parseJpegExif(buf) {
  const fields = [];
  try {
    const dv = tiffBlock(buf);
    if (!dv) return { fields };
    const order = String.fromCharCode(dv.getUint8(0), dv.getUint8(1)), le = order === "II";
    const u16 = (o) => dv.getUint16(o, le), u32 = (o) => dv.getUint32(o, le);
    if ((order !== "II" && order !== "MM") || u16(2) !== 42) return { fields };
    const text = (o, len) => {
      if (o < 0 || len < 0 || o + len > dv.byteLength) throw new RangeError("outside the TIFF block");
      return String.fromCharCode(...new Uint8Array(dv.buffer, dv.byteOffset + o, len));
    };
    const number = (type, o) => {
      return type === 3 ? u16(o) : type === 4 ? u32(o) : type === 5 ? u32(o) / u32(o + 4) : undefined;
    };
    let exifAt = 0, comment = "";
    const entry = (tag, type, count, o, names) => {
      if (tag === 0x8769 && names === IFD0) {
        exifAt = u32(o);
      } else if (tag === 0x9286 && type === 7 && count >= 8 && text(o, 8) === "ASCII\0\0\0") {
        comment = text(o + 8, count - 8);
      } else if (names[tag] && type === 2) {
        const s = text(o, count).split("\0")[0].trim();
        if (s) fields.push({ key: names[tag], value: s });
      } else if (names[tag] && Number.isFinite(number(type, o))) {
        fields.push({ key: names[tag], value: number(type, o) });
      }
    };
    // One IFD: `entry(tag, type, count, offset of the value, names)` for every entry.
    const walk = (at, names) => {
      for (let i = 0, n = u16(at); i < n; i++) {
        const e = at + 2 + 12 * i, type = u16(e + 2), count = u32(e + 4);
        entry(u16(e), type, count, (SIZE[type] ?? 0) * count <= 4 ? e + 8 : u32(e + 8), names);
      }
    };
    walk(u32(4), IFD0);
    if (exifAt) walk(exifAt, EXIF);
    fields.push(...pairs(comment));
  } catch {
    // a cut or crafted file: keep what was read
  }
  return { fields };
}
