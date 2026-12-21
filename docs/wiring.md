# Wiring — MKS Robin E3 v1.1

Other controller boards (built, not tested): their pins file header is their wiring note until one is wired up
(`docs/boards.md`, `docs/porting-a-board.md`).

Single source for pins and headers. Sources: Marlin `pins_MKS_ROBIN_E3_common.h` /
`pins_MKS_ROBIN_E3_V1_1_common.h`, Klipper `generic-mks-robin-e3.cfg`, makerbase schematic
`MKS Robin E3 V1.1_004`. **Our board is `_0003`**: rows marked ⚠ are unverified on it.

## MCU

STM32F103RCT6, Cortex-M3 72 MHz, 256 KB flash, 48 KB RAM (device id `0x10036414`, read over
SWD). Firmware at `0x08000000`, flashed with ST-Link V2 over SWD (J1, 2×3: SWDIO PA13, SWCLK
PA14, RESET, 3.3 V, GND ⚠ pin order). Factory image backed up in `backup/`.

Timers: stepper ISR on TIM6 at the lowest interrupt priority; TMC SoftwareSerial on TIM7
(`TIMER_SERIAL`); buzzer `tone()` on a free timer (see `platformio.ini` `TIMER_TONE`).

## Steppers (TMC2209, sense 0.11 Ω, single-wire UART per driver)

| Socket | Axis (default) | STEP | DIR | EN (low = on) | UART |
|---|---|---|---|---|---|
| X | RA | PC0 | PB2 | PC13 | PC7 |
| Y | DEC | PC2 | PB9 | PB12 | PD2 |
| Z | AZ | PC14 ⚠ | PC15 ⚠ | PB8 ⚠ | PC12 |
| E | ALT | PB4 | PB3 | PB5 | PC11 |

The Z socket carries AZ and the E socket carries ALT, both bipolar-modded 28BYJ-48 (below). The focuser
is not on a socket: it is a stock 28BYJ-48 on a ULN2003 board. Since 2026-11-26 that board lives in the
camera module and is driven by the ESP32 (see "Focus motor in the camera module"); ULN group B on the
Drive is kept as the fallback.

Motor connectors XH2.54-4P (Ender-3 order ⚠).

**Driver check (LCD Settings > Drivers).** Same for every TMC socket (X RA, Y DEC, Z AZ, E ALT): the board
reads the driver over its UART pin and makes a short out-and-back move in spreadCycle (150 full steps each way at
50 full steps/s, about 3 s a leg). The plug carries one coil per pair (pins 1-2 and 3-4); which pair the driver
calls A is not verified here. **Open A / Open B / Open A+B**: no current in that coil: broken wire, bad crimp, open
winding, or a coil not on its two pins. **Short A / Short B**: that coil's output is shorted to ground or to the
supply. **No UART**: the driver does not answer on its UART pin, or a write to it did not land. **Reset**: the
driver lost its settings since boot (supply dip); that axis is not moved. **Drv err** and **Reset** stay until the
next reboot: the check reads GSTAT and never clears it. A crossed pair (the two coils' wires mixed on
the plug) can still read OK, because current then flows through both coils by way of the other output; the
motor only shakes. Find the pairs by continuity (AZ motor section below).

## ULN2003 (28BYJ-48, unipolar) on EXP1 and EXP2

EXP1 (1–10): 1 PC1 · 2 PC3 · 3 PA4 · 4 PA5 · 5 PA6 · 6 PA7 · 7 PC4 · 8 PC5 · 9 GND · 10 5 V.
Pins 1–5 are **not free**: they are the same MCU pins (PC1, PC3, PA4, PA5, PA6) that the onboard
screen uses through the "Ender-3 EXP1" header (see below), so they are taken by the screen. Only
pins 6–8 (PA7, PC4, PC5) are available here, as ULN group B; 9/10 are GND and 5 V.

| Group | IN1 | IN2 | IN3 | IN4 | Power |
|---|---|---|---|---|---|
| A (unused) | PB13 (EXP2 2) | PB14 (EXP2 1) | PB15 (EXP2 6) | PA15 (EXP2) | ULN 5 V + GND from EXP1 9/10 |
| B (focus, fallback) | PA7 (6) | PC4 (7) | PC5 (8) | PC10 (EXP2 7) | same |

The 5 V rail on EXP1 is the board's buck output (MP1584, 3 A); two 28BYJ-48 draw ~240 mA each
at 5 V. 3.3 V logic drives the ULN2003 inputs fine. **PA15 and PB3/PB4 are JTAG pins at reset:
firmware disables JTAG and keeps SWD.**

## Focus motor in the camera module (decision 2026-11-26, power amended 2026-11-27)

The focus 28BYJ-48 (stock, unipolar, five-wire, 5 V) plugs into the ULN2003 board **inside the camera
module** (`hardware/camera-cap/`), and the ESP32-S3 CAM drives that board with 4 GPIOs:

- Motor plug: a JST-XH 5-pin side-entry header in the module's end wall (cradle and window in the model);
  its five pins are wired to the ULN board's motor socket with a short pigtail.
- ESP32 pins: IN1..IN4 on four free GPIOs, chosen per board in the Link slice (the camera, the SD slot
  and the Link UART take many; never the board's own USB pins). ULN 5 V and GND come from the module's
  own 5.1 V rail (the Mini-360 buck converter, below), not from the Drive.
- Power budget: ESP32 with camera and WiFi about 0.5 A + 28BYJ-48 about 0.24 A = about 0.75 A at 5.1 V
  (3.8 W), which is about 0.3 A at 15 V in the cable (see the Link section).
- ESP32 pins: IN1 GPIO1, IN2 GPIO14, IN3 GPIO21, IN4 GPIO47 (`firmware/link/include/boards/esp32s3_cam.hpp`). Same half-step
  coil order as the Drive's ULN2003 focuser below, so a motor that turns the right way there does here too; if it
  turns the wrong way set `kFocusInvert` (or swap IN1 with IN4 and IN2 with IN3). All four pins go low 0.5 s after a
  move.
- Firmware: the ESP32 serves the LX200 focus commands (`:F...`, `:MXf`) and the LCD Focus axis (the Drive queues
  LCD focus moves and the ESP32 picks them up with its `:XNF` poll); the robin_e3 example config switches the
  Drive's focus off (`FOCUS_ON_BRIDGE 1`, `FOCUS_STEPPER_TYPE STEPPER_TYPE_NONE`). The Drive's focus code stays as
  a fallback (docs/architecture.md section 6).

## Focus motor fallback: stock 28BYJ-48 on a ULN2003 board on the Robin E3 (ULN group B)

Still built and tested on the Drive side. The unmodified (unipolar, five-wire) 28BYJ-48 plugs into
its ULN2003 board as shipped. Wire the board to ULN group B:

| ULN2003 board | Robin E3 | Header pin |
|---|---|---|
| IN1 | PA7 | EXP1 6 |
| IN2 | PC4 | EXP1 7 |
| IN3 | PC5 | EXP1 8 |
| IN4 | PC10 | EXP2 7 |
| + (5-12 V) | 5 V | EXP1 10 |
| - | GND | EXP1 9 |

`FOCUS_DRIVER_TYPE DRIVER_TYPE_ULN2003`: half steps (AccelStepper `HALF4WIRE`, coils driven in the
order IN1, IN3, IN2, IN4), 4096 half steps per output turn, 800 half steps/s, 1000/s^2 (the motor at
5 V stalls near 1000/s). All four pins go low when the focuser is idle (`FOCUSER_ALWAYS_ON 0`). There
is no UART, no current setting and no fault detection: a focus move is never refused. If the motor
only hums, check the IN1..IN4 order first; if it turns the wrong way, swap IN1 with IN4 and IN2 with
IN3.

## ALT motor: bipolar-modded 28BYJ-48 on the E socket (TMC2209, UART)

Same motor mod, coil pairs (find them by continuity), current formula and safety rules as the AZ
motor below, on the E socket (PB4 step, PB3 dir, PB5 EN, PC11 UART, address 0). Peak 230 mA = about
153 mA RMS (`ALT_MOTOR_CURRENT_RATING` is a peak value, RMS = rating x `ALT_OPERATING_CURRENT_SETTING` % / 1.414),
hold 30 % (`ALT_MOTOR_HOLD_SETTING`), released when idle (`ALT_ALWAYS_ON 0`), coil resistance
`ALT_COIL_RESISTANCE_OHM` (example config 42 ohm, firmware default 50 ohm). EN stays high until the UART current is set. If the ALT
UART does not answer at boot, every ALT move is refused (no motion, no position change).
`UART_CONNECTION_TEST_TXRX 1` is mandatory (`#error` otherwise). 2048 steps per turn, 16 microsteps,
200 full steps/s and 100 full steps/s^2; steps per degree from upstream's OAE ALT formula (130 mm
radius, 1.25 mm rod pitch). Same quiet TMC settings as AZ.

## AZ motor: bipolar-modded 28BYJ-48 on the Z socket (TMC2209, UART)

Open the blue cap and cut the PCB trace that joins the red common wire to the coil centres, then
drop the red wire. The five wires become two separate coils, each with both halves in series.
Plug the remaining four wires into the Z socket (PC14 step, PC15 dir, PB8 EN, PC12 UART).

**Find the coils by continuity, not by wire colour.** With a multimeter on ohms, test the 6 pairs
of the four wires. Two pairs read about 2 x R_half (typically 44-100 Ω): each is one coil. The
other four pairs read open (the coils are not connected). Wire one pair to the socket's A1/A2 and
the other pair to B1/B2. If the motor only shakes or turns the wrong way, swap the two wires of
one coil (reverses direction) or recheck the pairing. Write the measured pair resistance down:
it is `AZ_COIL_RESISTANCE_OHM` (default 50 Ω for R_half of about 25 Ω).

**Current.** A current-chopping driver sets the coil current itself, so the 5 V motor on 12 to
24 V is fine once the UART current is applied. The firmware keeps EN high (driver off) until
the UART current is set. If the AZ UART does not answer at boot, AZ stays disabled and every AZ
move is refused (no motion, no position change), so it never runs on the board's VREF current.
`UART_CONNECTION_TEST_TXRX 1` is mandatory for AZ on this board (`#error` otherwise).

- Rated half-coil current = 5 V / R_half. In bipolar the two halves are in series, so equal
  torque needs about 0.5x that current and equal heat about 0.7x.
- For intermittent duty: **Irms = 0.7 x 5 / R_half** (R_half 25 Ω gives 140 mA, 50 Ω gives 70 mA).
- `AZ_MOTOR_CURRENT_RATING` is a **peak** value: RMS = rating x `AZ_OPERATING_CURRENT_SETTING` % / 1.414.
  Set rating = Irms x 1.414 at 100 %.
- The TMC2209 library programs the current in coarse steps. With R_SENSE 0.11 Ω (+0.02 Ω internal)
  at this low current it uses vsense = 1: IRUN 1 = 61 mA, **IRUN 2 = 91 mA**, IRUN 3 = 122 mA,
  IRUN 4 = 153 mA, IRUN 5 = 184 mA RMS. Any request of 92-122 mA gives IRUN 2. The example config
  (230 mA peak, 163 mA RMS requested, motor with R_half 21 ohm and a ~167 mA thermal limit) lands on
  **IRUN 4 = 153 mA RMS**. Pick a request that falls inside the bin you want.
- Hold is 30 % (`AZ_MOTOR_HOLD_SETTING`, rounds to IHOLD 0 here) and `AZ_ALWAYS_ON 0` releases EN
  when the axis is idle, so nothing is powered at rest. The motor can still run warm during moves.
- Quiet settings like RA and DEC: stealthChop, PWM at 47 kHz (`TMC_PWM_FREQ`), TOFF 3 with TBL 2
  (`TMC_TOFF`), current ramp-down `TMC_IHOLDDELAY` / `TMC_TPOWERDOWN`, stealthChop at all
  speeds (no `TMC_TPWMTHRS`).

**SoftwareSerial and the E socket's UART (PC11).** PC11 shares EXTI line 11 with knob A (PB11),
but STM32duino SoftwareSerial does not use `attachInterrupt` on the RX pin: it samples the pin
from the `TIMER_SERIAL` (TIM7) tick at 3x oversampling, and with RX == TX it runs half-duplex. No
pin EXTI line is used by TMC UART, so there is no conflict with the knob. The AZ UART (PC12) is on
line 12 with PA12 (the X- header, unused), and also does not use EXTI.

## Endstop headers (unused)

No microswitches and no level sensor: home is set at the OAE marks by eye (Adjust > Set home) and refined by plate
solving (the true home stage of Adjust > Align); limits are software limits.
The headers stay free: X- PA12, Y- PA11, Z- PC6, Z+ / probe PB1 (upstream's `*_DIAG_PIN`s; `b_setup` sets them `INPUT`,
nothing reads them). PA11/PA12 are also the MCU's USB pins: unused, USB goes via the CH340.

## I²C (PB6 SCL / PB7 SDA): the on-board AT24C32

The AT24C32 EEPROM (settings store, 0x50..0x57) is the only device on the bus. The MPU-6050 level sensor (RA housing,
optional second one at 0x69 on DEC) was removed in v0.19: a sensor still wired there is ignored; unplug it (a fault on
its cable that holds SDA or SCL low would also stall the EEPROM).

## OAFE Link (ESP32-S3 CAM, USART2, USB-C serial cable)

USART2 (`Serial2`) at 115200 baud, 3.3 V logic both sides, no level shifter. The ESP32-S3 CAM sits
on the telescope and is linked to the Drive by a **standard, data-capable USB-C (USB 2.0) cable** (a charge-only cable has no D+/D- wires) between two
USB-C breakout boards that join both contact rows (the plug works either way round). The cable
carries serial and **15 V** (power for the camera module), **not USB**: see the safety note in the
[README](../README.md).

| USB-C line | USB-C contacts | Robin E3 end | ESP32-S3 CAM end |
|---|---|---|---|
| VBUS | A4, A9, B4, B9 | **15 V** from the fused PD-trigger output (after the 3 A fuse), not the Robin E3's EXP1 pin 10 | Mini-360 IN+ (never the ESP32's 5V pin) |
| GND | A1, A12, B1, B12 | GND: the Robin E3's **Power in −** terminal (recommended; common with the 15 V return). EXP1 pin 9 is GND too, but pin 10 beside it is 5 V: count from the marked pin 1 | Mini-360 IN-, which is the module's ground |
| D+ | A6, B6 | PA2 (USART2 TX), NeoPixel header, through 220 Ω | GPIO41 (RX, UART1) |
| D- | A7, B7 | PA3 (USART2 RX), J24 BLTouch servo (GND, VCC, PA3 ⚠ order), through 220 Ω | GPIO42 (TX, UART1) |

- Bench board (confirmed in the spike): ESP32-S3 rev v0.2, 16 MB flash (XMC, JEDEC 20 70 18), 8 MB PSRAM, native USB only (no UART Link chip; firmware builds use USB CDC for `Serial`).
- Flash layout: `bridge/partitions_8mb.csv` (two 3 MB OTA app slots + about 1.9 MB LittleFS for data; the phone page is in the firmware image) uses the first 8 MB of the 16 MB; the rest is free. Flash and serial monitor go over the board's own USB-C port (a COM port); unplug the link cable first. Do not open that port with DTR/RTS asserted (it resets the board or enters download mode).
- XMC bootloader workaround: that flash trips the IDF bootloader's XMC startup check (boot loop), so the build patches `bootloader.bin` (`bridge/tools/patch_xmc_bootloader.py`, dio flash mode) and fails loudly if the bootloader layout changes.
- One 220 Ω series resistor on each data line, at the controller end.
- The NeoPixel header and J24 both carry 5 V next to PA2 / PA3: meter the pins first with the board powered (the 5 V pin reads 5 V) and wire only PA2 / PA3, never the 5 V pin.
- ESP32 end: GPIO41 (RX) and GPIO42 (TX) on UART1, never the board's own USB-C port. All Link pins live in
  `firmware/link/include/boards/esp32s3_cam.hpp` (change them there and here together). Avoided on this Freenove-style
  ESP32-S3 WROOM CAM: GPIO 17 and 18 (camera data Y8/Y7; the camera uses 4-13 and 15-18), GPIO 43/44 (UART0: the
  ROM boot log goes out on 43 at every boot and would reach the Drive), 35-37 (octal PSRAM), 19/20 (USB),
  38-40 (SD card, below) and the strapping pins 0, 3, 45, 46.
- microSD (the board's own slot): SDMMC 1-bit, CMD GPIO38, CLK GPIO39, D0 GPIO40 (Freenove layout, not yet
  checked with a card on the bench board); D1-D3 are not used, no card-detect line (the Link re-probes every 3 s).
- Camera (the board's 24-pin DVP socket, driven since `camera-live`; the map that worked in the spike): XCLK GPIO15
  (20 MHz), SCCB SDA GPIO4 / SCL GPIO5, Y2..Y9 = GPIO11, 9, 8, 10, 12, 18, 17, 16, VSYNC GPIO6, HREF GPIO7, PCLK
  GPIO13, no PWDN/RESET line. The driver also takes LEDC timer 0 / channel 0 (XCLK) and I2C port 1 (SCCB).
- Camera ribbon length (bench 2026-12-21, 20 MHz XCLK): the camera's own short FPC and a 15 cm FPC extension both give
  a clean live view (20 fps on the 15 cm one); a 35 cm extension is detected but its live view freezes after about 5 s.
  Keep the ribbon, extension included, at 15 cm or shorter.
- Focus ULN2003 IN1-IN4 (camera module): GPIO1, GPIO14, GPIO21, GPIO47.
- Power: the Drive no longer powers the module. A **Mini-360 buck converter** (MP2307 type, about 17 x 11 x 4 mm,
  input up to about 23 V, set to **5.1 V**) sits inside the camera module (`hardware/camera-cap/`). It is
  fed with the system's 15 V (USB-PD trigger output, after the 3 A fuse) over the cable's VBUS and makes 5.1 V
  for the ESP32-S3 CAM (about 0.5 A) and the ULN2003 + 28BYJ-48 (about 0.24 A): about 0.75 A at 5 V, about 0.3 A at
  15 V in the cable (3.8 W, about 88 % efficient, about 0.5 W heat in the box, behind the wall vents).
- Camera end: cable VBUS -> Mini-360 IN+; Mini-360 OUT+ (5.1 V) -> ESP32 5V pin and ULN2003 +; grounds
  join at the Mini-360 (IN- and OUT- are one node).
- Filter at the output: **100 uF electrolytic (16 V or more, 8 x 12 mm) plus 10 uF ceramic** across OUT+ / OUT-,
  soldered at the Mini-360's output pads; the electrolytic is polarised: + to OUT+ (5.1 V), the striped (−) lead to OUT−.
  C3 = the 100 uF 16 V electrolytic (alternatives: 47-470 uF at 10 V or more, or a 100-220 uF polymer at 10 V or more);
  C4 = the 10 uF X7R ceramic, 16 V or more (0805 or 1206). When 10 uF is not in stock, 2 x 1 uF X7R in parallel, 4 x 1 uF, or
  one 1-2.2 uF polyester film at 63 V do the same. Avoid Y5V / Z5U and 6.3 V / 10 V ceramics (they keep a fraction of
  their value at 5 V) and, for C3, plain tantalum and 6.3 V parts.
- Optional C2 at the Mini-360's input and the hold-up stage on the 15 V rail: [Power hold-up and filtering](#power-hold-up-and-filtering-optional-not-bench-tested).
- **Set 5.1 V before connecting anything**: the Mini-360's factory output can be anywhere up to the input
  voltage and would destroy the ESP32. On the bench, power the bare board from the 15 V (nothing on its output
  but the meter), turn the trim pot until a meter reads 5.10 V (5.0 to 5.2 V is fine), then **seal the pot**
  (nail varnish or a drop of hot glue). The module has no access hole to the pot.
- One ground path: the module's ground reaches the Drive only through the cable's GND. Do not tie the
  module's ground to the telescope, the mount or a second cable; with the ESP32's own USB-C port unplugged there is
  no other path.
- Use **22 AWG** for the 15 V tap (supply to the cable's Drive-end breakout) and keep it short (it is
  already behind the 3 A fuse). The Mini-360's input limit is about 23 V: use it only with the 15 V supply
  setting, never tap a 20 or 24 V supply.
- The CC1/CC2 pins carry nothing in this link (the breakouts only join the contact rows), so a breakout's own CC resistors do not matter for the serial link. They can make a USB-C charger switch VBUS on if the cable is plugged into one by mistake, which is why the README says never to.

## Camera temperature sensor (built in the firmware, not bench-tested)

An **MF52-10K 1 % epoxy bead NTC**, 3 mm (confirm B on the listing: 3950 is assumed, 3435 and 3470 parts exist, so B is
settable on the phone), on the camera module's back right behind the sensor, read on **GPIO2** (ADC1 channel 1) of the
ESP32-S3 CAM. On by default (Settings > Camera > Camera temperature sensor switches it Off). With no NTC fitted it shows
no reading and darks stay `notemp`: every 2 s the Link first turns on the pin's internal pull-down (about 45 kΩ) and
reads it, and a pin under 200 mV (floating, or an LED to GND) means "no sensor"; with the divider fitted the pull-down
only lowers the node a little, and the real reading is taken with it off. A reading counts only after 15 in a row (30 s)
within 2.0 °C of each other (a step over 3.0 °C, or a value outside -25 to +60 °C, starts the 30 s again); until then the
page shows "--". The probe is not bench-tested.

| Part | From | To |
|---|---|---|
| 10 kΩ 1 % | 3V3 | GPIO2 |
| NTC 10 kΩ B3950 | GPIO2 | GND |
| 100 nF | GPIO2 | GND |

- Parts: the divider resistor is a 10 kΩ 1 % metal film, 1/4 W (a 5 % part is about ±1 °C: enter its measured value in
  the phone's "Divider resistor" field); the capacitor is a 100 nF X7R 50 V ceramic at the ESP32 pin; GND is the module's
  ground (the Mini-360's OUT-).
- Mounting: the bead cannot sit under the heatsink. Drill a **3.5 mm hole through the heatsink base** (never into a fin;
  deburr it), cut the adhesive thermal pad to match, set the bead on the module's back through the hole in non-conductive
  thermal paste, put heat-shrink on both leads up to the bead (bare leads touch the aluminium) and hold it with Kapton
  tape over the hole and onto the heatsink. Build it reversible first (paste and Kapton); thermal epoxy only after the
  reading is validated. The reading is the module's back near the sensor, an offset from the die; the same sensor
  matches darks to lights, so a constant offset cancels.
- Range: about -23 °C to +60 °C. The ADC saturates near 3.1 V, so a node at 3050 mV or more (an open NTC, or colder than
  about -23 °C) is "no reading", never "cold"; so is a node under 100 mV (a short). The 3050 mV cut-off is to be
  confirmed on the bench.
- Why GPIO2: it must be an ADC1 pin (ADC2 does not work with WiFi on), and ADC1 is GPIO1-10 on the ESP32-S3. GPIO1 is
  focus IN1, GPIO3 is a strapping pin and GPIO4-10 are camera pins, so GPIO2 is the only free one.
- The node reads about 1.65 V at 25 °C and rises as the NTC cools (about 2.5 V at 0 °C, 2.8 V at -10 °C).
- Bench check still open: Freenove-style ESP32-S3 WROOM boards are reported to carry a blue LED on IO2. If the bench
  board has one, it sits on this node and starts to conduct around 2.5 V (cold nights), pulling the reading; lift that
  LED's resistor before relying on it, or compare with a thermometer in the cold. An unfitted board with that LED reads a
  plausible temperature on the pin: the pull-down probe and the 30 s steadiness check are what keep it out of the darks.
- The 100 nF goes at the pin; only the NTC and its two wires go to the camera (twisted pair, 28-30 AWG silicone wire,
  away from the Mini-360 and the camera ribbon).
- What the Link does with the reading: the wiki's Camera and Imaging page, Dark frames.

## Onboard screen (stock Ender 3 LCD ENH12864Z-1) on the "Ender-3 EXP1" header

The display's EXP3 connector plugs into the header labelled **"Ender-3 EXP1"** (third 10-pin
header; Marlin `EXP3_*`, Klipper `CR_EXP3`) with the stock cable. PSU off, connector key matched.
The ST7920 is 128×64 monochrome, driven by U8g2 (BSD-2-Clause) with software SPI, so the LCD pins
do not line up with SPI1. The pins are driven by direct register writes, and only the changed
8-pixel rows of each frame are sent. `LCD_SPI_HALF_PERIOD_NS` (default 500, a 1 µs clock) sets the
clock half period: raise it (for example 1000) if the screen shows garbage. `LCD_SHOW_FRAME_MS=1`
draws the last flush time in ms in the bottom-right corner, for timing on the bench (default off).

Pin map of the "Ender-3 EXP1" header (checked against Marlin `pins_MKS_ROBIN_E3_common.h`):

| Header pin | Signal | Function | Notes |
|---|---|---|---|
| 1 | PC1 | Buzzer | `tone()`, works with active and passive buzzers |
| 2 | PC3 | Click | active low, pull-up |
| 3 | PB11 | Encoder A | EXTI, internal pull-up; swap via `ENCODER_INVERT` |
| 4 | RESET | LCD reset | not driven by firmware |
| 5 | PB0 | Encoder B | EXTI, internal pull-up |
| 6 | PA6 | LCD SCK (E) | software SPI |
| 7 | PA5 | LCD CS (RS) | software SPI |
| 8 | PA4 | LCD data (SID / RW) | software SPI |
| 9 | GND | | |
| 10 | 5 V | | |

EXTI lines 0 and 11 are taken by the knob (PB0, PB11); no other pin numbered 0 or 11 may use
`attachInterrupt`. SoftwareSerial (TMC UART) samples from a timer and does not clash.

PB10 and PB11 are no longer reserved for a screen: PB11 is now encoder A, and PB10 is free (the
filament-runout input is unused).

## Power hold-up and filtering (optional, not bench-tested)

Optional. A power bank can drop its output for a moment when a second device is plugged into it, and the Drive then
resets (home, clock and tracking are runtime only) and so does the Link. A diode and a capacitor on the 15 V rail ride
through a short dropout. Nothing here is on the bench yet; the values are estimates and the stage is not needed to run
the rig.

On the 15 V rail the order is: PD trigger output -> **D1** -> **C1** -> the existing 3 A fuse -> the loads (Robin E3
Power in, and the tap for the link cable). The fuse stays after C1 so a short downstream still blows it.

| Part | Value | Where | Notes |
|---|---|---|---|
| D1 | Schottky SS54 or SB540 (5 A, 40 V; through-hole: a 5 A part such as SB560 or MBR745; a 1N5822 is only 3 A, too small) | In the 15 V line right after the PD trigger, **anode at the trigger** | Without it C1 empties back into the trigger and the dead bank. Drops about 0.4 V (the Robin E3 takes 12-24 V). |
| C1 | 2200-4700 uF low-ESR electrolytic, 105 °C | Across 15 V / GND after D1, before the fuse | 25 V on a fixed 15 V rail, 35 V when the bank can offer 20 V, 50 V when the Robin E3 runs from 24 V. Same total in 2 x 2200 uF or 4 x 1000 uF (easier to fit). Avoid ceramic, tantalum and a bare supercap. A hybrid polymer of 330-470 uF covers only about 10-20 ms. |
| Inrush NTC (optional) | About 5 Ω, rated 3 A or more | In the source line ahead of D1 | Only if the bank trips on a big C1 (below). |
| TVS (optional) | SMBJ16A | Across C1, **fixed 15 V rail only** | It conducts at 20 V. It limits spikes; it does not protect the Mini-360 (23 V input limit) from a 20 V source. |
| C2 (optional) | 47 uF 35 V electrolytic + 100 nF 50 V ceramic | Across the Mini-360's IN+ / IN-, in the camera module | Its ESR damps the hot-plug ringing on the cable's VBUS; a ceramic alone can ring to about 2 x the supply. Alternatives: 22-100 uF at 25-35 V (electrolytic or polymer). Skip it if the board already has 22 uF or more at its input. |

- Hold time from 15 V down to about 7 V (where the Mini-360 drops out; the Robin E3's own regulator may reset earlier, so these are upper bounds for the Drive): t ≈ 88 x C[F] / P[W]. At about 4.5 W (Link and camera): 2200 uF about 40 ms,
  4700 uF about 90 ms, 2 x 4700 uF about 180 ms; roughly half with the Drive tracking (estimate).
- A USB-PD renegotiation (0.3-1 s, VBUS to 0 V) is not covered by capacitors: that needs a small battery or supercap
  UPS, or a separate bank.
- Inrush: a large C1 can trip the bank's over-current protection when power comes back. Fit one capacitor first; if the
  bank hiccups, add the NTC limiter ahead of D1.
- Supply sense (tapped after the fuse) reads about 0.4 V low with D1 fitted and follows C1 during a dropout; the 20 V
  calibration (`SUPPLY_SENSE_CAL`) absorbs the steady drop: see [Supply sense](#supply-sense-j8-bed-thermistor-pa1).
- The picture is `docs/wiki/images/wiring-power-holdup.png`.
- Capacitors do not make a wrong source safe: a charger that negotiates 20 V still gives the Mini-360 more than its
  23 V limit.

## Supply sense (J8, bed thermistor, PA1)

The board has no input-voltage sense, so a plug on the unused bed-thermistor socket **J8 (TB)** carries a
divider (`SUPPLY_SENSE 1`, Settings > Supply **Auto**):

| Part | From | To |
|---|---|---|
| R_top 100 kΩ 1 % | supply + **after the 3 A fuse** | J8 pin 1 (PA1 side) |
| R_bot 10 kΩ 1 % | J8 pin 1 | J8 pin 2 (GND) |

On the board: R20 4.7 kΩ pull-up to 3.3 V on the node, R21 100 Ω node → PA1, C20 to GND. The node reads
about 2.55 V at 12 V, 2.64 V at 15 V, 2.80 V at 20 V, 2.92 V at 24 V and 3.10 V at 30 V (still below 3.3 V). Without
the divider the pull-up holds PA1 at 3.3 V, read as "not fitted" (`Auto --`).

- Use 1 % resistors and take the supply after the fuse. Fit **R_top at the supply end** (at the fuse tap), so the
  lead to J8 carries only a 100 kΩ-limited signal: a bare supply lead touching J8 pin 1 would push 12-24 V through
  R21 (100 Ω) into PA1. Polarity: supply + to R_top only; J8 pin 2 is the board's ground, never the supply. A
  plug fitted the wrong way round is harmless: it reads invalid (`Auto --`).
- Measure R_top and R_bot with a meter before fitting and check R20's value and tolerance on your board (cheap boards
  may fit 5 % parts): the divider is sensitive (1 % on R_bot is about 0.25-0.3 V, 1.2-1.5 V for a 5 % part), so use the
  calibration below.
- The firmware averages 16 reads every 500 ms, assumes the board's 3.3 V rail (no VREFINT) and only applies a
  reading inside a window around 12 V (10.5–14.2 V), 15 V (14.2–16.5 V), 20 V (18.5–21.5 V) or 24 V
  (22.5–25.5 V), once it has held for 2 s and never during a move. Readings in the gaps or out of range show
  but change nothing. Moving from the applied choice to the other side of the 14.2 V edge needs 0.3 V more
  (14.5 V up, 13.9 V down), so a 12 V battery on charge (13.2–14.4 V) stays on 12 V.
- Calibrate once, at about 20 V (the wall adapter, not the power bank: the error is smallest around there): with
  `SUPPLY_SENSE_CAL 1.0` read the voltage the row shows, measure the supply at the J8 plug's source with a
  meter, then set `SUPPLY_SENSE_CAL` = meter volts / shown volts (a new value = old x meter / shown if it was not 1.0)
  and rebuild and flash; it is a compile-time constant. Without a meter the windows still hold with 1 %
  resistors, but check the row against the supply you plug in.

## Other

- USB (mini-B) → CH340 → USART1 PA9/PA10 (`Serial`, 19200): LX200 for ASCOM / Stellarium desktop / debug.
- AT24C32 EEPROM on I²C PB6 SCL / PB7 SDA ⚠ (verify by I²C scan), alone on the bus (above).
- Power input 12–24 V; set Settings > Supply (Auto with the J8 divider, or 12, 15, 20 or 24 V) to match. Unused: heaters PC8/PC9, fan PA8, thermistor PA0 (PA1 = supply sense), runout PB10,
  SD on SPI2 (EXP2).
