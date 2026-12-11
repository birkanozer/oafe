"""Writes stack_look_fixture.inc, the expected numbers of core/Stack's colour JPEG pipeline (test_stack_look.cpp).

usage: uv run --no-project --with numpy --with pillow python stack_look_fixture.py
The image is the deterministic integer one test_stack_look.cpp builds (stackLookImage there, same arithmetic); the
numbers come from tools/stack_jpeg_proto.py (imported unchanged; its bilinear swapped for the binned frames' GRBG) in
three stages, all with core/Stack's colour smoothing (per Bayer cell, a 5 x 5-cell box; the JPEG always has it): t01 the stretch alone, t02 plus the background
model, t03 the whole new_pipeline (the staging asserted equal to it) with core/Stack's hot-fix rule; stage 4 the whole pipeline on the crop that a window
not at the origin covers.
"""
import os, sys
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'tools'))
import stack_jpeg_proto as proto  # noqa: E402

W, H = 416, 300  # not multiples of 96: the background grid's cells are stretched (bg_model's resize)
STEP = 6         # output pixels kept: every 6th row and column


def lcg(s):
    return (s * 1103515245 + 12345) & 0x7fffffff


def image():
    """1/256 ADU integers, as float32 ADU: background near 0 (negatives), per-colour offsets, gradient, vignette, noise,
    40 coloured stars (one at the 255 ADU cap), scattered hot pixels and two clusters."""
    phase_off = [0, 2 * 256, -256, 64]  # G, R / B, G (GRBG)
    v = np.zeros((H, W), np.int64)
    s = 1
    for y in range(H):
        for x in range(W):
            n = 0
            for _ in range(4):
                s = lcg(s); n += (s >> 16) & 0xFFF
            s = lcg(s); hot = (s >> 8) % 500 == 0
            val = -3 * 256 + phase_off[(y & 1) * 2 + (x & 1)] + x * 2 + y * 3 + ((x - 208) ** 2 + (y - 150) ** 2) // 64
            val += n // 8
            if hot:
                val += (20 + s % 60) * 256
            v[y, x] = val
    k = [1, 6, 15, 20, 15, 6, 1]
    for i in range(40):
        s = lcg(s); sx = 4 + s % (W - 8)
        s = lcg(s); sy = 4 + s % (H - 8)
        s = lcg(s); amp = 256 * (255 if i == 0 else 10 + s % 120)
        for j in range(7):
            for c in range(7):
                y, x = sy - 3 + j, sx - 3 + c
                ph = (y & 1) * 2 + (x & 1)
                cf = 5 if (ph == 1 and i % 2 == 0) or (ph == 2 and i % 2 == 1) else 4
                v[y, x] += amp * cf * k[j] * k[c] // (400 * 4)
    for (x, y) in ((100, 100), (102, 100), (200, 150), (201, 150)):  # same-colour pair, adjacent photosites
        v[y, x] += 50 * 256
    v = np.minimum(v, 255 * 256)
    return (v / 256.0).astype(np.float32)


def bilinear_grbg(x):
    h, w = x.shape; out = []
    for c in 'RGB':
        m = np.zeros((h, w), np.float32)
        if c == 'R': m[0::2, 1::2] = 1
        if c == 'G': m[0::2, 0::2] = 1; m[1::2, 1::2] = 1
        if c == 'B': m[1::2, 0::2] = 1
        v = proto.box(x * m, 3) / proto.box(m, 3)
        out.append(np.where(m > 0, x, v))
    return np.stack(out, -1)


def grid(p, g=48):
    h, w = p.shape; gh, gw = h // g, w // g
    t = p[:gh * g, :gw * g].reshape(gh, g, gw, g).transpose(0, 2, 1, 3).reshape(gh, gw, -1)
    return np.median(t, -1).astype(np.float32)


def look(a, hot, bg, smooth, hot_k=4.0, rule='proto'):
    """new_pipeline with its steps switchable (the same statements). rule 'oafe': core/Stack's hot fix (a pixel above all
    but one same-colour neighbour by hot_k sigma unless its left and right photosites hold a quarter of its excess, or
    below all but one by as much), judged on the unfixed frame."""
    a = a[:, :proto.W - proto.W % 4].copy(); fixed = 0; sig = []; cells = []
    raw = np.pad(a, 1, mode='reflect')
    for oy in (0, 1):
        for ox in (0, 1):
            p = a[oy::2, ox::2]; q = np.pad(p, 1, mode='reflect')
            nb = np.stack([q[1 + dy:1 + dy + p.shape[0], 1 + dx:1 + dx + p.shape[1]]
                           for dy in (-1, 0, 1) for dx in (-1, 0, 1) if dy or dx])
            mdn = np.median(nb, 0); s = 1.4826 * np.median(np.abs(p - mdn)); sig.append(s)
            if hot and rule == 'proto':
                bad = p > nb.max(0) + hot_k * max(s, 0.05)
                fixed += int(bad.sum()); p[bad] = mdn[bad]
            elif hot:
                srt = np.sort(nb, 0); thr = hot_k * max(s, 0.05)
                Y = np.arange(p.shape[0])[:, None] * 2 + oy + 1; X = np.arange(p.shape[1])[None, :] * 2 + ox + 1
                lit = np.minimum(raw[Y, X - 1], raw[Y, X + 1]) - mdn
                bad = ((p > srt[6] + thr) & ~(lit > 0.25 * (p - mdn))) | (p < srt[1] - thr)
                fixed += int(bad.sum()); p[bad] = mdn[bad]
            if bg:
                cells.append(grid(p)); bgv = proto.bg_model(p); a[oy::2, ox::2] = p - bgv
    rgb = proto.bilinear(a)
    med = np.median(rgb.reshape(-1, 3)[::17], 0)
    rgb -= med
    L = rgb.mean(-1)
    if smooth == 'cells':  # core/Stack: per Bayer cell R, mean G, B less the cell's luminance, 5 x 5-cell box, per cell
        c = np.stack([a[0::2, 1::2], (a[0::2, 0::2] + a[1::2, 1::2]) / 2, a[1::2, 0::2]], -1) - med
        c = c - c.mean(-1)[..., None]
        c = np.stack([proto.box(c[..., i], 5) for i in range(3)], -1)
        rgb = L[..., None] + np.repeat(np.repeat(c, 2, 0), 2, 1)
    elif smooth:
        Lb = proto.box(L, 9)
        rgb = L[..., None] + (np.stack([proto.box(rgb[..., i], 9) for i in range(3)], -1) - Lb[..., None])
    sub = L[::7, ::7]; s = 1.4826 * np.median(np.abs(sub - np.median(sub)))
    white = np.percentile(L, 99.99)
    lo, hi = -2.8 * s, max(white, 3 * s)
    m = proto.mid_for((0 - lo) / (hi - lo), 0.12)
    out = proto.mtf(m, np.clip((rgb - lo) / (hi - lo), 0, 1))
    return out, dict(fixed=fixed, hot=sig, cells=cells, med=med, sigma=s, white=white, m=m)


def u8(rgb):
    return np.clip(rgb * 255 + 0.5, 0, 255).astype(np.uint8)


def floats(xs):
    return ', '.join('%.6ff' % float(x) for x in xs)


def main():
    proto.bilinear = bilinear_grbg  # new_pipeline looks it up at call time
    a = image()
    ref, _ = proto.new_pipeline(a)
    assert np.array_equal(look(a, True, True, True)[0], ref), 'staged look() differs from new_pipeline'
    full, d3 = look(a, True, True, 'cells', rule='oafe')
    lines = ['// Written by stack_look_fixture.py (tools/stack_jpeg_proto.py on stackLookImage); do not edit.',
             'constexpr int kFixW = %d, kFixH = %d, kFixStep = %d;' % (W, H, STEP)]
    d2 = None
    for tag, (o, d) in (('1', look(a, False, False, 'cells')), ('2', look(a, False, True, 'cells')), ('3', (full, d3))):
        lines.append('constexpr float kFix%sMed[3] = {%s};' % (tag, floats(d['med'])))
        lines.append('constexpr float kFix%sSigma = %.6ff, kFix%sWhite = %.6ff, kFix%sM = %.6ff;'
                     % (tag, d['sigma'], tag, d['white'], tag, d['m']))
        if d['cells']:
            lines.append('constexpr float kFix%sCells[] = {%s};' % (tag, floats(np.concatenate([c.ravel() for c in d['cells']]))))
        if tag == '2':
            d2 = d
        if tag == '3':
            print('cells after the hot fix vs before: max diff %.4f ADU'
                  % max(float(np.abs(c3 - c2).max()) for c3, c2 in zip(d['cells'], d2['cells'])))
            lines.append('constexpr float kFix3Hot[4] = {%s};' % floats(d['hot']))
            lines.append('constexpr int kFix3Fixed = %d;' % d['fixed'])
        px = u8(o)[::STEP, ::STEP].ravel()
        lines.append('constexpr uint8_t kFix%sRgb[] = {' % tag)
        for i in range(0, len(px), 32):
            lines.append('    ' + ', '.join(str(int(v)) for v in px[i:i + 32]) + ',')
        lines.append('};')
        print('stage', tag, 'sigma %.4f white %.3f m %.4f med %s' % (d['sigma'], d['white'], d['m'], d['med']),
              'fixed', d['fixed'])
    # Stage 4: a window not at the origin (x0, y0 even; not whole cells): the prototype on the crop that is the window.
    x0, y0, x1, y1 = 16, 10, W - 20, H
    o, d = look(a[y0:y1, x0:x1], True, True, 'cells', rule='oafe')
    lines.append('constexpr int kFix4Win[4] = {%d, %d, %d, %d};' % (x0, y0, x1, y1))
    lines.append('constexpr float kFix4Med[3] = {%s};' % floats(d['med']))
    lines.append('constexpr float kFix4Sigma = %.6ff, kFix4White = %.6ff, kFix4M = %.6ff;' % (d['sigma'], d['white'], d['m']))
    lines.append('constexpr float kFix4Hot[4] = {%s};' % floats(d['hot']))
    lines.append('constexpr float kFix4Cells[] = {%s};' % floats(np.concatenate([c.ravel() for c in d['cells']])))
    px = u8(o)[::STEP, ::STEP].ravel()
    lines.append('constexpr uint8_t kFix4Rgb[] = {')
    for i in range(0, len(px), 32):
        lines.append('    ' + ', '.join(str(int(v)) for v in px[i:i + 32]) + ',')
    lines.append('};')
    print('stage 4 (window)', 'sigma %.4f white %.3f m %.4f' % (d['sigma'], d['white'], d['m']), 'cells', [c.shape for c in d['cells']])
    open(os.path.join(HERE, 'stack_look_fixture.inc'), 'w').write('\n'.join(lines) + '\n')


if __name__ == '__main__':
    main()
