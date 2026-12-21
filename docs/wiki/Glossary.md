# Glossary

| Term | Meaning |
| --- | --- |
| **Afocal** | The camera looks through the eyepiece with its own lens, as an eye would. The opposite of prime focus. |
| **Alt / Altitude** | The angle of an object above the horizon: 0° on the horizon, 90° straight up. |
| **Alignment (star)** | Telling the mount where it really points by centring a known star and pressing SYNC. |
| **ALT axis** | The OAE's altitude adjuster: tilts the whole mount to set the polar axis elevation. |
| **Aperture** | The diameter of the telescope's main lens or mirror (76 mm on the stock kit). |
| **Arc-minute (′), arc-second (″)** | 1/60 and 1/3600 of a degree. |
| **Autofocus** | The focuser sweeps through a range while the camera measures how sharp a star is, then goes to the sharpest position. |
| **Auto exposure (session)** | Auto x2 / x4 in the session's Frame preset list: one probe frame at the start picks the exposure, which then stays the same for the whole session (so a master dark matches). |
| **Autoguiding** | Watching a star and correcting the tracking with tiny RA and DEC pulses, so long exposures stay sharp. On OAFE it runs by itself (Guide automatically): during sessions at the eyepiece, while tracking at the finder. |
| **AZ / Azimuth** | The compass direction of an object: 0° north, 90° east, 180° south, 270° west. On the OAE also the azimuth adjuster that turns the whole mount. |
| **Backlash** | Slack in the gears: after a reversal the motor turns a little before the axis moves. The firmware can take it up first. |
| **Barlow** | A lens before the eyepiece that multiplies the focal length (2x, 3x). A reducer (0.5x) does the opposite. |
| **Bayer (GRBG)** | The colour filter pattern on the sensor: each pixel sees one colour; debayering rebuilds the colour image. The binned session frames read GRBG (BAYERPAT in each FITS). |
| **Bias** | The sensor's offset signal at the shortest exposure. Each dark run takes 10 bias frames at 0.01 s and stores their median in the master; a light subtracts it before the dark. |
| **Binning (2x2)** | The sensor averages each 2x2 block of same-colour pixels into one, in hardware: a quarter of the pixels (1280 x 948), the same 0-255 range (the Link treats a binned pixel as that average), a quieter picture and smaller files. Sessions and dark runs are binned. |
| **Calibration (guiding)** | The guider nudges RA and DEC to learn which way and how far a star moves per pulse. One per camera position (eyepiece, finder). |
| **Centre on target** | The Link solves a frame, compares it with the GoTo target and moves the mount until the target is within 1′ (up to 3 rounds). By default it runs after every GoTo with the camera behind an eyepiece. |
| **Celestial pole** | The point in the sky the Earth's axis points at (near Polaris in the north). The mount's polar axis must point there. |
| **Dark frame** | An exposure with the cap on: only the sensor's own noise and hot pixels. A master dark is subtracted from light frames of the same exposure and gain. |
| **DEC / Declination** | The sky's latitude: +90° north celestial pole, 0° celestial equator, -90° south pole. |
| **Drive (OAFE Drive)** | The mount controller firmware on the 3D-printer board (Robin E3 and the other supported boards), and that controller itself: motion, limits, homing, settings and the LCD. Called the Robin firmware up to v0.16. |
| **Exit pupil** | Eyepiece focal length divided by the telescope's f-ratio: the width of the light beam leaving the eyepiece. Wider than the camera lens means light lost. |
| **Field of view (FOV)** | How much sky a picture covers, in degrees. |
| **Finder** | The small guide telescope on the main tube. With the camera on it (a finder optics preset) the Link guides and plate-solves through it; sessions and framing stay with the eyepiece. |
| **Frame (view)** | The Camera page's default view: short RAW exposures on the Link, each stretched so faint targets show. Live is the camera's video. |
| **Frame preset** | One exposure x gain pair of the list in Settings > Camera, used by the session picker and Create dark frames. |
| **FITS** | The standard image file format in astronomy (Siril, DeepSkyStacker, ASTAP read it). Keeps the raw data and a header. |
| **Focal length** | The distance at which the telescope brings stars to focus (700 mm on the stock kit). |
| **f-ratio** | Focal length divided by aperture (700/76 ≈ f/9.2). |
| **Gain** | Amplification of the sensor's signal. Higher shows fainter stars sooner but adds noise. |
| **GoTo** | The mount slews to a target by itself and then tracks it. |
| **HA / Hour angle** | Time since an object crossed the meridian; negative means it has not got there yet. |
| **Home** | The axes' reference position (on the OAE: counterweight down, DEC at the pole). |
| **ISP RAW** | RAW from the sensor's image processor, after its defect-pixel correction (hot pixels are fixed before the frame is saved). Still one colour per pixel (Bayer), 8-bit. |
| **JNow / J2000** | Coordinates of today's sky (JNow) or of the year 2000 catalogs (J2000). The mount uses JNow; the page converts catalog positions. |
| **Link (OAFE Link)** | The firmware of the ESP32-S3 CAM on the telescope, and that module itself: serves the phone page, links phone and Stellarium to the Drive, does the camera work. Called the bridge up to v0.16. |
| **Keep centred** | Holds the target still in the Frame view between sessions with small guide pulses, plus a plate solve every 5 minutes. |
| **k (dark scale)** | How much of the master dark one light frame contains, fitted for every frame (about 1 when the sensor is as warm as when the dark was taken). The stack subtracts k x the master. |
| **LST / Local sidereal time** | The right ascension that is on the meridian right now. |
| **LX200** | The Meade telescope command protocol (`:GR#`, `:MS#`, ...) the Drive speaks, extended with OAFE's `:X...` commands. Stellarium uses it. |
| **Master dark** | The stack of the dark frames of one exposure, gain, mode and temperature step; subtracted from lights made with the same keys (with the camera temperature sensor: the own step, else the nearest within 10 °C, else `notemp`). |
| **Magnitude** | Star brightness: smaller is brighter (Vega 0, the faintest naked-eye stars about 6). |
| **Meridian** | The north-south line through the point straight overhead. Objects are highest there. |
| **Min alt** | The minimum altitude: GoTos below it are refused. |
| **Night (folder)** | The card's folder for one observing night, named by the evening's local date and starting at 10:00 local solar time at the Drive's site (noon to noon UTC until a site is set on the Drive); `NODATE` without a clock. |
| **Nudge** | A 5″ move of RA or DEC from the Framing card, for fine composition. |
| **OAE** | OpenAstroExplorer, the mount by OpenAstroTech that OAFE drives. |
| **OAFE** | OpenAstroFirmware Extended: this project. |
| **OAT** | OpenAstroTracker-Firmware, OpenAstroTech's firmware that the Drive firmware forks. |
| **OpenNGC** | A free catalog of NGC, IC and Messier objects with common names (CC BY-SA 4.0); the Link builds its object catalog from it. |
| **Pointing model** | The small errors of one mount (index offsets, cone, non-perpendicularity, polar error) fitted from plate solves and removed from every GoTo; see [Pointing Model](Pointing-Model). |
| **Pixel scale** | How much sky one pixel covers, in arc-seconds per pixel (″/px). Plate solving and guiding need it. |
| **Plate solving** | Finding where the telescope really points by matching the stars in a picture against a star catalog. |
| **Polar alignment** | Pointing the mount's RA axis exactly at the celestial pole, so stars do not drift during tracking. |
| **Polar alt** | The elevation the polar axis must have above the horizon: equal to your latitude. |
| **Preset (optics)** | One eyepiece and Barlow combination you use, with its pixel scale and field. |
| **Prime focus** | The bare sensor at the telescope's focus, no eyepiece or camera lens. |
| **RA / Right ascension** | The sky's longitude, in hours:minutes:seconds (0 to 24 h). |
| **RAW** | The sensor's unprocessed values (here 8-bit Bayer), as opposed to a JPEG. |
| **RMS** | Root mean square: the typical size of the guiding error. Smaller is better. |
| **Settle time** | How long guiding waits after a move before it guides again (5 s by default). |
| **Slew** | A fast move of the mount (a GoTo or a hand move). |
| **Stack** | Many frames aligned on the stars and averaged into one cleaner picture. |
| **Stealth / Spread** | The TMC2209's quiet stealthChop and stronger spreadCycle modes. |
| **Stellarium** | A free planetarium program (desktop and mobile) that can drive the mount over LX200. |
| **STOP** | Halts every motor at once: on every phone page (the docked mount bar, while anything moves), on every LCD screen (any click), and from Stellarium. A phone or Stellarium STOP during a GoTo or hand move that began while tracking is followed by tracking again; the LCD's STOP, any STOP during a step move and a STOP during a move begun from idle leave tracking off. |
| **SYNC** | Telling the mount that it points at a known object now. It corrects the mount's position without moving it. |
| **TMC2209** | The stepper driver chip on the Robin E3; its current and mode are set over a UART wire. |
| **Tracking** | Turning RA slowly against the Earth's rotation so the stars stay in place. |
| **Tycho-2** | The star catalog (2.5 million stars, ESA Hipparcos) the plate-solving catalog is built from. CC BY-NC: never shipped with OAFE. |
| **Tycho ID** | A star's number in Tycho-2 (`TYC 4766-2450-1`), shown on Point's star chart from `stars.ids`. |
| **White balance** | The red, green and blue gains that make a grey sky grey in the colour JPEG. |
