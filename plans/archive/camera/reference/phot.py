"""Star list, aperture photometry and empirical (random empty aperture) noise, on the 2x2-summed calibrated image."""
import json, os
import numpy as np
from scipy import ndimage as ndi
from common import *
from calib import *

RAP, RIN, ROUT = 2.5, 4.5, 7.0          # aperture and annulus radii in 2x2 (binned-quad) pixels
_m = int(np.ceil(ROUT)) + 1
_yy, _xx = np.mgrid[-_m:_m + 1, -_m:_m + 1]
_rr = np.hypot(_yy, _xx)
AP = _rr <= RAP
AN = (_rr >= RIN) & (_rr <= ROUT)


def phot(l, pos):
    """Flux (aperture sum minus area x annulus median) at integer positions (y, x) of lum2 image l."""
    out = []
    for y, x in pos:
        w = l[y - _m:y + _m + 1, x - _m:x + _m + 1]
        an = w[AN]
        m = np.median(an)
        s = 1.4826 * np.median(np.abs(an - m)) + 1e-3
        an = an[np.abs(an - m) < 3 * s]                 # clipped mean: the median is quantised on 8-bit frames
        out.append(float(w[AP].sum() - AP.sum() * an.mean()))
    return np.array(out)


def empty_positions(n=300, seed=1):
    """Random lum2 positions inside the lit rig disc whose annulus box avoids every star."""
    m2 = star_mask()[::2, ::2]
    bad = ndi.binary_dilation(m2, iterations=_m + 1)
    yy, xx = np.mgrid[0:m2.shape[0], 0:m2.shape[1]]
    ys, xs = np.nonzero((~bad) & (np.hypot(yy - 245, xx - 300) < 90))
    rng = np.random.default_rng(seed)
    i = rng.choice(len(ys), n, replace=False)
    return list(zip(ys[i], xs[i]))


def snr(l, stars, empt):
    """Per-star flux and SNR = flux / std of the same aperture on empty sky (pattern included)."""
    f = phot(l, stars)
    e = phot(l, empt)
    noise = 1.4826 * np.median(np.abs(e - np.median(e)))
    return f, noise


def pick_stars():
    """8 isolated rig stars spanning the brightness range, from the deepest stack (25 s x4, 50 frames). Cached JSON."""
    p = os.path.join(OUT, "stars.json")
    if os.path.exists(p):
        return [tuple(s) for s in json.load(open(p))["pos"]]
    E, G = 25, 4
    a, _ = load(light_prefix(E, G))
    a = a.astype(np.float32)
    X = master_excess(E, G)
    S = a.mean(0) - master_bias(G)
    C = S - fit_k(S, X, fit_free(X)) * X
    repair_frame(C, a.max(0), master_hot_top(X, (E, G)))
    R, _ = prot_rule(C)
    l = lum2(R)
    sm = ndi.gaussian_filter(ndi.median_filter(l, 3), 1.0)
    r = sm - ndi.median_filter(sm, 41)
    r = r + 1e-4 * np.random.default_rng(0).random(r.shape)       # break plateau ties
    s = mad(r)
    pk = (r == ndi.maximum_filter(r, 7)) & (r > 5 * s)
    ys, xs = np.nonzero(pk)
    keep = [(y, x) for y, x in zip(ys, xs) if np.hypot(y - 245, x - 300) < 95]          # the lit rig disc
    ys = np.array([k[0] for k in keep]); xs = np.array([k[1] for k in keep])
    f = phot(l, list(zip(ys, xs)))
    d = np.hypot(ys[:, None] - ys[None], xs[:, None] - xs[None]) + np.eye(len(ys)) * 999
    iso = d.min(1) > 9
    rawpk = np.array([a[:, 2 * y - 4:2 * y + 6, 2 * x - 4:2 * x + 6].max() for y, x in zip(ys, xs)])
    cand = [(f[i], ys[i], xs[i], rawpk[i]) for i in range(len(ys)) if iso[i] and f[i] > 0]
    cand.sort(reverse=True)
    print("isolated candidates (flux, y2, x2, raw peak over 50 frames):")
    print("  all in disc:", len(ys), " isolated:", len(cand))
    for c in cand:
        print(f"  {c[0]:8.1f} y{c[1]:4d} x{c[2]:4d} raw {c[3]:.0f}")
    # the rig has 10 bright stars (flux ~1000-1500) and 5 faint field stars (~30-80): take 4 + 4 across the range,
    # including the one that clips at 255 (second brightest)
    picks = [cand[i] for i in (0, 1, 4, 9, 10, 12, 13, 14)]
    picks.sort(reverse=True)
    pos = [(int(c[1]), int(c[2])) for c in picks]
    json.dump({"pos": pos, "flux_25s_x4_50": [round(c[0], 1) for c in picks],
               "rawpeak": [int(c[3]) for c in picks]}, open(p, "w"), indent=1)
    return pos


if __name__ == "__main__":
    print(pick_stars())
