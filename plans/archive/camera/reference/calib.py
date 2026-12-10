"""Calibration, repair, stacking and measurement building blocks."""
import numpy as np
from scipy import ndimage as ndi
from common import *

H, W = 948, 1280
# sensor artefacts kept out of every fit and metric: top rows (alternating level), left columns 0-63 (a hot column
# at 43 and a block that scales differently), right columns 1244+ (a block at +5 ADU after calibration, column 1263)
VALID = np.zeros((H, W), bool)
VALID[12:, 64:1244] = True


# ---------------------------------------------------------------- masters
_mcache = {}


def master_bias(G):
    k = ("B", G)
    if k not in _mcache:
        b, _ = load(bias_prefix(G))
        _mcache[k] = b.astype(np.float32).mean(0)
    return _mcache[k]


def dark_frames(E, G):
    d, n = load(dark_prefix(E, G))
    return d.astype(np.float32), n


def master_excess(E, G, nd=10):
    """Mean of the first nd darks minus the master bias."""
    k = ("X", E, G, nd)
    if k not in _mcache:
        d, _ = dark_frames(E, G)
        _mcache[k] = d[:nd].mean(0) - master_bias(G)
    return _mcache[k]


def master_pooled(E, G):
    """Per-pixel straight line X(t) = a + b t fitted over all 30 darks at gain G (3 exposures), evaluated at E."""
    k = ("XP", E, G)
    if k not in _mcache:
        ts = np.array(EXPS, float)
        Xs = np.stack([master_excess(e, G) for e in EXPS])          # each already a 10-frame mean
        tm = ts.mean()
        b = ((ts - tm)[:, None, None] * (Xs - Xs.mean(0))).sum(0) / ((ts - tm) ** 2).sum()
        a = Xs.mean(0) - b * tm
        _mcache[k] = (a + b * E).astype(np.float32)
    return _mcache[k]


# ---------------------------------------------------------------- star mask
_smask = None


def star_mask():
    """CFA-size bool mask of real rig stars (union over the 9 pairs), dilated by 4 binned px. Cached.
    Detection: calibrated 50-frame stack (scaled dark, comb + star-safe repair), 2x2 sum, 3x3 median, Gaussian 1,
    minus a 41 px median, > 5 sigma, at least 4 connected 2x2 cells (a lone hot photosite or a dark residual fails)."""
    global _smask
    if _smask is not None:
        return _smask
    import os
    p = os.path.join(CACHE, "starmask.npy")
    if os.path.exists(p):
        _smask = np.load(p)
        return _smask
    m2 = np.zeros((H // 2, W // 2), bool)
    boot = np.ones((H, W), bool)
    for E in EXPS:
        for G in GAINS:
            a, _ = load(light_prefix(E, G))
            a = a.astype(np.float32)
            X = master_excess(E, G)
            S = a.mean(0) - master_bias(G)
            k = fit_k(S, X, X < np.percentile(X, 99.9))
            C = S - k * X
            repair_frame(C, a.max(0), master_hot_top(X, (E, G)), free=boot)
            R, _ = prot_rule(C, 6, 4, free=boot)
            l = lum2(R)
            sm = ndi.gaussian_filter(ndi.median_filter(l, 3), 1.0)
            r = sm - ndi.median_filter(sm, 41)
            lab, n = ndi.label(r > 5 * mad(r))
            sizes = ndi.sum(np.ones_like(r), lab, range(1, n + 1))
            m2 |= np.isin(lab, 1 + np.nonzero(sizes >= 4)[0])
    m2 = ndi.binary_dilation(m2, iterations=4)
    _smask = np.repeat(np.repeat(m2, 2, 0), 2, 1)
    np.save(p, _smask)
    return _smask


# ---------------------------------------------------------------- high-pass per plane
def highpass(a, free=None, size=15):
    """a minus a masked box mean (per Bayer plane, size in plane pixels). free: bool mask of usable pixels."""
    out = np.empty(a.shape, np.float32)
    for dy in (0, 1):
        for dx in (0, 1):
            p = a[dy::2, dx::2].astype(np.float32)
            if free is None:
                bg = ndi.uniform_filter(p, size, mode="reflect")
            else:
                f = free[dy::2, dx::2].astype(np.float32)
                bg = ndi.uniform_filter(p * f, size, mode="reflect") / np.maximum(ndi.uniform_filter(f, size, mode="reflect"), 1e-3)
            out[dy::2, dx::2] = p - bg
    return out


# ---------------------------------------------------------------- k fit
def fit_k(Lb, X, free, hpX=None):
    """Scale of the master excess in one bias-subtracted light: slope of hp(L) on hp(X) over free pixels, 2 clip passes."""
    if hpX is None:
        hpX = highpass(X, free)
    y = highpass(Lb, free)[free]
    x = hpX[free]
    sel = np.ones(x.shape, bool)
    for _ in range(3):
        xs, ys = x[sel], y[sel]
        k = float((xs * ys).sum() / (xs * xs).sum())
        r = y - k * x
        s = mad(r[sel])
        sel = np.abs(r) < 4 * max(s, 0.3)
    return k


def fit_free(X):
    """Pixels used for the k fit: star-free, not in the master's top 0.1 % (often clipped)."""
    return (~star_mask()) & VALID & (X < np.percentile(X[VALID], 99.9))


# ---------------------------------------------------------------- repair
def nb_values(a, ys, xs, step):
    """(8, n) neighbour values at offsets of `step` (2 = same colour, 1 = adjacent), reflected at edges."""
    offs = [(dy, dx) for dy in (-step, 0, step) for dx in (-step, 0, step) if dy or dx]
    out = np.empty((8, len(ys)), np.float32)
    for i, (dy, dx) in enumerate(offs):
        yy = ys + dy
        xx = xs + dx
        yy = np.where(yy < 0, ys + step, np.where(yy >= a.shape[0], ys - step, yy))
        xx = np.where(xx < 0, xs + step, np.where(xx >= a.shape[1], xs - step, xx))
        out[i] = a[yy, xx]
    return out


def repair_at(a, mask):
    """Replace masked pixels with the median of their unmasked same-colour neighbours (in place)."""
    ys, xs = np.nonzero(mask)
    if not len(ys):
        return 0
    v = nb_values(a, ys, xs, 2)
    m = nb_values(mask.astype(np.float32), ys, xs, 2) > 0.5
    v[m] = np.nan
    with np.errstate(all="ignore"):
        rep = np.nanmedian(v, axis=0)
    ok = np.isfinite(rep)
    a[ys[ok], xs[ok]] = rep[ok]
    return int(ok.sum())


_hot_list = {}


def master_hot_top(X, key):
    """Top 1 % of the master's excess over its same-colour neighbour median (the 'comb' candidate list)."""
    if key not in _hot_list:
        nb = same_colour_nb(X)
        ex = X - np.median(nb, axis=0)
        _hot_list[key] = ex > np.percentile(ex, 99)
    return _hot_list[key]


def repair_frame(C, L, top, free=None):
    """Per-frame 'comb' repair on calibrated frame C: list pixels that are outliers now (> 3 sigma over the same-colour
    neighbour median) or saturated in the raw light L."""
    ys, xs = np.nonzero(top)
    v = nb_values(C, ys, xs, 2)
    med = np.median(v, axis=0)
    s = frame_sigma(C, free)
    bad = ((C[ys, xs] - med) > 3 * s) | (L[ys, xs] >= 255)
    m = np.zeros(C.shape, bool)
    m[ys[bad], xs[bad]] = True
    repair_at(C, m)
    return int(bad.sum())


def frame_sigma(C, free=None):
    if free is None:
        free = ~star_mask() & VALID
    return max(mad(highpass(C, free)[free][::7]), 0.3)


def prot_rule(S, T=6.0, Tc=4.0, sigma=None, free=None):
    """Star-safe hot rule plus cold rule on a (stacked) image. Returns the repaired copy and (n_hot, n_cold)."""
    S = S.astype(np.float32).copy()
    if free is None:
        free = ~star_mask() & VALID
    bg = S - highpass(S, free)   # local smooth background
    if sigma is None:
        sigma = max(mad(highpass(S, free)[free][::5]), 0.05)
    nb = same_colour_nb(S)
    mx = nb.max(0)
    mn = nb.min(0)
    hot = (S - mx) > T * sigma
    cold = (mn - S) > Tc * sigma
    ys, xs = np.nonzero(hot)
    if len(ys):
        nbv = nb[:, ys, xs]
        b = bg[ys, xs]
        exc = S[ys, xs] - b
        samecol_up = (np.median(nbv, axis=0) - b) > 1.5 * sigma
        # each adjacent photosite above its own plane's background: the Link (core/Calib) and this reference both use
        # per-colour levels since 2026-12-09 (was one plane's bg for all colours, which keeps hot pixels on the darker
        # planes of a sky with colour)
        adj = (nb_values(S, ys, xs, 1) - nb_values(bg, ys, xs, 1)).mean(0)
        lit = adj > np.maximum(1.2 * sigma, 0.08 * exc)
        starlike = samecol_up | lit
        hot[ys[starlike], xs[starlike]] = False
    m = hot | cold
    repair_at(S, m)
    return S, (int(hot.sum()), int(cold.sum()))


# ---------------------------------------------------------------- stacking
def sigma_clip_mean(F, kappa=3.0, iters=3, floor=0.5):
    """Sigma-clipped mean along axis 0, around the median, MAD sigma per pixel."""
    keep = np.ones(F.shape, bool)
    for _ in range(iters):
        Fm = np.where(keep, F, np.nan)
        med = np.nanmedian(Fm, axis=0)
        s = 1.4826 * np.nanmedian(np.abs(Fm - med), axis=0)
        s = np.maximum(s, floor)
        keep = np.abs(F - med) <= kappa * s
    n = keep.sum(0)
    return np.where(n > 0, (F * keep).sum(0) / np.maximum(n, 1), np.median(F, axis=0)).astype(np.float32)


# ---------------------------------------------------------------- metrics
def stack_metrics(S, thr=None):
    """Residual background pattern on star-free valid pixels: robust sigma (MAD) and std (clipped at 50 MAD) of the
    per-plane high-pass, plus hot/cold counts: pixels above/below their same-colour neighbour median by thr ADU
    (default 5 x this stack's MAD sigma), off stars."""
    free = ~star_mask() & VALID
    hp = highpass(S, free)
    v = hp[free]
    s = mad(v)
    std = float(np.std(np.clip(v, -50 * s, 50 * s)))
    nb = same_colour_nb(S.astype(np.float32))
    d = S - np.median(nb, axis=0)
    t = 5 * s if thr is None else thr
    hot = int(((d > t) & free).sum())
    cold = int(((d < -t) & free).sum())
    return dict(sigma=round(s, 4), std=round(std, 4), hot=hot, cold=cold, thr=round(float(t), 4))
