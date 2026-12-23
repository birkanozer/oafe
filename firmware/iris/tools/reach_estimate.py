"""Estimate which OpenNGC objects each eyepiece x Barlow combination can show from a site, and the stacking presets.

The reference of the reach model: the GitHub Pages calculator (pages/reach.js) and the phone page's Point filter and
ready-made sessions (app/reach.js, a byte copy of pages/reach.js, with app/reachplan.js on top) run the same model in JS.
Every constant below is an assumption until a plate-solved sky session measures the zero point and e-/ADU; every
result is labelled "estimate, +-1.5 mag" on the phone.

usage: python reach_estimate.py <dir with OpenNGC NGC.csv and addendum.csv> --lat 40 --lon 30 [--date 2026-12-07]
       [--objects NGC6720,NGC6853]
OpenNGC (CC BY-SA 4.0): https://github.com/mattiaverga/OpenNGC, database_files/ (make_objects.py names the release).
Stdlib only. The GitHub Pages calculator (pages/reach.js) is the same model in JS: change both together
(tools/tests/test_pages_reach.py runs both on the same inputs).

Model:
  signal per pixel (e-/s) = F0 * area (the kit's 42 cm2, the central obstruction counted; a refractor's full aperture) * throughput * light * (arcsec/px)^2 * 10^(-0.4 SB)
  light = min(1, (camera lens entrance pupil / exit pupil)^2) (afocal: a wide exit pupil overfills the lens)
  noise per pixel per frame: 13 e- (session logs) plus the sky's shot noise; frames are read-noise limited
  frames for an SNR per 2x2-binned pixel: faint 5, clear 10, good 20; 26 s frames (Iris's longest,
  kSessionExpMax in core/Session.hpp), at most 999 (kSessionCountMax); THROUGHPUT, NOISE_E, EXP and BIN are the
  OV5640's (the page's camera profile replaces them)
  Moon (sky_at, moon_factor): Krisciunas & Schaefer 1991 (PASP 103, 1033), V band, extinction EXT; it multiplies the
  sky's light toward the target (phase, the Moon's altitude, its distance from the target, the target's altitude);
  Moon position low precision (Astronomical Almanac, ~0.3 deg).
  site: an object counts on a night when the clear preset's time fits the minutes it spends above MIN_ALT while the Sun
  is below SUN_ALT, its frames taken under the mean Moon factor on it over those minutes (exactly 1 with the Moon
  down: then the moonless count); "this year" = on at least one of the nights scanned (one a week from the date, each
  with its own Moon; one night's run, no multi-night stacking yet)
  galaxies: OpenNGC SurfBr is the mean over the whole disc; the core is taken as 2.5 mag brighter (a guess), counted
  for galaxies of total mag 12 or brighter; open clusters by total mag <= 11 (their stars, not surface brightness);
  a cluster with nebulosity (Cl+N) is one of them, its catalog magnitude is its stars' (M 42 alone stays a nebula)
  a nebula, planetaries apart, brighter as a whole than STAR_SB (a guess) carries its star's light: no surface brightness
"""
import argparse, csv, datetime as dt, math, os

D, TEL_FL, CAM_FL, PIX_UM, W, H = 76.0, 700.0, 3.6, 1.4, 2556, 1920
CLEAR_CM2, THROUGHPUT, F0_PER_CM2 = 42.0, 0.25, 1.0e6
TYPE = 'mirror'  # 'refractor': its full area, no central obstruction (a catadioptric's larger obstruction is ignored)
NOISE_E, SKY, LENS_PUPIL, AFOV = 13.0, 20.5, 1.4, 50.0
EXP, MAX_FRAMES, MIN_ALT, SUN_ALT, STEP_MIN = 26.0, 999, 30.0, -18.0, 10
CORE_GAIN, CORE_MAG, OCL_MAG = 2.5, 12.0, 11.0
STAR_SB = 16.0
BIN, EXT = 2, 0.172
EYEPIECES, BARLOWS = [25.0, 12.5, 8.0], [1.0, 2.0, 3.0, 0.5]
GROUPS = {'Galaxies': {'G', 'GPair', 'GTrpl', 'GGroup'}, 'Nebulae': {'PN', 'HII', 'EmN', 'Neb', 'RfN', 'SNR'},
          'Globulars': {'GCl'}, 'Open clusters': {'OCl', '*Ass', 'Cl+N'}}


def fnum(s):
    try:
        return float(s)
    except (TypeError, ValueError):
        return None


def sexa(s, hours):
    sgn = -1 if s.startswith('-') else 1
    a, b, c = (float(x) for x in s.lstrip('+-').split(':'))
    return sgn * (a + b / 60 + c / 3600) * (15 if hours else 1)


def load(d):
    out = []
    for fn in ('NGC.csv', 'addendum.csv'):
        with open(os.path.join(d, fn), encoding='utf-8') as f:
            for r in csv.DictReader(f, delimiter=';'):
                g = next((k for k, v in GROUPS.items() if r['Type'] in v), None)
                if not g or not r['RA'] or not r['Dec']:
                    continue
                m = r['M'].lstrip('0')
                if m == '42':
                    g = 'Nebulae'  # Cl+N, but known for its nebula
                a, b = fnum(r['MajAx']), fnum(r['MinAx'])
                b = b or a
                mag = fnum(r['V-Mag']) or fnum(r['B-Mag'])
                sb = fnum(r['SurfBr'])
                if sb is None and mag is not None and a:
                    sb = mag + 2.5 * math.log10(math.pi / 4 * a * b * 3600)  # mean over the ellipse
                if g == 'Nebulae' and r['Type'] != 'PN' and sb is not None and sb < STAR_SB:
                    sb = None  # its star's light
                out.append(dict(name=r['Name'], m=m, common=r['Common names'].split(',')[0],
                                group=g, ra=sexa(r['RA'], True), dec=sexa(r['Dec'], False), a=a, mag=mag, sb=sb))
    return out


def optics(e, bl, afov=None):
    mag = TEL_FL * bl / e
    scale = 206.265 * PIX_UM / (mag * CAM_FL)
    circle = (AFOV if afov is None else afov) / mag * 60
    return dict(e=e, b=bl, mag=mag, light=min(1.0, (LENS_PUPIL / (D / mag)) ** 2), scale=scale,
                fw=min(W * scale / 60, circle), fh=min(H * scale / 60, circle))


def snr_one(o, sb, exp, moon=1.0):
    """SNR of one frame of exp s per binned pixel; moon multiplies the sky's light (moon_factor)."""
    area = math.pi / 4 * (D / 10) ** 2 if TYPE == 'refractor' else CLEAR_CM2
    k = F0_PER_CM2 * area * THROUGHPUT * o['light'] * (o['scale'] * o['scale'])
    r, rs = k * 10 ** (-0.4 * sb), k * 10 ** (-0.4 * SKY) * moon
    return r * exp * BIN / math.sqrt((r + rs) * exp + NOISE_E * NOISE_E)


def frames(o, sb, snr, moon=1.0):
    x = snr / snr_one(o, sb, EXP, moon)
    return math.ceil(x * x)


def preset_sb(o, ob):
    """The surface brightness the presets use (the core's for a galaxy whose disc is out of reach), or None when the object
    is judged by its stars or has none."""
    sb = ob['sb']
    if ob['group'] == 'Open clusters' or sb is None:
        return None
    if ob['group'] == 'Galaxies' and ob['mag'] is not None and ob['mag'] <= CORE_MAG and frames(o, sb, 10) > MAX_FRAMES:
        return sb - CORE_GAIN
    return sb


def needed_frames(o, ob, moon=1.0):
    """Frames of the clear preset under the Moon factor moon, or None when the object is judged by its stars (the Moon
    ignored) / has no surface brightness. Disc or core is chosen without the Moon; the Moon only adds frames."""
    if ob['group'] == 'Open clusters':
        return 1 if ob['mag'] is not None and ob['mag'] <= OCL_MAG else None
    sb = preset_sb(o, ob)
    return None if sb is None else frames(o, sb, 10, moon)


def fits(o, ob, n0, night, k):
    """Whether object k (ob; n0 = needed_frames without the Moon) fits night (dark_minutes): the clear preset's frames
    under the night's mean Moon factor on it fit the minutes it is up in the dark."""
    tn = night['mins'][k]
    if n0 is None or n0 > MAX_FRAMES or tn <= 0 or tn < n0 * EXP / 60:  # the Moon only adds frames
        return False
    n = n0 if night['moon'][k] == 1 else needed_frames(o, ob, night['moon'][k])
    return n <= MAX_FRAMES and tn >= n * EXP / 60


def count(o, objs, tonight, year):
    """Reachable objects with optics o on the night tonight and on at least one of the nights year (dark_minutes each):
    {group: [tonight, year]}, the Messier ones [tonight, year] and the count on each night of year."""
    cnt = {g: [0, 0] for g in GROUPS}; mes = [0, 0]; nights = [0] * len(year)
    for k, ob in enumerate(objs):
        n0 = needed_frames(o, ob)
        if n0 is None or n0 > MAX_FRAMES:
            continue
        t, y = fits(o, ob, n0, tonight, k), False
        for i, night in enumerate(year):
            if fits(o, ob, n0, night, k):
                y = True; nights[i] += 1
        cnt[ob['group']][0] += t; cnt[ob['group']][1] += y
        mes[0] += t and bool(ob['m']); mes[1] += y and bool(ob['m'])
    return cnt, mes, nights


def sun_radec(jd):
    n = jd - 2451545.0
    L, g = math.radians((280.460 + 0.9856474 * n) % 360), math.radians((357.528 + 0.9856003 * n) % 360)
    lam = L + math.radians(1.915) * math.sin(g) + math.radians(0.020) * math.sin(2 * g)
    eps = math.radians(23.439 - 4e-7 * n)
    return math.degrees(math.atan2(math.cos(eps) * math.sin(lam), math.cos(lam))) % 360, \
        math.degrees(math.asin(math.sin(eps) * math.sin(lam)))


def moon_radec(jd):
    n = jd - 2451545.0
    T = n / 36525
    s = lambda a, b: math.sin(math.radians((a + b * T) % 360))  # noqa: E731
    lam = math.radians(218.32 + 481267.881 * T + 6.29 * s(135.0, 477198.87) - 1.27 * s(259.3, -413335.36) +
                       0.66 * s(235.7, 890534.22) + 0.21 * s(269.9, 954397.74) - 0.19 * s(357.5, 35999.05) -
                       0.11 * s(186.5, 966404.03))
    bet = math.radians(5.13 * s(93.3, 483202.02) + 0.28 * s(228.2, 960400.89) - 0.28 * s(318.3, 6003.15) -
                       0.17 * s(217.6, -407332.21))
    eps = math.radians(23.439 - 4e-7 * n)
    return math.degrees(math.atan2(math.sin(lam) * math.cos(eps) - math.tan(bet) * math.sin(eps), math.cos(lam))) % 360, \
        math.degrees(math.asin(math.sin(bet) * math.cos(eps) + math.cos(bet) * math.sin(eps) * math.sin(lam)))


def moon_factor(sky, moon_alt, phase, sep, alt):
    """Krisciunas & Schaefer 1991: the factor the Moon puts on the light of a sky of `sky` mag/arcsec2 (1 when the Moon
    or the target is below the horizon). phase: phase angle (deg, 0 = full); sep: Moon to target (deg)."""
    return moon_on(moon_pre(sky, moon_alt, phase), sep, alt)


def airmass(a):
    """K&S eq. 3."""
    c = math.cos(math.radians(a))
    return 1 / math.sqrt(1 - 0.96 * c * c)


def moon_pre(sky, moon_alt, phase):
    """moon_factor's terms that depend only on the Moon and the sky (one per step): the Moon's light after its extinction
    (eqs. 8-9) and the dark sky in nanolamberts (Garstang eq. 19); None with the Moon down."""
    if moon_alt <= 0:  # shortcut: no glow from a Moon just below the horizon; upgrade if SQM shows it
        return None
    a2 = phase * phase
    return (10 ** (-0.4 * (3.84 + 0.026 * abs(phase) + 4e-9 * a2 * a2)) * 10 ** (-0.4 * EXT * airmass(moon_alt)),
            34.08 * math.exp(20.7233 - 0.92104 * sky))


def moon_on(q, sep, alt):
    """moon_factor toward a target sep deg from the Moon at altitude alt, from moon_pre's terms q (None: 1)."""
    if q is None or alt <= 0:
        return 1
    c, sm = math.cos(math.radians(sep)), max(sep, 1)
    f = 10 ** 5.36 * (1.06 + c * c) + (6.2e7 / (sm * sm) if sep < 10 else 10 ** (6.15 - sep / 40))  # eq. 21
    return 1 + f * q[0] * (1 - 10 ** (-0.4 * EXT * airmass(alt))) / q[1]


def sep_deg(r1, d1, r2, d2):
    """Distance between two sky positions (deg)."""
    return math.degrees(math.acos(max(-1, min(1, math.sin(math.radians(d1)) * math.sin(math.radians(d2)) +
                                          math.cos(math.radians(d1)) * math.cos(math.radians(d2)) *
                                          math.cos(math.radians(r1 - r2))))))


def sky_at(sky, ra, dec, lat, lon, jd):
    """Target, Moon and Sun altitudes, the Moon's phase angle, lit share and distance from the target, its factor."""
    lst, phi = math.radians((280.46061837 + 360.98564736629 * (jd - 2451545.0) + lon) % 360), math.radians(lat)
    def alt(r, d):  # noqa: E306
        return math.degrees(math.asin(math.sin(phi) * math.sin(math.radians(d)) + math.cos(phi) *
                                      math.cos(math.radians(d)) * math.cos(lst - math.radians(r))))
    sep = sep_deg
    (mr, md), (sr, sd) = moon_radec(jd), sun_radec(jd)
    a, ma, phase = alt(ra, dec), alt(mr, md), 180 - sep(sr, sd, mr, md)
    ms = sep(ra, dec, mr, md)
    return dict(alt=a, moonAlt=ma, sunAlt=alt(sr, sd), phase=phase, illum=(1 + math.cos(math.radians(phase))) / 2,
                moonSep=ms, moon=moon_factor(sky, ma, phase, ms, a))


def noon_jd(lon, day):
    """The night's start (jd, UT): local noon from lon on `day`."""
    t0 = dt.datetime(day.year, day.month, day.day, 12, tzinfo=dt.timezone.utc) - dt.timedelta(hours=lon / 15)
    return t0.timestamp() / 86400 + 2440587.5


def step_sky(jd, phi, lon):
    """One step of a night: local sidereal time (rad), the sine of the Sun's altitude, the Moon's ra, dec and altitude
    (deg) and its phase angle (deg, 0 = full)."""
    lst = math.radians((280.46061837 + 360.98564736629 * (jd - 2451545.0) + lon) % 360)
    sr, sd = sun_radec(jd)
    mr, md = moon_radec(jd)
    sra, sdec = math.radians(sr), math.radians(sd)
    sun = math.sin(phi) * math.sin(sdec) + math.cos(phi) * math.cos(sdec) * math.cos(lst - sra)
    moon_alt = math.degrees(math.asin(math.sin(phi) * math.sin(math.radians(md)) + math.cos(phi) *
                                      math.cos(math.radians(md)) * math.cos(lst - math.radians(mr))))
    return lst, sun, mr, md, moon_alt, 180 - sep_deg(sr, sd, mr, md)


def dark_minutes(objs, lat, lon, day):
    """Minutes each object spends above MIN_ALT while the Sun is below SUN_ALT, local noon to noon after `day`, and the
    mean Moon factor on it over those minutes (moon_factor on SKY; exactly 1 with the Moon down or the object never
    up): dict(mins, moon, dark) (dark: the night's dark minutes)."""
    jd0, phi = noon_jd(lon, day), math.radians(lat)
    ra = [math.radians(o['ra']) for o in objs]
    sd = [math.sin(math.radians(o['dec'])) for o in objs]
    cd = [math.cos(math.radians(o['dec'])) for o in objs]
    a = [math.sin(phi) * x for x in sd]
    b = [math.cos(phi) * x for x in cd]
    lim, mins, moon, dark = math.sin(math.radians(MIN_ALT)), [0] * len(objs), [0.0] * len(objs), 0
    for i in range(0, 24 * 60, STEP_MIN):
        lst, sun, mr, md, moon_alt, phase = step_sky(jd0 + i / 1440, phi, lon)
        if sun > math.sin(math.radians(SUN_ALT)):
            continue
        dark += STEP_MIN
        pre, smd, cmd, mra = moon_pre(SKY, moon_alt, phase), math.sin(math.radians(md)), math.cos(math.radians(md)), \
            math.radians(mr)
        for k in range(len(objs)):
            h = a[k] + b[k] * math.cos(lst - ra[k])
            if h < lim:
                continue
            mins[k] += STEP_MIN
            moon[k] += moon_on(pre, math.degrees(math.acos(max(-1, min(1, sd[k] * smd + cd[k] * cmd *
                                                                     math.cos(ra[k] - mra))))),
                               math.degrees(math.asin(h))) if pre else 1
    moon = [m / (n / STEP_MIN) if n else 1 for m, n in zip(moon, mins)]
    return dict(mins=mins, moon=moon, dark=dark)


def moon_night(lat, lon, day):
    """The Moon over the same night: dict(dark, moonless, illum): dark minutes (as dark_minutes), those with the Moon
    below the horizon and its lit share at the darkest step."""
    jd0, phi = noon_jd(lon, day), math.radians(lat)
    dark = moonless = illum = 0
    low = 2
    for i in range(0, 24 * 60, STEP_MIN):
        _, sun, _, _, moon_alt, phase = step_sky(jd0 + i / 1440, phi, lon)
        if sun < low:
            low, illum = sun, (1 + math.cos(math.radians(phase))) / 2
        if sun > math.sin(math.radians(SUN_ALT)):
            continue
        dark += STEP_MIN
        moonless += STEP_MIN if moon_alt <= 0 else 0
    return dict(dark=dark, moonless=moonless, illum=illum)


def hm(n):
    m = round(n * EXP / 60)
    return '%d min' % m if m < 60 else '%d h %02d min' % (m // 60, m % 60)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('dir'); ap.add_argument('--lat', type=float, required=True)
    ap.add_argument('--lon', type=float, required=True)
    ap.add_argument('--date', default=dt.date.today().isoformat())
    ap.add_argument('--objects', default='NGC6720,NGC6853,NGC6205,NGC1952,NGC3034,NGC0224,NGC1976,NGC5194')
    a = ap.parse_args()
    day = dt.date.fromisoformat(a.date)
    objs = load(a.dir)
    year = [dark_minutes(objs, a.lat, a.lon, day + dt.timedelta(days=k)) for k in range(0, 365, 7)]
    tonight, mn = year[0], moon_night(a.lat, a.lon, day)
    print('site %.1f, %.1f; night of %s: %.1f h of darkness (Sun below %g deg), %.1f h of it without the Moon (%d %% '
          'lit); objects above %g deg' % (a.lat, a.lon, a.date, mn['dark'] / 60, SUN_ALT, mn['moonless'] / 60,
                                          round(100 * mn['illum']), MIN_ALT))
    print()
    hdr = ('| Eyepiece x Barlow | Field | Light | ' + ' | '.join(GROUPS) +
           ' | Tonight | This year | Messier tonight / year |')
    print(hdr); print('|' + '---|' * (hdr.count('|') - 1))
    for e in EYEPIECES:
        for bl in BARLOWS:
            o = optics(e, bl)
            cnt, (mt, my), _ = count(o, objs, tonight, year)
            print('| %g mm x %s | %.0f x %.0f arcmin | %d %% | %s | %d | %d | %d / %d |' % (
                e, 'none' if bl == 1 else '%gx' % bl, o['fw'], o['fh'], round(100 * o['light']),
                ' | '.join('%d / %d' % tuple(cnt[g]) for g in GROUPS),
                sum(c[0] for c in cnt.values()), sum(c[1] for c in cnt.values()), mt, my))
    print('\n(per type: tonight / this year; with the Moon)\n')
    byname = {ob['name']: (ob, tn) for ob, tn in zip(objs, tonight['mins'])}
    for e, bl in [(12.5, 1.0), (12.5, 3.0)]:
        o = optics(e, bl)
        print('%g mm x %s, presets %g s x2 faint / clear / good:' % (e, 'none' if bl == 1 else '%gx' % bl, EXP))
        for nm in a.objects.split(','):
            ob, tn = byname.get(nm, (None, 0))
            sb = preset_sb(o, ob) if ob else None
            if sb is None:
                continue
            cells = ['x%d (%s)' % (n, hm(n)) if n <= MAX_FRAMES else 'over %d' % MAX_FRAMES
                     for n in (frames(o, sb, s) for s in (5, 10, 20))]
            print('  %s%s %s: %s; up %.1f h in the dark tonight%s%s' % (
                ('M' + ob['m'] + ' ') if ob['m'] else '', nm, ob['common'], ' / '.join(cells), tn / 60,
                ' [core]' if sb != ob['sb'] else '', ' [wider than the field]' if ob['a'] and ob['a'] > o['fw'] else ''))


if __name__ == '__main__':
    main()
