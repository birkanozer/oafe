# m33: LCD Adjust page, select first, then move

Status: approach approved (user, 2026-12-22), with the user's change that the step size comes before the move. Starts
after m28 (both touch the LCD code and its texts).

## Problem

On Adjust a turn always moves the motor, so only a click can pick an axis, and it goes one way: RA, DEC, AZ, ALT, FOCUS,
then the options cell. Leaving the options puts the cursor on the axis last moved; when that is FOCUS, the next click
enters the options again. Going back one axis takes a whole round, and the step size is only in the options.

## New behaviour

| State | Turn | Click | Hold | Footer |
|---|---|---|---|---|
| **Axes** (page opens here) | moves the cursor both ways over the fitted axes and the options cell, stops at the ends; no motor moves | axis: Step; options cell: the options | main menu | `click:select hold:menu` |
| **Step** | changes that axis's step size, stops at the ends of its list | Move | Axes | `click:move hold:axes` |
| **Move** | moves the axis, one step size per detent | Step | Axes | `click:step hold:axes` |

- The selected line (`Pos` in Move, `Step` in Step) is inverted; in Axes the strip's cell is.
- While a motor runs, any click or hold is STOP and the state stays Move, as today.
- In Axes and Step a turn never starts a motion. Turning in Move keeps today's rules: detents merged, refused during GoTo,
  park and home, axis limits, a failed driver, the LCD priority.
- The options lose their Step row: Axis, Set <axis> home, Set home all, Go home, Back. The Axis row starts on the axis last
  selected. Back or hold returns to Axes with the cursor on the options cell.
- After Set home the page returns to Axes, cursor on the options cell.
- Every opening of the page (menu, SET HOME bar) starts in Axes, on the axis last selected. Step sizes are kept per axis,
  as today.
- FOCUS disappears when the Link goes quiet: if it was selected, the page returns to Axes on the options cell.
- Cost: two clicks before the first move. Gain: a touched knob does not move the mount when the page opens.

## Not in this milestone

The step lists, speeds, limits, the phone's Adjust page and continuous jog on the LCD.
