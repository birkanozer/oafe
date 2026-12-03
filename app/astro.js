// Compact positional astronomy for the phone page (own code, GPL-3.0+). Angles in degrees, RA in degrees (0..360) unless a
// name says hours. Accuracy: Sun ~0.01 deg, Moon ~0.05 deg (truncated Meeus ch. 47 series), planets a few arc-minutes
// (JPL "Approximate Positions of the Planets", Keplerian elements valid 1800-2050). Coordinates "of date" are mean
// equator and equinox of date (no nutation or aberration, both under 0.01 deg), as the LX200 :Sr/:Sd target expects.
export const RAD = Math.PI / 180;
const sin = (d) => Math.sin(d * RAD), cos = (d) => Math.cos(d * RAD);
const atan2 = (y, x) => Math.atan2(y, x) / RAD, asin = (x) => Math.asin(Math.max(-1, Math.min(1, x))) / RAD;
export const norm360 = (d) => ((d % 360) + 360) % 360;
const norm180 = (d) => norm360(d + 180) - 180;

export const jdOf = (date) => date.getTime() / 86400000 + 2440587.5; // UT
const DT = 69 / 86400; // TT - UT, days (69 s around 2025; a minute either way moves the Moon 0.01 deg)

// Greenwich mean sidereal time (Meeus 12.4), degrees.
export function gmst(jd) {
  const d = jd - 2451545, T = d / 36525;
  return norm360(280.46061837 + 360.98564736629 * d + 0.000387933 * T * T - (T * T * T) / 38710000);
}
export const lst = (jd, lonEast) => norm360(gmst(jd) + lonEast);

// Horizontal coordinates; az from north through east, as the firmware's SkyMath. No refraction (the GoTo check uses none).
export function altAz(ra, dec, lat, lstDeg) {
  const h = lstDeg - ra;
  const y = -cos(dec) * sin(h), x = sin(dec) * cos(lat) - cos(dec) * cos(h) * sin(lat);
  return { alt: atan2(sin(dec) * sin(lat) + cos(dec) * cos(lat) * cos(h), Math.hypot(x, y)), az: norm360(atan2(y, x)) };
}

export function separation(ra1, dec1, ra2, dec2) {
  return Math.acos(Math.max(-1, Math.min(1, sin(dec1) * sin(dec2) + cos(dec1) * cos(dec2) * cos(ra1 - ra2)))) / RAD;
}

// J2000 mean -> mean of date (Meeus 21.2/21.3, rigorous).
export function precess(ra, dec, jd) {
  const t = (jd - 2451545) / 36525;
  const zeta = (2306.2181 * t + 0.30188 * t * t + 0.017998 * t * t * t) / 3600;
  const z = (2306.2181 * t + 1.09468 * t * t + 0.018203 * t * t * t) / 3600;
  const th = (2004.3109 * t - 0.42665 * t * t - 0.041833 * t * t * t) / 3600;
  const a = cos(dec) * sin(ra + zeta);
  const b = cos(th) * cos(dec) * cos(ra + zeta) - sin(th) * sin(dec);
  const c = sin(th) * cos(dec) * cos(ra + zeta) + cos(th) * sin(dec);
  return { ra: norm360(atan2(a, b) + z), dec: asin(c) };
}

const eclToEq = (lon, lat, eps) => ({
  ra: norm360(atan2(sin(lon) * cos(eps) - Math.tan(lat * RAD) * sin(eps), cos(lon))),
  dec: asin(sin(lat) * cos(eps) + cos(lat) * sin(eps) * sin(lon)),
});

// Sun, low precision (Astronomical Almanac; the firmware's GoTo check uses the same formula). jd is UT.
export function sun(jd) {
  const n = jd - 2451545, g = 357.528 + 0.9856003 * n;
  const lon = 280.46 + 0.9856474 * n + 1.915 * sin(g) + 0.02 * sin(2 * g);
  return eclToEq(lon, 0, 23.439 - 0.0000004 * n);
}

// Moon: Meeus ch. 47, the largest terms. Rows: D, M, M', F, coefficient (1e-6 deg; km*1e-3 for distance).
const ML = [[0,0,1,0,6288774],[2,0,-1,0,1274027],[2,0,0,0,658314],[0,0,2,0,213618],[0,1,0,0,-185116],[0,0,0,2,-114332],
  [2,0,-2,0,58793],[2,-1,-1,0,57066],[2,0,1,0,53322],[2,-1,0,0,45758],[0,1,-1,0,-40923],[1,0,0,0,-34720],[0,1,1,0,-30383],
  [2,0,0,-2,15327],[0,0,1,2,-12528],[0,0,1,-2,10980],[4,0,-1,0,10675],[0,0,3,0,10034],[4,0,-2,0,8548],[2,1,-1,0,-7888],
  [2,1,0,0,-6766],[1,0,-1,0,-5163],[1,1,0,0,4987],[2,-1,1,0,4036],[2,0,2,0,3994]];
const MB = [[0,0,0,1,5128122],[0,0,1,1,280602],[0,0,1,-1,277693],[2,0,0,-1,173237],[2,0,-1,1,55413],[2,0,-1,-1,46271],
  [2,0,0,1,32573],[0,0,2,1,17198],[2,0,1,-1,9266],[0,0,2,-1,8822],[2,-1,0,-1,8216],[2,0,-2,-1,4324],[2,0,1,1,4200]];
const MR = [[0,0,1,0,-20905355],[2,0,-1,0,-3699111],[2,0,0,0,-2955968],[0,0,2,0,-569925],[0,1,0,0,48888],[0,0,0,2,-3149],
  [2,0,-2,0,246158],[2,-1,-1,0,-152138],[2,0,1,0,-170733],[2,-1,0,0,-204586],[0,1,-1,0,-129620],[1,0,0,0,108743],
  [0,1,1,0,104755]];
// Geocentric Moon of date: {ra, dec, dist (km)}. jd is UT.
export function moon(jd) {
  const T = (jd + DT - 2451545) / 36525;
  const Lp = 218.3164477 + 481267.88123421 * T - 0.0015786 * T * T;
  const D = 297.8501921 + 445267.1114034 * T - 0.0018819 * T * T;
  const M = 357.5291092 + 35999.0502909 * T - 0.0001536 * T * T;
  const Mp = 134.9633964 + 477198.8675055 * T + 0.0087414 * T * T;
  const F = 93.272095 + 483202.0175233 * T - 0.0036539 * T * T;
  const E = 1 - 0.002516 * T - 0.0000074 * T * T;
  const sum = (rows, f) => rows.reduce((s, [d, m, mp, ff, k]) => {
    const e = Math.abs(m) === 1 ? E : m ? E * E : 1;
    return s + k * e * f(d * D + m * M + mp * Mp + ff * F);
  }, 0);
  const A1 = 119.75 + 131.849 * T, A2 = 53.09 + 479264.29 * T, A3 = 313.45 + 481266.484 * T;
  const l = sum(ML, sin) + 3958 * sin(A1) + 1962 * sin(Lp - F) + 318 * sin(A2);
  const b = sum(MB, sin) - 2235 * sin(Lp) + 382 * sin(A3) + 175 * sin(A1 - F) + 175 * sin(A1 + F) + 127 * sin(Lp - Mp) -
    115 * sin(Lp + Mp);
  const eq = eclToEq(Lp + l / 1e6, b / 1e6, 23.4392911 - 0.0130042 * T);
  return { ...eq, dist: 385000.56 + sum(MR, cos) / 1000 };
}

// Geocentric -> topocentric (Meeus 40.2/40.3, spherical Earth): the Moon shifts up to 1 deg.
export function topocentric(ra, dec, distKm, lat, lstDeg) {
  const p = 6378.14 / distKm, h = lstDeg - ra;
  const x = cos(dec) - p * cos(lat) * cos(h);
  const da = atan2(-p * cos(lat) * sin(h), x);
  return { ra: norm360(ra + da), dec: atan2((sin(dec) - p * sin(lat)) * cos(da), x) };
}

// JPL approximate Keplerian elements (J2000 ecliptic, 1800-2050): a, e, I, L, long. perihelion, long. node, then the
// rates per Julian century. Source: E.M. Standish, JPL Solar System Dynamics, "Approximate Positions of the Planets".
const EL = {
  mercury: [0.38709927, 0.20563593, 7.00497902, 252.2503235, 77.45779628, 48.33076593,
    0.00000037, 0.00001906, -0.00594749, 149472.67411175, 0.16047689, -0.12534081],
  venus: [0.72333566, 0.00677672, 3.39467605, 181.9790995, 131.60246718, 76.67984255,
    0.0000039, -0.00004107, -0.0007889, 58517.81538729, 0.00268329, -0.27769418],
  earth: [1.00000261, 0.01671123, -0.00001531, 100.46457166, 102.93768193, 0,
    0.00000562, -0.00004392, -0.01294668, 35999.37244981, 0.32327364, 0],
  mars: [1.52371034, 0.0933941, 1.84969142, -4.55343205, -23.94362959, 49.55953891,
    0.00001847, 0.00007882, -0.00813131, 19140.30268499, 0.44441088, -0.29257343],
  jupiter: [5.202887, 0.04838624, 1.30439695, 34.39644051, 14.72847983, 100.47390909,
    -0.00011607, -0.00013253, -0.00183714, 3034.74612775, 0.21252668, 0.20469106],
  saturn: [9.53667594, 0.05386179, 2.48599187, 49.95424423, 92.59887831, 113.66242448,
    -0.0012506, -0.00050991, 0.00193609, 1222.49362201, -0.41897216, -0.28867794],
  uranus: [19.18916464, 0.04725744, 0.77263783, 313.23810451, 170.9542763, 74.01692503,
    -0.00196176, -0.00004397, -0.00242939, 428.48202785, 0.40805281, 0.04240589],
  neptune: [30.06992276, 0.00859048, 1.77004347, -55.12002969, 44.96476227, 131.78422574,
    0.00026291, 0.00005105, 0.00035372, 218.45945325, -0.32241464, -0.00508664],
};
export const PLANETS = ["mercury", "venus", "mars", "jupiter", "saturn", "uranus", "neptune"];

// Heliocentric J2000 ecliptic position (AU) at T centuries TT from J2000.
function helio(name, T) {
  const k = EL[name], v = (i) => k[i] + k[i + 6] * T;
  const a = v(0), e = v(1), I = v(2), L = v(3), w = v(4), N = v(5);
  const M = norm180(L - w) * RAD, om = w - N;
  let E = M + e * Math.sin(M);
  for (let i = 0; i < 8; i++) E -= (E - e * Math.sin(E) - M) / (1 - e * Math.cos(E));
  const xp = a * (Math.cos(E) - e), yp = a * Math.sqrt(1 - e * e) * Math.sin(E);
  return [
    (cos(om) * cos(N) - sin(om) * sin(N) * cos(I)) * xp + (-sin(om) * cos(N) - cos(om) * sin(N) * cos(I)) * yp,
    (cos(om) * sin(N) + sin(om) * cos(N) * cos(I)) * xp + (-sin(om) * sin(N) + cos(om) * cos(N) * cos(I)) * yp,
    sin(om) * sin(I) * xp + cos(om) * sin(I) * yp,
  ];
}

// Geocentric planet of date: {ra, dec, dist (AU)}. One light-time pass. jd is UT.
export function planet(name, jd) {
  const T = (jd + DT - 2451545) / 36525;
  const ea = helio("earth", T);
  let p = helio(name, T), d = 0;
  for (let i = 0; i < 2; i++) {
    const x = p[0] - ea[0], y = p[1] - ea[1], z = p[2] - ea[2];
    d = Math.hypot(x, y, z);
    if (i === 0) p = helio(name, T - d / 173.1446 / 36525);
  }
  const x = p[0] - ea[0], y = p[1] - ea[1], z = p[2] - ea[2], e0 = 23.43928;
  const ye = y * cos(e0) - z * sin(e0), ze = y * sin(e0) + z * cos(e0);
  return { ...precess(norm360(atan2(ye, x)), atan2(ze, Math.hypot(x, ye)), jd), dist: d };
}

// Sun, Moon (topocentric) or a planet, of date, for the site.
export function body(id, jd, lat, lonEast) {
  if (id === "sun") return sun(jd);
  if (id === "moon") {
    const m = moon(jd);
    return topocentric(m.ra, m.dec, m.dist, lat, lst(jd, lonEast));
  }
  return planet(id, jd);
}

// ---- formatting and parsing (the LX200 forms are built from these) ----
export const pad = (n, w = 2) => String(n).padStart(w, "0");
// Splits a non-negative value into whole units, minutes and seconds, rounded to the second.
function sexa(v) {
  let s = Math.round(v * 3600);
  const u = Math.floor(s / 3600);
  s -= u * 3600;
  return [u, Math.floor(s / 60), s % 60];
}
export function fmtRa(raDeg) {
  const [h, m, s] = sexa(norm360(raDeg) / 15);
  return pad(h % 24) + ":" + pad(m) + ":" + pad(s);
}
export function fmtDec(dec, sep = "*") {
  const [d, m, s] = sexa(Math.min(90, Math.abs(dec)));
  return (dec < 0 ? "-" : "+") + pad(d) + sep + pad(m) + ":" + pad(s);
}
// "12:34:56", "12 34 56", "12h34m56s", "12.58", "-5*27'00", "-5 27" -> number (hours or degrees) or NaN.
export function parseSexa(text) {
  let t = String(text).trim();
  if (t.split(",").length === 2) t = t.replace(/(\d),(\d)/, "$1.$2"); // the only comma between digits: a decimal comma
  t = t.replace(/[hdms°'"*:,]+/gi, " ").trim();
  if (!/^[+-]?\d+(\.\d+)?( \d+(\.\d+)?){0,2}$/.test(t)) return NaN;
  const neg = t.startsWith("-");
  const [a, b = 0, c = 0] = t.replace(/^[+-]/, "").split(" ").map(Number);
  if (b >= 60 || c >= 60) return NaN;
  return (neg ? -1 : 1) * (a + b / 60 + c / 3600);
}
