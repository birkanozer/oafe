"""Shared loading and helpers for the 2026-12-08 stacking analysis (PC only). Reference for the Link's core/Calib
(plans/camera/design.md section 5); set OAFE_TEST_DIR to the test night's folder."""
import glob, json, os, re, sys
import numpy as np
from scipy import ndimage as ndi

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "bench"))
from run_night import parse_fits  # noqa: E402

# The test night's folder (card copy under card/, runner log run/night.jsonl), kept outside the repo.
ROOT = os.environ.get("OAFE_TEST_DIR", "OAFE-test-2026-12-08")
LAB = os.path.join(ROOT, "card", "OAFE", "LAB")
OUT = os.path.join(ROOT, "analysis")
CACHE = os.path.join(OUT, "cache")
BLACK = 67
EXPS = (10, 20, 25)
GAINS = (1, 2, 4)

_meta = None


def meta():
    """name (basename) -> night.jsonl frame record (last one wins)."""
    global _meta
    if _meta is None:
        _meta = {}
        with open(os.path.join(ROOT, "run", "night.jsonl")) as f:
            for ln in f:
                r = json.loads(ln)
                if r.get("kind") == "frame" and r.get("name"):
                    _meta[os.path.basename(r["name"])] = r
    return _meta


def files(prefix):
    """Frames of tags starting with prefix-sN (all shots), in shot then index order."""
    fs = glob.glob(os.path.join(LAB, prefix + "*_*.fits"))
    def key(p):
        b = os.path.basename(p)
        m = re.match(r"(.*?)(?:-s(\d+))?_bin2_.*_(\d{3})\.fits$", b)
        return (int(m.group(2) or 0), int(m.group(3)))
    return sorted(fs, key=key)


def load(prefix, cache=True):
    """Stack of frames (N, H, W) uint8 ADU plus their basenames. Cached as .npy."""
    os.makedirs(CACHE, exist_ok=True)
    cp = os.path.join(CACHE, prefix + ".npz")
    fs = files(prefix)
    names = [os.path.basename(p) for p in fs]
    if cache and os.path.exists(cp):
        z = np.load(cp)
        if list(z["names"]) == names:
            return z["a"], names
    arr = []
    for p in fs:
        with open(p, "rb") as f:
            arr.append(parse_fits(f.read()).astype(np.uint8))
    shapes = {a.shape for a in arr}
    if len(shapes) != 1:
        raise ValueError(f"{prefix}: mixed shapes {shapes}")
    a = np.stack(arr)
    if cache:
        np.savez(cp, a=a, names=np.array(names))
    return a, names


def light_prefix(E, G):
    return f"L-e{E}-g{G}-s"


def dark_prefix(E, G):
    return f"D-e{E}-g{G}-s1"


def bias_prefix(G):
    return f"B-g{G}_"


def temps(names):
    m = meta()
    return np.array([m.get(n, {}).get("chipC", np.nan) for n in names], float)


def mad(a):
    a = np.asarray(a, float).ravel()
    med = np.median(a)
    return 1.4826 * float(np.median(np.abs(a - med)))


# ---------------------------------------------------------------- CFA helpers
def planes(a):
    """4 Bayer planes of a (..., H, W) image."""
    return [a[..., dy::2, dx::2] for dy in (0, 1) for dx in (0, 1)]


def same_colour_nb(a):
    """(8, H, W) stack of the 8 same-colour neighbours (offsets +-2), edge-reflected."""
    p = np.pad(a, 2, mode="reflect")
    h, w = a.shape
    return np.stack([p[2 + dy:2 + dy + h, 2 + dx:2 + dx + w] for dy in (-2, 0, 2) for dx in (-2, 0, 2) if dy or dx])


def adjacent_nb(a):
    """(8, H, W) stack of the 8 adjacent photosites (other colours, offsets +-1)."""
    p = np.pad(a, 1, mode="reflect")
    h, w = a.shape
    return np.stack([p[1 + dy:1 + dy + h, 1 + dx:1 + dx + w] for dy in (-1, 0, 1) for dx in (-1, 0, 1) if dy or dx])


def smooth_bg(a, size=33):
    """Smooth background per Bayer plane (median filter on each plane, then a box smooth)."""
    out = np.empty(a.shape, float)
    for dy in (0, 1):
        for dx in (0, 1):
            p = a[dy::2, dx::2].astype(float)
            m = ndi.median_filter(p, size=size, mode="reflect")
            out[dy::2, dx::2] = ndi.uniform_filter(m, size=9, mode="reflect")
    return out


def lum2(a):
    """2x2 superpixel sum (one value per Bayer quad), shape (H/2, W/2)."""
    h, w = a.shape[-2] // 2 * 2, a.shape[-1] // 2 * 2
    a = a[..., :h, :w].astype(float)
    return a[..., 0::2, 0::2] + a[..., 0::2, 1::2] + a[..., 1::2, 0::2] + a[..., 1::2, 1::2]
