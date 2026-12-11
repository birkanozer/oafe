"""tools/oafe_console.py: how a one-shot command line is put together (no serial port)."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import oafe_console  # noqa: E402


class ConsoleLineTest(unittest.TestCase):
    def test_wifi_add_quotes_spaces_and_empty(self):
        self.assertEqual(oafe_console.join_command(["wifi", "add", "My Net", "pass word"]), 'wifi add "My Net" "pass word"')
        self.assertEqual(oafe_console.join_command(["wifi", "add", "Cafe", ""]), 'wifi add Cafe ""')
        self.assertEqual(oafe_console.join_command(["wifi", "add", "Home", "secret123"]), "wifi add Home secret123")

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


if __name__ == "__main__":
    unittest.main()
