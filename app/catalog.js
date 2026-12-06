// Offline catalog: the Messier objects and about a hundred bright stars, J2000 (precess with astro.js before a GoTo).
// Checked row by row on 2026-11-30. Stars: Hipparcos (VizieR I/239, moved to J2000 by proper motion) and the IAU WGSN
// star-name list (names and HIP numbers); all within 2", magnitudes within 0.1. Messier: the original rows, checked
// against published lists; M6-M8, M16, M18, M21, M23-M26, M34-M45, M47, M48, M50, M52, M78, M79, M93 and M103 (the rows
// v0.13.0 had corrected from OpenNGC) re-derived from SIMBAD (CDS, via Sesame on the CfA mirror, 2026-11-30; SIMBAD's
// open-cluster centres are Gaia member means, e.g. M39, M45), M20 the Trifid centre from SIMBAD (v0.13.0); magnitudes
// from the Messier table on Wikipedia (facts). Positions are 0.1 min / 1'; mags of clusters differ by source. Row: id|English name|Turkish name|type|RA "h m s"|Dec "d m s"|magnitude. Empty Turkish = the English one.
// Types: gx galaxy, gc globular cluster, oc open cluster, neb nebula, pn planetary nebula, sn supernova remnant,
// ds double star, ast asterism or star cloud, star.
const M = `M1|Crab Nebula|Yengeç Bulutsusu|sn|05 34.5|+22 01|8.4
M2|||gc|21 33.5|-00 49|6.5
M3|||gc|13 42.2|+28 23|6.2
M4|||gc|16 23.6|-26 32|5.6
M5|||gc|15 18.6|+02 05|5.6
M6|Butterfly Cluster|Kelebek Kümesi|oc|17 40.3|-32 15|4.2
M7|Ptolemy Cluster|Ptolemy Kümesi|oc|17 53.8|-34 50|3.3
M8|Lagoon Nebula|Lagün Bulutsusu|neb|18 03.6|-24 23|6.0
M9|||gc|17 19.2|-18 31|7.7
M10|||gc|16 57.1|-04 06|6.6
M11|Wild Duck Cluster|Yaban Ördeği Kümesi|oc|18 51.1|-06 16|5.8
M12|||gc|16 47.2|-01 57|6.7
M13|Hercules Cluster|Herkül Kümesi|gc|16 41.7|+36 28|5.8
M14|||gc|17 37.6|-03 15|7.6
M15|||gc|21 30.0|+12 10|6.2
M16|Eagle Nebula|Kartal Bulutsusu|neb|18 18.8|-13 48|6.0
M17|Omega Nebula|Omega Bulutsusu|neb|18 20.8|-16 11|6.0
M18|||oc|18 20.0|-17 05|7.5
M19|||gc|17 02.6|-26 16|6.8
M20|Trifid Nebula|Trifid Bulutsusu|neb|18 02.4|-23 02|6.3
M21|||oc|18 04.1|-22 30|6.5
M22|||gc|18 36.4|-23 54|5.1
M23|||oc|17 56.9|-18 59|6.9
M24|Sagittarius Star Cloud|Yay Yıldız Bulutu|ast|18 16.8|-18 33|4.6
M25|||oc|18 31.7|-19 07|4.6
M26|||oc|18 45.3|-09 23|8.0
M27|Dumbbell Nebula|Dambıl Bulutsusu|pn|19 59.6|+22 43|7.4
M28|||gc|18 24.5|-24 52|6.8
M29|||oc|20 23.9|+38 31|7.1
M30|||gc|21 40.4|-23 11|7.2
M31|Andromeda Galaxy|Andromeda Gökadası|gx|00 42.7|+41 16|3.4
M32|||gx|00 42.7|+40 52|8.1
M33|Triangulum Galaxy|Üçgen Gökadası|gx|01 33.9|+30 39|5.7
M34|||oc|02 42.1|+42 43|5.5
M35|||oc|06 09.1|+24 20|5.3
M36|||oc|05 36.3|+34 08|6.3
M37|||oc|05 52.3|+32 33|6.2
M38|||oc|05 28.7|+35 49|7.4
M39|||oc|21 31.6|+48 15|4.6
M40|Winnecke 4||ds|12 22.2|+58 05|8.4
M41|||oc|06 46.0|-20 43|4.5
M42|Orion Nebula|Orion Bulutsusu|neb|05 35.3|-05 23|4.0
M43|De Mairan's Nebula||neb|05 35.5|-05 16|9.0
M44|Beehive Cluster|Arı Kovanı Kümesi|oc|08 40.2|+19 37|3.7
M45|Pleiades|Ülker|oc|03 46.4|+24 07|1.6
M46|||oc|07 41.8|-14 49|6.1
M47|||oc|07 36.6|-14 29|4.4
M48|||oc|08 13.6|-05 44|5.8
M49|||gx|12 29.8|+08 00|8.4
M50|||oc|07 02.7|-08 22|5.9
M51|Whirlpool Galaxy|Girdap Gökadası|gx|13 29.9|+47 12|8.4
M52|||oc|23 24.8|+61 35|7.3
M53|||gc|13 12.9|+18 10|7.6
M54|||gc|18 55.1|-30 29|7.6
M55|||gc|19 40.0|-30 58|6.3
M56|||gc|19 16.6|+30 11|8.3
M57|Ring Nebula|Halka Bulutsusu|pn|18 53.6|+33 02|8.8
M58|||gx|12 37.7|+11 49|9.7
M59|||gx|12 42.0|+11 39|9.6
M60|||gx|12 43.7|+11 33|8.8
M61|||gx|12 21.9|+04 28|9.7
M62|||gc|17 01.2|-30 07|6.5
M63|Sunflower Galaxy|Ayçiçeği Gökadası|gx|13 15.8|+42 02|8.6
M64|Black Eye Galaxy|Kara Göz Gökadası|gx|12 56.7|+21 41|8.5
M65|||gx|11 18.9|+13 05|9.3
M66|||gx|11 20.2|+12 59|8.9
M67|||oc|08 51.4|+11 49|6.1
M68|||gc|12 39.5|-26 45|7.8
M69|||gc|18 31.4|-32 21|7.6
M70|||gc|18 43.2|-32 18|7.9
M71|||gc|19 53.8|+18 47|8.2
M72|||gc|20 53.5|-12 32|9.3
M73|||ast|20 58.9|-12 38|9.0
M74|||gx|01 36.7|+15 47|9.4
M75|||gc|20 06.1|-21 55|8.5
M76|Little Dumbbell|Küçük Dambıl|pn|01 42.4|+51 34|10.1
M77|||gx|02 42.7|-00 01|8.9
M78|||neb|05 46.8|+00 05|8.3
M79|||gc|05 24.2|-24 31|7.7
M80|||gc|16 17.0|-22 59|7.3
M81|Bode's Galaxy|Bode Gökadası|gx|09 55.6|+69 04|6.9
M82|Cigar Galaxy|Puro Gökadası|gx|09 55.8|+69 41|8.4
M83|Southern Pinwheel|Güney Fırıldak Gökadası|gx|13 37.0|-29 52|7.6
M84|||gx|12 25.1|+12 53|9.1
M85|||gx|12 25.4|+18 11|9.1
M86|||gx|12 26.2|+12 57|8.9
M87|Virgo A||gx|12 30.8|+12 23|8.6
M88|||gx|12 32.0|+14 25|9.6
M89|||gx|12 35.7|+12 33|9.8
M90|||gx|12 36.8|+13 10|9.5
M91|||gx|12 35.4|+14 30|10.2
M92|||gc|17 17.1|+43 08|6.4
M93|||oc|07 44.6|-23 51|6.0
M94|||gx|12 50.9|+41 07|8.2
M95|||gx|10 44.0|+11 42|9.7
M96|||gx|10 46.8|+11 49|9.2
M97|Owl Nebula|Baykuş Bulutsusu|pn|11 14.8|+55 01|9.9
M98|||gx|12 13.8|+14 54|10.1
M99|||gx|12 18.8|+14 25|9.9
M100|||gx|12 22.9|+15 49|9.3
M101|Pinwheel Galaxy|Fırıldak Gökadası|gx|14 03.2|+54 21|7.9
M102|Spindle Galaxy|İğ Gökadası|gx|15 06.5|+55 46|9.9
M103|||oc|01 33.4|+60 40|7.4
M104|Sombrero Galaxy|Sombrero Gökadası|gx|12 40.0|-11 37|8.0
M105|||gx|10 47.8|+12 35|9.3
M106|||gx|12 19.0|+47 18|8.4
M107|||gc|16 32.5|-13 03|7.9
M108|||gx|11 11.5|+55 40|10.0
M109|||gx|11 57.6|+53 23|9.8
M110|||gx|00 40.4|+41 41|8.5`;

const S = `Sirius|Akyıldız|06 45 08.9|-16 42 58|-1.46
Canopus||06 23 57.1|-52 41 45|-0.74
Rigil Kentaurus||14 39 36.5|-60 50 02|-0.27
Arcturus||14 15 39.7|+19 10 57|-0.05
Vega||18 36 56.3|+38 47 01|0.03
Capella||05 16 41.4|+45 59 53|0.08
Rigel||05 14 32.3|-08 12 06|0.13
Procyon||07 39 18.1|+05 13 30|0.34
Achernar||01 37 42.8|-57 14 12|0.46
Betelgeuse||05 55 10.3|+07 24 25|0.50
Hadar||14 03 49.4|-60 22 23|0.61
Altair||19 50 47.0|+08 52 06|0.76
Acrux||12 26 35.9|-63 05 57|0.76
Aldebaran||04 35 55.2|+16 30 33|0.86
Antares||16 29 24.5|-26 25 55|0.96
Spica||13 25 11.6|-11 09 41|0.97
Pollux||07 45 18.9|+28 01 34|1.14
Fomalhaut||22 57 39.0|-29 37 20|1.16
Deneb||20 41 25.9|+45 16 49|1.25
Mimosa||12 47 43.3|-59 41 19|1.25
Regulus||10 08 22.3|+11 58 02|1.35
Adhara||06 58 37.5|-28 58 20|1.50
Castor||07 34 36.0|+31 53 18|1.58
Shaula||17 33 36.5|-37 06 14|1.62
Gacrux||12 31 09.9|-57 06 48|1.63
Bellatrix||05 25 07.9|+06 20 59|1.64
Elnath||05 26 17.5|+28 36 27|1.65
Miaplacidus||09 13 12.0|-69 43 02|1.67
Alnilam||05 36 12.8|-01 12 07|1.69
Alnair||22 08 14.0|-46 57 40|1.73
Alioth||12 54 01.7|+55 57 35|1.76
Alnitak||05 40 45.5|-01 56 34|1.77
Dubhe||11 03 43.7|+61 45 03|1.79
Mirfak||03 24 19.4|+49 51 40|1.79
Wezen||07 08 23.5|-26 23 36|1.84
Kaus Australis||18 24 10.3|-34 23 05|1.85
Avior||08 22 30.8|-59 30 34|1.86
Alkaid||13 47 32.4|+49 18 48|1.86
Sargas||17 37 19.1|-42 59 52|1.86
Menkalinan||05 59 31.7|+44 56 51|1.90
Atria||16 48 39.9|-69 01 40|1.92
Alhena||06 37 42.7|+16 23 57|1.93
Peacock||20 25 38.9|-56 44 06|1.94
Alsephina||08 44 42.2|-54 42 32|1.96
Polaris|Kutup Yıldızı|02 31 49.1|+89 15 51|1.98
Mirzam||06 22 42.0|-17 57 21|1.98
Alphard||09 27 35.2|-08 39 31|1.98
Hamal||02 07 10.4|+23 27 45|2.00
Algieba||10 19 58.4|+19 50 29|2.01
Diphda||00 43 35.4|-17 59 12|2.04
Nunki||18 55 15.9|-26 17 48|2.05
Mirach||01 09 43.9|+35 37 14|2.05
Menkent||14 06 41.0|-36 22 12|2.06
Alpheratz||00 08 23.3|+29 05 26|2.06
Saiph||05 47 45.4|-09 40 11|2.07
Kochab||14 50 42.3|+74 09 20|2.08
Rasalhague||17 34 56.1|+12 33 36|2.08
Algol||03 08 10.1|+40 57 20|2.09
Almach||02 03 54.0|+42 19 47|2.10
Denebola||11 49 03.6|+14 34 19|2.13
Navi||00 56 42.5|+60 43 00|2.15
Naos||08 03 35.0|-40 00 12|2.21
Suhail||09 07 59.8|-43 25 57|2.21
Aspidiske||09 17 05.4|-59 16 31|2.21
Alphecca||15 34 41.3|+26 42 53|2.23
Mizar||13 23 55.5|+54 55 31|2.23
Sadr||20 22 13.7|+40 15 24|2.23
Schedar||00 40 30.4|+56 32 14|2.24
Eltanin||17 56 36.4|+51 29 20|2.24
Mintaka||05 32 00.4|-00 17 57|2.25
Caph||00 09 10.7|+59 08 59|2.28
Dschubba||16 00 20.0|-22 37 18|2.29
Merak||11 01 50.5|+56 22 57|2.37
Izar||14 44 59.2|+27 04 27|2.37
Enif||21 44 11.2|+09 52 30|2.39
Ankaa||00 26 17.0|-42 18 22|2.40
Scheat||23 03 46.5|+28 04 58|2.42
Sabik||17 10 22.7|-15 43 29|2.43
Phecda||11 53 49.8|+53 41 41|2.44
Aludra||07 24 05.7|-29 18 11|2.45
Alderamin||21 18 34.8|+62 35 08|2.45
Markab||23 04 45.7|+15 12 19|2.48
Menkar||03 02 16.8|+04 05 23|2.54
Zosma||11 14 06.5|+20 31 25|2.56
Arneb||05 32 43.8|-17 49 20|2.58
Gienah||12 15 48.4|-17 32 31|2.59
Ascella||19 02 36.7|-29 52 49|2.60
Zubeneschamali||15 17 00.4|-09 22 59|2.61
Acrab||16 05 26.2|-19 48 19|2.62
Unukalhai||15 44 16.1|+06 25 32|2.63
Sheratan||01 54 38.4|+20 48 29|2.64
Kraz||12 34 23.2|-23 23 48|2.65
Phact||05 39 38.9|-34 04 27|2.65
Ruchbah||01 25 49.0|+60 14 07|2.68
Muphrid||13 54 41.1|+18 23 52|2.68
Hassaleh||04 56 59.6|+33 09 58|2.69
Lesath||17 30 45.8|-37 17 45|2.70
Tarazed||19 46 15.6|+10 36 48|2.72
Porrima||12 41 39.6|-01 26 58|2.74
Zubenelgenubi||14 50 52.7|-16 02 30|2.75
Cebalrai||17 43 28.4|+04 34 02|2.77
Kornephoros||16 30 13.2|+21 29 22|2.78
Rastaban||17 30 26.0|+52 18 05|2.79
Vindemiatrix||13 02 10.6|+10 57 33|2.83
Algenib||00 13 14.2|+15 11 01|2.83
Deneb Algedi||21 47 02.4|-16 07 38|2.85
Alcyone||03 47 29.1|+24 06 18|2.87
Tejat||06 22 57.6|+22 30 49|2.87
Cor Caroli||12 56 01.7|+38 19 06|2.89
Gomeisa||07 27 09.0|+08 17 22|2.89
Sadalsuud||21 31 33.5|-05 34 16|2.90
Sadalmelik||22 05 47.0|-00 19 11|2.95
Algorab||12 29 51.9|-16 30 56|2.95
Zaurak||03 58 01.8|-13 30 31|2.95
Albireo||19 30 43.3|+27 57 35|3.05
Pherkad||15 20 43.7|+71 50 02|3.05
Errai||23 39 20.8|+77 37 57|3.21
Megrez||12 15 25.6|+57 01 57|3.31
Thuban||14 04 23.3|+64 22 33|3.65
Alcor||13 25 13.5|+54 59 17|3.99`;

// "h m s" / "d m s" -> degrees.
function sexa(t) {
  const neg = t.trim().startsWith("-");
  const [a, b = 0, c = 0] = t.replace(/^[+-]/, "").trim().split(/\s+/).map(Number);
  return (neg ? -1 : 1) * (a + b / 60 + c / 3600);
}

// The common name of a short id as a session or shot folder carries it ("M42" -> "Orion Nebula"); "" when it has none.
const key = (s) => String(s || "").toUpperCase().replace(/[^A-Z0-9]/g, "");
export function commonName(id, lang) {
  const o = id ? OBJECTS.find((x) => key(x.id) === key(id)) : null;
  return !o ? "" : lang === "tr" ? o.nameTr : o.name;
}

// [{id, name, nameTr, type, ra, dec (J2000 degrees), mag}]
export const OBJECTS = [
  ...M.split("\n").map((l) => {
    const [id, name, nameTr, type, ra, dec, mag] = l.split("|");
    return { id, name: name || id, nameTr: nameTr || name || id, type, ra: sexa(ra) * 15, dec: sexa(dec), mag: +mag };
  }),
  ...S.split("\n").map((l) => {
    const [name, nameTr, ra, dec, mag] = l.split("|");
    return { id: name, name, nameTr: nameTr || name, type: "star", ra: sexa(ra) * 15, dec: sexa(dec), mag: +mag };
  }),
];
