# Pointing Model

No mount points exactly where its scales say. The RA and DEC scales start a little off, the tube is not perfectly square
to its axes and the polar axis is never exactly on the pole. Each error is small (minutes of arc) but together they put a
GoTo target a little off the middle of the frame. The **pointing model** measures them from your own plate solves and
corrects every GoTo, so the first frame after a GoTo already holds the target. Words you may not know:
[Glossary](Glossary).

## Contents

- [How it works](#how-it-works)
- [What clears it](#what-clears-it)
- [One model per camera position](#one-model-per-camera-position)
- [The pictures](#the-pictures)
- [Index offsets (IH, ID)](#index-offsets-ih-id)
- [Cone (CH)](#cone-ch)
- [Non-perpendicularity (NP)](#non-perpendicularity-np)
- [Polar error in altitude (ME)](#polar-error-in-altitude-me)
- [Polar error in azimuth (MA)](#polar-error-in-azimuth-ma)
- [A base that is not level](#a-base-that-is-not-level)
- [What it does not do](#what-it-does-not-do)

## How it works

- **It loads by itself.** Every good plate solve taken while the mount tracks and stays still (Solve and sync, the Frame view,
  Centre on target) adds one point: where the mount thought it pointed against where the solve says it did.
  OAC Iris (the camera module) fits the six errors below from these points and sends the result to OAC Motus (the mount controller). There is nothing to start, and
  no setup step. It refits as points arrive.
- **Motus applies it to every GoTo**, whoever sends it: the phone, Stellarium, the LCD's Point GO and Centre's
  offset move. The mount goes to the target minus the error, so it lands on the target. The positions the phone, the LCD and
  Stellarium show are corrected the same way, so they read the target after a corrected GoTo. When the model loads or is
  cleared, the shown position jumps by the amount of the error: nothing moves.
- **The card**: the phone's Adjust page, **Align** tab, has a **Pointing model** card below Solve and sync.

  ![The Pointing model card](images/web-03-adjust-09-align-pointing.png)

  - The first line says what it is doing: **On** (every GoTo is corrected), **Collecting points** (under 3 points so far),
    **Off**, or **No fit**. No fit means the points show no model that beats the raw error, or the fit asks for an
    error over 2 degrees (check home and the last sync); nothing is applied then.
  - Below it: how many **points** there are (and how many the fit used), the **terms in use**, the error of the points
    **before and after** the model in minutes of arc, and the **camera position** it belongs to.
  - When the points cover only one pier side, a **Corrects** line says so ("the home side only", or "the flipped side
    only"): the model is applied on that side and the other side is not corrected yet. It joins once points are taken there.
  - **Turn off** stops applying it (it keeps collecting; Off lasts until Iris restarts), **Turn on** applies it again,
    **Clear** throws away the points and the model (it asks first). Only the phone that controls the mount can press them;
    a phone that only watches sees the card read-only.
- **How many points it needs.** It starts with the two index offsets from 3 points. The two polar errors join from 6
  points spread over several hours of hour angle and 20 degrees of declination. Cone and non-perpendicularity join from
  10 points that cover both pier sides, or at least 40 degrees of declination. Points close together (within 2 degrees on
  the same pier side) replace each other, so many Centre rounds on one target do not weigh more than one. If the points
  cannot separate the errors, or the fit would not beat the raw error, the card says there is no fit and Motus keeps
  what it had.
- **It is held in RAM only.** A restart of Iris or Motus starts without a model, on purpose: each night's polar
  alignment and home change the mount's geometry.

## What clears it

The model describes the mount as it was when its points were taken, so anything that changes that geometry clears it
and starts the points again:

- a Sync, Set home, a home set from a solve, a park, a change of hemisphere (the site's latitude crossing the equator),
  or setting the date, time, UTC offset or longitude;
- any move of the AZ or ALT motors, including Adjust's AZ and ALT moves, the automatic alignment and the guider's polar
  nudge (they turn the polar axis, which is what MA and ME measure);
- a change of steps per degree or of the motor directions, and a factory reset;
- a reset of Motus or a restart of Iris;
- a change of the camera position (below);
- **Clear** on the phone.

**STOP does not clear it**: stopping changes no geometry. The same goes for tracking off and on, a GoTo and a
normal jog.

## One model per camera position

The eyepiece and the finder are two camera positions, and each has its own model. The camera module comes off and goes
on again when you change position, so its optical axis moves, and an index from the old position would be wrong in the
new one. Changing the position clears the model and its points, and a model is never applied with the other position
selected. Changing the eyepiece or adding a Barlow at the same position keeps the model: the camera sits on its rings and
the telescope's axis does not move.

## The pictures

Each drawing below shows the mechanism, then a grid of the sky (hour angle across, declination up) with an arrow from
each target to where a GoTo without the model lands. The error drawn is 30 minutes of arc, the high end of what real
mounts have, and the arrows are drawn several times longer than the real shift so that they show. Where the error
flips with the pier side, the home side is blue and the flipped side is orange. The last panel is the same grid with the
model: every GoTo lands on its target, with a leftover under 0.1 arcsecond (computed with the same formula the firmware
uses). The pictures are made by `tools/pointing_diagrams/diagrams.py`.

## Index offsets (IH, ID)

[![Index offsets: the RA and DEC scale zeros are off, the shift of a GoTo for each, and the corrected GoTo](images/pointing-index-offsets.png)](images/pointing-index-offsets.svg)

- **What it is.** The RA scale (IH) or the DEC scale (ID) has its zero a little off the real direction, because the home
  mark was set by eye or the tube sits a little off the scale.
- **How it shifts a GoTo.** IH shifts every GoTo by the same amount along hour angle, on both pier sides. ID shifts every
  GoTo by the same amount in declination, the opposite way after a flip (the scale is read from the other side).
- **How the model corrects it.** It needs only 3 points. It sends the mount to the target minus the offset. A Sync moves
  the scales' zero to the star you synced on and clears the model, so the points start again from there.

## Cone (CH)

[![Cone: the tube leans off square to the DEC axis, the shift of a GoTo grows toward the poles and flips with the pier side](images/pointing-cone.png)](images/pointing-cone.svg)

- **What it is.** The tube is not square to the DEC axis, for example because the camera or the finder sits a hair off
  its mount. The optical axis then sweeps a cone, not a great circle.
- **How it shifts a GoTo.** Along hour angle only, by the error divided by the cosine of the declination: small at the
  equator, large near the poles. After a flip the tube leans the other way, so the shift reverses.
- **How the model corrects it.** CH is fitted once there are points on both pier sides, or a wide spread in declination,
  and every GoTo is moved by the opposite amount on the side it takes.

## Non-perpendicularity (NP)

[![Non-perpendicular axes: the DEC axis leans off square to the polar axis, the shift of a GoTo grows with the tangent of the declination and flips with the pier side](images/pointing-non-perpendicular.png)](images/pointing-non-perpendicular.svg)

- **What it is.** The DEC axis meets the polar axis at a little more or less than 90 degrees (a machining or assembly
  error).
- **How it shifts a GoTo.** Along hour angle by the error times the tangent of the declination: nothing at the equator,
  growing toward the poles, and reversed after a flip.
- **How the model corrects it.** Like CH, from points spread in declination (and on both pier sides), and applied on the
  side each GoTo takes. NP and CH look alike near one declination, which is why the fit asks for a spread before it
  trusts either.

## Polar error in altitude (ME)

[![Polar error in altitude: the polar axis points above or below the pole, the shift of a GoTo is in declination near the meridian and along hour angle at the sides](images/pointing-polar-altitude.png)](images/pointing-polar-altitude.svg)

- **What it is.** The polar axis points a little above or below the celestial pole. The altitude knobs (or the Adjust
  page's ALT moves) set it.
- **How it shifts a GoTo.** It is the same on both pier sides. Near the meridian the miss is in declination, and at the
  eastern and western sides of the sky it is along hour angle, growing toward the poles.
- **How the model corrects it.** ME is fitted together with MA from points spread over several hours of hour angle and
  20 degrees of declination. The correction is applied to every GoTo, whatever the pier side.
- The model corrects where the mount points. It does not remove the drift while tracking: that is what polar alignment
  and the guider are for ([Camera and Imaging](Camera-and-Imaging#polar-alignment-by-solving)).

## Polar error in azimuth (MA)

[![Polar error in azimuth: the polar axis points east or west of the pole, the shift of a GoTo is in declination at the sides and along hour angle near the meridian](images/pointing-polar-azimuth.png)](images/pointing-polar-azimuth.svg)

- **What it is.** The polar axis points a little east or west of the celestial pole. The azimuth knobs (or the Adjust
  page's AZ moves) set it.
- **How it shifts a GoTo.** It is the same on both pier sides. At the eastern and western sides of the sky the miss is in
  declination, and near the meridian it is along hour angle, growing toward the poles.
- **How the model corrects it.** Fitted together with ME, and applied to every GoTo.
- The page never tells you to turn a knob: the fitted value takes whichever sign fits. The same formula holds in the
  southern hemisphere.

## A base that is not level

[![A base that is not level: its tilt tilts the polar axis, and once the axis is aligned to the pole again only a polar error is left](images/pointing-base-tilt.png)](images/pointing-base-tilt.svg)

- **What it is.** The tripod or pier is not level, so the mount's polar axis is not where its scale says.
- **How it shifts a GoTo.** A tilted base tilts the polar axis with it, and the shift of the first panel is the same
  pattern as a polar error. Once the polar axis is put back on the pole with the altitude and azimuth knobs (or the
  automatic alignment), the tilt has no effect of its own: what remains is the leftover of the alignment, which is a
  polar error.
- **How the model corrects it.** It has no term for the tilt, because there is none to find. The leftover shows as a small
  MA and ME and is corrected like any other. Level the base to make the alignment easy and the knobs' travel small, not
  because the model needs it.

## What it does not do

- It never moves the mount by itself and it is never needed for tracking.
- It does not correct drift while tracking (polar alignment and the guider do), the gear's periodic error, flexure or the
  backlash of the DEC axis (Motus has its own backlash setting).
- It ignores points above 85 degrees of declination, where a small error moves the target a long way.
