"""Prototype of the stack JPEG fixes (BACKLOG "Stack JPEG quality"): the Link's JPEG today against the proposed one.

usage: python stack_jpeg_proto.py <card copy root> <out dir> [--darks <dir with <exp>s_x<gain>.fits>] [--only <name part>]
Needs numpy and pillow (`uv run --no-project --with numpy --with pillow python stack_jpeg_proto.py ...`).
For every session's stack.fits writes <session>_old.jpg (the Link's pipeline today: stretch and grey-world blacks from
the 4x4-binned preview, applied to the full bilinear image) and <session>_new.jpg (hot pixels replaced from their 8
same-colour neighbours, per-channel background model subtracted, full-size luminance with smoothed colour, stretch
measured on the full image: black -2.8 sigma, background at 12 %, white at 99.99 %). With --darks, _old_dark /
_new_dark instead: sessions whose frames are present are re-stacked frame by frame at the logged shifts with the dark
subtracted per frame (the re-stack matches the Link's stack.fits exactly), else the dark comes off stack.fits.
"""
import os, re, sys
import numpy as np
from PIL import Image

H, W = 1920, 2556


def fits_header(raw):
    cards, off = {}, 0
    while True:
        blk = raw[off:off + 2880].decode('ascii', 'replace'); off += 2880
        for i in range(0, 2880, 80):
            c = blk[i:i + 80]
            if c.startswith('END'):
                return cards, off
            if '=' in c[:10]:
                cards[c[:8].strip()] = c[10:].split('/')[0].strip().strip("'").strip()


def load_fits_adu(path):
    """8-bit sensor ADU as float32 (stacks: float 0..1 * 255, frames: uint16 << 8)."""
    raw = open(path, 'rb').read()
    h, off = fits_header(raw)
    w, hh, bp = int(h['NAXIS1']), int(h['NAXIS2']), int(h['BITPIX'])
    if bp == -32:
        a = np.frombuffer(raw[off:off + w * hh * 4], '>f4').reshape(hh, w).astype(np.float32) * 255
    else:
        a = (np.frombuffer(raw[off:off + w * hh * 2], '>i2').reshape(hh, w).astype(np.float32) + 32768) / 256
    return a, h


def box(x, k):
    p = k // 2
    y = np.pad(x, ((p, p), (0, 0)), mode='reflect'); c = np.cumsum(y, 0, dtype=np.float64)
    c = np.vstack([np.zeros((1, y.shape[1])), c]); y = (c[k:] - c[:-k]) / k
    y = np.pad(y, ((0, 0), (p, p)), mode='reflect'); c = np.cumsum(y, 1, dtype=np.float64)
    c = np.hstack([np.zeros((y.shape[0], 1)), c]); return ((c[:, k:] - c[:, :-k]) / k).astype(np.float32)


def bilinear(x):  # BGGR
    h, w = x.shape; out = []
    for c in 'RGB':
        m = np.zeros((h, w), np.float32)
        if c == 'B': m[0::2, 0::2] = 1
        if c == 'G': m[0::2, 1::2] = 1; m[1::2, 0::2] = 1
        if c == 'R': m[1::2, 1::2] = 1
        v = box(x * m, 3) / box(m, 3)
        out.append(np.where(m > 0, x, v))
    return np.stack(out, -1)


def mtf(m, x):
    return np.where(x <= 0, 0, (m - 1) * x / ((2 * m - 1) * x - m))


def mid_for(xm, t):
    return 0.5 if not (0 < xm < t) else xm * (t - 1) / (2 * t * xm - t - xm)


def old_pipeline(a):
    """The Link today: stretch + grey-world blacks from the 4x4-binned preview, applied to the full bilinear image."""
    a = a[:, :W - W % 4]; h, w = a.shape
    R, G, B = a[1::2, 1::2], (a[0::2, 1::2] + a[1::2, 0::2]) / 2, a[0::2, 0::2]
    pr = np.stack([R, G, B], -1).reshape(h // 4, 2, w // 4, 2, 3).mean((1, 3))
    blk = np.median(pr.reshape(-1, 3), 0)
    pr = pr - blk + blk[1]
    lum = pr.mean(-1)
    lo, hi, med = np.percentile(lum, 0.1), np.percentile(lum, 99.95), np.median(lum)
    hi = max(hi, lo + 1 / 16)
    m = mid_for(min(1, max(0, (med - lo) / (hi - lo))), 0.25)
    full = bilinear(a) - blk + blk[1]
    return mtf(m, np.clip((full - lo) / (hi - lo), 0, 1)), 'black %.1f white %.1f mid %.3f' % (lo, hi, m)


def bg_model(p, g=48):
    h, w = p.shape; gh, gw = h // g, w // g
    t = p[:gh * g, :gw * g].reshape(gh, g, gw, g).transpose(0, 2, 1, 3).reshape(gh, gw, -1)
    md = np.median(t, -1).astype(np.float32)
    return np.asarray(Image.fromarray(md).resize((w, h), Image.BILINEAR))


def new_pipeline(a, hot_k=4.0):
    a = a[:, :W - W % 4].copy(); fixed = 0
    for oy in (0, 1):
        for ox in (0, 1):
            p = a[oy::2, ox::2]; q = np.pad(p, 1, mode='reflect')
            nb = np.stack([q[1 + dy:1 + dy + p.shape[0], 1 + dx:1 + dx + p.shape[1]]
                           for dy in (-1, 0, 1) for dx in (-1, 0, 1) if dy or dx])
            mdn = np.median(nb, 0); s = 1.4826 * np.median(np.abs(p - mdn))
            bad = p > nb.max(0) + hot_k * max(s, 0.05)  # brighter than all 8 same-colour neighbours: one hot pixel
            fixed += int(bad.sum()); p[bad] = mdn[bad]
            bgv = bg_model(p); a[oy::2, ox::2] = p - bgv
    rgb = bilinear(a)
    rgb -= np.median(rgb.reshape(-1, 3)[::17], 0)
    L = rgb.mean(-1); Lb = box(L, 9)
    rgb = L[..., None] + (np.stack([box(rgb[..., i], 9) for i in range(3)], -1) - Lb[..., None])
    sub = L[::7, ::7]; s = 1.4826 * np.median(np.abs(sub - np.median(sub)))
    lo, hi = -2.8 * s, max(np.percentile(L, 99.99), 3 * s)
    m = mid_for((0 - lo) / (hi - lo), 0.12)
    return mtf(m, np.clip((rgb - lo) / (hi - lo), 0, 1)), 'hot fixed %d, sigma %.2f, white %.1f, mid %.3f' % (fixed, s, hi, m)


def save(rgb, path):
    Image.fromarray(np.clip(rgb * 255 + 0.5, 0, 255).astype(np.uint8)).save(path, quality=92)


def restack_frames(sdir, dark):
    """Mean of the frames at the logged shifts (frame k contributes frame[y+dy, x+dx]); dark at the frame's pixels."""
    log = open(os.path.join(sdir, 'session.txt'), encoding='utf-8', errors='replace').read()
    shifts = {int(k): (int(dx), int(dy)) for k, dx, dy in re.findall(r'^(\d{4}) t=.* dx=(-?\d+) dy=(-?\d+)', log, re.M)}
    acc = np.zeros((H, W), np.float64); cnt = np.zeros((H, W), np.float64)
    for k in sorted(shifts):
        f = os.path.join(sdir, '%04d.fits' % k)
        if not os.path.exists(f):
            return None
        a, _ = load_fits_adu(f)
        if dark is not None:
            a = a - dark
        dx, dy = shifts[k]
        ys, xs = slice(max(0, -dy), H - max(0, dy)), slice(max(0, -dx), W - max(0, dx))
        yd, xd = slice(max(0, dy), H - max(0, -dy)), slice(max(0, dx), W - max(0, -dx))
        acc[ys, xs] += a[yd, xd]; cnt[ys, xs] += 1
    return (acc / np.maximum(cnt, 1)).astype(np.float32)


def main():
    root, out = sys.argv[1], sys.argv[2]
    darks = sys.argv[sys.argv.index('--darks') + 1] if '--darks' in sys.argv else None
    only = sys.argv[sys.argv.index('--only') + 1] if '--only' in sys.argv else None
    os.makedirs(out, exist_ok=True)
    for dp, dn, fn in sorted(os.walk(root)):
        if 'stack.fits' not in fn or os.path.abspath(dp).startswith(os.path.abspath(out)):
            continue
        name = os.path.basename(dp)
        if only and only not in name:
            continue
        st, h = load_fits_adu(os.path.join(dp, 'stack.fits'))
        if h.get('IMAGETYP') == 'DARK':
            continue
        has_frames = os.path.exists(os.path.join(dp, '0001.fits'))
        variants = [('', None)]
        if darks:
            exp = int(round(float(h['EXPTIME']))); gain = int(h['GAIN'])
            df = os.path.join(darks, '%ds_x%d.fits' % (exp, gain))
            if os.path.exists(df):
                variants = [('_dark', load_fits_adu(df)[0])]
            else:
                print(name, 'no dark', os.path.basename(df)); continue
        for tag, dark in variants:
            if dark is None:
                a = st
            elif has_frames:
                a = restack_frames(dp, dark); how = 'frames'
            else:
                a = st - dark; how = 'stack'
            if dark is not None:
                a = a + float(np.median(dark))  # keep a pedestal so the old pipeline's percentiles stay positive
            o, oi = old_pipeline(a); save(o, os.path.join(out, name + '_old' + tag + '.jpg'))
            n, ni = new_pipeline(a); save(n, os.path.join(out, name + '_new' + tag + '.jpg'))
            print(name + tag, ('(dark from ' + how + ')') if dark is not None else '', '| old:', oi, '| new:', ni, flush=True)


if __name__ == '__main__':
    main()
