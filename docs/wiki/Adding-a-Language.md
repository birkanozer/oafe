# Adding a language to the phone page

*This page mirrors [docs/adding-a-language.md](https://github.com/birkanozer/openastrocam/blob/dev/docs/adding-a-language.md) in the repository.*

The phone page (`app/`) keeps each language in one file, `app/lang/<code>.js`. English (`en.js`) is the reference:
every other file has exactly its keys, and a key a file lacks shows the English text. The page loads `en.js` and the
chosen language only. This guide is for the phone page. The LCD on OAC Motus (the mount controller) has its own language files, chosen when the
firmware is built. README, wiki and docs stay in English.

## Steps

1. **Pick the code.** Use the two-letter ISO 639-1 code (`it`, `pt`, `nl`). The page matches it against the start of
   the phone's `navigator.language` (`it-IT` picks `it`).
2. **Copy** `app/lang/en.js` to `app/lang/<code>.js`. Change the first comment line to the language's own name.
3. **Translate every value; never change a key.** Keep the file's syntax as it is:
   - Strings in double quotes only, no `'...'` or `` `...` ``. Escape an inner `"` as `\"`, or use typographic quotes
     (`“ ”`, `« »`, `„ “`).
   - Keep every placeholder `{0}`, `{1}`, ... with the same numbers. The order may change to suit the grammar.
   - Lists (`esDir`, `modes`, `opt_*`) keep their length and order.
   - The `errors` block is translated like the rest. Keep its keys, including the quoted ones such as
     `"mount busy"`.
4. **Register it.** Add one entry to `LANGS` in `app/text.js`, the code with the language's own name (the menu shows
   that name):
   `export const LANGS = { en: "English", tr: "Türkçe", ..., it: "Italiano" };`
   Optionally add the two texts of the load message ("Could not load the page from Iris.", "Reload") to the `T`
   table of the inline script near the end of `app/index.html` (it runs before the language files, so it carries its
   own copy; a language missing there gets English).
5. **Check it:** `.venv/Scripts/python.exe tools/check_app_text.py`. It must end with no `FAIL` line. It lists:
   missing keys, keys that are not in `en.js`, empty texts, sentences left in English, placeholder and list-length
   differences, and a file without a `LANGS` entry (or the other way round). `bash tools/gate.sh` runs the same check.
6. **Look at it on a phone width.** Serve the page from OAC Iris (the camera module) (build and flash `esp32s3cam`; the build embeds every
   file under `app/`), or from any local static server with the browser at 375 px. Pick the language in the menu at the
   top right. Check Status, Point, Adjust, Camera and every Settings tab, and look for buttons whose text no longer
   fits. Shorten those texts rather than changing the style.

## What not to translate

- **Units and symbols:** `mm`, `µm`, `mA`, `st/s`, `°`, `′`, `″`, `″/px`, `px`, `ms`, `s`, `%`, `V`, `MB`, `°C`.
- **Codes and names that are on the wire, on the card or on the board:** LX200 commands (`:XU#`, `:XCL`), file and folder
  names (`stars.bin`, `iris-firmware.bin`, `.sig`, `OAC/NIGHTS`, `OAC/CATALOG/stars.bin`,
  `firmware/iris/tools/make_catalog.py`), `FITS`, `JPEG`, `RAW`, `JNow`, `J2000`, `UTC`, `LST`, `RMS`,
  `OV5640`, `TMC2209`, `Tycho-2`, `CDS`, `GitHub`, `ESP32`, `Robin E3`, `WiFi`.
- **Axis and coordinate names as the LCD shows them:** `RA`, `DEC`, `AZ`, `ALT`, `N`/`S`/`E`/`W` in a typed site
  (`esDir`, the compass words, *is* translated).
- **Product and project names:** `OAC`, `OpenAstroCam`, `Iris`, `Motus`, `OpenAstroTech`, `OpenAstroExplorer (OAE)`,
  `OpenAstroTracker-Firmware`, `GPL-3.0-or-later`, and the example telescope `76/700`.
- **Common terms of the trade:** `GoTo`, `Barlow`, `Plössl`, `FITS`. The big buttons (`stop`, `go`, `sync`) are
  translated where the language has a short word (TR `DUR`, `GİT`, `EŞİTLE`); keep them in capitals.
- **Star names** come from `app/catalog.js` (English, plus Turkish), not from these files. Planet names (`b_*`) are
  translated here.

## Notes

- Keep button texts short: the page is laid out for a 375 px wide phone. German and French run long.
- Use the astronomy terms your language's amateur community uses (for example, polar alignment is FR "mise en station",
  DE "Polausrichtung", ES "alineación polar"). Use one term for one thing across the file.
- The `row_*` and `opt_*` keys name the rows of the firmware settings table on the Settings page. English comes from the
  firmware; every other language uses these keys. The `help_*` keys are the texts behind the small `?` buttons.
- The imaging calculator, explainer and location hop on the GitHub Pages site have their own small files,
  `pages/lang/<code>.js` (registered in `LANGS` in `pages/text.js`): the same steps, the same rules, checked by the same
  script.
- Right-to-left scripts (Arabic, Hebrew) are not supported yet: the layout is left-to-right only.
- The page sets `<html lang>` to the code, and numbers are formatted with it (`toLocaleString`). Nothing else is
  needed.

## The Motus LCD

The LCD has its own texts, one file per language in `firmware/motus/src/core/ui/lang/<code>.hpp` (en, tr, fr, de, es
today). A build links up to five of them, `OAC_LCD_LANG1` .. `OAC_LCD_LANG5` in the board's config file (official
images carry all five; the [Installer](Installer) asks for the first two; `none` as the second = one language, no
Language row), and the LCD's Language row picks one at runtime. A sixth language also needs `kMaxLcdLangs`
(`core/ui/UiText.hpp`) and the `kTables` list in `adapters/LcdUi.cpp` raised, and a measure of the flash it takes
(about 2.8 KB a language on the Robin E3). To add one:

1. Copy `lang/en.hpp` to `lang/<code>.hpp`; rename its table (`kEnText` -> `k<Code>Text`, `en` -> `<code>`) and
   translate every text. Keep one line per `TextId`, in order: the build fails otherwise.
2. Add the language to `enum class Lang` in `core/ui/UiText.hpp` and include the file in
   `firmware/motus/src/adapters/LcdUi.cpp` beside the others. Add it to the length checks in
   `unit_tests/test_core/ui/test_ui_text.cpp` and to `LANGS` in `tools/installer.py`.
3. Keep every text within its column budget (the 128 px screen fits 21 characters of the 6x10 font; the test checks
   each text against the English and Turkish lengths). Use Latin-1 letters only (é, ü, ñ work; letters outside
   Latin-1 need a plain form, as Turkish does today).
4. Run `pio test -e native` in `firmware/motus/`, build, and render the screens with `tools/lcd_render/render.sh` to
   look at them.
