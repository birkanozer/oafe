"""Export FITS stacks (BITPIX -32, ADU above black, 2D binned Bayer) for the side-by-side viewer into stacks/."""
import os
import numpy as np
from common import *
from calib import *
from main import calibrate

DST = os.path.join(OUT, "stacks")
os.makedirs(DST, exist_ok=True)


def card(k, v, c=""):
    if isinstance(v, str):
        vs = f"'{v:<8}'"
        s = f"{k:<8}= {vs:<20}"
    elif isinstance(v, bool):
        s = f"{k:<8}= {('T' if v else 'F'):>20}"
    else:
        s = f"{k:<8}= {v:>20}"
    if c:
        s += f" / {c}"
    return s[:80].ljust(80)


def write_fits(path, img, keys):
    img = np.asarray(img, np.float32)
    h, w = img.shape
    cards = [card("SIMPLE", True), card("BITPIX", -32), card("NAXIS", 2), card("NAXIS1", w), card("NAXIS2", h)]
    cards += [card(k, v, c) for k, v, c in keys]
    cards += [card("BAYERPAT", "BGGR", "hardware 2x2 binned CFA"), card("BUNIT", "ADU", "above black (bias subtracted)")]
    cards.append("END".ljust(80))
    hdr = "".join(cards)
    hdr += " " * (-len(hdr) % 2880)
    data = img.astype(">f4").tobytes()
    data += b"\0" * (-len(data) % 2880)
    with open(path, "wb") as f:
        f.write(hdr.encode("ascii") + data)


def sigclip_full(F, floor, rows=96):
    out = np.empty(F.shape[1:], np.float32)
    for y in range(0, F.shape[1], rows):
        out[y:y + rows] = sigma_clip_mean(F[:, y:y + rows], 3.0, 3, floor)
    return out


def median_full(F, rows=96):
    out = np.empty(F.shape[1:], np.float32)
    for y in range(0, F.shape[1], rows):
        out[y:y + rows] = np.median(F[:, y:y + rows], axis=0)
    return out


def save(pair, method, n, img, E, G, note):
    keys = [("EXPTIME", float(E), "s per frame"), ("GAIN", G, "OV5640 gain"), ("NFRAMES", n, ""),
            ("METHOD", method, note[:40]), ("PAIR", pair, "")]
    p = os.path.join(DST, f"{pair}_{method}_n{n}.fits")
    write_fits(p, img, keys)
    print("wrote", os.path.basename(p), flush=True)


for E in EXPS:
    for G in GAINS:
        pair = f"e{E}-g{G}"
        a, _ = load(light_prefix(E, G))
        B = master_bias(G)
        X = master_excess(E, G)
        write_fits(os.path.join(DST, f"master-dark_{pair}.fits"), X,
                   [("EXPTIME", float(E), "s per frame"), ("GAIN", G, ""), ("NFRAMES", 10, "darks"),
                    ("METHOD", "master-dark", "mean of darks minus master bias"), ("PAIR", pair, "")])
        print("wrote", f"master-dark_{pair}.fits", flush=True)
        F, ks = calibrate(a, B, X, "kframe+repair", master_hot_top(X, (E, G)))
        free = ~star_mask() & VALID
        floor = max(float(np.std(np.clip((F[1] - F[0])[free], -20, 20)) / 2 ** .5), 0.3)
        save(pair, "single", 1, F[0], E, G, "scaled dark + list repair, frame 1")
        for n in (10, 20, 50):
            S, _ = prot_rule(sigclip_full(F[:n], floor))
            save(pair, "best", n, S, E, G, "scaled dark+repair, sigclip k3, rule")
            if (E, G) == (25, 4) and n == 50:
                save(pair, "sigclip", 50, S, E, G, "same as best")
                save(pair, "mean", 50, prot_rule(F.mean(0))[0], E, G, "scaled dark+repair, mean, rule")
                save(pair, "median", 50, prot_rule(median_full(F))[0], E, G, "scaled dark+repair, median, rule")
                save(pair, "scaledrepair", 50, prot_rule(F.mean(0))[0], E, G, "scaled dark + repair, mean")
        if (E, G) == (25, 4):
            for m, mode, note in (("nodark", "none", "bias only, mean"), ("master", "k1", "unscaled master, mean"),
                                  ("scaled", "kframe", "k-scaled master per frame, mean")):
                Fm, _ = calibrate(a, B, X, mode)
                save(pair, m, 50, Fm.mean(0), E, G, note)
                del Fm
        del F
