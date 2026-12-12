"""Estimate which OpenNGC objects each eyepiece x Barlow combination can show from a site, and the stacking presets.

Prototype of the reachable-objects filter (BACKLOG "Reachable objects filter"); the device matrix and the GitHub Pages
calculator are to use the same model. Every constant below is an assumption until a plate-solved sky session measures
the zero point and e-/ADU.

usage: python reach_estimate.py <dir with OpenNGC NGC.csv and addendum.csv> --lat 40 --lon 30 [--date 2026-12-07]
       [--objects NGC6720,NGC6853]
OpenNGC (CC BY-SA 4.0): https://github.com/mattiaverga/OpenNGC, database_files/ (make_objects.py names the release).
Stdlib only. The GitHub Pages calculator (pages/reach.js) is the same model in JS: change both together
(tools/tests/test_pages_reach.py runs both on the same inputs).

Model:
  signal per pixel (e-/s) = F0 * area * throughput * light * (arcsec/px)^2 * 10^(-0.4 SB)
  light = min(1, (camera lens entrance pupil / exit pupil)^2) (afocal: a wide exit pupil overfills the lens)
  noise per pixel per frame: 13 e- (session logs) plus the sky's shot noise; frames are read-noise limited
  frames for an SNR per 2x2-binned pixel: faint 5, clear 10, good 20; 26 s frames (the Link's longest,
  kSessionExpMax in core/Session.hpp), at most 999 (kSessionCountMax); THROUGHPUT, NOISE_E, EXP and BIN are the
  OV5640's (the page's camera profile replaces them)
  Moon (sky_at, moon_factor): Krisciunas & Schaefer 1991 (PASP 103, 1033), V band, extinction EXT; it multiplies the
  sky's light toward the target (phase, the Moon's altitude, its distance from the target, the target's altitude);
  Moon position low precision (Astronomical Almanac, ~0.3 deg). The counts below assume a moonless sky.
  site: an object counts on a night when the clear preset's time fits the minutes it spends above MIN_ALT while the Sun
  is below SUN_ALT; "this year" = on at least one night of the year (one night's run, no multi-night stacking yet)
  galaxies: OpenNGC SurfBr is the mean over the whole disc; the core is taken as 2.5 mag brighter (a guess), counted
  for galaxies of total mag 12 or brighter; open clusters by total mag <= 11 (their stars, not surface brightness)
"""
import argparse, csv, datetime as dt, math, os

D, TEL_FL, CAM_FL, PIX_UM, W, H = 76.0, 700.0, 3.6, 1.4, 2556, 1920
CLEAR_CM2, THROUGHPUT, F0_PER_CM2 = 42.0, 0.25, 1.0e6
NOISE_E, SKY, LENS_PUPIL, AFOV = 13.0, 20.5, 1.4, 50.0
EXP, MAX_FRAMES, MIN_ALT, SUN_ALT, STEP_MIN = 26.0, 999, 30.0, -18.0, 10
CORE_GAIN, CORE_MAG, OCL_MAG = 2.5, 12.0, 11.0
BIN, EXT = 2, 0.172
EYEPIECES, BARLOWS = [25.0, 12.5, 8.0], [1.0, 2.0, 3.0, 0.5]
GROUPS = {'Galaxies': {'G', 'GPair', 'GTrpl', 'GGroup'}, 'Nebulae': {'PN', 'HII', 'EmN', 'Neb', 'RfN', 'SNR', 'Cl+N'},
          'Globulars': {'GCl'}, 'Open clusters': {'OCl', '*Ass'}}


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
                a, b = fnum(r['MajAx']), fnum(r['MinAx'])
                b = b or a
                mag = fnum(r['V-Mag']) or fnum(r['B-Mag'])
                sb = fnum(r['SurfBr'])
                if sb is None and mag is not None and a:
                    sb = mag + 2.5 * math.log10(math.pi / 4 * a * b * 3600)  # mean over the ellipse
                out.append(dict(name=r['Name'], m=r['M'].lstrip('0'), common=r['Common names'].split(',')[0],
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
    k = F0_PER_CM2 * CLEAR_CM2 * THROUGHPUT * o['light'] * (o['scale'] * o['scale'])
    r, rs = k * 10 ** (-0.4 * sb), k * 10 ** (-0.4 * SKY) * moon
    return r * exp * BIN / math.sqrt((r + rs) * exp + NOISE_E * NOISE_E)


def frames(o, sb, snr):
    x = snr / snr_one(o, sb, EXP)
    return math.ceil(x * x)


def needed_frames(o, ob):
    """Frames of the clear preset, or None when the object is judged by its stars / has no surface brightness."""
    if ob['group'] == 'Open clusters':
        return 1 if ob['mag'] is not None and ob['mag'] <= OCL_MAG else None
    if ob['sb'] is None:
        return None
    n = frames(o, ob['sb'], 10)
    if ob['group'] == 'Galaxies' and n > MAX_FRAMES and ob['mag'] is not None and ob['mag'] <= CORE_MAG:
        n = frames(o, ob['sb'] - CORE_GAIN, 10)  # its core
    return n


def count(o, objs, tonight, best):
    """Reachable objects with optics o: {group: [tonight, this year]} and the Messier ones [tonight, this year]."""
    cnt = {g: [0, 0] for g in GROUPS}; mes = [0, 0]
    for ob, tn, by in zip(objs, tonight, best):
        n = needed_frames(o, ob)
        if n is None or n > MAX_FRAMES:
            continue
        need = n * EXP / 60
        t, y = tn >= need and tn > 0, by >= need and by > 0
        cnt[ob['group']][0] += t; cnt[ob['group']][1] += y
        mes[0] += t and bool(ob['m']); mes[1] += y and bool(ob['m'])
    return cnt, mes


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
    if moon_alt <= 0 or alt <= 0:  # shortcut: no glow from a Moon just below the horizon; upgrade if SQM shows it
        return 1
    def airmass(a):  # noqa: E306  (eq. 3)
        c = math.cos(math.radians(a))
        return 1 / math.sqrt(1 - 0.96 * c * c)
    a2, c = phase * phase, math.cos(math.radians(sep))
    istar = 10 ** (-0.4 * (3.84 + 0.026 * abs(phase) + 4e-9 * a2 * a2))  # eqs. 8-9
    sm = max(sep, 1)
    f = 10 ** 5.36 * (1.06 + c * c) + (6.2e7 / (sm * sm) if sep < 10 else 10 ** (6.15 - sep / 40))  # eq. 21
    bm = f * istar * 10 ** (-0.4 * EXT * airmass(moon_alt)) * (1 - 10 ** (-0.4 * EXT * airmass(alt)))
    return 1 + bm / (34.08 * math.exp(20.7233 - 0.92104 * sky))


def sky_at(sky, ra, dec, lat, lon, jd):
    """Target, Moon and Sun altitudes, the Moon's phase angle, lit share and distance from the target, its factor."""
    lst, phi = math.radians((280.46061837 + 360.98564736629 * (jd - 2451545.0) + lon) % 360), math.radians(lat)
    def alt(r, d):  # noqa: E306
        return math.degrees(math.asin(math.sin(phi) * math.sin(math.radians(d)) + math.cos(phi) *
                                      math.cos(math.radians(d)) * math.cos(lst - math.radians(r))))
    def sep(r1, d1, r2, d2):  # noqa: E306
        return math.degrees(math.acos(max(-1, min(1, math.sin(math.radians(d1)) * math.sin(math.radians(d2)) +
                                              math.cos(math.radians(d1)) * math.cos(math.radians(d2)) *
                                              math.cos(math.radians(r1 - r2))))))
    (mr, md), (sr, sd) = moon_radec(jd), sun_radec(jd)
    a, ma, phase = alt(ra, dec), alt(mr, md), 180 - sep(sr, sd, mr, md)
    ms = sep(ra, dec, mr, md)
    return dict(alt=a, moonAlt=ma, sunAlt=alt(sr, sd), phase=phase, illum=(1 + math.cos(math.radians(phase))) / 2,
                moonSep=ms, moon=moon_factor(sky, ma, phase, ms, a))


def dark_minutes(objs, lat, lon, day):
    """Minutes each object spends above MIN_ALT while the Sun is below SUN_ALT, local noon to noon after `day`."""
    t0 = dt.datetime(day.year, day.month, day.day, 12, tzinfo=dt.timezone.utc) - dt.timedelta(hours=lon / 15)
    jd0 = t0.timestamp() / 86400 + 2440587.5
    phi = math.radians(lat)
    ra = [math.radians(o['ra']) for o in objs]
    a = [math.sin(phi) * math.sin(math.radians(o['dec'])) for o in objs]
    b = [math.cos(phi) * math.cos(math.radians(o['dec'])) for o in objs]
    lim, mins = math.sin(math.radians(MIN_ALT)), [0] * len(objs)
    for i in range(0, 24 * 60, STEP_MIN):
        jd = jd0 + i / 1440
        lst = math.radians((280.46061837 + 360.98564736629 * (jd - 2451545.0) + lon) % 360)
        sra, sdec = (math.radians(x) for x in sun_radec(jd))
        if math.sin(phi) * math.sin(sdec) + math.cos(phi) * math.cos(sdec) * math.cos(lst - sra) > \
                math.sin(math.radians(SUN_ALT)):
            continue
        for k in range(len(objs)):
            if a[k] + b[k] * math.cos(lst - ra[k]) >= lim:
                mins[k] += STEP_MIN
    return mins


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
    tonight = dark_minutes(objs, a.lat, a.lon, day)
    best = [0] * len(objs)
    for k in range(0, 365, 7):
        best = list(map(max, best, dark_minutes(objs, a.lat, a.lon, day + dt.timedelta(days=k))))
    print('site %.1f, %.1f; night of %s: %.1f h of darkness (Sun below %g deg); objects above %g deg' % (
        a.lat, a.lon, a.date, max(tonight + [0]) / 60, SUN_ALT, MIN_ALT))
    print()
    hdr = ('| Eyepiece x Barlow | Field | Light | ' + ' | '.join(GROUPS) +
           ' | Tonight | This year | Messier tonight / year |')
    print(hdr); print('|' + '---|' * (hdr.count('|') - 1))
    for e in EYEPIECES:
        for bl in BARLOWS:
            o = optics(e, bl)
            cnt, (mt, my) = count(o, objs, tonight, best)
            print('| %g mm x %s | %.0f x %.0f arcmin | %d %% | %s | %d | %d | %d / %d |' % (
                e, 'none' if bl == 1 else '%gx' % bl, o['fw'], o['fh'], round(100 * o['light']),
                ' | '.join('%d / %d' % tuple(cnt[g]) for g in GROUPS),
                sum(c[0] for c in cnt.values()), sum(c[1] for c in cnt.values()), mt, my))
    print('\n(per type: tonight / this year)\n')
    byname = {ob['name']: (ob, tn) for ob, tn in zip(objs, tonight)}
    for e, bl in [(12.5, 1.0), (12.5, 3.0)]:
        o = optics(e, bl)
        print('%g mm x %s, presets %g s x2 faint / clear / good:' % (e, 'none' if bl == 1 else '%gx' % bl, EXP))
        for nm in a.objects.split(','):
            if nm not in byname or byname[nm][0]['sb'] is None:
                continue
            ob, tn = byname[nm]
            sb = ob['sb']
            core = ob['group'] == 'Galaxies' and frames(o, sb, 10) > MAX_FRAMES and (ob['mag'] or 99) <= CORE_MAG
            if core:
                sb -= CORE_GAIN
            cells = ['x%d (%s)' % (n, hm(n)) if n <= MAX_FRAMES else 'over %d' % MAX_FRAMES
                     for n in (frames(o, sb, s) for s in (5, 10, 20))]
            print('  %s%s %s: %s; up %.1f h in the dark tonight%s%s' % (
                ('M' + ob['m'] + ' ') if ob['m'] else '', nm, ob['common'], ' / '.join(cells), tn / 60,
                ' [core]' if core else '', ' [wider than the field]' if ob['a'] and ob['a'] > o['fw'] else ''))


if __name__ == '__main__':
    main()
