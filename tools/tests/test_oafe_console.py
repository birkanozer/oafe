"""tools/oafe_console.py: how a one-shot command line is put together (no serial port)."""
import os
import sys
import unittest
from unittest import mock
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import oafe_console  # noqa: E402


class ConsoleLineTest(unittest.TestCase):
    def test_wifi_add_quotes_spaces_and_empty(self):
        self.assertEqual(oafe_console.join_command(["wifi", "add", "My Net", "pass word"]), 'wifi add "My Net" "pass word"')
        self.assertEqual(oafe_console.join_command(["wifi", "add", "Cafe", ""]), 'wifi add Cafe ""')
        self.assertEqual(oafe_console.join_command(["wifi", "add", "Home", "secret123"]), "wifi add Home secret123")

    def test_late_answers_wait_longer(self):
        self.assertEqual(oafe_console.quiet_for(["wifi", "scan"], 1.5), 8.0)
        self.assertEqual(oafe_console.quiet_for(["wifi", "own", "on"], 1.5), 8.0)
        self.assertEqual(oafe_console.quiet_for(["wifi", "own"], 1.5), 1.5)  # a show answers at once
        self.assertEqual(oafe_console.quiet_for(["status"], 1.5), 1.5)
        self.assertEqual(oafe_console.quiet_for(["wifi", "scan"], 20), 20)

    def test_other_commands_joined_as_before(self):
        self.assertEqual(oafe_console.join_command(["wifi", "join", "My", "Net"]), "wifi join My Net")
        self.assertEqual(oafe_console.join_command(["update", "drive", "--yes"]), "update drive --yes")

    def test_password_asked_only_for_wifi_add_with_a_name_alone(self):
        calls = []
        oafe_console.getpass.getpass = lambda prompt: calls.append(prompt) or "pw 12345678"
        self.assertEqual(oafe_console.ask_password(["wifi", "add", "Home"]), ["wifi", "add", "Home", "pw 12345678"])
        self.assertEqual(oafe_console.ask_password(["wifi", "add", "Home", "x"]), ["wifi", "add", "Home", "x"])
        self.assertEqual(oafe_console.ask_password(["status"]), ["status"])
        self.assertEqual(len(calls), 1)


@unittest.skipUnless(os.name == "posix", "the Linux open order (Windows sets both lines in one DCB)")
class ConsoleOpenTest(unittest.TestCase):
    """open_port over a pty with pyserial's real open(): the DTR/RTS writes it makes, after the kernel raised both
    lines at open (Linux tty_port_block_til_ready). RTS high with DTR low resets the ESP32-S3 (USB Serial/JTAG)."""

    def setUp(self):
        try:
            import serial.serialposix  # noqa: F401
        except ImportError:
            self.skipTest("no pyserial")

    def lines_after(self, opener):
        import serial.serialposix as sp

        state = {"dtr": True, "rts": True}
        seen = []
        real = sp.fcntl.ioctl

        def ioctl(fd, req, arg=0, *rest):
            if req in (sp.TIOCMBIS, sp.TIOCMBIC) and arg in (sp.TIOCM_DTR_str, sp.TIOCM_RTS_str):
                state["dtr" if arg == sp.TIOCM_DTR_str else "rts"] = req == sp.TIOCMBIS
                seen.append(dict(state))
                return arg
            return real(fd, req, arg, *rest)

        master, slave = os.openpty()
        try:
            with mock.patch.object(sp.fcntl, "ioctl", ioctl):
                opener(os.ttyname(slave)).close()
        finally:
            os.close(master)
            os.close(slave)
        return seen

    def test_rts_goes_low_before_dtr(self):
        seen = self.lines_after(oafe_console.open_port)
        self.assertTrue(seen)
        self.assertFalse([s for s in seen if s["rts"] and not s["dtr"]], seen)
        self.assertEqual(seen[-1], {"dtr": False, "rts": False})

    def test_plain_pyserial_open_passes_the_reset_state(self):  # the cause: why open_port sets dsrdtr
        import serial

        def plain(name):
            s = serial.Serial()
            s.port, s.dtr, s.rts = name, False, False
            s.open()
            return s

        self.assertIn({"dtr": False, "rts": True}, self.lines_after(plain))


if __name__ == "__main__":
    unittest.main()
