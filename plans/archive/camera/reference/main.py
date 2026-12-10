"""Main analysis: Q1 (frame count), Q2 (calibration), Q3 (exposure x gain), Q5 inputs. Writes results/main_e<E>_g<G>.json."""
import json, os, sys, time
import numpy as np
from common import *
from calib import *
from phot import *

RES = os.path.join(OUT, "results")
os.makedirs(RES, exist_ok=True)
STARS = pick_stars()
EMPTY = empty_positions()
SUBSETS = {1: [[i] for i in range(10)],
           5: [list(range(i, i + 5)) for i in range(0, 50, 5)],
           10: [list(range(i, i + 10)) for i in range(0, 50, 10)],
           20: [list(range(0, 20)), list(range(20, 40))],
           25: [list(range(0, 25)), list(range(25, 50))],
           30: [list(range(0, 30))],
           50: [list(range(50))]}


def measure(S):
    l = lum2(S)
    f = phot(l, STARS)
    e = phot(l, EMPTY)
    return f, e


def calibrate(a, B, X, mode, top=None):
    """Per-frame calibrated frames (float32). mode: none | k1 | kframe | kframe+repair. Returns frames and k list."""
    free = fit_free(X)
    hpX = highpass(X, free)
    F = np.empty(a.shape, np.float32)
    ks = []
    for i in range(len(a)):
        Lb = a[i].astype(np.float32) - B
        if mode == "none":
            F[i] = Lb
            continue
        k = 1.0 if mode == "k1" else fit_k(Lb, X, free, hpX)
        ks.append(k)
        C = Lb - k * X
        if mode == "kframe+repair":
            repair_frame(C, a[i], top)
        F[i] = C
    return F, ks


def series(F, rule):
    """Q1 series: per N, per subset: star fluxes, empty-aperture fluxes, pixel noise."""
    out = {}
    free = ~star_mask() & VALID
    for N, subs in SUBSETS.items():
        rows = []
        for sub in subs:
            S = F[sub].mean(0)
            if rule:
                S, _ = prot_rule(S)
            f, e = measure(S)
            hp = highpass(S, free)[free]
            rows.append(dict(flux=f.tolist(), e_std=float(np.std(e)), e_mad=mad(e), e_mean=float(np.mean(e)),
                             px_mad=mad(hp), px_std=float(np.std(hp))))
        out[N] = rows
    return out


def run(E, G):
    t0 = time.time()
    a, names = load(light_prefix(E, G))
    B = master_bias(G)
    X10 = master_excess(E, G, 10)
    X5 = master_excess(E, G, 5)
    d, _ = dark_frames(E, G)
    X610 = d[5:10].mean(0) - B
    XP = master_pooled(E, G)
    top = master_hot_top(X10, (E, G))
    topP = master_hot_top(XP, ("P", E, G))
    res = dict(E=E, G=G, temps=temps(names).tolist(), names=names)

    # raw light per-frame stats for Q3/Q5
    res["level"] = (a.reshape(len(a), -1).astype(np.float32) - 0).mean(1).tolist()
    clip = []
    for (y, x) in STARS[:4]:
        w = a[:, 2 * y - 6:2 * y + 8, 2 * x - 6:2 * x + 8]
        clip.append(dict(frames_with_255=int((w.reshape(50, -1).max(1) >= 255).sum()),
                         peak_med=float(np.median(w.reshape(50, -1).max(1)))))
    res["clip"] = clip

    # per-frame single-frame star flux (c-calibrated, for temporal scatter) is taken from the series N=1 below
    stacks = {}
    variants = [("a", "none", X10, None, False), ("b", "k1", X10, None, False), ("c", "kframe", X10, None, False),
                ("d", "kframe+repair", X10, top, True), ("c5", "kframe", X5, None, False),
                ("c610", "kframe", X610, None, False), ("d5", "kframe+repair", X5, master_hot_top(X5, ("5", E, G)), True),
                ("cP", "kframe", XP, None, False), ("dP", "kframe+repair", XP, topP, True)]
    for name, mode, X, tp, rule in variants:
        F, ks = calibrate(a, B, X, mode, tp)
        res["k_" + name] = ks
        S = F.mean(0)
        if rule:
            S, nhc = prot_rule(S)
            res["stackrule_" + name] = nhc
        stacks[name] = S
        f, e = measure(S)
        res["s50_" + name] = dict(flux=f.tolist(), e_std=float(np.std(e)), e_mad=mad(e))
        if name in ("a", "c", "d", "dP"):
            res["series_" + name] = series(F, rule)
            # temporal: single-frame flux of every frame (with the stack rule per frame for d)
            if name in ("d", "dP"):
                fl = []
                for i in range(50):
                    Si, _ = prot_rule(F[i])
                    fl.append(measure(Si)[0].tolist())
                res["single_" + name] = fl
        if name == "d":
            np.save(os.path.join(CACHE, f"stack_d_e{E}_g{G}.npy"), S)
        if name in ("a", "b", "c"):
            np.save(os.path.join(CACHE, f"stack_{name}_e{E}_g{G}.npy"), S)
        del F
        print(f"  e{E} g{G} {name} done {time.time() - t0:.0f}s", flush=True)
    # Q2 metrics, common absolute hot threshold = 5 x the d stack's sigma
    thr = 5 * stack_metrics(stacks["d"])["sigma"]
    res["metrics"] = {n: dict(stack_metrics(S), **{"hot_common": stack_metrics(S, thr)["hot"],
                                                  "cold_common": stack_metrics(S, thr)["cold"]})
                      for n, S in stacks.items()}
    res["thr_common"] = thr
    # master-dark noise share: lights calibrated with darks 1-5 minus with darks 6-10 (light noise cancels)
    free = ~star_mask() & VALID
    dd = highpass(stacks["c5"] - stacks["c610"], free)[free]
    res["master_split"] = dict(diff_std=float(np.std(dd)), diff_mad=mad(dd),
                               x10_noise_est=mad(dd) / 2, x5_noise_est=mad(dd) / 2 ** 0.5)
    # dark frame temporal noise (std of frame-pair differences / sqrt 2, valid area)
    dif = (d[1] - d[0])[VALID]
    res["dark_temporal_std"] = float(np.std(np.clip(dif, -20, 20)) / 2 ** 0.5)
    lf = a[1].astype(np.float32) - a[0]
    res["light_temporal_std"] = float(np.std(np.clip(lf[free], -20, 20)) / 2 ** 0.5)
    json.dump(res, open(os.path.join(RES, f"main_e{E}_g{G}.json"), "w"))
    print(f"e{E} g{G} written {time.time() - t0:.0f}s", flush=True)


if __name__ == "__main__":
    star_mask()
    pairs = [(E, G) for E in EXPS for G in GAINS]
    if len(sys.argv) > 1:
        pairs = [tuple(int(v) for v in p.split(",")) for p in sys.argv[1:]]
    for E, G in pairs:
        run(E, G)
