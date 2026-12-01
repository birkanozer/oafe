# Hardware

What OAFE runs on, how the parts connect and the rules that keep them alive. The pin-by-pin source for the Robin E3 is
[docs/wiring.md](https://github.com/birkanozer/oafe/blob/dev/docs/wiring.md) in the repository; this page has
what you need to build one.

## Parts list

| Part | What OAFE uses | Notes |
| --- | --- | --- |
| Mount | OpenAstroExplorer (OAE) | Mechanical design by OpenAstroTech (CC BY-NC 4.0), not part of this project. |
| Controller | MKS Robin E3 v1.1 (STM32F103RC, 4 onboard TMC2209) | Other boards: [Supported Boards](Supported-Boards). |
| Flasher | ST-Link V2 (or clone) | For the controller, over SWD. Only needed to install or update the Drive firmware. |
| RA and DEC motors | The OAE's NEMA 17 steppers | On the X (RA) and Y (DEC) driver sockets. |
| AZ and ALT motors | 28BYJ-48, modded to bipolar | On the Z (AZ) and E (ALT) sockets. Optional. |
| Focus motor | Stock 5 V 28BYJ-48 on a ULN2003 board | Inside the camera module, driven by the ESP32. Optional. |
| Link and camera | ESP32-S3 WROOM CAM (Freenove layout, 16 MB flash, 8 MB PSRAM) with an OV5640 | Serves the phone page and does all camera work. |
| microSD card | Any, FAT32 | In the ESP32 board: photos, sessions, star catalog. |
| Level sensor (**optional add-on**) | MPU-6050 board (GY-521) on the RA housing | Homes RA and levels ALT. Without it you home and level by hand (no faults, the level runs are hidden). A second one on DEC is optional too. |
| Onboard screen | Stock Ender-3 LCD (ENH12864Z-1, 128x64, knob, buzzer) | Optional. Runs the mount without a phone. |
| Power | 12 to 24 V supply, for example a USB-PD trigger (ZY12PDN) giving 15 V from a power bank | Behind a 3 A fuse. |
| Camera module power | Mini-360 buck converter, set to 5.1 V | Inside the camera module, fed with 15 V over the link cable. |
| Link cable | A plain USB-C cable between two USB-C breakout boards | Carries serial and 15 V: **not USB**. See below. |
| Supply sense plug | 100 kΩ and 10 kΩ resistors, 1 % | Optional. Lets the board read its supply voltage ([Supply Sense](Supply-Sense)). |
| Printed parts | Camera module with kinematic eyepiece rings, camera arm, focus motor mount | `hardware/camera-cap/`, `hardware/camera-arm/`, `hardware/focus-mount/` in the repository. |
| Phone | Any phone with Safari, Chrome or Firefox | No app to install. |

## How it fits together

```
 12-24 V supply ──3 A fuse──┬── Robin E3 ── RA, DEC (TMC2209), AZ, ALT (TMC2209)
   (15 V PD trigger)        │      │ ├── Ender-3 LCD + knob (Ender-3 EXP1 header)
                            │      │ └── MPU-6050 (I2C, PB6/PB7)
                            │      │
                            │   USART2 (PA2/PA3)
                            │      │
                            └── 15 V ─┤ USB-C cable (serial + 15 V, NOT USB) ├── camera module:
                                                                                  Mini-360 (5.1 V)
                                                                                  ESP32-S3 CAM + OV5640 + microSD
                                                                                  ULN2003 + focus 28BYJ-48
                                          phone ~~~ WiFi ~~~ ESP32
```

The Drive owns all motion, limits and settings. The OAFE Link (ESP32) serves the phone page over WiFi, shares the Drive
between the phone, Stellarium and its own checks, and does everything with the camera. The phone does the sky maths
and the user interface.

## Robin E3 connections

### Motors (TMC2209 sockets)

| Socket | Axis | STEP | DIR | EN | UART |
| --- | --- | --- | --- | --- | --- |
| X | RA | PC0 | PB2 | PC13 | PC7 |
| Y | DEC | PC2 | PB9 | PB12 | PD2 |
| Z | AZ | PC14 | PC15 | PB8 | PC12 |
| E | ALT | PB4 | PB3 | PB5 | PC11 |

Motor connectors are XH2.54-4P.

### AZ and ALT: the bipolar 28BYJ-48 mod

1. Open the blue cap and cut the PCB trace that joins the red common wire to the coil centres. Drop the red wire.
2. **Find the two coils by continuity, not by colour.** Of the six pairs of the four wires, two read about 44 to
   100 Ω (one coil each); the other four read open.
3. Wire one coil to the socket's A pins and the other to the B pins. If the motor only shakes, recheck the pairs; if it
   turns the wrong way, swap the two wires of one coil (or use Settings > Motors > Invert).
4. Write down the coil resistance: it is `AZ_COIL_RESISTANCE_OHM` / `ALT_COIL_RESISTANCE_OHM` in the config.

The firmware keeps these drivers off until their current is set over UART, and refuses every move on an axis whose
driver does not answer, so a 5 V motor on a 12 to 24 V board is safe. The example config asks for 230 mA peak (about
153 mA RMS) with a 30 % hold, released when idle.

### Focus motor

The focus 28BYJ-48 plugs into the ULN2003 board inside the camera module; the ESP32 drives it on GPIO1, 14, 21 and 47
(IN1 to IN4). If it turns the wrong way, set `OAFE_FOCUS_INVERT 1` in the Link config. A fallback on the Drive
itself (ULN group B: PA7, PC4, PC5, PC10) still exists but is off in the example config.

### Level sensor (MPU-6050, optional add-on)

Fit it any time: the firmware runs without it (home RA and DEC by hand with Adjust, type the polar alignment values),
and finds it at the next power-up (or within seconds of plugging it in). Settings > System > MPU-6050 switches its use
off.


A GY-521 board on the RA housing, the part that turns with RA, its z axis roughly along the polar axis (sign and
rotation do not matter: the calibration takes care of them).

| MPU-6050 | Robin E3 |
| --- | --- |
| VCC | 3.3 V |
| GND | GND |
| SCL | PB6 |
| SDA | PB7 |
| AD0 | GND or open (address 0x68) |

An optional second board on the DEC body homes DEC too: same four wires, but **AD0 to 3.3 V** (address 0x69). Leave a
cable loop for the full RA (and DEC) travel and strain-relieve both ends. A missing sensor never blocks the mount.

### Onboard screen

The stock Ender-3 LCD plugs with its own cable into the header labelled **"Ender-3 EXP1"** (the third 10-pin header).
Power off, key matched. If the screen shows garbage, raise `LCD_SPI_HALF_PERIOD_NS` (for example to 1000). If the
knob turns the wrong way, flip `ENCODER_INVERT`.

### Flashing header

ST-Link on the SWD header J1: SWDIO (PA13), SWCLK (PA14) and GND only. Leave the ST-Link's 3V3 pin unconnected (it would
power the board's 3.3 V rail and hide a missing supply). Firmware goes to `0x08000000`.

## The Drive to ESP32 link cable: not USB

The Drive and the camera module are joined by an ordinary USB-C cable between two USB-C breakout boards. It carries the
Drive's serial port and **15 V on VBUS** (the camera module makes its own 5.1 V from it). **It is not USB.**

| Cable line | controller end | Camera module end |
| --- | --- | --- |
| VBUS | 15 V from the fused PD-trigger output | Mini-360 IN+ (never the ESP32's 5 V pin) |
| GND | Drive GND | Mini-360 IN-, the module's ground |
| D+ | PA2 (USART2 TX) through 220 Ω | GPIO41 (RX) |
| D- | PA3 (USART2 RX) through 220 Ω | GPIO42 (TX) |

- **Never plug it into a computer, phone, charger or power bank.** 15 V on a USB port's VBUS can destroy that
  device, and it puts USB signals on the board's serial pins.
- **Never plug it into the ESP32 board's own USB-C port**, and unplug the link cable before connecting that port to a
  computer to flash it: 15 V there would destroy the board and the computer behind it.
- **Label both ends "15 V – NOT USB".**
- Safer still: use a **non-USB connector** for this link (a GX12 4-pin aviation connector or a JST-SM), which nothing
  else fits. The label is then a second line of defence.
- The 220 Ω resistors on the data lines limit damage on those lines from a wrong plug; they do not make 15 V on VBUS
  safe.
- **Power the Drive off** before connecting or disconnecting the cable.

## Camera module power

- A Mini-360 buck converter inside the module makes 5.1 V for the ESP32 (about 0.5 A) and the focus motor (about
  0.24 A) from the cable's 15 V: about 0.3 A in the cable.
- **Set 5.1 V before connecting anything.** The factory output can be anywhere up to the input voltage and would
  destroy the ESP32. Power the bare converter from 15 V with only a meter on its output, turn the trim pot to 5.10 V
  (5.0 to 5.2 V is fine), then seal the pot (nail varnish or hot glue).
- **Feed it 15 V only.** Its input limit is about 23 V: never tap a 20 or 24 V supply.
- Solder a 100 µF electrolytic (16 V or more) and a 10 µF ceramic across its output.
- One ground path: the module's ground reaches the Drive only through the cable. Do not tie it to the telescope or the
  mount.
- Use 22 AWG for the 15 V tap and keep it short, after the 3 A fuse.

## Safety

- **Flash the Drive only with the board on its 12/24 V supply**, and never wire the ST-Link's 3V3 pin. An ST-Link alone
  back-powers it at about 2 V.
  Flashing overwrites the board's factory image (about 31 KB at `0x08000000`, probably the MKS bootloader, so SD-card
  updates stop working); read the factory flash out first if you want to go back to it.
- **Unplug the link cable before connecting the ESP32's own USB-C port** to a computer.
- **Power the Drive off before connecting or disconnecting** the link cable or the supply-sense plug.
- **Change the default WiFi password** (`OAFE-Link` / `oafe12345`): anyone on the WiFi can drive the mount.
- **Keep a hand on STOP** during GoTos and any first test. Any STOP (phone, Stellarium, a click on the LCD) halts
  every motor.
- Try homing, limits and the first GoTos with the mount **unloaded**.

## Optional extras

- **Supply sense plug** on J8: lets Supply Auto follow a 15 V power bank or a 20 V adapter by itself.
  [Supply Sense](Supply-Sense).
- **USB on the Robin E3** (mini-B, CH340, 19200 baud): LX200 for ASCOM, Stellarium desktop or debugging.
- **USB console on the Link** with the link cable connected (a home PC that triggers updates): only with the
  camera module's Mini-360 disconnected first. Read the warnings in [Advanced Usage](Advanced-Usage).
