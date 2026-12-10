"""Tests for tools/installer.py: config writer, answer validation, flash-safety helpers, secret masking.

Run: .venv/Scripts/python.exe -m unittest discover -s tools/tests   (pytest collects them too)
"""
import contextlib
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import installer as I  # noqa: E402


class RequirementsFile(unittest.TestCase):
    def test_pins_match_installer_and_every_line_has_hashes(self):
        text = (I.ROOT / "tools" / "requirements.txt").read_text(encoding="utf-8")
        self.assertIn(f"\nplatformio=={I.PIO_VERSION} \\\n", text)
        self.assertIn(f"\ncryptography=={I.CRYPTO_VERSION} \\\n", text)
        entries = [b for b in text.split("\n\n") if "==" in b]
        self.assertTrue(entries and all("--hash=sha256:" in b for b in entries))


def good_answers(env="robin_e3"):
    return I.defaults_for(env, "esp32s3cam", robin_text=I.robin_paths(env)[0].read_text(encoding="utf-8"),
                          bridge_local_text="")


class DefineEditing(unittest.TestCase):
    TEXT = "\n".join([
        "#define BOARD BOARD_X",
        "#define OAE                     // keep",
        "#define RA_INVERT_DIR  0",
        "#define RA_MOTOR_CURRENT_RATING      1000  // mA, peak",
        "// #define RA_HOLD_PERCENT            50    // % of run current",
        "// #define RA_STEPPER_SPR          (200 * 9)            // steps",
        '#define OAFE_AP_SSID "a//b"  // name',
        "",
    ])

    def test_parse(self):
        d = I.parse_defines(self.TEXT)
        self.assertEqual(d["OAE"], ("", True))
        self.assertEqual(d["RA_MOTOR_CURRENT_RATING"], ("1000", True))
        self.assertEqual(d["RA_HOLD_PERCENT"], ("50", False))
        self.assertEqual(d["RA_STEPPER_SPR"], ("(200 * 9)", False))
        self.assertEqual(d["OAFE_AP_SSID"], ('"a//b"', True))

    def test_replace_active_keeps_columns_and_comment(self):
        t = I.set_define(self.TEXT, "RA_MOTOR_CURRENT_RATING", "800")
        self.assertIn("#define RA_MOTOR_CURRENT_RATING      800   // mA, peak", t)
        t = I.set_define(self.TEXT, "RA_INVERT_DIR", "1")
        self.assertIn("#define RA_INVERT_DIR  1\n", t)

    def test_uncomment(self):
        t = I.set_define(self.TEXT, "RA_STEPPER_SPR", "(400 * 9)")
        self.assertIn("#define RA_STEPPER_SPR          (400 * 9)            // steps", t)
        self.assertNotIn("// #define RA_STEPPER_SPR", t)

    def test_absent_goes_to_installer_block_once(self):
        t = I.set_define(self.TEXT, "OAFE_LCD_LANG1", "en")
        t = I.set_define(t, "OAFE_LCD_LANG2", "tr")
        self.assertEqual(t.count(I.INSTALLER_BLOCK), 1)
        self.assertTrue(t.rstrip().endswith("#define OAFE_LCD_LANG1 en\n#define OAFE_LCD_LANG2 tr"))
        self.assertEqual(I.parse_defines(t)["OAFE_LCD_LANG2"], ("tr", True))

    def test_replace_present_lang_line_in_place(self):
        t = I.set_define(self.TEXT + "#define OAFE_LCD_LANG1 en\n", "OAFE_LCD_LANG1", "de")
        self.assertIn("#define OAFE_LCD_LANG1 de", t)
        self.assertNotIn(I.INSTALLER_BLOCK, t)

    def test_string_value_with_slashes(self):
        t = I.set_define(self.TEXT, "OAFE_AP_SSID", I.c_string("x"))
        self.assertIn('#define OAFE_AP_SSID "x"', t)
        self.assertIn("// name", t)

    def test_string_values_read_back_exactly(self):
        for pw in ('a"//b', 'x\\"//y', "a//b", 'q"', "back\\", "p\\ss word", '"//"'):
            line = f"#define OAFE_HOME_WIFI_PASS {I.c_string(pw)}  // note"
            value = I.parse_defines(line)["OAFE_HOME_WIFI_PASS"][0]
            self.assertEqual(I.c_unstring(value), pw, line)
            t = I.set_define(line, "OAFE_HOME_WIFI_PASS", I.c_string("new12345"))
            self.assertIn("// note", t)
            self.assertEqual(I.c_unstring(I.parse_defines(t)["OAFE_HOME_WIFI_PASS"][0]), "new12345")

    def test_comment_out(self):
        t = I.set_define(self.TEXT, "RA_INVERT_DIR", None)
        self.assertEqual(I.parse_defines(t)["RA_INVERT_DIR"], ("0", False))


class Values(unittest.TestCase):
    def test_c_string(self):
        self.assertEqual(I.c_string('a"b\\c'), '"a\\"b\\\\c"')
        self.assertEqual(I.c_unstring(I.c_string('a"b\\c')), 'a"b\\c')
        with self.assertRaises(ValueError):
            I.c_string("tab\there")
        with self.assertRaises(ValueError):
            I.c_string("ş")

    def test_num_value(self):
        self.assertEqual(I.num_value("(200 * 9)"), 1800)
        self.assertAlmostEqual(I.num_value("(200 * 50 * 4.5f)"), 45000)
        self.assertAlmostEqual(I.num_value("704.97f"), 704.97)
        for bad in ("__import__('os')", "1/0", "abc", "", "2**10", "(1\n+2)"):
            with self.assertRaises(ValueError):
                I.num_value(bad)

    def test_gear_expressions_as_c_computes_them(self):
        for good in ("(200 * 9)", "(200 * 50 * 4.5f)", "704.97f", "(400 / 2)", "(400.0f / 3)", "2048"):
            self.assertEqual(I._expr(good), good)
        with self.assertRaisesRegex(ValueError, "C computes"):
            I._expr("(400 / 3)")  # 133 in C, 133.33 meant
        with self.assertRaisesRegex(ValueError, "above 0.*C computes"):
            I._expr("1/3")  # 0 in C: a stopped axis
        with self.assertRaises(ValueError):
            I._expr("(1\r\n+2)")


class Validation(unittest.TestCase):
    def test_example_defaults_are_valid_for_every_board(self):
        for env in I.CONTROLLERS:
            a, errors = I.validate(good_answers(env))
            self.assertEqual(errors, [], env)
            self.assertEqual(a["lcd_langs"], ["en", "tr"])

    def test_rules(self):
        cases = {
            "lcd_langs": (dict(lcd_langs="en,tr,de"), "one or two"),
            "ap_pass": (dict(ap_pass="short"), "8..63"),
            "ap_ssid": (dict(ap_ssid="x" * 33), "1..32"),
            "home_pass": (dict(home_ssid="", home_pass="secret123"), "without home_ssid"),
            "lat": (dict(lat="91"), "-90..90"),
            "ra_current_ma": (dict(ra_current_ma="5000"), "100..2500"),
            "dec_stepper_spr": (dict(dec_stepper_spr="0"), "above 0"),
        }
        for key, (change, msg) in cases.items():
            a = dict(good_answers(), **change)
            _, errors = I.validate(a)
            self.assertTrue(any(e.startswith(key.strip()) and msg in e for e in errors), (key, errors))

    def test_parsing(self):
        a, errors = I.validate(dict(good_answers(), lcd_langs="DE fr", lat="-33,9", az="no", home_ssid="Home",
                                    home_pass=""))
        self.assertEqual(errors, [])
        self.assertEqual(a["lcd_langs"], ["de", "fr"])
        self.assertEqual(a["lat"], -33.9)
        self.assertFalse(a["az"])

    def test_unknown_and_missing(self):
        a = good_answers()
        del a["lcd"]
        a["colour"] = "red"
        _, errors = I.validate(a)
        self.assertIn("lcd: missing", errors)
        self.assertIn("colour: unknown answer", errors)

    def test_missing_lines_take_the_firmware_defaults(self):
        d = I.defaults_for("robin_e3", "esp32s3cam", robin_text="#define BOARD BOARD_STM32_MKS_ROBIN_E3\n",
                           bridge_local_text="")
        self.assertFalse(d["lcd"])  # Configuration_adv.hpp: USE_LCD_UI 0
        self.assertFalse(d["focus_on_bridge"])  # FOCUS_ON_BRIDGE 0


class RobinFile(unittest.TestCase):
    def test_defaults_change_only_the_language_lines(self):
        for env in I.CONTROLLERS:
            ex = I.robin_paths(env)[0].read_text(encoding="utf-8")
            a, _ = I.validate(good_answers(env))
            text, changes = I.apply_values(ex, I.robin_values(a, ex))
            # Only the language lines (none at all once the examples carry them, feature/robin-size).
            self.assertLessEqual({c[0] for c in changes}, {"OAFE_LCD_LANG1", "OAFE_LCD_LANG2"}, env)

    def test_choices(self):
        ex = I.robin_paths("robin_e3")[0].read_text(encoding="utf-8")
        a, errors = I.validate(dict(good_answers(), az=False, lcd=False, ra_invert=True,
                                    ra_stepper_spr="(400 * 9)", lat=-30))
        self.assertEqual(errors, [])
        d = I.parse_defines(I.apply_values(ex, I.robin_values(a, ex))[0])
        self.assertEqual(d["AZ_STEPPER_TYPE"], ("STEPPER_TYPE_NONE", True))
        self.assertEqual(d["AZ_DRIVER_TYPE"], ("DRIVER_TYPE_NONE", True))
        self.assertEqual(d["USE_LCD_UI"], ("0", True))
        self.assertEqual(d["SUPPLY_SENSE"], ("0", True))  # needs the LCD UI
        self.assertEqual(d["RA_INVERT_DIR"], ("1", True))
        self.assertEqual(d["RA_STEPPER_SPR"], ("(400 * 9)", True))
        self.assertEqual(d["NORTHERN_HEMISPHERE"], ("0", True))
        self.assertNotIn("OAFE_LCD_LANG1", I.robin_values(a, ex))  # no LCD: the language lines are left alone

    def test_one_language_and_rerun_is_stable(self):
        ex = I.robin_paths("robin_e3")[0].read_text(encoding="utf-8")
        a, _ = I.validate(dict(good_answers(), lcd_langs=["fr"]))
        once, _ = I.apply_values(ex, I.robin_values(a, ex))
        d = I.parse_defines(once)
        self.assertEqual((d["OAFE_LCD_LANG1"][0], d["OAFE_LCD_LANG2"][0]), ("fr", "none"))
        twice, changes = I.apply_values(once, I.robin_values(a, ex))
        self.assertEqual((twice, changes), (once, []))

    def test_az_back_on_restores_the_example_driver(self):
        ex = I.robin_paths("robin_e3")[0].read_text(encoding="utf-8")
        off, _ = I.apply_values(ex, I.robin_values(I.validate(dict(good_answers(), az=False))[0], ex))
        on, _ = I.apply_values(off, I.robin_values(I.validate(good_answers())[0], ex))
        self.assertEqual(I.parse_defines(on)["AZ_DRIVER_TYPE"][0], "DRIVER_TYPE_TMC2209_UART")


class RobinOverrideFile(unittest.TestCase):
    """The local file includes the committed example and holds only the differences (later example fixes reach it)."""

    @staticmethod
    def ex(env="robin_e3"):
        return I.robin_paths(env)[0].read_text(encoding="utf-8")

    @staticmethod
    def eff(text, env="robin_e3"):
        return I.robin_effective(env, RobinOverrideFile.ex(env), text, read=False)

    def test_defaults_give_no_block(self):
        for env in I.CONTROLLERS:
            ex = self.ex(env)
            a, _ = I.validate(good_answers(env))
            text, changes = I.robin_override_text(env, ex, I.robin_values(a, ex))
            self.assertEqual(changes, [], env)
            self.assertNotIn(I.INSTALLER_BLOCK, text)
            self.assertTrue(I.is_override_file(text, env))
            self.assertNotIn("#define", text.split(I.robin_include(env))[1])

    def test_only_differences_with_undef_and_rerun_is_stable(self):
        ex = self.ex()
        a, _ = I.validate(dict(good_answers(), az=False, ra_invert=True, ra_stepper_spr="(400 * 9)"))
        values = I.robin_values(a, ex)
        text, changes = I.robin_override_text("robin_e3", ex, values)
        self.assertIn("#undef RA_INVERT_DIR\n#define RA_INVERT_DIR 1", text)
        self.assertNotIn("DEC_INVERT_DIR", text)
        d = self.eff(text)
        self.assertEqual(d["AZ_STEPPER_TYPE"], ("STEPPER_TYPE_NONE", True))
        self.assertEqual(d["AZ_DRIVER_TYPE"], ("DRIVER_TYPE_NONE", True))
        self.assertEqual(d["RA_STEPPER_SPR"], ("(400 * 9)", True))
        self.assertEqual(d["DEC_INVERT_DIR"], ("0", True))  # from the example
        self.assertEqual({c[0] for c in changes}, {"AZ_STEPPER_TYPE", "AZ_DRIVER_TYPE", "RA_INVERT_DIR", "RA_STEPPER_SPR"})
        self.assertEqual(I.robin_override_text("robin_e3", ex, values, text), (text, []))

    def test_own_lines_kept_block_rebuilt(self):
        ex = self.ex()
        a, _ = I.validate(dict(good_answers(), ra_invert=True))
        text, _ = I.robin_override_text("robin_e3", ex, I.robin_values(a, ex))
        inc = I.robin_include("robin_e3")
        mine = text.replace(inc, inc + "\n#undef RA_HOLD_PERCENT\n#define RA_HOLD_PERCENT 40")
        back, changes = I.robin_override_text("robin_e3", ex, I.robin_values(I.validate(good_answers())[0], ex), mine)
        self.assertIn("#define RA_HOLD_PERCENT 40", back)
        self.assertNotIn(I.INSTALLER_BLOCK, back)
        self.assertEqual(changes, [("RA_INVERT_DIR", "1", "0")])

    def test_full_copy_converted_keeps_own_edits(self):
        ex = self.ex()
        old = I.set_define(I.set_define(ex, "RA_HOLD_PERCENT", "40"), "ENCODER_INVERT", "0")
        old = I.set_define(old, "OAE", None)  # commented out in the copy
        a, _ = I.validate(I.defaults_for("robin_e3", "esp32s3cam", robin_text=old, bridge_local_text=""))
        text, changes = I.robin_override_text("robin_e3", ex, I.robin_values(a, ex), old)
        self.assertEqual(changes, [])
        self.assertTrue(I.is_override_file(text, "robin_e3"))
        d = self.eff(text)
        self.assertEqual(d["RA_HOLD_PERCENT"], ("40", True))
        self.assertEqual(d["ENCODER_INVERT"], ("0", True))
        self.assertNotIn("OAE", d)
        self.assertLess(len(text), len(ex) // 3)


class BridgeFile(unittest.TestCase):
    DEFAULTS = I.BRIDGE_DEFAULTS.read_text(encoding="utf-8")

    def test_defaults_write_nothing(self):
        a, _ = I.validate(good_answers())
        self.assertEqual(I.bridge_text(a, self.DEFAULTS, "")[1], [])

    def test_only_differences_and_escaping(self):
        a, _ = I.validate(dict(good_answers(), ap_ssid='My "Scope"', ap_pass="p\\ss word", home_ssid="Home",
                               home_pass="secret123"))
        text, changes = I.bridge_text(a, self.DEFAULTS, "")
        d = I.parse_defines(text)
        self.assertEqual(d["OAFE_AP_SSID"][0], '"My \\"Scope\\""')
        self.assertEqual(I.c_unstring(d["OAFE_AP_PASS_DEFAULT"][0]), "p\\ss word")
        self.assertEqual(I.c_unstring(d["OAFE_HOME_WIFI_PASS"][0]), "secret123")
        self.assertNotIn("OAFE_FOCUS_ON_BRIDGE", d)
        self.assertTrue(text.startswith("#pragma once"))

    def test_existing_lines_kept(self):
        local = '#pragma once\n#define OAFE_ROBIN_RX_PIN 5\n#define OAFE_AP_SSID "Old"\n'
        a, _ = I.validate(good_answers())
        text, changes = I.bridge_text(a, self.DEFAULTS, local)
        self.assertIn("#define OAFE_ROBIN_RX_PIN 5", text)
        self.assertEqual(I.parse_defines(text)["OAFE_AP_SSID"][0], '"OAFE-Link"')
        self.assertEqual(changes, [("OAFE_AP_SSID", '"Old"', '"OAFE-Link"')])

    def test_defaults_read_back_from_local_file(self):
        local = '#define OAFE_AP_SSID "Scope 2"\n#define OAFE_HOME_WIFI_SSID "Home"\n'
        d = I.defaults_for("robin_e3", "esp32s3cam", bridge_local_text=local)
        self.assertEqual((d["ap_ssid"], d["home_ssid"]), ("Scope 2", "Home"))


class FlashSafety(unittest.TestCase):
    def test_target_voltage(self):
        self.assertEqual(I.parse_target_voltage("Info : STLINK V2J37S7 (API v2) VID:PID 0483:3748\n"
                                                "Info : Target voltage: 3.245614\nError: init mode failed"), 3.245614)
        self.assertEqual(I.parse_target_voltage("Info : Target voltage: 2.03\n"), 2.03)
        self.assertIsNone(I.parse_target_voltage("Error: open failed\n"))

    def test_low_voltage_refused(self):
        self.assertLess(I.parse_target_voltage("Target voltage: 2.03"), I.MIN_TARGET_VOLTS)

    def test_flash_offsets_from_platformio_ini(self):
        self.assertEqual(I.flash_offset("robin_e3"), 0x08004000)  # the app alone, behind the OAFE loader
        self.assertEqual(I.install_offset("robin_e3"), 0x08000000)  # the installer writes loader + app
        self.assertEqual(I.install_offset("skr_mini_e3_v2"), 0x08007000)
        self.assertEqual(I.flash_offset("skr_mini_e3_v2"), 0x08007000)
        self.assertEqual(I.flash_offset("skr_mini_e3_v1_2"), 0x08007000)  # via extends
        self.assertEqual(I.flash_offset("robin_nano_v3"), 0x0800C000)

    def test_unattended_never_sudo(self):
        self.assertFalse(I.Asker(False).sudo_ok("Install udev rules with sudo?", True))
        self.assertTrue(I.Asker(False).yes("Write these files?", True))

    def test_no_terminal_and_no_flags_refuses(self):
        saved = I.OUT
        buf = io.StringIO()
        try:
            with mock.patch.object(sys.stdin, "isatty", lambda: False), contextlib.redirect_stdout(buf), \
                    mock.patch.object(I, "tools_step", side_effect=AssertionError("must not get this far")):
                self.assertEqual(I.main(["--target", "esp32", "--dry-run"]), 1)
        finally:
            I.OUT = saved
        self.assertIn("--defaults or --config", buf.getvalue())

    def test_never_writes_backup_or_outside(self):
        with self.assertRaises(I.InstallError):
            I.safe_write(I.ROOT / "backup" / "robin_e3_factory_full.bin", "x")
        with self.assertRaises(I.InstallError):
            I.safe_write(Path(tempfile.gettempdir()) / "oafe-x.txt", "x")


class Secrets(unittest.TestCase):
    def test_masked_in_log_and_output(self):
        with tempfile.TemporaryDirectory() as tmp:
            log = Path(tmp) / "install.log"
            out = I.Out(log_path=log)
            out.secret("hunter2pass")
            buf = io.StringIO()
            with contextlib.redirect_stdout(buf):
                out.say("password is hunter2pass")
            out.log.close()
            self.assertNotIn("hunter2pass", buf.getvalue())
            self.assertNotIn("hunter2pass", log.read_text(encoding="utf-8"))

    def test_answers_file_has_no_passwords(self):
        a, _ = I.validate(dict(good_answers(), ap_pass="topsecret1", home_ssid="Home", home_pass="topsecret2"))
        text = json.dumps(I.public_answers(a))
        self.assertNotIn("topsecret", text)

    def test_dry_run_summary_hides_passwords(self):
        a, _ = I.validate(dict(good_answers(), ap_pass="topsecret1", home_ssid="Home", home_pass="topsecret2"))
        saved = I.OUT
        I.OUT = I.Out(dry_run=True)
        for k in I.SECRET_KEYS:
            I.OUT.secret(a[k])
        buf = io.StringIO()
        try:
            with contextlib.redirect_stdout(buf):
                I.write_configs(a, ["esp32"], I.Asker(False))
        finally:
            I.OUT = saved
        self.assertIn("OAFE_HOME_WIFI_PASS", buf.getvalue())
        self.assertNotIn("topsecret", buf.getvalue())

    def test_escaped_forms_masked(self):
        out = I.Out()
        pw = 'pa"ss' + chr(92) + "word"
        out.secret(pw)
        for form in (pw, I.c_string(pw), I.c_string(pw)[1:-1], json.dumps(pw)):
            self.assertEqual(out.mask(form), "***", form)

    def test_summary_never_shows_password_values(self):
        self.assertEqual(I.change_line("OAFE_HOME_WIFI_PASS", None, '"topsecret2"'), "    OAFE_HOME_WIFI_PASS: (set)")
        self.assertEqual(I.change_line("OAFE_AP_PASS_DEFAULT", '"old12345"', '"new12345"'),
                         "    OAFE_AP_PASS_DEFAULT: (changed)")
        self.assertIn("-> 1", I.change_line("RA_INVERT_DIR", "0", "1"))

    def test_old_and_new_passwords_absent_from_output_and_log(self):
        """An existing local file's password and the new ones, in the printed summary and install.log."""
        I.CACHE_DIR.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=I.CACHE_DIR) as tmp:
            local = Path(tmp) / "Configuration_bridge_local.hpp"
            local.write_text("\n".join(['#define OAFE_AP_PASS_DEFAULT "oldsecret9"',
                                        '#define OAFE_HOME_WIFI_PASS "oldsecret8"',
                                        '#define OAFE_HOME_WIFI_SSID "Home"', ""]), encoding="utf-8")
            log = Path(tmp) / "install.log"
            saved_out, saved_local = I.OUT, I.BRIDGE_LOCAL
            I.OUT, I.BRIDGE_LOCAL = I.Out(log_path=log), local
            I.OUT.dry_run = True  # print the writes, keep the log
            a, _ = I.validate(dict(good_answers(), ap_pass="newsecret1", home_ssid="Home", home_pass="newsecret2"))
            buf = io.StringIO()
            try:
                with contextlib.redirect_stdout(buf):
                    I.write_configs(a, ["esp32"], I.Asker(False))  # the new passwords are not registered: by name only
            finally:
                I.OUT.log.close()
                I.OUT, I.BRIDGE_LOCAL = saved_out, saved_local
            printed, logged = buf.getvalue(), log.read_text(encoding="utf-8")
            self.assertIn("OAFE_HOME_WIFI_PASS: (changed)", printed)
            for secret in ("oldsecret9", "oldsecret8", "newsecret1", "newsecret2"):
                self.assertNotIn(secret, printed)
                self.assertNotIn(secret, logged)


class FocusParity(unittest.TestCase):
    def test_robin_only_run_moves_the_bridge_focus_line_too(self):
        I.CACHE_DIR.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=I.CACHE_DIR) as tmp:
            saved = I.OUT, I.BRIDGE_LOCAL
            I.OUT, I.BRIDGE_LOCAL = I.Out(dry_run=True), Path(tmp) / "Configuration_bridge_local.hpp"
            buf = io.StringIO()
            try:
                a, _ = I.validate(dict(good_answers(), focus_on_bridge=False))
                with contextlib.redirect_stdout(buf):
                    I.write_configs(a, ["robin"], I.Asker(False))
                    same, _ = I.validate(good_answers())  # the example's FOCUS_ON_BRIDGE 1 = the bridge default
                    quiet = io.StringIO()
                with contextlib.redirect_stdout(quiet):
                    I.write_configs(same, ["robin"], I.Asker(False))
            finally:
                I.OUT, I.BRIDGE_LOCAL = saved
        self.assertIn("Configuration_bridge_local.hpp", buf.getvalue())
        self.assertIn("OAFE_FOCUS_ON_BRIDGE: 1 -> 0", buf.getvalue())
        self.assertIn("rebuild and flash the ESP32", buf.getvalue())
        self.assertNotIn("OAFE_FOCUS_ON_BRIDGE", quiet.getvalue())


class FakeRun:
    """Stands in for installer.run: records commands, answers OpenOCD's probe with canned output."""

    def __init__(self, probe_out, probe_code=0):
        self.cmds, self.probe_out, self.probe_code = [], probe_out, probe_code

    def __call__(self, cmd, **kw):
        self.cmds.append([str(c) for c in cmd])
        if any(c == "init; shutdown" for c in self.cmds[-1]):
            return self.probe_code, self.probe_out
        return 0, "** Verified OK **"


class RobinFlashGuard(unittest.TestCase):
    def flash(self, fake):
        saved_run, saved_out = I.run, I.OUT
        I.run, I.OUT = fake, I.Out()
        try:
            with contextlib.redirect_stdout(io.StringIO()):
                I.flash_robin("robin_e3", Path("firmware.bin"), I.Asker(False))
        finally:
            I.run, I.OUT = saved_run, saved_out

    def writes(self, fake):
        return [c for c in fake.cmds if "upload" in c or any(x.startswith("program ") for x in c)]

    def test_back_powered_board_is_refused(self):
        fake = FakeRun("Info : Target voltage: 2.03\n")
        with self.assertRaisesRegex(I.InstallError, "12/24 V supply"):
            self.flash(fake)
        self.assertEqual(self.writes(fake), [])

    def test_no_voltage_line_is_refused(self):
        fake = FakeRun("Error: open failed\n", probe_code=1)
        with self.assertRaisesRegex(I.InstallError, "no ST-Link"):
            self.flash(fake)
        self.assertEqual(self.writes(fake), [])

    def test_supply_on_but_chip_silent_is_refused(self):
        fake = FakeRun("Info : Target voltage: 3.24\nError: init mode failed\n", probe_code=1)
        with self.assertRaisesRegex(I.InstallError, "SWD wiring"):
            self.flash(fake)
        self.assertEqual(self.writes(fake), [])

    def test_powered_board_is_flashed_after_the_probe(self):
        fake = FakeRun("Info : Target voltage: 3.24\n")
        self.flash(fake)
        self.assertEqual(len(self.writes(fake)), 1)
        self.assertIn("init; shutdown", fake.cmds[0])  # the probe comes first
        # the Robin E3 gets loader + app in one image at 0x08000000, OpenOCD directly (pio's upload writes the app alone)
        self.assertIn("program {firmware.bin} 0x08000000 verify reset; shutdown", fake.cmds[1])


class SwdOffBoard(unittest.TestCase):
    """SKR Mini E3 V2 turns SWD off once OAFE runs: probe and flash connect under reset, OpenOCD directly."""

    class StlinkAsker(I.Asker):
        def __init__(self):
            super().__init__(False)

        def choose(self, prompt, options, default):
            return "stlink"

    def flash(self, fake, env):
        saved_run, saved_out = I.run, I.OUT
        I.run, I.OUT = fake, I.Out()
        try:
            with contextlib.redirect_stdout(io.StringIO()):
                I.flash_robin(env, Path("firmware.bin"), self.StlinkAsker())
        finally:
            I.run, I.OUT = saved_run, saved_out

    def test_connect_under_reset_and_program_directly(self):
        fake = FakeRun("Info : Target voltage: 3.24\n")
        self.flash(fake, "skr_mini_e3_v2")
        self.assertEqual(len(fake.cmds), 2)
        for cmd in fake.cmds:
            self.assertIn("reset_config srst_only srst_nogate connect_assert_srst", cmd)
        self.assertTrue(any(c.startswith("program {firmware.bin} 0x08007000 verify") for c in fake.cmds[1]))

    def test_silent_chip_names_nrst(self):
        fake = FakeRun("Info : Target voltage: 3.24\nError: init mode failed\n", probe_code=1)
        with self.assertRaisesRegex(I.InstallError, "NRST"):
            self.flash(fake, "skr_mini_e3_v2")

    def test_v1_2_does_not_inherit_it(self):
        self.assertFalse(I.CONTROLLERS["skr_mini_e3_v1_2"].get("swd_off"))
        self.assertNotIn("reset_config srst_only srst_nogate connect_assert_srst", [str(c) for c in I.openocd_cmd("robin_e3")])


class Interactive(unittest.TestCase):
    def test_questions_with_enter_a_bad_answer_and_a_board_change(self):
        """Enter keeps defaults, a bad answer is asked again, a board change reloads that board's defaults."""
        asked = []
        script = {"Controller board": ["2"], "RA motor current": ["99999", "800"],
                  "LCD languages": ["de"], "Own WiFi name": ["Scope 1"]}

        def fake_input(prompt):
            asked.append(prompt)
            for key, answers in script.items():
                if key in prompt and answers:
                    return answers.pop(0)
            return ""

        import builtins
        saved = (builtins.input, I.getpass.getpass, I.OUT)
        builtins.input, I.getpass.getpass, I.OUT = fake_input, lambda prompt: "", I.Out()
        try:
            with contextlib.redirect_stdout(io.StringIO()):
                raw = I.ask_answers(I.Asker(True), good_answers(), ["robin", "esp32"])
        finally:
            builtins.input, I.getpass.getpass, I.OUT = saved
        a, errors = I.validate(raw)
        self.assertEqual(errors, [])
        self.assertEqual(a["controller"], "skr_mini_e3_v2")
        self.assertEqual(a["ra_current_ma"], 800)
        self.assertEqual(sum("RA motor current" in p for p in asked), 2)
        self.assertEqual(a["lcd_langs"], ["de"])
        self.assertEqual(a["ap_ssid"], "Scope 1")
        self.assertEqual(a["ap_pass"], "oafe12345")  # Enter at the password keeps it
        self.assertTrue(a["az"])


class OsWarnings(unittest.TestCase):
    def test_macos_not_tested_and_wsl_refers_to_native_linux(self):
        self.assertIn("macOS: not tested", I.os_warnings("Darwin", "24.1.0")[0])
        self.assertIn("native Linux", I.os_warnings("Linux", "6.6.87.2-microsoft-standard-WSL2")[0])
        self.assertEqual(I.os_warnings("Linux", "6.8.0-48-generic"), [])
        self.assertEqual(I.os_warnings("Windows", "11"), [])


if __name__ == "__main__":
    unittest.main()


class Retired(unittest.TestCase):
    """v0.19 removed the MPU-6050 level: an older answers file or local config still holding it keeps working."""

    def test_old_answers_file_with_mpu6050(self):
        a, errors = I.validate(dict(good_answers(), mpu6050=True))
        self.assertEqual(errors, [])
        self.assertNotIn("mpu6050", a)

    def test_use_gyro_level_dropped_from_a_local_file(self):
        old = "\n".join(["#define BOARD BOARD_X", "#undef USE_GYRO_LEVEL", "#define USE_GYRO_LEVEL    1  // sensor",
                         "#define RA_INVERT_DIR 0", ""])
        text, gone = I.drop_retired(old)
        self.assertNotIn("USE_GYRO_LEVEL", text)
        self.assertIn("#define RA_INVERT_DIR 0", text)
        self.assertEqual(gone, [("USE_GYRO_LEVEL", "1", "(removed: retired in v0.19)")])
        self.assertEqual(I.drop_retired("#define RA_INVERT_DIR 0\n"), ("#define RA_INVERT_DIR 0\n", []))
        self.assertEqual(I.drop_retired(None), (None, []))

    def test_migrated_full_copy_keeps_no_use_gyro_level(self):
        ex = I.robin_paths("robin_e3")[0].read_text(encoding="utf-8")
        old = ex + "\n#define USE_GYRO_LEVEL    1\n"
        local, _ = I.drop_retired(old)
        a, _ = I.validate(good_answers())
        text, _ = I.robin_override_text("robin_e3", ex, I.robin_values(a, ex), local)
        self.assertNotIn("USE_GYRO_LEVEL", text)


class CryptographyProbe(unittest.TestCase):
    def test_probes_the_venv_interpreter(self):
        with mock.patch.object(I, "run", return_value=(0, "")) as r:
            self.assertTrue(I.has_cryptography())
        self.assertEqual(r.call_args[0][0][0], I.venv_python())
        with mock.patch.object(I, "run", return_value=(1, "")):
            self.assertFalse(I.has_cryptography())
