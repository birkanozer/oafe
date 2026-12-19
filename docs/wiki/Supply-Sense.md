# Supply Sense

The Robin E3 cannot measure its input voltage on its own (its only dividers feed the 5 V regulator), so a two-resistor
plug on the unused bed-thermistor socket **J8 (TB, PA1)** lets the firmware read it (`SUPPLY_SENSE 1`, on in the
example config). With a USB-PD trigger such as the ZY12PDN, which gives 15 V from a power bank and 20 V from a wall
adapter on the same setting, the firmware then follows the source by itself (Settings > Supply **Auto**).

Why it matters: the supply voltage sets the TMC2209 starting values and caps the slew speed (70 % on 12 V, 87.5 % on
15 V, full speed from 20 V).

## 1. Make the plug

Power off while fitting it.

| Part | From | To |
| --- | --- | --- |
| R_top 100 kΩ, 1 % | supply + (after the 3 A fuse) | J8 pin 1 |
| R_bot 10 kΩ, 1 % | J8 pin 1 | J8 pin 2 (GND) |

- Fit **R_top at the supply end** (at the fuse tap), so the lead to J8 only carries a 100 kΩ-limited signal: a bare
  supply lead touching J8 pin 1 would push 12 to 24 V into the MCU pin.
- Polarity: supply + to R_top only; J8 pin 2 is the board's ground, never the supply.
- A plug in backwards, or a missing, open or shorted divider, never reads as a valid voltage (`Auto --`).
- Measure both resistors before fitting. On the board, R20 (4.7 kΩ pull-up) is part of the reading too.

## 2. Turn Auto on

LCD: Settings > Supply, click until the row shows `Auto`. Phone: Settings > Mount > Supply. A blank board starts in
Auto; a board upgraded from v0.5.0 or older keeps its manual voltage until Auto is picked once.

## 3. Check it

The Supply row shows the applied voltage and the measurement:

| Row shows | Meaning |
| --- | --- |
| `Auto 15 15.1` | Auto, 15 V applied, 15.1 V measured |
| `Auto 15 --` | Auto, no valid reading (no plug): keeps the last voltage |
| `Auto --` | Auto, nothing applied yet |
| `15 V (15.1)` | Manual 15 V; the measurement in brackets |
| `15 V` | Manual 15 V, no sense input |

Power bank: about 15. Wall adapter: about 20. A value applies once the reading stays 2 s inside its window, and only
while the mount is not moving (tracking is fine; it never switches in the moment a GoTo, Home or Park starts):

| Applies | Reading window |
| --- | --- |
| 12 V | 10.5 – 14.2 V |
| 15 V | 14.2 – 16.5 V |
| 20 V | 18.5 – 21.5 V |
| 24 V | 22.5 – 25.5 V |

Readings between the windows change nothing. Leaving 12 V for 15 V needs 14.5 V (0.3 V hysteresis), so a 12 V
lead-acid or LiFePO4 battery on charge (13.2 – 14.4 V) stays on 12 V.

A click on the row leaves Auto for the applied voltage (nothing changes), then steps through the other values and back
to Auto.

## 4. Calibrate once

The divider is sensitive (1 % on R_bot is about 0.25-0.3 V, 1.2-1.5 V for a 5 % part) and the firmware assumes the
board's 3.3 V rail exactly, so an uncalibrated reading can be off by about a volt; 12 and 15 V are the pair most likely
to be confused.

1. Run with `SUPPLY_SENSE_CAL 1.0` (the default in `Configuration_adv.hpp`; override it in your local config).
2. Measure the supply with a meter, ideally at about 20 V (the wall adapter), and note the voltage the Supply row
   shows at the same time.
3. Set `SUPPLY_SENSE_CAL` = meter ÷ shown (for example 20.1 ÷ 19.7 = 1.02). To refine it later:
   new = old × meter ÷ shown.
4. Rebuild and flash, then check the row against the meter on both the power bank and the adapter.

If it is still far off, check the board's R20 pull-up (4.7 kΩ; its tolerance enters the reading) and the resistor
values in the plug.
