#!/usr/bin/env python3
"""The bridge's USB console from a PC (docs/wiki/Advanced-Usage.md): the ESP32-S3's own USB port, line commands.

  python tools/oafe_console.py                       interactive (type help; Ctrl+C or "exit" leaves)
  python tools/oafe_console.py status                one command, prints the answer, exits
  python tools/oafe_console.py update robin --yes
  python tools/oafe_console.py --port COM7 log 50

Finds the bridge by its USB IDs (Espressif's USB Serial/JTAG, VID 0x303A) unless --port is given. Opens the port with
DTR and RTS low, so it never resets the board or drops it into download mode (firmware/esp32/CLAUDE.md "Serial-read
trap"). Needs pyserial (pip install pyserial; the project .venv has it with PlatformIO).

Read the warning on the wiki page first: with the Robin link connected the camera module must not be powered from the
link and the PC at the same time.
"""
import argparse
import sys
import threading
import time

ESPRESSIF_VID = 0x303A


def find_port():
    from serial.tools import list_ports

    hits = [p.device for p in list_ports.comports() if p.vid == ESPRESSIF_VID]
    if not hits:
        sys.exit("oafe_console: no ESP32-S3 USB port found (plug the bridge's USB in, or give --port)")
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
    s.open()
    return s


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
            s.write((line + "\n").encode("ascii", "replace"))
    except KeyboardInterrupt:
        pass
    stop.set()
    t.join(1)


def main(argv=None):
    ap = argparse.ArgumentParser(description="OAFE bridge USB console")
    ap.add_argument("--port", help="serial port (default: the one Espressif USB port found)")
    ap.add_argument("--wait", type=float, default=1.5, help="one-shot: seconds of silence that end the answer")
    ap.add_argument("command", nargs=argparse.REMAINDER, help="one command, e.g. status or update robin --yes")
    a = ap.parse_args(argv)
    try:
        s = open_port(a.port or find_port())
    except ImportError:
        sys.exit("oafe_console: pyserial is missing (pip install pyserial)")
    except OSError as e:
        sys.exit(f"oafe_console: {e}")
    with s:
        if a.command:
            one_shot(s, " ".join(a.command), a.wait)
        else:
            interactive(s)


if __name__ == "__main__":
    main()
