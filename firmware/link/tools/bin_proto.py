"""Software-binning test tool (prototype, PC only): the stacked CFA binned in several ways, then a new_pipeline-like stretch.

usage: bin_proto.py <card root> <out dir> [--only <name part>] [--modes a,b,c] [--check]
Run: `uv run --no-project --with numpy --with pillow python -B firmware/link/tools/bin_proto.py ...`.
Reads each session's stack.fits (frames do not move), crops it to 1920x2544 (a multiple of 12 both ways) and runs:
  none          full-res BGGR -> repair -> background -> bilinear demosaic -> stretch (= stack_jpeg_proto.new_pipeline)
  super2        every BGGR quad -> one RGB pixel (R, mean of the 2 G, B), half size, no interpolation
  bin2          each colour plane binned 2x2 (mean), put back as a half-size BGGR mosaic (4x4 sensor px per output quad),
                then the same bilinear demosaic + pipeline
  bin3          each colour plane binned 3x3, then superpixel to RGB (6x6 sensor px per output pixel)
  super2+bin2   each colour plane binned 2x2, then superpixel to RGB (4x4 sensor px per output pixel)
  <mode>_pre    the same, but the hot pixels are repaired at full resolution BEFORE the binning (bin2_pre, bin3_pre,
                super2+bin2_pre; super2_pre is identical to super2 and exists only via --modes). Repairing AFTER the
                binning treats a star core on a 4-6 px plane pixel as a hot pixel and eats it: use the _pre order.
Binning is the mean, so levels and noise are in ADU per sensor pixel. The pipeline per grid: hot pixel (brighter than
all 8 same-colour neighbours by 4 robust sigma) -> median of the 8, per-plane background model (tile 96 sensor px),
median subtracted, luminance + smoothed colour (box = odd nearest to 9 sensor px), stretch as new_pipeline.

Two star sets, both measured on the linear luminance of each mode (sigma = robust sigma of star-free 64 sensor-px tiles):
  dipper    the 14 dipper stars of session 051755 (DIPPER; frames and rig do not move). On this card only 044014 and
            051755 really show them (checked by `dipper_present`); the other sessions have none: their star numbers
            are then meaningless and left out of the summary, but their noise and hot-pixel numbers count.
  inj       28 Gaussian stars (FWHM 6 px, peak 3 x the plane noise, so ~6 sigma in `none`) added to the stack CFA at the
            dipper layout shifted by (+200, -300) and (+500, -700) px, each at a random sub-pixel centre (fixed seed, so
            every session and mode sees the same stars), in every session. Real noise, hot pixels and fixed pattern;
            synthetic stars.
Per star: peak SNR (peak above local background / sigma), flux SNR (flux in a 2*FWHM-radius aperture / (sigma*sqrt(npix)))
and flux SNR with the empirical aperture noise (robust sigma of the same measurement on 2000 star-free spots, the same in
every mode: bilinear demosaic and non-white noise make sigma*sqrt(npix) optimistic). FWHM: a Gaussian + constant fitted by a
sigma scan to each star's samples inside 4 FWHM, median and IQR over the stars (so it includes the binning blur).
plane_sigma_x_k: robust sigma of the binned CFA planes (after the background model) times the binning k: constant if the
noise were white. agg_noise_emp_adu_px: the empirical aperture noise in ADU x sensor px. Rates are per sensor megapixel. Hot: `hot_in` = pixels
brighter than all 8 same-colour neighbours by 5 robust sigma on the binned CFA planes before repair, `hot_out` the same
on the final luminance (8 neighbours), both off the stars.
Writes metrics_bin.csv (per set x session x mode), metrics_bin_stars.csv (per star), <session>_<mode>.jpg (native size,
real data), <session>_bincrops.jpg (480 sensor px square around the dipper, because the dipper spans ~440 px; nearest-neighbour, one panel per mode) and
<session>_bincrops_inj.jpg (the same for the first 14 injected stars). Nothing here writes to the card copy or the repo.
"""
import argparse, csv, os, re, sys

sys.dont_write_bytecode = True
import numpy as np
from PIL import Image, ImageDraw

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from stack_jpeg_proto import load_fits_adu, box, bilinear, bg_model, mtf, mid_for, new_pipeline  # noqa: E402
from dark_sub_proto import nb8, rsig  # noqa: E402

H, W = 1920, 2544
PL = ((0, 0), (0, 1), (1, 0), (1, 1))  # B, G1, G2, R
MODES = {  # name: (k = binning of each colour plane, demosaic to the full grid (else superpixel RGB), repair before binning)
    'none': (1, True, False), 'super2': (1, False, False), 'bin2': (2, True, False), 'bin3': (3, False, False),
    'super2+bin2': (2, False, False),
    'super2_pre': (1, False, True), 'bin2_pre': (2, True, True), 'bin3_pre': (3, False, True), 'super2+bin2_pre': (2, False, True)}
DEFAULT = ['none', 'super2', 'bin2', 'bin3', 'super2+bin2', 'bin2_pre', 'bin3_pre', 'super2+bin2_pre']
ARCSEC = 0.477
FW0 = 6.0  # FWHM of the stars, sensor px
DIPPER = [(654, 1191), (736, 1381), (714, 1229), (755, 1330), (732, 1276), (799, 1434), (841, 1394),
          (1086, 1197), (1061, 1163), (1025, 1133), (971, 1097), (976, 1128), (915, 1115), (927, 1145)]  # (y, x) in 051755
SHIFT, SHIFT2 = (200, -300), (500, -700)


def binp(p, k):
    h, w = p.shape
    return p[:h // k * k, :w // k * k].reshape(h // k, k, w // k, k).mean((1, 3)) if k > 1 else p


def hot(p, hot_k=4.0):
    p = p.copy(); nb = nb8(p); md = np.median(nb, 0); s = 1.4826 * np.median(np.abs(p - md))
    bad = p > nb.max(0) + hot_k * max(s, 0.05)
    p[bad] = md[bad]
    return p, int(bad.sum())


def pipeline(a, mode):
    """-> (stretched rgb 0..1, linear luminance, binned CFA planes before repair, grid pitch f in sensor px, hot repaired, plane noise x k)."""
    k, demo, pre = MODES[mode]; f = k if demo else 2 * k
    P = [a[oy::2, ox::2] for oy, ox in PL]; fixed = 0
    if pre:
        r = [hot(p) for p in P]; P = [x[0] for x in r]; fixed += sum(x[1] for x in r)
    P = [binp(p, k) for p in P]; raw = P
    if not pre:
        r = [hot(p) for p in P]; P = [x[0] for x in r]; fixed += sum(x[1] for x in r)
    g = max(4, round(48 / k))  # tile 96 sensor px
    P = [p - bg_model(p, g) for p in P]
    psig = float(np.median([rsig(p[::2, ::2]) for p in P])) * k  # binned-plane noise x k: constant over modes if white
    if demo:
        m = np.zeros((2 * P[0].shape[0], 2 * P[0].shape[1]), np.float32)
        for (oy, ox), p in zip(PL, P):
            m[oy::2, ox::2] = p
        rgb = bilinear(m)
    else:
        rgb = np.stack([P[3], (P[1] + P[2]) / 2, P[0]], -1)
    rgb -= np.median(rgb.reshape(-1, 3)[::17], 0)
    L = rgb.mean(-1); kb = 2 * int(round((9 / f - 1) / 2)) + 1
    if kb > 1:
        Lb = box(L, kb); rgb = L[..., None] + (np.stack([box(rgb[..., i], kb) for i in range(3)], -1) - Lb[..., None])
    sub = L[::7, ::7]; s = 1.4826 * np.median(np.abs(sub - np.median(sub)))
    lo, hi = -2.8 * s, max(np.percentile(L, 99.99), 3 * s)
    m = mid_for((0 - lo) / (hi - lo), 0.12)
    return mtf(m, np.clip((rgb - lo) / (hi - lo), 0, 1)), L, raw, f, fixed, psig


def plane_noise(a):
    return float(np.median([rsig((p - bg_model(p, 48))[::3, ::3]) for p in (a[oy::2, ox::2] for oy, ox in PL)]))


def inj_stars(seed=5):
    """14 dipper-layout stars at (+200, -300) (the `show` set) and 14 at (+500, -700), each at a random sub-pixel centre."""
    rng = np.random.default_rng(seed)
    return [(y + sy + rng.uniform(-6, 6), x + sx + rng.uniform(-6, 6)) for sy, sx in (SHIFT, SHIFT2) for y, x in DIPPER]


def inject(a, amp, stars):
    """Gaussian stars (FWHM FW0, peak amp) added to every sensor pixel (grey stars)."""
    a = a.copy(); sg = FW0 / 2.3548
    for cy, cx in stars:
        iy, ix = int(round(cy)), int(round(cx)); ys = np.arange(iy - 16, iy + 17)[:, None]; xs = np.arange(ix - 16, ix + 17)[None, :]
        a[iy - 16:iy + 17, ix - 16:ix + 17] += amp * np.exp(-((ys - cy) ** 2 + (xs - cx) ** 2) / (2 * sg * sg))
    return a


# ---------- metrics ----------

def cidx(f):  # sensor index of an output pixel's centre = f*i + (f-1)/2
    return (f - 1) / 2


def out_xy(y, x, f):
    return (y - cidx(f)) / f, (x - cidx(f)) / f


def window(L, f, y0, x0, rad):
    i0, j0 = out_xy(y0, x0, f); r = int(np.ceil(rad / f)) + 1
    ii = np.arange(max(0, int(round(i0)) - r), min(L.shape[0], int(round(i0)) + r + 1))
    jj = np.arange(max(0, int(round(j0)) - r), min(L.shape[1], int(round(j0)) + r + 1))
    sy, sx = np.meshgrid(f * ii + cidx(f), f * jj + cidx(f), indexing='ij')
    return sy, sx, ii, jj


def moments(v, sy, sx, y0, x0, rad):
    """Centroid and Gaussian-equivalent FWHM (sensor px) from second moments inside rad, local background removed."""
    d = np.hypot(sy - y0, sx - x0); ann = v[(d > rad) & (d <= rad + 12)]
    v = v - (np.median(ann) if ann.size else 0); w = np.where(d <= rad, v, 0); t = w.sum()
    if t <= 0:
        return y0, x0, float('nan')
    cy, cx = (w * sy).sum() / t, (w * sx).sum() / t
    return cy, cx, 2.355 * np.sqrt(max((w * ((sy - cy) ** 2 + (sx - cx) ** 2)).sum() / t / 2, 1e-6))


def fit_fwhm(v, sy, sx, cy, cx):
    """FWHM (sensor px) of the Gaussian (+ constant) that best fits the samples v at (sy, sx) around (cy, cx), by a sigma scan."""
    d2 = ((sy - cy) ** 2 + (sx - cx) ** 2).ravel(); y = v.ravel().astype(np.float64); best = (1e30, float('nan'))
    for sg in np.arange(0.8, 9.0, 0.05):
        A = np.stack([np.exp(-d2 / (2 * sg * sg)), np.ones_like(d2)], 1)
        c, res, *_ = np.linalg.lstsq(A, y, rcond=None); r = float(((A @ c - y) ** 2).sum())
        if r < best[0] and c[0] > 0:
            best = (r, 2.3548 * sg)
    return best[1]


def measure(L, f, cy, cx, fw0=FW0):
    """Peak, aperture flux (radius 2 FWHM, pixel centres) and pixel count at (cy, cx), local background = annulus median."""
    sy, sx, ii, jj = window(L, f, cy, cx, 4 * fw0); v = L[np.ix_(ii, jj)]
    d = np.hypot(sy - cy, sx - cx); ap = d <= 2 * fw0; ann = v[(d > 2.5 * fw0) & (d <= 4 * fw0)]
    bgv = np.median(ann) if ann.size else 0.0
    return float(v[d <= max(1.5 * fw0, f)].max()) - bgv, float((v[ap] - bgv).sum()), int(ap.sum()), v, sy, sx


def star_metrics(L, f, stars, sigma, sky, exact, fw0=FW0):
    """Per star dicts; flux noise from `sky` spots (the same positions in every mode), measured exactly like a star."""
    emp = rsig(np.array([measure(L, f, y, x)[1] for y, x in sky]))
    rows = []
    for y0, x0 in stars:
        cy, cx = y0, x0
        if not exact:
            sy, sx, ii, jj = window(L, f, y0, x0, 2.5 * fw0 + 12); cy, cx = moments(L[np.ix_(ii, jj)], sy, sx, y0, x0, 2.5 * fw0)[:2]
            if not np.hypot(cy - y0, cx - x0) <= 6:  # no star there (noise): keep the nominal position
                cy, cx = y0, x0
        pk, fl, n, v, sy, sx = measure(L, f, cy, cx)
        rows.append(dict(peak=pk, flux=fl, n=n, fwhm=fit_fwhm(v, sy, sx, cy, cx), peak_snr=pk / sigma,
                         flux_snr=fl / (sigma * np.sqrt(n)), flux_snr_emp=fl / emp))
    return rows, emp


def star_mask(shape, stars, f, half=40):
    m = np.zeros(shape, bool)
    for y, x in stars:
        i, j = out_xy(y, x, f); h = int(np.ceil(half / f))
        m[max(0, int(i) - h):int(i) + h + 1, max(0, int(j) - h):int(j) + h + 1] = True
    return m


def count_hot(planes, masks, s5=5.0):
    n = 0
    for p, sm in zip(planes, masks):
        nb = nb8(p); md = np.median(nb, 0); s = max(rsig((p - md)[::2, ::2]), 1e-3)
        n += int(((p > nb.max(0) + s5 * s) & ~sm).sum())
    return n


def sigma_bg(L, smask, t):
    out = [rsig(L[y:y + t, x:x + t]) for y in range(0, L.shape[0] - t + 1, t) for x in range(0, L.shape[1] - t + 1, t)
           if not smask[y:y + t, x:x + t].any()]
    return float(np.median(out))


# ---------- per session ----------

def run_set(name, setname, a, stars, show, exp, gain, modes, out, jpg):
    rows, srows, imgs = [], [], []
    rng = np.random.default_rng(2); sky = []  # star-free spots, sensor coordinates, the same for every mode
    while len(sky) < 2000:
        y, x = rng.uniform(60, H - 60), rng.uniform(60, W - 60)
        if all(abs(y - sy) > 45 or abs(x - sx) > 45 for sy, sx in stars):
            sky.append((y, x))
    for mode in ['none'] + [m for m in modes if m != 'none']:
        rgb, L, raw, f, fixed, psig = pipeline(a, mode)
        sm = star_mask(L.shape, stars, f); kk = MODES[mode][0]
        sig = sigma_bg(L, sm, max(4, 64 // f))
        sr, emp = star_metrics(L, f, stars, sig, sky, setname == 'inj')
        h_in = count_hot(raw, [star_mask(p.shape, stars, 2 * kk) for p in raw])
        nbL = nb8(L); sL = max(rsig((L - np.median(nbL, 0))[::2, ::2]), 1e-3)
        h_out = int(((L > nbL.max(0) + 5 * sL) & ~sm).sum())
        for i, r in enumerate(sr):
            srows.append(dict(set=setname, session=name, mode=mode, star=i, **{k: round(float(v), 4) for k, v in r.items()}))
        med = lambda key: float(np.nanmedian([r[key] for r in sr]))
        fw = np.array([r['fwhm'] for r in sr]) * ARCSEC
        rows.append(dict(set=setname, session=name, exp=exp, gain=gain, mode=mode, grid_px=f, bg_sigma_L=round(sig, 4),
                         plane_sigma_x_k=round(psig, 4), agg_noise_emp_adu_px=round(emp * f * f, 2), peak_snr=round(med('peak_snr'), 2),
                         flux_snr=round(med('flux_snr'), 2), flux_snr_emp=round(med('flux_snr_emp'), 2),
                         fwhm_arcsec=round(float(np.nanmedian(fw)), 3), fwhm_iqr=round(float(np.nanpercentile(fw, 75) - np.nanpercentile(fw, 25)), 3),
                         hot_in=h_in, hot_out=h_out, hot_in_per_mpx=round(h_in / (H * W / 1e6), 1), hot_out_per_mpx=round(h_out / (H * W / 1e6), 1),
                         repaired=fixed))
        u8 = np.clip(rgb * 255 + 0.5, 0, 255).astype(np.uint8)
        if jpg:
            Image.fromarray(u8).save(os.path.join(out, '%s_%s.jpg' % (name, mode)), quality=92)
        imgs.append((mode, f, u8))
        r = rows[-1]
        print('  %-6s %-16s grid %d psig*k %.3f aggnoise %7.1f peakSNR %6.1f fluxSNR %6.1f (emp %6.1f) fwhm %.2f+-%.2f" hot/Mpx in %.0f out %.0f' % (
            setname, mode, f, psig, r['agg_noise_emp_adu_px'], r['peak_snr'], r['flux_snr'], r['flux_snr_emp'], r['fwhm_arcsec'],
            r['fwhm_iqr'], r['hot_in_per_mpx'], r['hot_out_per_mpx']), flush=True)
    crop_sheet(imgs, show, os.path.join(out, name + ('_bincrops_inj.jpg' if setname == 'inj' else '_bincrops.jpg')), name + ' ' + setname)
    return rows, srows


def crop_sheet(imgs, stars, path, name, cs=480):
    cy, cx = (min(s[0] for s in stars) + max(s[0] for s in stars)) / 2, (min(s[1] for s in stars) + max(s[1] for s in stars)) / 2
    y0 = int(np.clip(round((cy - cs / 2) / 12) * 12, 0, H - cs)); x0 = int(np.clip(round((cx - cs / 2) / 12) * 12, 0, W - cs))
    ncol = 3; nrow = (len(imgs) + ncol - 1) // ncol
    sheet = Image.new('RGB', (ncol * (cs + 4), 20 + nrow * (cs + 18)), (20, 20, 20)); d = ImageDraw.Draw(sheet)
    d.text((4, 4), '%s  crop y%d x%d, %d sensor px, nearest-neighbour' % (name, y0, x0, cs), fill=(230, 230, 230))
    for n, (mode, f, u8) in enumerate(imgs):
        tile = Image.fromarray(u8[y0 // f:(y0 + cs) // f, x0 // f:(x0 + cs) // f]).resize((cs, cs), Image.NEAREST)
        ox, oy = (n % ncol) * (cs + 4), 20 + (n // ncol) * (cs + 18)
        d.text((ox + 4, oy + 2), '%s (grid %d px)' % (mode, f), fill=(255, 220, 120)); sheet.paste(tile, (ox, oy + 16))
    sheet.save(path, quality=92)


def dipper_present(st):
    """Median of the 3x3-median-filtered, box-9 smoothed stack at the dipper stars against shifted copies of the layout."""
    bg = np.median(st); p = np.pad(st, 1, mode='edge')
    m = np.median(np.stack([p[i:i + H, j:j + W] for i in range(3) for j in range(3)]), 0); z = box(m - bg, 9)
    rng = np.random.default_rng(0); pos = np.array(DIPPER)
    st_ = lambda ps: float(np.median([z[y, x] for y, x in ps]))
    null = [st_(pos + np.array([rng.integers(-500, 500), rng.integers(-800, 800)])) for _ in range(40)]
    return st_(pos) > max(null) + 3 * rsig(np.array(null)) and st_(pos) > 3.0, st_(pos), float(np.median(null))


def load_crop(path):
    st, h = load_fits_adu(path)
    return np.ascontiguousarray(st[:H, :W]), h


def summary(rows, srows, present):
    import statistics as S
    by = {}
    for r in rows:
        by.setdefault((r['set'], r['session']), {})[r['mode']] = r
    sty = {}
    for r in srows:
        sty.setdefault((r['set'], r['session'], r['mode']), {})[r['star']] = r
    modes = [m for m in dict.fromkeys(r['mode'] for r in rows) if m != 'none']
    spl = (('all', [None]), ('gain', [1, 2, 4]), ('exp', [10, 20, 30, 40, 50]))
    pick = lambda r0, split: r0['gain' if split == 'gain' else 'exp']
    for setname in ('inj', 'dipper'):
        keys = [k for k in by if k[0] == setname and (setname == 'inj' or present[k[1]])]
        print('\n=== set %s: %d sessions; median over sessions of (median over stars of per-star ratio to none) ===' % (setname, len(keys)))
        for key, label in (('peak_snr', 'peak SNR'), ('flux_snr_emp', 'flux SNR, empirical aperture noise'), ('flux_snr', 'flux SNR, sigma*sqrt(n)')):
            print(label)
            for split, vals in spl:
                for v in vals:
                    line = []
                    for m in modes:
                        g = []
                        for k in keys:
                            if m not in by[k] or (v is not None and pick(by[k]['none'], split) != v):
                                continue
                            a, b = sty[(k[0], k[1], 'none')], sty[(k[0], k[1], m)]
                            q = [b[i][key] / a[i][key] for i in a if i in b and a[i][key] > 0]
                            if q:
                                g.append(S.median(q))
                        line.append('%s %.2f(n%d,sd%.2f)' % (m, S.median(g) if g else float('nan'), len(g), S.pstdev(g) if len(g) > 1 else 0))
                    if any('(n0' not in x for x in line):
                        print('  %-5s %-3s %s' % (split, '' if v is None else v, '  '.join(line)))
        print('FWHM arcsec, median over sessions of the per-session median (iqr over stars)' + ('; true 2.86' if setname == 'inj' else ''))
        print('  ' + '  '.join('%s %.2f(iqr %.2f)' % (m, S.median(by[k][m]['fwhm_arcsec'] for k in keys if m in by[k]),
                                                   S.median(by[k][m]['fwhm_iqr'] for k in keys if m in by[k])) for m in ['none'] + modes))
    print('\n=== all sessions, real data, median over sessions ===')
    keys = [k for k in by if k[0] == 'dipper']
    for m in ['none'] + modes:
        g = [by[k][m] for k in keys if m in by[k]]
        print('  %-16s hot/Mpx in %7.0f out %6.0f | plane_sigma*k %.3f (ratio %.3f) | agg aperture noise ADU*px ratio %.3f | bg_sigma_L ratio %.3f | repaired %6.0f' % (
            m, S.median(r['hot_in_per_mpx'] for r in g), S.median(r['hot_out_per_mpx'] for r in g), S.median(r['plane_sigma_x_k'] for r in g),
            S.median(r['plane_sigma_x_k'] / by[('dipper', r['session'])]['none']['plane_sigma_x_k'] for r in g),
            S.median(r['agg_noise_emp_adu_px'] / by[('dipper', r['session'])]['none']['agg_noise_emp_adu_px'] for r in g),
            S.median(r['bg_sigma_L'] / by[('dipper', r['session'])]['none']['bg_sigma_L'] for r in g), S.median(r['repaired'] for r in g)))
    print('plane_sigma*k / aperture-noise ratio to none by gain, by exposure (real data)')
    for col in ('plane_sigma_x_k', 'agg_noise_emp_adu_px'):
        for split, vals in spl[1:]:
            for v in vals:
                line = []
                for m in modes:
                    g = [by[k][m][col] / by[k]['none'][col] for k in keys if m in by[k] and pick(by[k]['none'], split) == v]
                    line.append('%s %.2f' % (m, S.median(g) if g else float('nan')))
                print('  %-20s %-5s %-3s %s' % (col, split, v, '  '.join(line)))


def main():
    ap = argparse.ArgumentParser(); ap.add_argument('root'); ap.add_argument('out')
    ap.add_argument('--only'); ap.add_argument('--modes'); ap.add_argument('--check', action='store_true')
    a = ap.parse_args()
    modes = a.modes.split(',') if a.modes else DEFAULT
    os.makedirs(a.out, exist_ok=True); allr, alls, present = [], [], {}
    for dp, dn, fn in sorted(os.walk(a.root)):
        if 'stack.fits' not in fn or os.path.abspath(dp).startswith(os.path.abspath(a.out)) or 'DARKRUNS' in dp:
            continue
        name = os.path.basename(dp)
        if a.only and a.only not in name:
            continue
        try:
            st, h = load_crop(os.path.join(dp, 'stack.fits'))
            if h.get('IMAGETYP') == 'DARK':
                continue
            m = re.search(r'_(\d+)s_x(\d+)_', name); exp, gain = int(m.group(1)), int(m.group(2))
            if a.check:
                full, _ = load_fits_adu(os.path.join(dp, 'stack.fits'))
                print('check none vs new_pipeline: max abs diff', float(np.abs(new_pipeline(full[:, :W])[0] - pipeline(st, 'none')[0]).max()))
            ok, zs, zn = dipper_present(st); present[name] = ok
            amp = 3 * plane_noise(st); ist = inj_stars()
            print(name, 'dipper present: %s (box-9 median %.2f ADU, shifted layouts %.2f), injected peak %.1f ADU' % (ok, zs, zn, amp), flush=True)
            r, s = run_set(name, 'dipper', st, DIPPER, DIPPER, exp, gain, modes, a.out, True); allr += r; alls += s
            r, s = run_set(name, 'inj', inject(st, amp, ist), ist, ist[:14], exp, gain, modes, a.out, False); allr += r; alls += s
        except Exception as e:  # noqa: BLE001
            print(name, 'SKIPPED:', type(e).__name__, e, flush=True)
    for fnm, rows in (('metrics_bin.csv', allr), ('metrics_bin_stars.csv', alls)):
        if rows:
            with open(os.path.join(a.out, fnm), 'w', newline='') as f:
                w = csv.DictWriter(f, list(rows[0])); w.writeheader(); w.writerows(rows)
    if allr:
        summary(allr, alls, present)


if __name__ == '__main__':
    main()
