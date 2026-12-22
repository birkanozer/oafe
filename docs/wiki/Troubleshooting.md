# Troubleshooting

Installing and flashing problems: [Installer](Installer#troubleshooting).

## Connection

| Problem | Fix |
| --- | --- |
| No `OAC-Iris` WiFi | Own WiFi is Auto by default: the access point starts only when no saved hotspot links within about 20 s, and goes down while one is joined. Auto or Off (LCD: Settings > Network): set it On to keep it up. Check the camera module gets power (the Mini-360's 5.1 V) and the link cable is in. LCD Network page saying **No Iris**: OAC Iris (the camera module) has been silent for 5 s. |
| Joined, but `https://oac.local` does not open | Use `https://192.168.4.1` on `OAC-Iris` (some Android phones do not resolve `.local`); with Own WiFi Auto joined to your hotspot, use the IP on the LCD Network page instead (a page opened by IP starts with empty stored settings). Turn off "mobile data while on WiFi" switches that route the page to the internet. |
| "Not private" or "not secure" warning before the page | Normal the first time: Iris's certificate is its own ([what to tap](Onboarding#the-certificate-warning)). It comes again for the other address (`oac.local` or the IP), in a private tab, after clearing the browser's site data, or after Iris's stored data was erased. |
| The phone drops off `OAC-Iris` | Changing the WiFi password restarts the access point: rejoin with the new one. With Own WiFi Auto the access point also goes down when Iris joins a saved hotspot: join the same hotspot with the phone. With On it never joins a hotspot while a phone is on the access point. |
| Iris does not join my hotspot | With Own WiFi On it only searches while no phone is on its own WiFi (switch your phone off `OAC-Iris`; Auto searches regardless), it joins at -80 dBm or stronger, and skips a hotspot for 10 minutes after 3 failures. Hidden hotspots cannot be joined. The name must match exactly. |
| A Windows laptop does not list `OAC-Iris` for minutes | Seen on laptops with Intel WiFi, probably Windows' scan cache: wait a few minutes, or turn the laptop's WiFi off and on, then pick `OAC-Iris`. Once listed it joined fine, and a saved profile joins it directly. Phones list it at once. |
| Red bar "Could not load the page from Iris." with **Reload** | The page's script did not arrive within 8 s, or the page could not fetch itself again after an Iris update (Iris's few web connections were busy). Tap **Reload**. If it keeps coming back, close other pages open on Iris (another phone, the live view, Stellarium) and try again; `https://<ip>/update` still works for an update. |
| Banner "Could not load Français from Iris" | The language file did not arrive after three tries; the page stays in its language. Tap **Try again** (or pick the language again). |
| Page says "Not connected, retrying…" (the mount bar: `NOT CONNECTED · STOP`) | The page's link to Iris dropped; it reconnects by itself. STOP pressed meanwhile goes out first when the link is back: use the LCD knob now. |
| Mount bar says `NO REPLY · STOP` | The page has had no state from the mount for over 4 s (the link is up but OAC Motus (the mount controller) does not answer, or the page was in the background): the bar offers only STOP until a fresh reply. A shorter stall keeps the last state words for 3 s, with STOP as the action (`TRACKING · STOP`). |
| "No reply from the mount" | Iris hears nothing from Motus: check the link cable's data lines (PA2/PA3 to GPIO41/42 through 220 Ω), that Motus is powered, and that both sides use 115200 baud (`IRIS_SERIAL_BAUDRATE` = `OAC_MOTUS_BAUD`). |
| Banner "Another phone controls the mount"; GoTo, jogs and settings are refused | Only one phone controls the mount ([One controlling phone](Iris-and-Phone-Guide#one-controlling-phone)). Tap **Take control**: the other phone may refuse within 30 s, and control moves at once if that phone has no page open. Opening the page by another address (`oac.local` vs the IP) or in a private tab counts as another phone. From a PC, the USB console's `prime clear` forgets the controlling phone. STOP always works. |
| "Use phone location" does nothing or says location is blocked | The browser asks once and remembers a No: allow location for this page in the browser's site settings (iPhone: Settings > Safari > Location), and the phone's own location service must be on. A page that was not opened over `https://` gets no location: open `https://oac.local`. Or type the site. |

## Mount and motion

| Problem | Fix |
| --- | --- |
| Point and Track here locked (`Set date+time first`, `Set the site first` or `Set home first`); the phone's mount bar shows `IDLE · STOP` instead of Start tracking and its banner says what is missing | After every power-up: the date and time (phone connect does it, or the LCD's SET DATE & TIME bar), the site (phone: Settings > Setup, **Use phone location** or **Use typed site**; the page does not resend it by itself; or on the LCD click the SET SITE bar: the stored latitude, one click, then the longitude, one click) and home on every axis at the OAE marks (the SET HOME bar or the menu's Set home row opens Adjust, then the `≡` cell > Set home all; with Iris connected Focus counts too). Motus has no clock battery and keeps no home across power-up. |
| Tracking came back after a phone STOP | A STOP from the phone or Stellarium during a move that began while tracking ramps the axes down and then resumes tracking (Motus's own rule). The LCD's STOP leaves tracking off; on the phone tap Stop tracking afterwards. |
| GoTo refused | Below the minimum altitude (Settings > Min alt), within 15° of the Sun, no clock, no site or home since power-up, or a driver fault. The LCD and the page say which. |
| An axis does not move | Its driver may not answer on UART (`No UART` on Settings > Drivers): every move of that axis is refused for safety. Check the driver and its UART pin. AZ and ALT also need `UART_CONNECTION_TEST_TXRX 1`. |
| Build stops with `Unsupported gyro configuration` | Your `Configuration_local_<board>.hpp` still has `#define USE_GYRO_LEVEL 1` from v0.18 or earlier (the MPU-6050 level was removed in v0.19). Delete the line, or run the installer: it removes it ([Configuration](Configuration)). |
| A motor only shakes | The coil pairs are crossed: find them by continuity ([Hardware](Hardware#az-and-alt-the-bipolar-28byj-48-mod)). Settings > Drivers can still read OK in that case. |
| An axis turns the wrong way | Settings > Motors > Invert (stored), or `<AXIS>_INVERT_DIR` in the config. |
| Fault page | `RA/DEC/ALT DRIVER FAULT`: run Settings > Drivers to see the coil; check wiring and the supply. `Reset` means the driver lost its settings in a supply dip. |
| The board restarted (`REBOOTED - SET TIME`) | A supply dip. Check the power bank and the cable; set the clock again. |
| Supply shows `Auto --` | No valid supply-sense reading: no plug, or the plug is wrong ([Supply Sense](Supply-Sense)). |
| Slews are slow | 12 V caps slew speed at 70 %, 15 V at 87.5 %. Check Settings > Supply matches the real supply. |

### Measuring backlash

Backlash (Settings > Motors, the last row of each motor, in steps, 0 = off) is the gear slack the motor turns through
first, uncounted, whenever it reverses. To measure it: jog the axis one way, then step it back in small Adjust steps
while watching the live view (or a mark on the gear) and count the steps until the image starts to move; that count is
the backlash. For DEC, after a guide calibration, **Use as DEC backlash** on the Guide panel fills it in (up to about 20
DEC steps; a larger one shows as "over n steps": measure it by hand). The focuser has its own Backlash (half steps) on
the Adjust page's Focus tab.

### Motor noise (TMC2209)

RA, DEC, AZ and ALT run stealthChop at idle, tracking and guiding, and spreadCycle only when moving fast. If a motor
still hisses, set these as `#define`s in your local config: `TMC_PWM_FREQ` 3 (58 kHz) or 1 (35 kHz),
`RA_HOLD_PERCENT` / `DEC_HOLD_PERCENT` lower (20; the default is 30) if the hiss is at standstill, `TMC_TOFF` 4 or 5, or `TMC_TPWMTHRS`
raised (3000) to stay in stealthChop for faster moves. More hold means more torque and heat; less hold is quieter but a
softer stop. Settings > Motors > Mode (Stealth or Spread) and Hold change some of this without a rebuild.

## LCD

| Problem | Fix |
| --- | --- |
| Blank or garbled screen | Check the cable is on the **"Ender-3 EXP1"** header with the key matched. Raise `LCD_SPI_HALF_PERIOD_NS` (for example 1000) and rebuild. |
| Knob turns the wrong way | Flip `ENCODER_INVERT`. |
| Knob skips or doubles | `ENCODER_COUNTS_PER_DETENT` (default 4). |
| Turning does nothing | The mount moves: turning only works on Adjust while moving. A click is STOP. |

## Camera

| Problem | Fix |
| --- | --- |
| No live view | One viewer at a time: close the page on another phone. It pauses during a session (until its stack is done) and while the guider takes its own exposures. **Retry** restarts it. |
| Stars do not show | Auto exposure and auto gain off, about 1 s exposure, gain up. Check focus. |
| Session "Overexposed" | Shorter exposure or less gain. |
| "not enough memory on Iris" | A session, stack, plate solve or guide loop found too little free memory and did not start, or ran out part way (the RAW frame setup, the stack buffers, the star catalog load); frames already on the card stay and can be re-stacked later. Wait for a download or update to finish and try again; if it keeps coming, restart Iris and send the USB console's `log` (its `heap ...` lines) with an issue. |
| Moon session: "No Moon in the frame", "touches the edge" or "fills too much of the frame" | Nothing was written. Centre the Moon with Adjust (a cap-on camera gives the first), use a longer eyepiece or no Barlow for the last, and start again. [The Moon](Camera-and-Imaging#the-moon). |
| Moon session ends with "the Moon left the frame" | Ten frames in a row lacked the whole disc (drift, cloud or a tracking stop). The frames before them were stacked; centre again and start a new session. |
| Solve says "too few stars" | Longer exposure, a richer field (Milky Way), correct optics preset (pixel scale). Needs the star catalog on the card. |
| Solve says "set up the telescope and a preset first" | Iris has no pixel scale yet: set up the telescope and a preset in use in Settings > Optics ([Camera and Imaging](Camera-and-Imaging#telescope-and-optics)). |
| Solve takes long the first time | It searches the whole scale range once; after a good solve it stores the scale and is fast. **Use measured** fixes the camera lens focal length. |
| Guiding "lost" | Clouds, a star leaving the frame or too short an exposure. Calibrate again after turning the camera. |
| Autofocus "no minimum" | Widen the range; start nearer focus. "saturated": shorter exposure or less gain. |

## SD card

| Problem | Fix |
| --- | --- |
| Card not read | Cards over 32 GB come as exFAT: Settings > SD card > Format card (FAT32; erases it). |
| Folder check reports errors | The card's folders were repaired at mount; `OAC/boot-check.txt` has the details. Unstacked sessions can be re-stacked. |

## Updates

| Problem | Fix |
| --- | --- |
| Upload refused (signature) | Pick both `iris-firmware.bin` and its `.sig` from the same release. A locally built image is unsigned: flash it over USB. |
| Update refused, "mount busy" | Updates wait for the mount, autofocus and sessions to stop. |
| Check for update greyed out | Iris has no internet: join a hotspot with mobile data. |
