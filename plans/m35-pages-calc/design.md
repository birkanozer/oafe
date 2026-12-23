# m35-pages-calc: the calculator answers "what can I shoot tonight?"

User, 2026-12-23: the explainer asks for the telescope again; the calculator is not friendly (eyepiece and Barlow fields
confuse, the object table and its order are unexplained, the planner's purpose is unclear). Layout approved the same day.

## Explainer (`explain.html`)
- No rig form. Numbers come from the rig stored by the calculator (`Rig.stored()` over the defaults), with a one-line
  summary and a "Change the setup" link to `calc.html#rig`. The eyepiece and Barlow menus stay: the drawings follow them.

## Calculator (`calc.html`), top to bottom
1. **Site and date.** Location button, latitude, longitude, night.
2. **Setup**: one summary line (telescope, eyepieces, Barlows, sky) in a closed `<details id="rig...">`; `#rig` opens it.
   - Eyepiece row: focal length only; name and apparent field under "Details". An assumed field stays marked.
   - Barlows: toggles 0.5x, 2x, 3x, plus "Other" for any value the model accepts (0.2 to 6). "None" is always counted.
   - Camera profile visible; its technical values under "Advanced". The sky preset stays visible.
   - A bad value inside a closed part opens that part.
3. **"What can I shoot this night?"** The setup that reaches the most objects that night is picked at first; the user's
   own pick stays. Row: object, type, total time for a clear result under that night's Moon, hours up in the dark.
   A visible, changeable order: easiest first (default: least total time, then brightest), brightest, longest up.
   Type buttons above it, one active (user, 2026-12-23): All, Nebulae, Galaxies, Clusters, each with that night's count;
   they filter the list and a search. A line says what the list is. Without a site: ask for the location instead of listing 12,000 objects; search still works.
4. **"What do I get if I shoot this?"** Opens when an object is tapped. Frames start at the number a clear result needs
   (at most 999), the start time in the first stretch above 30 degrees in the dark that holds those frames, else in the
   longest one (at its first quarter hour). Faint / clear / good frame counts and the best night of the year are shown here. The quarter-hour table is in a closed "Details".
5. **Compare setups** and **The coming year**: closed `<details>` at the bottom.

## Brightness of nebulae in the model (t05, user 2026-12-23)
OpenNGC gives the mean over the whole object. That failed both ways: M 42 was "out of reach" though its bright parts show early, and
clusters with nebulosity looked "clear in 26 s" by their stars' light. No ready data set gives the bright parts, and none are measured by
hand (user), so:
1. **Cl+N** is judged by its stars (group open cluster); M 42 alone stays a nebula.
2. **Not credible:** a nebula other than a planetary under 16 mag/arcsec2 as a whole (an assumption) carries its star's light: no
   brightness. The loaders decide 1 and 2 (`load()` in `reach_estimate.py`, `parseObjects` in `app/reachplan.js`); `ngc.json`'s format stays.
3. **Worth trying** (`judge` in `pages/tonight.js`): a nebula up in the dark that the setup does not reach that night (over 999 frames
   or no brightness; one that is only up too briefly keeps that reason). Listed after the reached objects in every order, brightest first, never in the counts.
   Tapped, it says why, shows only the frame counts within 999, and offers a session of 20 of the longest frames without a verdict.
   The explainer says the same. The phone page leaves such nebulae out of Tonight without a word: not changed.

## Not changed
The rest of the model (`pages/reach.js` = `app/reach.js`, byte copy), the stored rig's format (`oac-calc`), `?sky=` links from Iris,
`rig.js` exports used by the compare page, offline copy (`sw.js`). No firmware file.

## Done when
Five languages, wiki and README true, tests green, no sideways page scroll at 320-390 px, keyboard and labels work, the
user has seen the screenshots. Publishing waits for the user.
