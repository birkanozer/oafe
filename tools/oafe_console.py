#!/usr/bin/env python3
"""The OAFE Link USB console from a PC (docs/wiki/Advanced-Usage.md): the ESP32-S3's own USB port, line commands.

  python tools/oafe_console.py                       interactive (type help; Ctrl+C or "exit" leaves)
  python tools/oafe_console.py status                one command, prints the answer, exits
  python tools/oafe_console.py update drive --yes
  python tools/oafe_console.py --port COM7 log 50

Finds the Link by its USB IDs (Espressif's USB Serial/JTAG, VID 0x303A) unless --port is given. Opens the port with
DTR and RTS low (RTS first), so it never resets the board or drops it into download mode (firmware/link/CLAUDE.md
"Serial-read trap"). Needs pyserial (pip install pyserial; the project .venv has it with PlatformIO).

Read the warning on the wiki page first: with the link cable connected the camera module must not be powered from the
link and the PC at the same time.
"""
import argparse
import getpass
import os
import shlex
import sys
import threading
import time

ESPRESSIF_VID = 0x303A


def find_port():
    from serial.tools import list_ports

    hits = [p.device for p in list_ports.comports() if p.vid == ESPRESSIF_VID]
    if not hits:
        sys.exit("oafe_console: no ESP32-S3 USB port found (plug the Link's USB in, or give --port)")
    if len(hits) > 1:
        sys.exit("oafe_console: several Espressif ports: " + ", ".join(hits) + " (give --port)")
    return hits[0]


def open_port(name):
    import serial

    s = serial.Serial()
    s.port = name
    s.baudrate = 115200
    s.timeout = 0.2
    s.dtr = False  # before open(): asserting DTR/RTS resets the ESP32-S3 or enters its ROM download mode
    s.rts = False
    if os.name == "posix":
        # Linux raises DTR and RTS together at open, then pyserial lowers DTR before RTS: RTS high with DTR low is the
        # USB Serial/JTAG chip reset. dsrdtr (no flow control on POSIX) skips that DTR write: RTS goes low first.
        s.dsrdtr = True
    s.open()
    s.dtr = False
    return s


def join_command(words):
    """The words of a one-shot command as one console line; `wifi add` gets its name and password quoted again
    (the shell took the quotes off), so a name or password with spaces, or an empty one, survives."""
    if words[:2] == ["wifi", "add"]:
        words = words[:2] + ['"%s"' % w if (not w or " " in w or "\t" in w) else w for w in words[2:]]
    return " ".join(words)


def ask_password(words):
    """`wifi add <name>` without a password: asks for it with no echo, so it is neither in argv nor in a history."""
    if words[:2] == ["wifi", "add"] and len(words) == 3:
        words = words + [getpass.getpass(f"Password for {words[2]!r} (empty: open network): ")]
    return words


def quiet_for(words, wait):
    """Seconds of silence that end a one-shot answer: `wifi scan` and `wifi own <choice>` print their result a few
    seconds after the command line (a scan, the Drive's answer), so they wait longer."""
    slow = words[:2] == ["wifi", "scan"] or (words[:2] == ["wifi", "own"] and len(words) == 3)
    return max(wait, 8.0) if slow else wait


def one_shot(s, line, quiet_s):
    s.reset_input_buffer()
    s.write((line + "\n").encode("ascii", "replace"))
    last = time.time()
    while time.time() - last < quiet_s:  # the answer ends when the port has been quiet a while
        data = s.read(512)
        if data:
            sys.stdout.write(data.decode("utf-8", "replace"))
            sys.stdout.flush()
            last = time.time()


def interactive(s):
    stop = threading.Event()

    def reader():
        while not stop.is_set():
            data = s.read(512)
            if data:
                sys.stdout.write(data.decode("utf-8", "replace"))
                sys.stdout.flush()

    t = threading.Thread(target=reader, daemon=True)
    t.start()
    print(f"connected to {s.port}; type help, exit to leave")
    try:
        for line in sys.stdin:
            line = line.rstrip("\r\n")
            if line.strip() in ("exit", "quit"):
                break
            try:
                words = ask_password(shlex.split(line))
                line = join_command(words) if words[:2] == ["wifi", "add"] else line
            except ValueError:  # an unbalanced quote: the Link says what it makes of the line
                pass
            s.write((line + "\n").encode("ascii", "replace"))
    except KeyboardInterrupt:
        pass
    stop.set()
    t.join(1)


def main(argv=None):
    ap = argparse.ArgumentParser(description="OAFE Link USB console")
    ap.add_argument("--port", help="serial port (default: the one Espressif USB port found)")
    ap.add_argument("--wait", type=float, default=1.5, help="one-shot: seconds of silence that end the answer")
    ap.add_argument("command", nargs=argparse.REMAINDER, help="one command, e.g. status or update drive --yes")
    a = ap.parse_args(argv)
    try:
        s = open_port(a.port or find_port())
    except ImportError:
        sys.exit("oafe_console: pyserial is missing (pip install pyserial)")
    except OSError as e:
        sys.exit(f"oafe_console: {e}")
    with s:
        if a.command:
            words = ask_password(a.command)
            one_shot(s, join_command(words), quiet_for(words, a.wait))
        else:
            interactive(s)


if __name__ == "__main__":
    main()
