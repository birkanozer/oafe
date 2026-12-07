"""Dark subtraction test tool (prototype, PC only): re-stacks each session's RAW frames with several dark treatments.

usage: dark_sub_proto.py <card root> <darks dir> <out dir> [--only <name part>] [--darkframes <dir>] [--sigclip]
                         [--variants a,b,c] [--T 5]
       dark_sub_proto.py --selftest [<out dir>]
Run: `uv run --no-project --with numpy --with pillow python -B firmware/link/tools/dark_sub_proto.py ...`.

Every session folder under <card root> with stack.fits and its frames is re-stacked at the shifts in session.txt (the
convention of stack_jpeg_proto.restack_frames) with each variant applied per frame in sensor coordinates, then run
through stack_jpeg_proto.new_pipeline to <out>/<session>_<variant>.jpg. The master is <darks dir>/<exp>s_x<gain>.fits
(the Link's mean of the dark frames; a session with none is skipped). Variants:
  none             no dark
  sub              frame - master
  scaled           frame - (ped + k*(master - ped)), ped = median(master), k fitted per session (clamped to [0, 2]) by
                   least squares on the master's hottest 0.1 % (star-free, unsaturated): the light's excess over its 8
                   same-colour neighbours' median against the master's, in sensor coordinates (unshifted frame mean)
  cosmetic         no subtraction; the master's hot map (excess over its same-colour neighbours > T robust sigma) is
                   replaced in every frame by the median of the 8 same-colour neighbours not in the map
  scaled+cosmetic  scaled, then cosmetic
  with --darkframes (a folder searched for a dark run named ..._<exp>s_x<gain>_n<N> with its frames):
  sub_median, scaled_median, sub_clipmean, scaled_clipmean: the same with a median / 3-sigma clipped mean master
--sigclip: the frames are combined by a 3-sigma clipped mean around the per-pixel median (sigma 1.4826*MAD, at least
0.5 ADU) instead of the mean; outputs get a _sigclip suffix. Metrics (all on the re-stacked CFA, before new_pipeline,
which repairs isolated hot pixels itself; star mask and star list from `none`, the master's defects left out because
this camera's hot-pixel pairs look like small stars) go to metrics.csv and the console: hot / cold (brighter / darker
than all 8 same-colour neighbours by > 5 robust sigma, off stars), bg_sigma and bg_level (star-free 64x64 tiles),
star_flux (7x7 boxes on the 30 brightest unsaturated stars, ratio to none; nan with no star), clipped_low (<= 0; also
counts a master black level above the light's, read it with bg_level), k, map_frac (cosmetic map share).
Nothing here writes to the card copy or the repo; keep <out dir> outside both.
"""
import argparse, csv, os, re, sys, warnings

sys.dont_write_bytecode = True
import numpy as np
from PIL import Image, ImageDraw

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from stack_jpeg_proto import load_fits_adu, box, bg_model, new_pipeline, save  # noqa: E402

PLANES = ((0, 0), (0, 1), (1, 0), (1, 1))
BASE = ['none', 'sub', 'scaled', 'cosmetic', 'scaled+cosmetic']
FROM_FRAMES = ['sub_median', 'scaled_median', 'sub_clipmean', 'scaled_clipmean']
MARGIN = 4  # px left out of the metrics at the edges (shifted frames leave uncovered borders)


def valid_w(shape):
    return 2553 if shape[1] == 2556 else shape[1]  # the RAW's last 3 columns are invalid


def rsig(x):
    x = x[np.isfinite(x)]
    return 1.4826 * float(np.median(np.abs(x - np.median(x)))) if x.size else 0.0


def nb8(p):
    q = np.pad(p, 1, mode='reflect')
    return np.stack([q[1 + dy:1 + dy + p.shape[0], 1 + dx:1 + dx + p.shape[1]]
                     for dy in (-1, 0, 1) for dx in (-1, 0, 1) if dy or dx])


def med8(a):
    """Median of the 8 same-colour neighbours (BGGR planes, step 2)."""
    out = np.empty(a.shape, np.float32)
    for oy, ox in PLANES:
        out[oy::2, ox::2] = np.median(nb8(a[oy::2, ox::2].astype(np.float32)), 0)
    return out


def exp_text(e):  # core/Session sessionExpText
    m = int(round(e * 1000))
    return str(m // 1000) if m % 1000 == 0 else ('%d.%03d' % (m // 1000, m % 1000)).rstrip('0')


# ---------- stacking ----------

def slices(dx, dy, H, W):
    ys, xs = slice(max(0, -dy), H - max(0, dy)), slice(max(0, -dx), W - max(0, dx))
    yd, xd = slice(max(0, dy), H - max(0, -dy)), slice(max(0, dx), W - max(0, -dx))
    return ys, xs, yd, xd


def clip_combine(L, kappa=3.0, floor=0.5, rows=64):
    """Per pixel: mean of the values within kappa*sigma of the median (sigma = 1.4826*MAD, >= floor); NaN = no data."""
    H, W = L[0].shape; out = np.zeros((H, W), np.float32)
    with warnings.catch_warnings():
        warnings.simplefilter('ignore', RuntimeWarning)
        for r0 in range(0, H, rows):
            c = np.stack([b[r0:r0 + rows] for b in L]).astype(np.float32)
            md = np.nanmedian(c, 0)
            s = np.maximum(1.4826 * np.nanmedian(np.abs(c - md), 0), floor)
            c = np.where(np.abs(c - md) <= kappa * s, c, np.nan)
            out[r0:r0 + rows] = np.nan_to_num(np.nanmean(c, 0))
    return out


def restack(frames, shifts, fn, sigclip):
    """Frame k contributes fn(frame)[y+dy, x+dx] at stack (y, x); fn runs in sensor coordinates."""
    H, W = frames[0].shape
    if not sigclip:
        acc = np.zeros((H, W), np.float64); cnt = np.zeros((H, W), np.float64)
        for a, (dx, dy) in zip(frames, shifts):
            ys, xs, yd, xd = slices(dx, dy, H, W); b = fn(a)
            acc[ys, xs] += b[yd, xd]; cnt[ys, xs] += 1
        return (acc / np.maximum(cnt, 1)).astype(np.float32)
    L = []
    for a, (dx, dy) in zip(frames, shifts):
        ys, xs, yd, xd = slices(dx, dy, H, W); b = np.full((H, W), np.nan, np.float32)
        b[ys, xs] = fn(a)[yd, xd]; L.append(b)
    return clip_combine(L)


def median_master(frames, rows=64):
    H, W = frames[0].shape; out = np.empty((H, W), np.float32)
    for r0 in range(0, H, rows):
        out[r0:r0 + rows] = np.median(np.stack([f[r0:r0 + rows] for f in frames]).astype(np.float32), 0)
    return out


# ---------- dark models ----------

def star_resid(a):
    """Single hot pixels repaired (as new_pipeline), 3x3-smoothed, background-subtracted; and its robust sigma."""
    f = a.astype(np.float32, copy=True)
    for oy, ox in PLANES:
        p = f[oy::2, ox::2]; nb = nb8(p); md = np.median(nb, 0); s = rsig((p - md)[::2, ::2])
        bad = p > nb.max(0) + 4 * max(s, 0.05); p[bad] = md[bad]
    s = box(f, 3); r = s - bg_model(s)
    return r, max(rsig(r[::3, ::3]), 1e-3)


def defect_map(master, floor):
    """What the star detector would take for a star in the master (on this camera: pairs and clusters of hot pixels),
    response > 10 sigma and > floor (the light's star threshold / 4: shows as a star in a light for any k up to 4)."""
    rm, sm = star_resid(master)
    return box((rm > max(10 * sm, floor)).astype(np.float32), 3) > 0.5 / 9


def star_mask(r, sig, thr, dil, defects=None):
    """Stars: star_resid above thr sigma, the master's defects left out, dilated; and the residual with them zeroed."""
    if defects is not None:
        r = np.where(defects, 0, r)
    return box((r > thr * sig).astype(np.float32), dil) > 0.5 / (dil * dil), r


def fit_k(lmean, master, smask):
    """k of light ~ ped + k*(master - ped) on the master's hottest 0.1 %; returns k (clamped), ped, pixels used."""
    ped = float(np.median(master))
    ok = (~smask) & (master < 250) & (lmean < 250); ok[:, valid_w(master.shape):] = False
    ex = master - ped
    sel = ok & (ex >= np.percentile(ex[ok], 99.9))
    x = (master - med8(master))[sel].astype(np.float64); y = (lmean - med8(lmean))[sel].astype(np.float64)
    base = x > 0; keep = base.copy(); k = 0.0
    for _ in range(4):
        if keep.sum() < 3:
            break
        k = float((x[keep] * y[keep]).sum() / (x[keep] ** 2).sum())
        res = y - k * x; s = max(rsig(res[keep]), 1e-3)
        keep = base & (np.abs(res) <= 3 * s)
    return min(2.0, max(0.0, k)), ped, int(keep.sum())


def hot_map(master, T):
    d = master - med8(master); vw = valid_w(master.shape)
    s = max(rsig(d[:, :vw][::3, ::3]), 0.05)
    m = d > T * s; m[:, vw:] = False
    return m


class Cosmetic:
    """Replace the map's pixels by the median of their 8 same-colour neighbours that are not in the map."""

    def __init__(self, m):
        H, W = m.shape; self.ys, self.xs = np.nonzero(m)
        offs = [(dy, dx) for dy in (-2, 0, 2) for dx in (-2, 0, 2) if dy or dx]
        ref = lambda v, n: np.where(v < 0, -v, np.where(v >= n, 2 * (n - 1) - v, v))  # keeps the colour (even n)
        self.ny = np.stack([ref(self.ys + dy, H) for dy, dx in offs]); self.nx = np.stack([ref(self.xs + dx, W) for dy, dx in offs])
        self.free = ~m[self.ny, self.nx]

    def __call__(self, a):
        a = a.astype(np.float32, copy=True)
        if not self.ys.size:
            return a
        v = a[self.ny, self.nx]
        with warnings.catch_warnings():
            warnings.simplefilter('ignore', RuntimeWarning)
            md = np.nanmedian(np.where(self.free, v, np.nan), 0)
        a[self.ys, self.xs] = np.where(np.isnan(md), np.median(v, 0), md)
        return a


# ---------- metrics ----------

def region(shape):
    r = np.zeros(shape, bool); vw = valid_w(shape)
    r[MARGIN:shape[0] - MARGIN, MARGIN:vw - MARGIN] = True
    return r


def plane_resid(st):
    r = np.empty(st.shape, np.float32)
    for oy, ox in PLANES:
        p = st[oy::2, ox::2]; r[oy::2, ox::2] = p - bg_model(p)
    return r


def find_stars(st0, r, sig, reg, n=30, sat=240.0, sep=15):
    H, W = r.shape; q = np.pad(r, 2, mode='edge'); mx = r.copy()
    for dy in range(-2, 3):
        for dx in range(-2, 3):
            mx = np.maximum(mx, q[2 + dy:2 + dy + H, 2 + dx:2 + dx + W])
    e = 32 if H >= 1000 else 12; inner = np.zeros_like(reg); inner[e:H - e, e:valid_w(r.shape) - e] = True
    ys, xs = np.nonzero((r >= mx) & (r > 10 * sig) & inner)
    stars = []
    for i in np.argsort(-r[ys, xs]):
        y, x = int(ys[i]), int(xs[i])
        if any(abs(y - a) < sep and abs(x - b) < sep for a, b in stars):
            continue
        if st0[y - 4:y + 5, x - 4:x + 5].max() >= sat:
            continue
        stars.append((y, x))
        if len(stars) >= n:
            break
    return stars


def metrics(st, ref):
    """ref: star mask, stars, region and tile size taken from `none`."""
    smask, stars, reg, t = ref['smask'], ref['stars'], ref['reg'], ref['tile']
    hot = cold = 0
    for oy, ox in PLANES:
        p = st[oy::2, ox::2]; nb = nb8(p); md = np.median(nb, 0)
        s = max(rsig((p - md)[::2, ::2]), 0.05)
        ok = reg[oy::2, ox::2] & ~smask[oy::2, ox::2]
        hot += int(((p > nb.max(0) + 5 * s) & ok).sum()); cold += int(((p < nb.min(0) - 5 * s) & ok).sum())
    res = plane_resid(st); sig, lev = [], []
    for y in range(0, st.shape[0] - t + 1, t):
        for x in range(0, valid_w(st.shape) - t + 1, t):
            if smask[y:y + t, x:x + t].any() or not reg[y:y + t, x:x + t].all():
                continue
            sig.append(rsig(res[y:y + t, x:x + t])); lev.append(float(np.median(st[y:y + t, x:x + t])))
    flux = float(sum(res[y - 3:y + 4, x - 3:x + 4].sum() for y, x in stars))
    return dict(hot=hot, cold=cold, bg_sigma=float(np.median(sig)) if sig else float('nan'),
                bg_level=float(np.median(lev)) if lev else float('nan'), flux=flux,
                clipped_low=float((st[reg] <= 0).mean()))


# ---------- one session ----------

def crop_boxes(shape, hm, c):
    H, vw = shape[0], valid_w(shape)
    boxes = [('centre', H // 2 - c // 2, vw // 2 - c // 2), ('corner', H - c - 8, vw - c - 8)]
    ii = np.pad(np.cumsum(np.cumsum(hm.astype(np.int32), 0), 1), ((1, 0), (1, 0)))
    best, by, bx = -1, 8, 8
    for y in range(8, H - c - 8, max(1, c // 12)):
        for x in range(8, vw - c - 8, max(1, c // 12)):
            v = ii[y + c, x + c] - ii[y, x + c] - ii[y + c, x] + ii[y, x]
            if v > best:
                best, by, bx = v, y, x
    boxes.append(('hottest (%d)' % best, by, bx))
    return boxes


def crop_sheet(rows, boxes, c, path):
    lab = 170; sheet = Image.new('RGB', (lab + 3 * (c + 4), 18 + len(rows) * (c + 4)), (20, 20, 20))
    d = ImageDraw.Draw(sheet)
    for j, (bn, y, x) in enumerate(boxes):
        d.text((lab + j * (c + 4) + 4, 3), '%s y%d x%d' % (bn, y, x), fill=(230, 230, 230))
    for i, (label, img) in enumerate(rows):
        oy = 18 + i * (c + 4); d.text((6, oy + 6), label, fill=(230, 230, 230))
        for j, (bn, y, x) in enumerate(boxes):
            sheet.paste(Image.fromarray(img[y:y + c, x:x + c]), (lab + j * (c + 4), oy))
    sheet.save(path, quality=92)


def process(name, frames, shifts, master, dframes, variants, sigclip, T, out, verbose=True):
    """Returns metric rows (dicts). frames: sensor frames (uint8 or float32); dframes: dark frames or None."""
    sfx = '_sigclip' if sigclip else ''
    small = frames[0].shape[0] < 1000
    dil, tile = (7, 32) if small else (15, 64)
    lmean = np.zeros(frames[0].shape, np.float32)  # sensor coordinates (no shifts): where the hot pixels are
    for f in frames:
        lmean += f
    lmean /= len(frames)
    rl, sl = star_resid(lmean)
    defects = defect_map(master, 10 * sl / 4)
    kmask = star_mask(rl, sl, 5, dil, defects)[0]
    masters = {'': master}
    if dframes is not None:
        masters['_median'] = median_master(dframes)
        masters['_clipmean'] = clip_combine(dframes)
    hm = hot_map(master, T); cos = Cosmetic(hm)
    ident = lambda a: a.astype(np.float32)
    st0 = restack(frames, shifts, ident, sigclip)
    r0, sig0 = star_resid(st0)
    smask, r0 = star_mask(r0, sig0, 10, dil, defects)
    reg = region(st0.shape)
    ref = dict(smask=smask, reg=reg, tile=tile, stars=find_stars(st0, r0, sig0, reg))
    m0 = metrics(st0, ref)
    rows, imgs, kinfo = [], [], {}
    for v in variants:
        mk = '_median' if v.endswith('_median') else '_clipmean' if v.endswith('_clipmean') else ''
        if mk and mk not in masters:
            if verbose:
                print('  %s: needs --darkframes, skipped' % v)
            continue
        M = masters[mk]; k = ped = None; nk = 0
        if v == 'none':
            fn, st = ident, st0
        else:
            if v.startswith('scaled'):
                if mk not in kinfo:
                    kinfo[mk] = fit_k(lmean, M, kmask)
                k, ped, nk = kinfo[mk]
                D = (ped + k * (M - ped)).astype(np.float32)
            elif v.startswith('sub'):
                D = M.astype(np.float32)
            else:
                D = None
            if v in ('cosmetic',):
                fn = lambda a: cos(a)
            elif v == 'scaled+cosmetic':
                fn = lambda a, D=D: cos(a.astype(np.float32) - D)
            else:
                fn = lambda a, D=D: a.astype(np.float32) - D
            st = restack(frames, shifts, fn, sigclip)
        m = m0 if v == 'none' else metrics(st, ref)
        row = dict(session=name, variant=v, stack='sigclip' if sigclip else 'mean',
                   k='' if k is None else round(k, 3), k_pixels=nk if k is not None else '',
                   ped='' if ped is None else round(ped, 2), hot=m['hot'], cold=m['cold'],
                   bg_sigma=round(m['bg_sigma'], 3), bg_level=round(m['bg_level'], 2),
                   star_flux=round(m['flux'] / m0['flux'], 4) if m0['flux'] > 0 else float('nan'),
                   clipped_low=round(m['clipped_low'], 6), map_frac=round(float(hm.mean()), 5), defect_frac=round(float(defects.mean()), 5),
                   n_stars=len(ref['stars']))
        rows.append(row)
        if out:
            rgb, info = new_pipeline(st)
            save(rgb, os.path.join(out, '%s_%s%s.jpg' % (name, v, sfx)))
            imgs.append(('%s%s\n%s' % (v, sfx, '' if k is None else 'k=%.3f' % k),
                         np.clip(rgb * 255 + 0.5, 0, 255).astype(np.uint8)))
        if verbose:
            print('  ' + fmt_row(row), flush=True)
    if out and imgs:
        c = min(300, st0.shape[0] // 2, valid_w(st0.shape) // 2)
        crop_sheet(imgs, crop_boxes(st0.shape, hm, c), c, os.path.join(out, '%s_crops%s.jpg' % (name, sfx)))
    return rows


COLS = ['session', 'variant', 'stack', 'k', 'k_pixels', 'ped', 'hot', 'cold', 'bg_sigma', 'bg_level', 'star_flux',
        'clipped_low', 'map_frac', 'defect_frac', 'n_stars']


def fmt_row(r):
    return '%-18s %-8s k=%-6s hot=%-6d cold=%-6d bg_sigma=%-7.3f bg_level=%-7.2f star_flux=%-7.4f clipped_low=%-9.6f map=%.5f defects=%.4f stars=%d' % (
        r['variant'], r['stack'], r['k'] if r['k'] != '' else '-', r['hot'], r['cold'], r['bg_sigma'], r['bg_level'],
        r['star_flux'], r['clipped_low'], r['map_frac'], r['defect_frac'], r['n_stars'])


# ---------- card ----------

def compact(a):
    if a.min() >= 0 and a.max() <= 255 and np.array_equal(a, np.round(a)):
        return a.astype(np.uint8)
    return a.astype(np.float32)


def run_meta(d):
    """session.txt text, exposure, gain and type of a run folder (None without session.txt)."""
    p = os.path.join(d, 'session.txt')
    if not os.path.exists(p):
        return None
    log = open(p, encoding='utf-8', errors='replace').read()
    e = re.search(r'^exposure=([\d.]+)', log, re.M); g = re.search(r'^gain=(\d+)', log, re.M)
    typ = re.search(r'^type=(\w+)', log, re.M)
    return dict(log=log, exp=float(e.group(1)) if e else None, gain=int(g.group(1)) if g else None,
                type=typ.group(1) if typ else '')


def load_frames(d):
    """A dark run's frames: every NNNN.fits in name order (no session.txt needed)."""
    return [compact(load_fits_adu(os.path.join(d, f))[0]) for f in sorted(os.listdir(d)) if re.fullmatch(r'\d{4}\.fits', f)]


def load_run(d):
    """Frames, shifts, exposure, gain of a run folder; (None, why) when per-frame re-stacking is impossible."""
    meta = run_meta(d)
    if meta is None:
        return None, 'no session.txt'
    log = meta['log']
    shifts = {int(k): (int(dx), int(dy)) for k, dx, dy in re.findall(r'^(\d{4}) t=.* dx=(-?\d+) dy=(-?\d+)', log, re.M)}
    kept = re.search(r'^frames_kept=(\d+)', log, re.M)
    if not shifts:
        return None, 'no per-frame shifts in session.txt'
    if kept and int(kept.group(1)) != len(shifts):
        return None, 'frames_kept=%s but %d frames with shifts: cannot tell which frames the stack used' % (kept.group(1), len(shifts))
    frames = []
    for k in sorted(shifts):
        f = os.path.join(d, '%04d.fits' % k)
        if not os.path.exists(f):
            return None, 'frame %04d.fits missing' % k
        frames.append(compact(load_fits_adu(f)[0]))
    return dict(meta, frames=frames, shifts=[shifts[k] for k in sorted(shifts)]), ''


def find_darkrun(root, exp, gain):
    pat = re.compile(r'_%ss_x%d_n\d+$' % (re.escape(exp_text(exp)), gain)); hits = []
    for dp, dn, fn in os.walk(root):
        if pat.search(os.path.basename(dp)) and '0001.fits' in fn:
            hits.append(dp)
    return sorted(hits)[-1] if hits else None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('root', nargs='?'); ap.add_argument('darks', nargs='?'); ap.add_argument('out', nargs='?')
    ap.add_argument('--only'); ap.add_argument('--darkframes'); ap.add_argument('--sigclip', action='store_true')
    ap.add_argument('--variants'); ap.add_argument('--T', type=float, default=5.0)
    ap.add_argument('--selftest', action='store_true')
    a = ap.parse_args()
    if a.selftest:
        sys.exit(selftest(a.root))
    if not (a.root and a.darks and a.out):
        ap.error('need <card root> <darks dir> <out dir>')
    variants = a.variants.split(',') if a.variants else BASE + (FROM_FRAMES if a.darkframes else [])
    bad = [v for v in variants if v not in BASE + FROM_FRAMES]
    if bad:
        ap.error('unknown variant(s): ' + ','.join(bad))
    if 'none' not in variants:
        variants = ['none'] + variants  # star_flux is a ratio to none
    os.makedirs(a.out, exist_ok=True); allrows = []
    for dp, dn, fn in sorted(os.walk(a.root)):
        if 'stack.fits' not in fn or 'DARKRUNS' in dp.replace('\\', '/').split('/') \
                or os.path.abspath(dp).startswith(os.path.abspath(a.out)):
            continue
        name = os.path.basename(dp)
        if a.only and a.only not in name:
            continue
        st, h = load_fits_adu(os.path.join(dp, 'stack.fits'))
        if h.get('IMAGETYP') == 'DARK':
            continue
        meta = run_meta(dp) or dict(exp=None, gain=None, type='')
        if meta['type'] == 'dark':
            continue
        exp = meta['exp'] if meta['exp'] else float(h['EXPTIME']); gain = meta['gain'] if meta['gain'] else int(h['GAIN'])
        mf = os.path.join(a.darks, '%ss_x%d.fits' % (exp_text(exp), gain))
        if not os.path.exists(mf):
            print(name, 'skipped: no master', os.path.basename(mf)); continue
        run, why = load_run(dp)
        if run is None:
            print(name, 'STOP: per-frame re-stack impossible:', why); continue
        master = load_fits_adu(mf)[0]
        if master.shape != run['frames'][0].shape:
            print(name, 'skipped: master', master.shape, 'frames', run['frames'][0].shape); continue
        dframes = None
        if a.darkframes:
            dr = find_darkrun(a.darkframes, exp, gain)
            if dr:
                dframes = load_frames(dr)
                if dframes and dframes[0].shape != master.shape:
                    print(name, 'dark frames', dr, 'shape', dframes[0].shape, 'unlike the lights: not used'); dframes = None
                else:
                    print(name, 'dark frames: %s (%d)' % (dr, len(dframes)))
            else:
                print(name, 'no dark run for %ss_x%d under --darkframes' % (exp_text(exp), gain))
        print(name, '(%d frames, master %s)' % (len(run['frames']), os.path.basename(mf)), flush=True)
        allrows += process(name, run['frames'], run['shifts'], master, dframes, variants, a.sigclip, a.T, a.out)
    with open(os.path.join(a.out, 'metrics%s.csv' % ('_sigclip' if a.sigclip else '')), 'w', newline='') as f:
        w = csv.DictWriter(f, COLS); w.writeheader(); w.writerows(allrows)
    print('wrote', len(allrows), 'rows')


# ---------- self-test ----------

def synth(seed=7):
    """256x256 BGGR: pedestal 16, sky 4, read noise 1.5 ADU, 20 stars, 300 hot pixels (lights 0.4x the darks)."""
    rng = np.random.default_rng(seed); H = W = 256; ped, sky, rn = 16.0, 4.0, 1.5
    col = np.empty((H, W), np.float32); col[0::2, 0::2] = 0.7; col[0::2, 1::2] = 1.0; col[1::2, 0::2] = 1.0; col[1::2, 1::2] = 0.85
    idx = rng.choice(H * W, 300, replace=False); d = np.zeros(H * W, np.float32)
    d[idx] = np.clip(rng.lognormal(np.log(30), 0.8, 300), 4, 200); d = d.reshape(H, W)
    sy, sx = rng.uniform(14, H - 14, 20), rng.uniform(14, W - 14, 20)
    ss, sp = rng.uniform(1.6, 2.4, 20), rng.uniform(15, 110, 20)
    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
    shifts = [(0, 0)] * 8 + [(2, 0), (0, -2)]  # mostly unshifted, as on the real card (383 of 400 frames)

    def q(x):
        return np.clip(np.round(x), 0, 255).astype(np.uint8)
    lights = []
    for dx, dy in shifts:  # a star at stack (y, x) is at (y + dy, x + dx) in the frame
        s = sum(p * np.exp(-((yy - (y + dy)) ** 2 + (xx - (x + dx)) ** 2) / (2 * w * w)) for y, x, w, p in zip(sy, sx, ss, sp))
        sig = (sky + s) * col
        lights.append(q(ped + sig + 0.4 * d + rng.normal(0, 1, (H, W)) * np.sqrt(rn * rn + sig)))
    darks = [q(ped + d + rng.normal(0, rn, (H, W))) for _ in range(20)]
    master = np.mean([f.astype(np.float32) for f in darks], 0)
    return lights, shifts, darks, master


def selftest(out):
    if out:
        os.makedirs(out, exist_ok=True)
    lights, shifts, darks, master = synth(); ok = True
    for sigclip in (False, True):
        print('selftest stack=%s' % ('sigclip' if sigclip else 'mean'))
        rows = process('selftest', lights, shifts, master, darks, BASE + FROM_FRAMES, sigclip, 5.0, out)
        R = {r['variant']: r for r in rows}
        checks = [
            ('k ~0.4 (+-0.05)', abs(R['scaled']['k'] - 0.4) <= 0.05, 'k=%s' % R['scaled']['k']),
            ('k_median ~0.4', abs(R['scaled_median']['k'] - 0.4) <= 0.05, 'k=%s' % R['scaled_median']['k']),
            ('scaled hot << none hot', R['scaled']['hot'] <= 0.2 * R['none']['hot'],
             '%d vs %d' % (R['scaled']['hot'], R['none']['hot'])),
            ('scaled hot+cold << sub hot+cold', R['scaled']['hot'] + R['scaled']['cold'] <= 0.2 * (R['sub']['hot'] + R['sub']['cold']),
             '%d vs %d' % (R['scaled']['hot'] + R['scaled']['cold'], R['sub']['hot'] + R['sub']['cold'])),
            ('star_flux ~1.0 (0.95..1.05) all', all(0.95 <= r['star_flux'] <= 1.05 for r in rows),
             ' '.join('%s=%.3f' % (r['variant'], r['star_flux']) for r in rows)),
            ('sub holes: clipped_low up', R['sub']['clipped_low'] > max(R['none']['clipped_low'], R['scaled']['clipped_low']) and R['sub']['cold'] > 0,
             'sub %.5f (cold %d), none %.5f, scaled %.5f' % (R['sub']['clipped_low'], R['sub']['cold'], R['none']['clipped_low'], R['scaled']['clipped_low'])),
            ('cosmetic hot << none hot', R['cosmetic']['hot'] <= 0.2 * R['none']['hot'],
             '%d vs %d' % (R['cosmetic']['hot'], R['none']['hot'])),
        ]
        for n, p, info in checks:
            ok &= bool(p); print('  %s %s: %s' % ('PASS' if p else 'FAIL', n, info))
    print('SELFTEST', 'PASS' if ok else 'FAIL')
    return 0 if ok else 1


if __name__ == '__main__':
    main()
