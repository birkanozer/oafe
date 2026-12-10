#!/usr/bin/env python3
"""OAFE installer: checks or installs the build tools, asks for your configuration, builds and flashes the controller
(Robin) and/or the ESP32 bridge. Started by install.ps1 / install.sh with the repo's .venv Python; docs/installer.md.

  install.ps1 / install.sh [options]          (or: .venv python tools/installer.py [options])
    --check              only check the tools and the boards' config files; change nothing
    --dry-run            print every command and file write instead of doing it (read-only checks still run)
    --target T           robin, esp32 or both (asked when not given)
    --defaults           accept every default answer, no questions
    --config FILE        answers from a JSON file (see docs/installer.md); missing answers take their defaults
    --build-only         build, do not flash
    --flash              let an unattended run (--defaults / --config) flash too
    --release            flash the latest GitHub release images instead of building (stock config only)
    --port PORT          the ESP32's serial port (else picked by USB id or asked)

Safety: nothing outside the repo's .venv is installed without asking; sudo only after a yes; never writes under
backup/; the Robin is flashed only with its own supply on (ST-Link target voltage >= 3.0 V). Log: install.log (no
passwords).
"""
import argparse
import ast
import configparser
import datetime
import getpass
import hashlib
import json
import os
import platform
import re
import shutil
import subprocess
import sys
import tempfile
import urllib.request
from pathlib import Path

ROOT = Path(os.path.abspath(__file__)).parent.parent  # not resolve(): a junction / symlink path is what the tools see
ROBIN_DIR = ROOT / "firmware" / "drive"
ESP_DIR = ROOT / "firmware" / "link"
CORE_DIR = ROOT / ".pio-core"
VENV = ROOT / ".venv"
LOG_PATH = ROOT / "install.log"
ANSWERS_PATH = ROOT / "install-answers.json"
CACHE_DIR = ROOT / ".installer-cache"
BRIDGE_DEFAULTS = ESP_DIR / "include" / "Configuration_bridge.hpp"
BRIDGE_LOCAL = ESP_DIR / "include" / "Configuration_bridge_local.hpp"

# Windows: the ARM GCC opens unnormalised include paths (<root>\.pio-core\...\bin\../lib/gcc/../../../../...) about
# 172 characters past the folder and fails past MAX_PATH (260) even with long paths enabled. The Link's ESP-IDF build
# is tighter: CMake makes object folders that hold the folder path twice (...\CMakeFiles\mbedcrypto.dir\D_\<root>\
# .pio-core\packages\framework-espidf\components\mbedtls\port\crypto_shared_gdma: 2 x root + 174), and a folder path
# stops at 247 characters without Windows' long paths, so at most 36. 34 leaves a little room. Measured on the
# 2026-12-07 build, not tested on a long root.
MAX_ROOT_WINDOWS = 34
PIO_VERSION = "6.2.0"  # the version the repo's own .venv runs (wiki Manual Installation)
CRYPTO_VERSION = "46.0.7"  # release signature checks (tools/sign_release.py); CI pins the same
# Both packages and every dependency, pinned with hashes (tools/requirements.in -> tools/requirements.txt, see its header).
PIP_HASHED = ["-m", "pip", "install", "--disable-pip-version-check", "--require-hashes", "-r", str(ROOT / "tools" / "requirements.txt")]
REPO = "birkanozer/oafe"
PUBLIC_AP_PASS = "oafe12345"  # the documented default (D7): public, so never masked
MIN_TARGET_VOLTS = 3.0  # ST-Link alone back-powers the Robin at ~2 V: never flash then
LANGS = ("en", "tr", "fr", "de", "es")
ESP_VIDS = (0x303A,)  # Espressif native USB (ESP32-S3)
OTHER_VIDS = {0x1A86: "CH340 (a controller board's USB, or an ESP32 with a CH340)",
              0x10C4: "CP210x (an ESP32 dev board's USB bridge)", 0x0483: "STMicroelectronics (a controller's native USB)"}

# Controller boards (docs/boards.md). env = PlatformIO env = Configuration_local_<env>.hpp. sd_file: the vendor SD-card
# bootloader's file name (None: no bootloader, ST-Link only). swd_off: the pins file sets OAFE_SWJ_DISABLE (setup() turns SWD off), so OpenOCD must connect under reset (NRST wired to the ST-Link).
# loader: the OAFE loader's env (firmware/loader, docs/loader-protocol.md): the ST-Link writes loader + app in one image at
# 0x08000000 (tools/robin_image.py combine); later updates go over the bridge.
CONTROLLERS = {
    "robin_e3": dict(name="MKS Robin E3 v1.1", tested=True, target="stm32f1x", sd_file=None,
                     loader="robin_e3_loader"),
    "skr_mini_e3_v2": dict(name="BIGTREETECH SKR Mini E3 V2.0", tested=False, target="stm32f1x", sd_file="firmware.bin",
                           swd_off=True),
    "skr_mini_e3_v1_2": dict(name="BIGTREETECH SKR Mini E3 V1.2", tested=False, target="stm32f1x", sd_file="firmware.bin"),
    "robin_nano_v3": dict(name="MKS Robin Nano V3.x", tested=False, target="stm32f4x", sd_file="Robin_nano_v3.bin"),
}
BRIDGES = {"esp32s3cam": dict(name="Freenove ESP32-S3 WROOM CAM (and same-pinout clones)", tested=True)}

# Release assets (CLAUDE.md "Release assets") and where they go. REL_ROBIN is the loader + app image the ST-Link writes
# at 0x08000000; the app alone (robin-robin_e3-firmware.bin) is the bridge's to install over the UART.
REL_BRIDGE, REL_ROBIN = "bridge-firmware.bin", "robin-robin_e3-full.bin"
LOADER_DIR = ROOT / "firmware" / "loader"
ESP_APP_OFFSET, ESP_OTADATA_OFFSET, ESP_OTADATA_SIZE = 0x10000, 0xE000, 0x2000  # partitions_8mb.csv


# ════ Output, log, commands ═══════════════════════════════════════════════════════════════════════════════════════
class Out:
    """Every line the user or the log sees goes through here; known secrets are masked on the way."""

    def __init__(self, dry_run=False, log_path=None):
        self.dry_run = dry_run
        self.secrets = set()
        self.log = None
        if log_path is not None and not dry_run:
            self.log = open(log_path, "a", encoding="utf-8")
            self.log.write(f"\n==== {datetime.datetime.now().isoformat(timespec='seconds')} {' '.join(sys.argv[1:])}\n")

    def secret(self, s):
        """Masks s from now on, also as written in a C file (quoted and escaped) or as JSON."""
        if not s or s == PUBLIC_AP_PASS:
            return
        self.secrets.add(s)
        esc = s.replace("\\", "\\\\").replace('"', '\\"')
        self.secrets.update({esc, '"' + esc + '"', json.dumps(s)})

    def mask(self, text):
        for s in sorted(self.secrets, key=len, reverse=True):
            text = text.replace(s, "***")
        return text

    def say(self, text="", log_only=False):
        text = self.mask(str(text))
        if not log_only:
            print(text, flush=True)
        if self.log:
            self.log.write(text + "\n")
            self.log.flush()

    def step(self, name, status, hint=None):
        self.say(f"  [{status:<10}] {name}" + (f"\n               -> {hint}" if hint else ""))


OUT = Out()


def run(cmd, *, mutating=True, cwd=None, env=None, capture=False, check=False):
    """Runs a command (list). In --dry-run a mutating command is only printed. Returns (code, output)."""
    shown = " ".join(f'"{c}"' if (" " in str(c) or not c) else str(c) for c in cmd)
    if OUT.dry_run and mutating:
        OUT.say(f"  [dry-run] {shown}" + (f"   (in {cwd})" if cwd else ""))
        return 0, ""
    OUT.say(f"  $ {shown}")
    full_env = dict(os.environ, PLATFORMIO_CORE_DIR=str(CORE_DIR), **(env or {}))
    try:
        p = subprocess.Popen([str(c) for c in cmd], cwd=cwd, env=full_env, stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace")
    except OSError as e:
        OUT.say(f"  cannot start {cmd[0]}: {e}")
        return 127, str(e)
    lines = []
    for line in p.stdout:
        lines.append(line)
        if capture:
            OUT.say(line.rstrip(), log_only=True)
        else:
            OUT.say(line.rstrip())
    code = p.wait()
    if check and code != 0:
        raise InstallError(f"{shown} failed (exit {code})")
    return code, "".join(lines)


class InstallError(Exception):
    pass


def safe_write(path, text, mode=None):
    """The one file writer: refuses backup/ (the factory flash image) and anything outside the repo."""
    path = Path(path).resolve()
    if ROOT.resolve() not in path.parents:
        raise InstallError(f"refusing to write outside the repo: {path}")
    if (ROOT / "backup").resolve() in path.parents or path == (ROOT / "backup").resolve():
        raise InstallError(f"refusing to write under backup/: {path}")
    if OUT.dry_run:
        OUT.say(f"  [dry-run] write {path.relative_to(ROOT.resolve())} ({len(text)} bytes)")
        return
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8", newline="\n")
    if mode is not None and os.name != "nt":
        os.chmod(path, mode)


def backup_file(path):
    """Copies an existing file to <name>.bak-<time> next to it (git-ignored with the file)."""
    path = Path(path)
    if not path.exists():
        return None
    dst = path.with_name(path.name + ".bak-" + datetime.datetime.now().strftime("%Y%m%d-%H%M%S"))
    safe_write(dst, path.read_text(encoding="utf-8"), mode=0o600)
    return dst


# ════ Config files: parse and edit #define lines ══════════════════════════════════════════════════════════════════
DEFINE_RE = re.compile(r"^(?P<lead>\s*)(?P<comment>//\s*)?#define\s+(?P<name>[A-Za-z_][A-Za-z0-9_]*)"
                       r"(?:[ \t]+(?P<value>.*?))?(?P<tail>\s*//.*)?$")
INSTALLER_BLOCK = "// ---- Set by the installer (tools/installer.py) ----"


def _split(line):
    """(name, value, active, match) for a `#define NAME value // comment` line, or None. Strings keep their quotes."""
    m = DEFINE_RE.match(line)
    if not m:
        return None
    value = (m.group("value") or "").strip()
    tail = m.group("tail") or ""
    # A string value ends at its first unescaped quote: a // (or \" ) inside it is part of the value, not a comment.
    if value.startswith('"'):
        rest, i, esc = value + tail, 1, False
        while i < len(rest):
            if esc:
                esc = False
            elif rest[i] == "\\":
                esc = True
            elif rest[i] == '"':
                break
            i += 1
        after = rest[i + 1:]
        if i < len(rest) and (after.strip() == "" or after.lstrip().startswith("//")):
            value, tail = rest[:i + 1], after
    return m.group("name"), value, m.group("comment") is None, m, tail


def parse_defines(text):
    """{NAME: (value, active)}. The first active line wins, else the first commented one."""
    out = {}
    for line in text.splitlines():
        s = _split(line)
        if not s:
            continue
        name, value, active, _, _ = s
        if name not in out or (active and not out[name][1]):
            out[name] = (value, active)
    return out


def set_define(text, name, value):
    """Sets NAME to value: replaces the active line, or uncomments the first commented one, keeping indentation and the
    trailing comment; a name in neither goes into the installer block at the end. value None comments the line out."""
    lines = text.split("\n")
    target = None
    for i, line in enumerate(lines):
        s = _split(line)
        if s and s[0] == name:
            if s[2]:
                target = i
                break
            if target is None:
                target = i
    if target is not None:
        _, old, active, m, tail = _split(lines[target])
        if value is None:
            if active:
                lines[target] = f"{m.group('lead')}// #define {name}" + (f" {old}" if old else "") + tail
            return "\n".join(lines)
        line = lines[target]
        cut = 0 if active else len(m.group("comment"))  # "// " goes; the rest of the line keeps its columns
        prefix = m.group("lead") + line[m.end("lead") + cut:m.end("name")]
        gap = re.match(r"[ 	]*", line[m.end("name"):]).group(0) or " "
        if not old:
            gap = " "
        new = prefix + (gap + value if value != "" else "")
        if tail.strip():
            col = len(line) - len(tail.lstrip()) - cut
            new += " " * max(1, col - len(new)) + tail.lstrip()
        lines[target] = new
        return "\n".join(lines)
    if value is None:
        return text
    if INSTALLER_BLOCK not in text:
        while lines and lines[-1] == "":
            lines.pop()
        lines += ["", INSTALLER_BLOCK]
        lines.append(f"#define {name} {value}".rstrip())
        lines.append("")
    else:
        idx = max(i for i, l in enumerate(lines) if l.strip())  # last non-empty line of the block
        lines.insert(idx + 1, f"#define {name} {value}".rstrip())
    return "\n".join(lines)


def same_value(a, b):
    return re.sub(r"\s+", "", str(a)) == re.sub(r"\s+", "", str(b))


def c_string(s):
    """A C string literal: printable ASCII only, backslash and quote escaped."""
    if any(not (32 <= ord(c) < 127) for c in s):
        raise ValueError("only printable ASCII characters")
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


def c_unstring(v):
    """The text of a C string literal written by c_string (or the raw value when it is not quoted)."""
    v = v.strip()
    if len(v) >= 2 and v[0] == '"' and v[-1] == '"':
        return re.sub(r"\\(.)", r"\1", v[1:-1])
    return v


def num_value(expr, c_semantics=False):
    """The number a config value like `(200 * 50 * 4.5f)` or `704.97f` stands for; ValueError when it is not one.
    c_semantics: as the C compiler computes it, where int / int truncates (`400 / 3` is 133, `1 / 3` is 0)."""
    s = str(expr).strip()
    if not re.fullmatch(r"[0-9().*+/ \tf]+", s) or not re.search(r"[0-9]", s):  # one line: no newline in a #define
        raise ValueError(f"not a number: {expr}")
    s = re.sub(r"(?<=[0-9.])f", "", s)
    try:
        tree = ast.parse(s, mode="eval")
    except SyntaxError:
        raise ValueError(f"not a number: {expr}")

    def ev(n):
        if isinstance(n, ast.Expression):
            return ev(n.body)
        if isinstance(n, ast.Constant) and isinstance(n.value, (int, float)):
            return n.value
        if isinstance(n, ast.BinOp) and isinstance(n.op, (ast.Mult, ast.Add, ast.Div)):
            a, b = ev(n.left), ev(n.right)
            if isinstance(n.op, ast.Div) and b == 0:
                raise ValueError(f"not a number: {expr}")
            if isinstance(n.op, ast.Div) and c_semantics and isinstance(a, int) and isinstance(b, int):
                return a // b  # both positive here: truncation
            return a * b if isinstance(n.op, ast.Mult) else a + b if isinstance(n.op, ast.Add) else a / b
        raise ValueError(f"not a number: {expr}")

    return ev(tree)


# ════ Answers: questions, defaults, validation ════════════════════════════════════════════════════════════════════
def robin_paths(env):
    return (ROBIN_DIR / "Configuration_local_examples" / f"Configuration_local_{env}.hpp",
            ROBIN_DIR / f"Configuration_local_{env}.hpp")


def robin_texts(env):
    """(example text, your local file's text or None)."""
    example, local = robin_paths(env)
    return example.read_text(encoding="utf-8"), (local.read_text(encoding="utf-8") if local.exists() else None)


def robin_include(env):
    return f'#include "Configuration_local_examples/Configuration_local_{env}.hpp"'


def is_override_file(text, env):
    """True for a local file that includes the committed example (the installer's format), False for a full copy."""
    return text is not None and robin_include(env) in text


ROBIN_LOCAL_HEAD = """#pragma once

// Your controller settings (git-ignored; docs/configuration.md). Written by tools/installer.py: the committed example
// first, then only what differs from it, so a later fix to the example still reaches your build. Own lines go below
// the #include and above the installer block: #undef NAME, then #define NAME value.
{include}
"""

UNDEF_RE = re.compile(r"^\s*#undef\s+([A-Za-z_][A-Za-z0-9_]*)")


def overlay_defines(defs, text):
    """defs with text's lines applied in order, as the preprocessor does: an active #define sets, #undef removes."""
    out = dict(defs)
    for line in text.splitlines():
        u = UNDEF_RE.match(line)
        if u:
            out.pop(u.group(1), None)
            continue
        s = _split(line)
        if s and s[2]:
            out[s[0]] = (s[1], True)
    return out


def robin_effective(env, example_text=None, local_text=None, read=True):
    """{NAME: (value, active)} the build sees: the example, overlaid with an override file; an old full copy alone."""
    if read:
        example_text, local_text = robin_texts(env)
    if local_text is None:
        return parse_defines(example_text)
    if not is_override_file(local_text, env):
        return parse_defines(local_text)
    return overlay_defines(parse_defines(example_text), local_text)


# Retired options and answers (v0.19 removed the MPU-6050 level): an older local config or answers file may still hold
# them. The answer is dropped quietly; the define is removed from a local file the installer writes (USE_GYRO_LEVEL 1
# would stop the build: ConfigurationValidation.hpp).
RETIRED_ANSWERS = ("mpu6050",)
RETIRED_DEFINES = ("USE_GYRO_LEVEL",)
_RETIRED_RE = re.compile(r"^\s*#\s*(?:define|undef)\s+(" + "|".join(RETIRED_DEFINES) + r")\b")


def drop_retired(text):
    """(text without the retired options' #define / #undef lines, [(name, old value, note)] for each one dropped)."""
    if text is None:
        return None, []
    defs, kept, gone = parse_defines(text), [], []
    for line in text.split("\n"):
        m = _RETIRED_RE.match(line)
        if not m:
            kept.append(line)
        elif m.group(1) not in [g[0] for g in gone]:
            old = defs.get(m.group(1))
            gone.append((m.group(1), old[0] if old and old[1] else None, "(removed: retired in v0.19)"))
    return "\n".join(kept), gone


def migrated_lines(example_text, old_text, skip):
    """The #undef / #define lines that keep an old full copy's own changes (names in skip are the installer's)."""
    ex, old, lines = parse_defines(example_text), parse_defines(old_text), []
    for name, (v, act) in old.items():
        if act and name not in skip and not (name in ex and ex[name][1] and same_value(ex[name][0], v)):
            lines += [f"#undef {name}", f"#define {name} {v}".rstrip()]
    for name, (v, act) in ex.items():
        if act and name not in skip and not (name in old and old[name][1]):
            lines.append(f"#undef {name}")
    return lines


def robin_override_text(env, example_text, values, local_text=None):
    """(text, changes) for the override file: its head kept (a new one, or an old full copy's own changes carried over),
    then the installer block rebuilt with #undef/#define for each value that differs from the example plus the head."""
    if is_override_file(local_text, env):
        head = local_text.split(INSTALLER_BLOCK)[0].rstrip("\n") + "\n"
        before = robin_effective(env, example_text, local_text, read=False)
    else:
        head = ROBIN_LOCAL_HEAD.format(include=robin_include(env))
        if local_text is not None:  # an old full copy: its own edits stay, below the include
            kept = migrated_lines(example_text, local_text, set(values))
            if kept:
                head += "\n// Kept from your earlier full copy of the example:\n" + "\n".join(kept) + "\n"
            before = parse_defines(local_text)
        else:
            before = parse_defines(example_text)
    base = overlay_defines(parse_defines(example_text), head)
    block, changes = [], []
    for name, new in values.items():
        b, o = base.get(name), before.get(name)
        if b is None or not same_value(b[0], new):  # a default left commented in the example counts as set
            block += [f"#undef {name}", f"#define {name} {new}".rstrip()]
        if o is None or not same_value(o[0], new):
            changes.append((name, o[0] if o else None, new))
    text = head + (f"\n{INSTALLER_BLOCK}\n" + "\n".join(block) + "\n" if block else "")
    return text, changes


def _flag(defs, name, default):
    v = defs.get(name, (str(default), True))[0]
    return v.strip() == "1"


def _val(defs, name, default):
    return defs.get(name, (default, True))[0] or default


def defaults_for(env, bridge, robin_text=None, bridge_local_text=None):
    """Default answers, read from the chosen board's current config (the example plus your local file)."""
    d = robin_effective(env) if robin_text is None else parse_defines(robin_text)
    b = parse_defines(BRIDGE_DEFAULTS.read_text(encoding="utf-8"))
    if bridge_local_text is None:
        bridge_local_text = BRIDGE_LOCAL.read_text(encoding="utf-8") if BRIDGE_LOCAL.exists() else ""
    bl = {k: v for k, (v, active) in parse_defines(bridge_local_text).items() if active}

    def bval(name, default=""):
        return c_unstring(bl.get(name, b.get(name, (default, True))[0]))

    langs = [x for x in (_val(d, "OAFE_LCD_LANG1", "en"), _val(d, "OAFE_LCD_LANG2", "tr")) if x in LANGS]
    return {
        "controller": env,
        "bridge": bridge,
        "az": _val(d, "AZ_STEPPER_TYPE", "STEPPER_TYPE_ENABLED") != "STEPPER_TYPE_NONE",
        "alt": _val(d, "ALT_STEPPER_TYPE", "STEPPER_TYPE_ENABLED") != "STEPPER_TYPE_NONE",
        "focus_on_bridge": _flag(d, "FOCUS_ON_BRIDGE", 0),  # fallbacks: Configuration_adv.hpp's defaults
        "ra_invert": _flag(d, "RA_INVERT_DIR", 0),
        "dec_invert": _flag(d, "DEC_INVERT_DIR", 0),
        "az_invert": _flag(d, "AZ_INVERT_DIR", 0),
        "alt_invert": _flag(d, "ALT_INVERT_DIR", 0),
        "ra_current_ma": int(num_value(_val(d, "RA_MOTOR_CURRENT_RATING", "1000"))),
        "dec_current_ma": int(num_value(_val(d, "DEC_MOTOR_CURRENT_RATING", "1000"))),
        "az_current_ma": int(num_value(_val(d, "AZ_MOTOR_CURRENT_RATING", "230"))),
        "alt_current_ma": int(num_value(_val(d, "ALT_MOTOR_CURRENT_RATING", "230"))),
        "ra_stepper_spr": _val(d, "RA_STEPPER_SPR", "(200 * 9)"),
        "ra_wheel_circumference": _val(d, "RA_WHEEL_CIRCUMFERENCE", "704.97f"),
        "dec_stepper_spr": _val(d, "DEC_STEPPER_SPR", "(200 * 50 * 4.5f)"),
        "az_stepper_spr": _val(d, "AZ_STEPPER_SPR", "2048"),
        "alt_stepper_spr": _val(d, "ALT_STEPPER_SPR", "2048"),
        "lcd": _flag(d, "USE_LCD_UI", 0),
        "lcd_langs": langs or ["en", "tr"],
        "ap_ssid": bval("OAFE_AP_SSID", "OAFE-Link"),
        "ap_pass": bval("OAFE_AP_PASS_DEFAULT", PUBLIC_AP_PASS),
        "home_ssid": bval("OAFE_HOME_WIFI_SSID", ""),
        "home_pass": bval("OAFE_HOME_WIFI_PASS", ""),
        "lat": None,
        "lon": None,
    }


def _bool(v):
    if isinstance(v, bool):
        return v
    s = str(v).strip().lower()
    if s in ("1", "y", "yes", "true", "on", "e", "evet"):
        return True
    if s in ("0", "n", "no", "false", "off", "h", "hayir"):
        return False
    raise ValueError("answer yes or no")


def _langs(v):
    items = v if isinstance(v, list) else re.split(r"[\s,+/]+", str(v).strip().lower())
    items = [str(x).strip().lower() for x in items if str(x).strip()]
    if not 1 <= len(items) <= 2 or len(set(items)) != len(items):
        raise ValueError("one or two different languages, e.g. en,tr")
    bad = [x for x in items if x not in LANGS]
    if bad:
        raise ValueError(f"unknown language {bad[0]} (choose from {', '.join(LANGS)})")
    return items


def _int_range(lo, hi):
    def f(v):
        try:
            n = int(str(v).strip())
        except ValueError:
            raise ValueError(f"a whole number {lo}..{hi}")
        if not lo <= n <= hi:
            raise ValueError(f"{lo}..{hi}")
        return n
    return f


def _expr(v):
    s = str(v).strip()
    exact, c = num_value(s), num_value(s, c_semantics=True)
    if c <= 0:
        raise ValueError("must be above 0" + ("" if exact <= 0 else f" (C computes {s} as {c}: write decimals, e.g. "
                                              f"{exact:.4f}f)"))
    if abs(c - exact) > 1e-9 * abs(exact):
        raise ValueError(f"C computes {s} as {c}, not {exact:g} (whole-number division): write decimals, e.g. "
                         f"{exact:.4f}f")
    return s


def _ssid(v):
    s = str(v)
    if not 1 <= len(s.encode()) <= 32:
        raise ValueError("1..32 characters")
    c_string(s)
    return s


def _ap_pass(v):
    s = str(v)
    if not 8 <= len(s) <= 63:
        raise ValueError("8..63 characters (WPA2)")
    c_string(s)
    return s


def _home_ssid(v):
    s = str(v or "")
    return _ssid(s) if s else ""


def _home_pass(v):
    s = str(v or "")
    if s and not 8 <= len(s) <= 63:
        raise ValueError("empty (open network) or 8..63 characters")
    c_string(s)
    return s


def _coord(lo, hi):
    def f(v):
        if v is None or str(v).strip() == "":
            return None
        try:
            x = float(str(v).strip().replace(",", "."))
        except ValueError:
            raise ValueError(f"a number {lo}..{hi} in degrees, or empty")
        if not lo <= x <= hi:
            raise ValueError(f"{lo}..{hi} degrees")
        return x
    return f


VALIDATORS = {
    "controller": lambda v: v if v in CONTROLLERS else (_ for _ in ()).throw(ValueError(f"one of {', '.join(CONTROLLERS)}")),
    "bridge": lambda v: v if v in BRIDGES else (_ for _ in ()).throw(ValueError(f"one of {', '.join(BRIDGES)}")),
    "az": _bool, "alt": _bool, "focus_on_bridge": _bool,
    "ra_invert": _bool, "dec_invert": _bool, "az_invert": _bool, "alt_invert": _bool,
    "ra_current_ma": _int_range(100, 2500), "dec_current_ma": _int_range(100, 2500),
    "az_current_ma": _int_range(50, 600), "alt_current_ma": _int_range(50, 600),
    "ra_stepper_spr": _expr, "ra_wheel_circumference": _expr, "dec_stepper_spr": _expr,
    "az_stepper_spr": _expr, "alt_stepper_spr": _expr,
    "lcd": _bool, "lcd_langs": _langs,
    "ap_ssid": _ssid, "ap_pass": _ap_pass, "home_ssid": _home_ssid, "home_pass": _home_pass,
    "lat": _coord(-90, 90), "lon": _coord(-180, 180),
}
SECRET_KEYS = ("ap_pass", "home_pass")


def validate(answers):
    """(clean answers, errors). Applies the cross rules."""
    clean, errors = {}, []
    answers = {k: v for k, v in answers.items() if k not in RETIRED_ANSWERS}  # an older installer's answers file
    for key, fn in VALIDATORS.items():
        if key not in answers:
            errors.append(f"{key}: missing")
            continue
        try:
            clean[key] = fn(answers[key])
        except ValueError as e:
            errors.append(f"{key}: {e}")
    unknown = sorted(set(answers) - set(VALIDATORS))
    errors += [f"{k}: unknown answer" for k in unknown]
    if not errors:
        if clean["home_pass"] and not clean["home_ssid"]:
            errors.append("home_pass: given without home_ssid")
    return clean, errors


# ════ Answers -> config files ═════════════════════════════════════════════════════════════════════════════════════
def robin_values(a, example_text):
    """{NAME: value} the controller file should hold for these answers (strings as written in C)."""
    ex = parse_defines(example_text)
    on = "STEPPER_TYPE_ENABLED"
    v = {
        "AZ_STEPPER_TYPE": on if a["az"] else "STEPPER_TYPE_NONE",
        "AZ_DRIVER_TYPE": _val(ex, "AZ_DRIVER_TYPE", "DRIVER_TYPE_TMC2209_UART") if a["az"] else "DRIVER_TYPE_NONE",
        "ALT_STEPPER_TYPE": on if a["alt"] else "STEPPER_TYPE_NONE",
        "ALT_DRIVER_TYPE": _val(ex, "ALT_DRIVER_TYPE", "DRIVER_TYPE_TMC2209_UART") if a["alt"] else "DRIVER_TYPE_NONE",
        "FOCUS_ON_BRIDGE": "1" if a["focus_on_bridge"] else "0",
        "RA_INVERT_DIR": str(int(a["ra_invert"])),
        "DEC_INVERT_DIR": str(int(a["dec_invert"])),
        "AZ_INVERT_DIR": str(int(a["az_invert"])),
        "ALT_INVERT_DIR": str(int(a["alt_invert"])),
        "RA_MOTOR_CURRENT_RATING": str(a["ra_current_ma"]),
        "DEC_MOTOR_CURRENT_RATING": str(a["dec_current_ma"]),
        "AZ_MOTOR_CURRENT_RATING": str(a["az_current_ma"]),
        "ALT_MOTOR_CURRENT_RATING": str(a["alt_current_ma"]),
        "RA_STEPPER_SPR": a["ra_stepper_spr"],
        "RA_WHEEL_CIRCUMFERENCE": a["ra_wheel_circumference"],
        "DEC_STEPPER_SPR": a["dec_stepper_spr"],
        "AZ_STEPPER_SPR": a["az_stepper_spr"],
        "ALT_STEPPER_SPR": a["alt_stepper_spr"],
        "USE_LCD_UI": "1" if a["lcd"] else "0",
    }
    if not a["lcd"]:
        v["SUPPLY_SENSE"] = "0"  # its Auto setting lives in the LCD settings (ConfigurationValidation.hpp)
    else:
        # LCD languages chosen at build (feature/robin-size): bare codes; "none" = one language, no switch on the LCD.
        v["OAFE_LCD_LANG1"] = a["lcd_langs"][0]
        v["OAFE_LCD_LANG2"] = a["lcd_langs"][1] if len(a["lcd_langs"]) > 1 else "none"
    if a["lat"] is not None:
        v["NORTHERN_HEMISPHERE"] = "1" if a["lat"] >= 0 else "0"
    return v


def apply_values(base_text, values):
    """(new text, [(name, old, new)]) setting only values that differ from the base (active or commented line): a
    default left commented in the example stays commented, so the mechanics file keeps its say."""
    defs = parse_defines(base_text)
    text, changes = base_text, []
    for name, new in values.items():
        old = defs.get(name)
        if old is not None and same_value(old[0], new):
            continue
        text = set_define(text, name, new)
        changes.append((name, old[0] if old else None, new))
    return text, changes


def bridge_values(a):
    return {
        "OAFE_AP_SSID": c_string(a["ap_ssid"]),
        "OAFE_AP_PASS_DEFAULT": c_string(a["ap_pass"]),
        "OAFE_FOCUS_ON_BRIDGE": "1" if a["focus_on_bridge"] else "0",
        "OAFE_HOME_WIFI_SSID": c_string(a["home_ssid"]),
        "OAFE_HOME_WIFI_PASS": c_string(a["home_pass"]),
    }


BRIDGE_LOCAL_HEAD = """#pragma once

// Your OAFE Link settings (git-ignored; docs/configuration.md "Link options"). Written by tools/installer.py: only the
// values that differ from include/Configuration_bridge.hpp. Holds WiFi passwords: never commit or share this file.
"""


def bridge_text(a, defaults_text, local_text):
    """(new text, [(name, old, new)]): your existing file kept, the installer's values set, a value equal to the default
    added only when the file already had that line."""
    dflt = parse_defines(defaults_text)
    have = {k: v for k, (v, act) in parse_defines(local_text).items() if act} if local_text else {}
    text = local_text or BRIDGE_LOCAL_HEAD
    changes = []
    for name, new in bridge_values(a).items():
        d = dflt.get(name, ('""', True))[0]
        if name in have:
            if same_value(have[name], new):
                continue
            text = set_define(text, name, new)
            changes.append((name, have[name], new))
        elif not same_value(d, new):
            text = set_define(text, name, new)
            changes.append((name, None, new))
    return text, changes


def public_answers(a):
    """The answers file content: everything but the passwords."""
    return {k: v for k, v in a.items() if k not in SECRET_KEYS}


# ════ PlatformIO project facts ════════════════════════════════════════════════════════════════════════════════════
def pio_env_option(project_dir, env, key, default=None):
    """An option of [env:<env>], following `extends` like PlatformIO does."""
    cp = configparser.ConfigParser(interpolation=None, inline_comment_prefixes=(";",), strict=False)
    cp.read(Path(project_dir) / "platformio.ini", encoding="utf-8")
    seen, sec = set(), f"env:{env}"
    while sec and sec not in seen and cp.has_section(sec):
        seen.add(sec)
        if cp.has_option(sec, key):
            return cp.get(sec, key).strip()
        sec = cp.get(sec, "extends").strip() if cp.has_option(sec, "extends") else None
    if cp.has_section("env") and cp.has_option("env", key):
        return cp.get("env", key).strip()
    return default


def flash_offset(env):
    """Where `pio run -t upload` writes the env's own image (the app alone behind the OAFE loader on the Robin E3)."""
    return int(pio_env_option(ROBIN_DIR, env, "board_upload.offset_address", "0x08000000"), 0)


def install_offset(env):
    """Where the installer writes: a board with the OAFE loader gets loader + app in one image at 0x08000000."""
    return 0x08000000 if CONTROLLERS.get(env, {}).get("loader") else flash_offset(env)


def parse_target_voltage(text):
    """The ST-Link's target voltage from OpenOCD's output ("Target voltage: 3.245"), or None."""
    m = re.findall(r"[Tt]arget voltage:\s*([0-9]+(?:\.[0-9]+)?)", text)
    return float(m[-1]) if m else None


# ════ Tools: check and install ════════════════════════════════════════════════════════════════════════════════════
def venv_python():
    return VENV / ("Scripts/python.exe" if os.name == "nt" else "bin/python")


def pio_exe():
    return VENV / ("Scripts/pio.exe" if os.name == "nt" else "bin/pio")


def openocd_exe():
    return CORE_DIR / "packages" / "tool-openocd" / "bin" / ("openocd.exe" if os.name == "nt" else "openocd")


def esptool_exe():  # PlatformIO's tool-esptool (v5): a standalone binary, no Python
    return CORE_DIR / "packages" / "tool-esptool" / ("esptool.exe" if os.name == "nt" else "esptool")


def in_repo_venv():
    try:
        return Path(sys.prefix).resolve() == VENV.resolve()
    except OSError:
        return False


def pio_version():
    try:
        from importlib.metadata import version
        return version("platformio")
    except Exception:
        return None


def has_cryptography():  # the repo .venv's interpreter, like the PlatformIO check (pip installs there)
    code, _ = run([venv_python(), "-c", "from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey"],
                  mutating=False, capture=True)
    return code == 0


SIDE_PACKAGES = {
    "robin": ("platforms/ststm32", "packages/toolchain-gccarmnoneeabi", "packages/framework-arduinoststm32"),
    "esp32": ("platforms/espressif32", "packages/toolchain-xtensa-esp-elf", "packages/framework-arduinoespressif32",
              "packages/framework-espidf", "packages/tool-esptool"),
}
SIDE_SIZE = {"robin": "a few hundred MB, once",
             "esp32": "about 1 GB with the first Link build (ESP-IDF, its components), once"}


def tools_step(sides, controller, install, ask_yes):
    """Checks (and with install=True installs) everything the chosen sides need. Returns True when all is OK."""
    ok = True
    OUT.say("\n== Tools")
    OUT.step(f"Python {platform.python_version()}", "OK" if sys.version_info >= (3, 10) else "FAILED",
             None if sys.version_info >= (3, 10) else "Python 3.10 or newer is needed (run install.ps1 / install.sh)")

    if os.name == "nt" and len(str(ROOT)) > MAX_ROOT_WINDOWS:
        OUT.step(f"folder path length ({len(str(ROOT))} characters)", "FAILED",
                 f"over {MAX_ROOT_WINDOWS}: the compilers fail on Windows' 260-character path limit. Move the folder to "
                 "a short path such as C:\\oafe and run the installer there")
        return False
    if os.name == "nt" and not str(ROOT).isascii():
        OUT.step("folder path characters", "FAILED",
                 "the path has non-ASCII characters (e.g. a user name with accents): PlatformIO and GCC fail on it late in "
                 "the build. Move the folder to a short ASCII path such as C:\\oafe and run the installer there")
        return False

    # PlatformIO in the repo's .venv, pinned.
    have = pio_version()
    if have == PIO_VERSION:
        OUT.step(f"PlatformIO {have} in .venv", "OK")
    elif not install:
        OUT.step("PlatformIO in .venv", "FAILED", f"found {have or 'none'}, want {PIO_VERSION}: run the installer without --check")
        ok = False
    elif not in_repo_venv() and not OUT.dry_run:
        OUT.step("PlatformIO in .venv", "FAILED", "run the installer through install.ps1 / install.sh (it makes .venv)")
        ok = False
    else:
        OUT.step(f"PlatformIO {PIO_VERSION} into .venv", "installing")
        code, _ = run([sys.executable if in_repo_venv() else venv_python(), *PIP_HASHED])
        if code != 0:
            OUT.step("PlatformIO", "FAILED", "check the internet connection, then run again (install.log has the pip output)")
            return False

    # cryptography in the repo's .venv, pinned (checks the release signatures; the installer and the gate need it).
    if has_cryptography():
        OUT.step("cryptography (signature check) in .venv", "OK")
    elif not install:
        OUT.step("cryptography in .venv", "FAILED", "run the installer without --check")
        ok = False
    elif not in_repo_venv() and not OUT.dry_run:
        OUT.step("cryptography in .venv", "FAILED", "run the installer through install.ps1 / install.sh (it makes .venv)")
        ok = False
    else:
        OUT.step(f"cryptography {CRYPTO_VERSION} into .venv", "installing")
        code, _ = run([sys.executable if in_repo_venv() else venv_python(), *PIP_HASHED])
        if code != 0:
            OUT.step("cryptography", "FAILED", "check the internet connection, then run again (install.log has the pip output)")
            return False

    # Toolchains, frameworks and platforms (PlatformIO keeps them in .pio-core, set in each platformio.ini).
    for side in sides:
        missing = [p for p in SIDE_PACKAGES[side] if not (CORE_DIR / p).exists()]
        label = {"robin": "STM32 toolchain and framework", "esp32": "ESP32-S3 toolchain and framework"}[side]
        if not missing:
            OUT.step(label, "OK")
        elif not install:
            OUT.step(label, "FAILED", f"missing {', '.join(missing)}: run the installer without --check")
            ok = False
        else:
            OUT.step(f"{label} ({SIDE_SIZE[side]})", "installing")
            proj, env = (ROBIN_DIR, controller) if side == "robin" else (ESP_DIR, "esp32s3cam")
            code, _ = run([pio_exe(), "pkg", "install", "-d", proj, "-e", env])
            if code != 0:
                OUT.step(label, "FAILED", "check the internet connection and the disk space, then run again")
                ok = False

    if "robin" in sides:
        if openocd_exe().exists():
            OUT.step("OpenOCD (ST-Link flasher)", "OK")
        elif not install:
            OUT.step("OpenOCD (ST-Link flasher)", "FAILED", "run the installer without --check")
            ok = False
        else:
            spec = "~3.1200.7"
            pj = CORE_DIR / "platforms" / "ststm32" / "platform.json"
            if pj.exists():
                spec = json.loads(pj.read_text(encoding="utf-8"))["packages"]["tool-openocd"]["version"]
            OUT.step("OpenOCD (ST-Link flasher)", "installing")
            code, _ = run([pio_exe(), "pkg", "install", "-g", "-t", f"platformio/tool-openocd@{spec}"])
            if code != 0:
                OUT.step("OpenOCD", "FAILED", "check the internet connection, then run again")
                ok = False
    if "esp32" in sides:
        try:
            import serial.tools.list_ports  # noqa: F401  (comes with PlatformIO)
            OUT.step("pyserial (port list)", "OK")
        except ImportError:
            if not install:
                OUT.step("pyserial (port list)", "FAILED", "comes with PlatformIO: run the installer without --check")
                ok = False
            elif not in_repo_venv():  # never pip-install into the system or user Python
                OUT.step("pyserial (port list)", "FAILED", "run the installer through install.ps1 / install.sh (it makes .venv)")
                ok = False
            else:
                OUT.step("pyserial (port list)", "installing")
                run([sys.executable, *PIP_HASHED])

    drivers_step(sides, install, ask_yes)
    if shutil.which("git"):
        OUT.step("git (optional: updates with git pull)", "OK")
    else:
        OUT.step("git (optional)", "not found", "updates then come as release zips; install git to use git pull")
    return ok


UDEV_RULES = """# OAFE (tools/installer.py): ST-Link and the ESP32-S3 / CH340 USB serial without root
SUBSYSTEMS=="usb", ATTRS{idVendor}=="0483", ATTRS{idProduct}=="3748", MODE="0660", TAG+="uaccess"
SUBSYSTEMS=="usb", ATTRS{idVendor}=="0483", ATTRS{idProduct}=="374b", MODE="0660", TAG+="uaccess"
SUBSYSTEMS=="usb", ATTRS{idVendor}=="0483", ATTRS{idProduct}=="374e", MODE="0660", TAG+="uaccess"
SUBSYSTEMS=="usb", ATTRS{idVendor}=="0483", ATTRS{idProduct}=="374f", MODE="0660", TAG+="uaccess"
SUBSYSTEMS=="usb", ATTRS{idVendor}=="0483", ATTRS{idProduct}=="3752", MODE="0660", TAG+="uaccess"
SUBSYSTEMS=="usb", ATTRS{idVendor}=="0483", ATTRS{idProduct}=="3753", MODE="0660", TAG+="uaccess"
SUBSYSTEMS=="usb", ATTRS{idVendor}=="0483", ATTRS{idProduct}=="3754", MODE="0660", TAG+="uaccess"
SUBSYSTEMS=="usb", ATTRS{idVendor}=="303a", MODE="0660", TAG+="uaccess"
SUBSYSTEMS=="usb", ATTRS{idVendor}=="1a86", ATTRS{idProduct}=="7523", MODE="0660", TAG+="uaccess"
"""
UDEV_PATH = "/etc/udev/rules.d/60-oafe.rules"


def os_warnings(system=None, release=None):
    """Lines to show first: macOS is not tested, and Linux means native Linux (docs/installer.md)."""
    system = system or platform.system()
    release = (release if release is not None else platform.release()).lower()
    if system == "Darwin":
        return ["macOS: not tested. The installer should work, but nobody has run it on a Mac yet: report what fails."]
    if system == "Linux" and ("microsoft" in release or "wsl" in release):
        return ["Use native Linux: this looks like WSL, which is not supported (USB to the ST-Link and the ESP32)."]
    return []


def drivers_step(sides, install, ask_yes):
    system = platform.system()
    if system == "Windows":
        if "robin" in sides:
            OUT.step("ST-Link USB driver", "info", "if OpenOCD cannot open the ST-Link, install ST's driver "
                     "(STSW-LINK009, st.com) or set the ST-Link to WinUSB with Zadig")
        if "esp32" in sides:
            OUT.step("ESP32-S3 USB serial", "info", "built into Windows 10/11; a CH340 or CP210x board needs the "
                     "WCH CH340 or Silicon Labs CP210x driver")
        return
    if system == "Darwin":
        if "esp32" in sides:
            OUT.step("ESP32-S3 USB serial", "info", "no driver needed; a CH340 / CP210x board may need the vendor driver")
        return
    # Linux: udev rules for the ST-Link and the serial ports, and the serial group.
    rules_ok = Path(UDEV_PATH).exists() or any(Path("/etc/udev/rules.d").glob("*platformio*")) if Path("/etc/udev/rules.d").exists() else True
    if rules_ok:
        OUT.step("udev rules (ST-Link, USB serial)", "OK")
    elif not install:
        OUT.step("udev rules (ST-Link, USB serial)", "missing", f"run the installer without --check (writes {UDEV_PATH} with sudo)")
    elif ask_yes(f"Install udev rules to {UDEV_PATH} with sudo (lets you flash without root)?", True):
        fd, tmp = tempfile.mkstemp(suffix=".rules")
        with os.fdopen(fd, "w") as f:
            f.write(UDEV_RULES)
        code, _ = run(["sudo", "install", "-m", "644", tmp, UDEV_PATH])
        if code == 0:
            run(["sudo", "udevadm", "control", "--reload-rules"])
            run(["sudo", "udevadm", "trigger"])
            OUT.step("udev rules", "OK", "unplug and replug the boards")
        else:
            OUT.step("udev rules", "FAILED", f"copy the rules from docs/installer.md to {UDEV_PATH} by hand")
        os.unlink(tmp)
    else:
        OUT.step("udev rules", "skipped", "flashing may need sudo; docs/installer.md has the rules")
    import grp
    group = next((g for g in ("dialout", "uucp") if _group_exists(grp, g)), None)
    user = os.environ.get("USER") or getpass.getuser()
    if group is None:
        OUT.step("serial port group", "info", "no dialout/uucp group: the udev rules above give access")
    elif group in [g.gr_name for g in grp.getgrall() if user in g.gr_mem] or os.getgid() == grp.getgrnam(group).gr_gid:
        OUT.step(f"user {user} in group {group}", "OK")
    elif not install:
        OUT.step(f"user {user} in group {group}", "missing", "run the installer without --check")
    elif ask_yes(f"Add {user} to the {group} group with sudo (serial port access; log out and in afterwards)?", True):
        code, _ = run(["sudo", "usermod", "-aG", group, user])
        OUT.step(f"group {group}", "OK" if code == 0 else "FAILED", "log out and back in for it to apply" if code == 0 else
                 f"run: sudo usermod -aG {group} {user}")
    else:
        OUT.step(f"group {group}", "skipped", f"later: sudo usermod -aG {group} {user}")


def _group_exists(grp, name):
    try:
        grp.getgrnam(name)
        return True
    except KeyError:
        return False


# ════ Interaction ═════════════════════════════════════════════════════════════════════════════════════════════════
class Asker:
    """Questions on the terminal; non-interactive (--defaults / --config) answers every question with its default."""

    def __init__(self, interactive):
        self.interactive = interactive

    def ask(self, prompt, default, validator, secret=False, show_default=True):
        if not self.interactive:
            return validator(default)
        while True:
            dshow = ("(keep current)" if default else "(none)") if secret else (
                "yes" if default is True else "no" if default is False else
                ",".join(default) if isinstance(default, list) else "none" if default in (None, "") else str(default))
            q = f"  {prompt} [{dshow}]: " if show_default else f"  {prompt}: "
            try:
                raw = getpass.getpass(q) if secret else input(q)
            except EOFError:
                raise InstallError("no terminal input (use --defaults or --config for unattended runs)")
            OUT.say(q + ("***" if secret and raw else raw), log_only=True)
            if raw.strip() == "":
                raw = default
            try:
                return validator(raw)
            except ValueError as e:
                print(f"    {e}")

    def sudo_ok(self, prompt, default=True):
        """A yes for sudo or a system change: only ever from a person at the terminal, never from --defaults/--config."""
        return self.interactive and self.yes(prompt, default)

    def yes(self, prompt, default=True):
        if not self.interactive:
            return default
        return self.ask(prompt, default, _bool)

    def choose(self, prompt, options, default):
        """options: [(key, label)]; returns a key."""
        if not self.interactive:
            return default
        for i, (k, label) in enumerate(options, 1):
            print(f"    {i}) {label}" + ("   <- default" if k == default else ""))
        keys = [k for k, _ in options]

        def pick(v):
            s = str(v).strip()
            if s.isdigit() and 1 <= int(s) <= len(keys):
                return keys[int(s) - 1]
            if s in keys:
                return s
            raise ValueError(f"1..{len(keys)}")
        return self.ask(prompt, default, pick)


def board_label(env, info):
    return f"{info['name']} ({env})" + ("" if info["tested"] else "  - built, NOT tested on hardware")


def ask_answers(asker, d, sides):
    """The configuration questions, defaults from d. Returns the raw answers (validated per question)."""
    a = dict(d)
    if "robin" in sides:
        OUT.say("\n== Controller")
        a["controller"] = asker.choose("Controller board", [(k, board_label(k, v)) for k, v in CONTROLLERS.items()],
                                       d["controller"])
        if not CONTROLLERS[a["controller"]]["tested"]:
            OUT.say("  WARNING: this board builds but nobody has run it yet. Bench-test it first (docs/porting-a-board.md).")
        if a["controller"] != d["controller"]:
            d = defaults_for(a["controller"], d["bridge"])
            a.update({k: v for k, v in d.items() if k not in ("controller", "bridge")})
        a["az"] = asker.ask("AZ motor fitted (azimuth adjuster)", d["az"], _bool)
        a["alt"] = asker.ask("ALT motor fitted (altitude adjuster)", d["alt"], _bool)
        a["focus_on_bridge"] = asker.ask("Focus motor on the ESP32 camera module", d["focus_on_bridge"], _bool)
        for ax in ("ra", "dec") + (("az",) if a["az"] else ()) + (("alt",) if a["alt"] else ()):
            a[f"{ax}_invert"] = asker.ask(f"{ax.upper()} direction inverted", d[f"{ax}_invert"], _bool)
        a["ra_current_ma"] = asker.ask("RA motor current, mA peak", d["ra_current_ma"], VALIDATORS["ra_current_ma"])
        a["dec_current_ma"] = asker.ask("DEC motor current, mA peak", d["dec_current_ma"], VALIDATORS["dec_current_ma"])
        if a["az"]:
            a["az_current_ma"] = asker.ask("AZ motor current, mA peak (28BYJ-48 bipolar)", d["az_current_ma"], VALIDATORS["az_current_ma"])
        if a["alt"]:
            a["alt_current_ma"] = asker.ask("ALT motor current, mA peak", d["alt_current_ma"], VALIDATORS["alt_current_ma"])
        if asker.yes("Change the gears / steps (stock OAE otherwise)?", False):
            a["ra_stepper_spr"] = asker.ask("RA steps per motor turn x pulley ratio", d["ra_stepper_spr"], _expr)
            a["ra_wheel_circumference"] = asker.ask("RA wheel circumference, mm", d["ra_wheel_circumference"], _expr)
            a["dec_stepper_spr"] = asker.ask("DEC steps per DEC turn (whole reduction)", d["dec_stepper_spr"], _expr)
            if a["az"]:
                a["az_stepper_spr"] = asker.ask("AZ steps per output turn", d["az_stepper_spr"], _expr)
            if a["alt"]:
                a["alt_stepper_spr"] = asker.ask("ALT steps per output turn", d["alt_stepper_spr"], _expr)
        a["lcd"] = asker.ask("Ender-3 LCD (128x64 + knob) fitted", d["lcd"], _bool)
        if a["lcd"]:
            a["lcd_langs"] = asker.ask(f"LCD languages, one or two of {'/'.join(LANGS)}", d["lcd_langs"], _langs)
        a["lat"] = asker.ask("Site latitude, degrees (+N/-S, optional)", d["lat"], VALIDATORS["lat"])
        a["lon"] = asker.ask("Site longitude, degrees (+E/-W, optional)", d["lon"], VALIDATORS["lon"])
    if "esp32" in sides:
        OUT.say("\n== OAFE Link (ESP32)")
        a["bridge"] = asker.choose("OAFE Link board", [(k, board_label(k, v)) for k, v in BRIDGES.items()], d["bridge"])
        if "robin" not in sides:
            a["focus_on_bridge"] = asker.ask("Focus motor on the ESP32 camera module", d["focus_on_bridge"], _bool)
        a["ap_ssid"] = asker.ask("Own WiFi name", d["ap_ssid"], _ssid)
        a["ap_pass"] = asker.ask("Own WiFi password (8..63, Enter keeps it)", d["ap_pass"], _ap_pass, secret=True)
        OUT.secret(a["ap_pass"])
        if a["ap_pass"] == PUBLIC_AP_PASS:
            OUT.say("  WARNING: the default password is public. Change it here or later in the app (Settings > Network).")
        a["home_ssid"] = asker.ask("Home WiFi the Link joins too (optional, Enter for none)", d["home_ssid"], _home_ssid)
        if a["home_ssid"]:
            a["home_pass"] = asker.ask(f"Password of {a['home_ssid']} (Enter keeps it, empty for open)", d["home_pass"],
                                       _home_pass, secret=True)
            OUT.secret(a["home_pass"])
        else:
            a["home_pass"] = ""
    return a


# ════ Build and flash ═════════════════════════════════════════════════════════════════════════════════════════════
def build(side, env):
    proj = ROBIN_DIR if side == "robin" else ESP_DIR
    OUT.say(f"\n== Build {env}")
    code, _ = run([pio_exe(), "run", "-d", proj, "-e", env])
    if code != 0:
        raise InstallError(f"the {env} build failed: install.log has the compiler output")
    image = proj / ".pio" / "build" / env / "firmware.bin"
    loader = CONTROLLERS.get(env, {}).get("loader") if side == "robin" else None
    if not loader:
        return image
    OUT.say(f"\n== Build the OAFE loader ({loader})")
    code, _ = run([pio_exe(), "run", "-d", LOADER_DIR, "-e", loader])
    if code != 0:
        raise InstallError(f"the {loader} build failed: install.log has the compiler output")
    full = image.with_name(f"robin-{env}-full.bin")
    if OUT.dry_run:
        return full
    sys.path.insert(0, str(ROOT / "tools"))
    import robin_image
    try:
        data = robin_image.combine((LOADER_DIR / ".pio" / "build" / loader / "firmware.bin").read_bytes(), image.read_bytes())
    except (robin_image.ImageError, OSError) as e:
        raise InstallError(f"loader + app image: {e}")
    full.write_bytes(data)
    OUT.step(f"loader + app image {full.name}", f"{len(data)} bytes")
    return full


def openocd_cmd(env):
    """OpenOCD up to the target config; a board that turns SWD off (swd_off) is reached under reset."""
    scripts = CORE_DIR / "packages" / "tool-openocd" / "openocd" / "scripts"
    cmd = [openocd_exe(), "-s", scripts, "-f", "interface/stlink.cfg", "-c", "transport select swd",
           "-f", f"target/{CONTROLLERS[env]['target']}.cfg"]
    if CONTROLLERS[env].get("swd_off"):
        cmd += ["-c", "reset_config srst_only srst_nogate connect_assert_srst"]
    return cmd


def stlink_probe(env):
    """Reads the ST-Link's target voltage without touching the flash. Returns the volts; raises when unsafe."""
    cmd = openocd_cmd(env) + ["-c", "init; shutdown"]
    if OUT.dry_run:
        run(cmd)  # printed only
        return None
    code, out = run(cmd, mutating=False, capture=True)
    volts = parse_target_voltage(out)
    if volts is None:
        raise InstallError("no ST-Link found (or it reports no target voltage): plug the ST-Link into USB and the "
                           "board's SWD header, close other flashing tools, then run again")
    OUT.say(f"  ST-Link target voltage: {volts:.2f} V")
    if volts < MIN_TARGET_VOLTS:
        raise InstallError(f"target voltage {volts:.2f} V is below {MIN_TARGET_VOLTS} V: switch on the board's 12/24 V "
                           "supply (the ST-Link alone back-powers it at ~2 V), then run again")
    if code != 0:
        if CONTROLLERS[env].get("swd_off"):
            raise InstallError("the ST-Link sees the supply but the chip does not answer. This board turns SWD off once "
                               "OAFE runs, so OpenOCD connects under reset: wire the board's NRST (RST) pin to the "
                               "ST-Link's RST as well as SWDIO, SWCLK and GND, or flash by SD card. install.log has "
                               "OpenOCD's output")
        raise InstallError("the ST-Link sees the supply but the chip does not answer: check the SWD wiring (SWDIO, "
                           "SWCLK, GND), then run again. install.log has OpenOCD's output")
    return volts


def flash_robin(env, image, asker, from_release=False):
    info = CONTROLLERS[env]
    offset = install_offset(env)
    OUT.say(f"\n== Flash the controller ({info['name']}) at 0x{offset:08X}")
    if info.get("loader"):
        OUT.say("  Loader + app in one image: from now on the phone updates this board over the Link\n"
                "  (Settings > Update > OAFE Drive).")
    if info["sd_file"]:
        how = asker.choose("This board has a vendor SD-card bootloader. How do you want to flash it?",
                           [("sd", f"SD card: copy the image as {info['sd_file']} (keeps the bootloader, no ST-Link)"),
                            ("stlink", f"ST-Link at 0x{offset:08X} (behind the bootloader, which stays)")], "sd")
        if how == "sd":
            OUT.say(f"  1. Copy {image}\n     to the root of a FAT32 microSD card as {info['sd_file']}.\n"
                    "  2. Power the board off, insert the card, power on: the bootloader flashes it (about 10 s) and\n"
                    "     renames the file (e.g. to FIRMWARE.CUR). 3. Remove the card.")
            return
    OUT.say("  The board must be on its own 12/24 V supply: the ST-Link alone back-powers it at ~2 V. Wire only SWDIO,\n"
            "  SWCLK and GND: with the ST-Link's 3V3 pin wired too, the voltage check below reads 3.3 V even with the\n"
            "  supply off, so it cannot catch that.")
    if not asker.yes("Is the 12/24 V supply on (the board's power LED lit) and the ST-Link on SWD, its 3V3 pin not wired?",
                     True):
        raise InstallError("controller not flashed")
    stlink_probe(env)
    # OpenOCD directly: a release image, a board whose SWD is off (pio's upload does not connect under reset), or loader +
    # app (pio's upload writes the app alone at its own offset)
    if from_release or info.get("swd_off") or info.get("loader"):
        img = str(image).replace("\\", "/")
        code, out = run(openocd_cmd(env) + ["-c", f"program {{{img}}} 0x{offset:08X} verify reset; shutdown"],
                        capture=True)
    else:
        code, out = run([pio_exe(), "run", "-d", ROBIN_DIR, "-e", env, "-t", "upload"])
    if code != 0:
        raise InstallError("flashing failed: install.log has OpenOCD's output (check the supply and the SWD wiring)")
    if not OUT.dry_run and "Verified OK" not in out:
        OUT.say("  WARNING: OpenOCD did not print 'Verified OK'; check install.log.")
    OUT.step("controller flashed and verified", "dry-run" if OUT.dry_run else "OK")


def esp_ports():
    try:
        from serial.tools import list_ports
    except ImportError:
        return []
    # USB ports only: built-in UARTs (COM1, /dev/ttyS*) have no USB id and are never the ESP32.
    return sorted((p for p in list_ports.comports() if p.vid), key=lambda p: (p.vid not in ESP_VIDS, p.device))


def pick_port(asker, given):
    if given:
        return given
    ports = esp_ports()
    esp = [p for p in ports if p.vid in ESP_VIDS]
    for p in ports:
        kind = "ESP32-S3 native USB" if p.vid in ESP_VIDS else OTHER_VIDS.get(p.vid, p.description or "serial port")
        OUT.say(f"    {p.device}: {kind}" + (f" (USB {p.vid:04X}:{p.pid:04X})" if p.vid else ""))
    if not ports:
        raise InstallError("no serial port found: connect the ESP32's USB-C (the port marked USB / OTG, not the link "
                           "cable) with a data cable; if it still does not show, hold BOOT, tap RESET, release BOOT")
    default = (esp[0] if esp else ports[0]).device
    if not asker.interactive:
        if len(esp) != 1:
            raise InstallError(f"{len(esp)} ESP32-S3 USB ports found: name the port with --port")
        return default
    return asker.ask("ESP32 serial port", default, lambda v: str(v).strip())


def flash_esp(image, asker, port, from_release=False):
    OUT.say("\n== Flash OAFE Link (ESP32)")
    OUT.say("  Unplug the controller <-> ESP32 cable while the ESP32's own USB is connected (two supplies, one board).")
    if asker.interactive:
        try:
            input("  Press Enter when the link cable is unplugged and the ESP32's USB is in... ")
        except EOFError:
            raise InstallError("no terminal input")
    port = pick_port(asker, port)
    if from_release:
        blank = CACHE_DIR / "otadata-blank.bin"
        if not OUT.dry_run:
            CACHE_DIR.mkdir(parents=True, exist_ok=True)
            blank.write_bytes(b"\xff" * ESP_OTADATA_SIZE)
        # App only, into app0, and a blank otadata so the bootloader boots app0 (an OTA-updated bridge may run app1).
        code, _ = run([esptool_exe(), "--chip", "esp32s3", "--port", port, "--baud", "460800",
                       "write-flash", f"0x{ESP_OTADATA_OFFSET:x}", blank, f"0x{ESP_APP_OFFSET:x}", image])
    else:
        code, _ = run([pio_exe(), "run", "-d", ESP_DIR, "-e", "esp32s3cam", "-t", "upload", "--upload-port", port])
    if code != 0:
        raise InstallError("upload failed: hold BOOT, tap RESET, release BOOT and run again (install.log has the output)")
    OUT.step("OAFE Link flashed", "dry-run" if OUT.dry_run else "OK")


def wifi_help(a):
    host = c_unstring(parse_defines(BRIDGE_DEFAULTS.read_text(encoding="utf-8")).get("OAFE_MDNS_HOST", ('"oafe"', True))[0])
    pw = f"{PUBLIC_AP_PASS} (the public default: change it in the app)" if a["ap_pass"] == PUBLIC_AP_PASS else "the password you chose"
    OUT.say(f"\n  Plug the controller <-> ESP32 cable back in and power the mount. On the phone, join the WiFi\n"
            f"  \"{a['ap_ssid']}\" (password: {pw}) and open http://{host}.local (or http://192.168.4.1).")
    if a.get("lat") is not None:
        OUT.say(f"  Site: enter {a['lat']}, {a['lon'] if a['lon'] is not None else '?'} in the app (Site) if the phone"
                " gives no GPS.")


# ════ Release images ══════════════════════════════════════════════════════════════════════════════════════════════
def _tls():
    """Certificates for HTTPS: certifi when present (comes with PlatformIO; python.org's macOS Python has none of its own)."""
    import ssl
    try:
        import certifi
        return ssl.create_default_context(cafile=certifi.where())
    except ImportError:
        return ssl.create_default_context()


def fetch_release(want, fresh=False):
    """Downloads the latest release's assets into .installer-cache/<tag>/<sha256 prefix>/<name> (GitHub's asset digest,
    when it gives one) and returns ({name: path}, tag). A cached file whose hash no longer matches, or every file with
    fresh=True, is downloaded again; a download that does not match the digest is refused."""
    req = urllib.request.Request(f"https://api.github.com/repos/{REPO}/releases/latest",
                                 headers={"Accept": "application/vnd.github+json", "User-Agent": "oafe-installer"})
    with urllib.request.urlopen(req, timeout=30, context=_tls()) as r:
        rel = json.load(r)
    tag = rel["tag_name"]
    assets = {a["name"]: a for a in rel.get("assets", [])}
    out = {}
    dest = CACHE_DIR / re.sub(r"[^A-Za-z0-9._-]", "_", tag)
    for name in want:
        if name not in assets:
            raise InstallError(f"release {tag} has no {name} (an older release: build from source instead, without "
                               "--release)")
        digest = str(assets[name].get("digest") or "")
        sha = digest[7:].lower() if digest.startswith("sha256:") else None
        path = dest / (sha[:16] if sha else "no-digest") / name
        if path.exists() and (fresh or (sha and sha256_file(path) != sha)):
            if not OUT.dry_run:
                path.unlink()
        if fresh or not path.exists():
            OUT.say(f"  downloading {name} ({tag})")
            if OUT.dry_run:
                out[name] = path
                continue
            req = urllib.request.Request(assets[name]["browser_download_url"], headers={"User-Agent": "oafe-installer"})
            with urllib.request.urlopen(req, timeout=120, context=_tls()) as r:
                data = r.read()
            if sha and hashlib.sha256(data).hexdigest() != sha:
                raise InstallError(f"{name}: the download does not match the release's SHA-256: not used")
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        out[name] = path
    OUT.say(f"  release {tag}")
    return out, tag


def sha256_file(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def _signer():
    """tools/sign_release.py (its checks and the public key in firmware/common/oafe_loader/src/OafeReleaseKey.hpp)."""
    sys.path.insert(0, str(ROOT / "tools"))
    try:
        import sign_release
    except SystemExit as e:  # no `cryptography` package
        raise InstallError(f"signature check: {e}")
    return sign_release


def release_version(tag):
    return str(tag).lstrip("vV")


def verify_bridge_image(path, sig_path=None, tag=None):
    """Checks the bridge image's .sig against the public key in OafeReleaseKey.hpp (tools/sign_release.py's own check)
    and, with a tag, that it is that release's version."""
    sr = _signer()
    try:
        data = Path(path).read_bytes()
        ver, sig = sr.read_sig(sig_path or str(path) + ".sig")
        found = sr.VERSION_RE.findall(data) or re.findall(rb"OAE_BRIDGE_VERSION=([0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3})\x00", data)
        if len(found) != 1 or found[0].decode() != ver:
            raise InstallError(f"{Path(path).name}: the image's version marker does not match its signature ({ver})")
        if tag is not None and ver != release_version(tag):
            raise InstallError(f"{Path(path).name}: signed as {ver}, the release is {tag}: not flashed")
        if not sr.verify_bytes(sr.firmware_public(), data, sig, ver):
            raise InstallError(f"{Path(path).name}: BAD signature: not flashed")
        return ver
    except SystemExit as e:
        raise InstallError(f"signature check: {e}")
    except (OSError, ValueError) as e:
        raise InstallError(f"signature check: {e}")


def verify_robin_image(path, sig_path, tag, app_at=None):
    """Checks the Robin's release image before it is flashed: a plausible STM32 image for 0x08000000 that fits the
    flash, with app_at its app part (loader + app: the OAFH header, length, vectors and CRC, tools/robin_image.py), and
    its .sig (tools/sign_release.py, domain "oafe-robin ") from the release key, signed as this release's version (an
    older signed image cannot pass as the latest)."""
    sr = _signer()
    name = Path(path).name
    try:
        data = Path(path).read_bytes()
        problem = sr.stm32_image_problem(data)
        if not problem and app_at is not None:
            sys.path.insert(0, str(ROOT / "tools"))
            import robin_image
            problem = robin_image.check(data[app_at:], 3001)
        if problem:
            raise InstallError(f"{name}: not a Robin E3 image ({problem}): not flashed")
        ver, sig = sr.read_sig(sig_path)
        if ver != release_version(tag):
            raise InstallError(f"{name}: signed as {ver}, the release is {tag}: not flashed")
        if not sr.verify_bytes(sr.firmware_public(), data, sig, ver, sr.ROBIN_DOMAIN):
            raise InstallError(f"{name}: BAD signature: not flashed")
        return ver
    except SystemExit as e:
        raise InstallError(f"signature check: {e}")
    except (OSError, ValueError) as e:
        raise InstallError(f"signature check: {e}")


def check_release(files, tag, sides):
    """Every image of the chosen sides verified; returns [(name, version)]. Raises InstallError on the first failure."""
    done = []
    if "robin" in sides:
        done.append((REL_ROBIN, verify_robin_image(files[REL_ROBIN], files[REL_ROBIN + ".sig"], tag, app_at=0x4000)))
    if "esp32" in sides:
        done.append((REL_BRIDGE, verify_bridge_image(files[REL_BRIDGE], files[REL_BRIDGE + ".sig"], tag)))
    return done


# ════ Main ════════════════════════════════════════════════════════════════════════════════════════════════════════
SECRET_NAME_RE = re.compile(r"PASS|KEY|SECRET|TOKEN", re.I)


def change_line(name, old, new):
    """One summary line. Password / key options never show a value, old or new."""
    if SECRET_NAME_RE.search(name):
        return f"    {name}: " + ("(set)" if old is None else "(changed)")
    return f"    {name}: {old if old is not None else '(unset)'} -> {new}"


def write_configs(a, sides, asker):
    """Shows what changes, asks, backs up and writes. Returns True when written (or nothing to write)."""
    plan = []
    if "robin" in sides:
        env = a["controller"]
        example, orig = robin_texts(env)
        local, retired = drop_retired(orig)
        values, path = robin_values(a, example), robin_paths(env)[1]
        if local is not None and not is_override_file(local, env):
            OUT.say(f"\n  {path.relative_to(ROOT)} is a full copy of the example (an older installer or a manual copy):\n"
                    "  later fixes to the example never reach it. It can become a small file that includes the example\n"
                    "  and keeps only your differences (the old file is backed up first).")
            if asker.interactive and asker.yes("Convert it?", True):
                text, changes = robin_override_text(env, example, values, local)
                plan.append((path, text, retired + changes + [("(converted to include the example)", None, "")], None))
            else:
                OUT.say("  Kept as a full copy (edited in place).")
                text, changes = apply_values(local, values)
                if changes or retired:
                    plan.append((path, text, retired + changes, None))
        else:
            text, changes = robin_override_text(env, example, values, local)
            if changes or retired or (orig is not None and text != orig):
                plan.append((path, text, retired + changes, None))
    if "esp32" in sides:
        local = BRIDGE_LOCAL.read_text(encoding="utf-8") if BRIDGE_LOCAL.exists() else ""
        for name, (value, _) in parse_defines(local).items():
            if SECRET_NAME_RE.search(name):
                OUT.secret(c_unstring(value))  # backstop: an old password never reaches the screen or the log
        text, changes = bridge_text(a, BRIDGE_DEFAULTS.read_text(encoding="utf-8"), local)
        if changes:
            plan.append((BRIDGE_LOCAL, text, changes, 0o600))
    elif "robin" in sides:
        # Robin <-> bridge parity: exactly one side drives focus and answers :F... The bridge's file follows the answer
        # (only that line changes); its image needs a rebuild and flash to apply it.
        local = BRIDGE_LOCAL.read_text(encoding="utf-8") if BRIDGE_LOCAL.exists() else ""
        want = {"OAFE_FOCUS_ON_BRIDGE": "1" if a["focus_on_bridge"] else "0"}
        have = {k: v for k, (v, act) in parse_defines(local).items() if act}
        dflt = parse_defines(BRIDGE_DEFAULTS.read_text(encoding="utf-8"))
        cur = have.get("OAFE_FOCUS_ON_BRIDGE", dflt.get("OAFE_FOCUS_ON_BRIDGE", ("1", True))[0])
        if not same_value(cur, want["OAFE_FOCUS_ON_BRIDGE"]):
            text = set_define(local or BRIDGE_LOCAL_HEAD, "OAFE_FOCUS_ON_BRIDGE", want["OAFE_FOCUS_ON_BRIDGE"])
            plan.append((BRIDGE_LOCAL, text, [("OAFE_FOCUS_ON_BRIDGE", cur, want["OAFE_FOCUS_ON_BRIDGE"])], 0o600))
            OUT.say("  Note: focus moves between the controller and the Link: rebuild and flash the ESP32 too "
                    "(install --target esp32), or both or neither will answer the focus commands.")
    OUT.say("\n== Configuration")
    if not plan:
        OUT.say("  Your config files already hold these answers: nothing to write.")
        return True
    for path, _, changes, _ in plan:
        OUT.say(f"  {path.relative_to(ROOT)}" + ("" if path.exists() else " (new)"))
        for name, old, new in changes:
            OUT.say(change_line(name, old, new) if not name.startswith("(") else f"    {name}")
        if not changes:
            OUT.say("    (installer block tidied, same values)")
    if a.get("lat") is not None:
        OUT.say("  Note: the controller has no compile-time site; the latitude sets NORTHERN_HEMISPHERE only.")
    if not asker.yes("Write these files (existing ones are backed up first)?", True):
        OUT.say("  Nothing written.")
        return False
    for path, text, _, mode in plan:
        b = backup_file(path)
        if b:
            OUT.say(f"  backup: {Path(b).relative_to(ROOT)}")
        safe_write(path, text, mode)
    safe_write(ANSWERS_PATH, json.dumps(public_answers(a), indent=2) + "\n")
    OUT.step("config files written", "dry-run" if OUT.dry_run else "OK")
    return True


def check_configs():
    OUT.say("\n== Config files")
    for env in CONTROLLERS:
        local = robin_paths(env)[1]
        if local.exists():
            full = not is_override_file(local.read_text(encoding="utf-8"), env)
            OUT.step(f"{local.relative_to(ROOT)}", "full copy" if full else "present",
                     "a full copy of the example: run the installer to make it include the example" if full else None)
    OUT.step(f"{BRIDGE_LOCAL.relative_to(ROOT)}", "present" if BRIDGE_LOCAL.exists() else "not yet",
             None if BRIDGE_LOCAL.exists() else "the Link builds with Configuration_bridge.hpp's defaults")


def load_answers_file(path):
    try:
        data = json.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, ValueError) as e:
        raise InstallError(f"cannot read {path}: {e}")
    if not isinstance(data, dict):
        raise InstallError(f"{path}: expected a JSON object")
    return data


def main(argv=None):
    global OUT
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--dry-run", action="store_true")
    ap.add_argument("--target", choices=["drive", "link", "both", "robin", "esp32"],
                    help="drive (the controller), link (the ESP32) or both; robin/esp32 are the old names")
    ap.add_argument("--defaults", action="store_true")
    ap.add_argument("--config")
    ap.add_argument("--build-only", action="store_true")
    ap.add_argument("--flash", action="store_true", help="unattended runs (--defaults/--config) flash only with this")
    ap.add_argument("--release", action="store_true")
    ap.add_argument("--port")
    args = ap.parse_args(argv)
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(errors="replace")  # a console code page without box-drawing or accents must not crash us
        except (AttributeError, ValueError):
            pass

    OUT = Out(dry_run=args.dry_run or args.check, log_path=None if args.check else LOG_PATH)
    if args.check:
        OUT.dry_run = False  # --check runs only read-only steps and installs nothing
    interactive = not (args.defaults or args.config) and sys.stdin.isatty()
    asker = Asker(interactive)
    OUT.say(f"OAFE installer ({platform.system()} {platform.machine()}, repo {ROOT})" + ("  [dry run]" if args.dry_run else ""))
    for line in os_warnings():
        OUT.say(f"  WARNING: {line}")

    try:
        if args.check:
            ok = tools_step(["robin", "esp32"], "robin_e3", install=False, ask_yes=asker.sudo_ok)
            check_configs()
            OUT.say("\nAll checks passed." if ok else "\nSome checks FAILED: run the installer without --check to fix them.")
            return 0 if ok else 1

        if not interactive and not (args.defaults or args.config):
            # No terminal (an IDE task, a pipe, cron): nobody could say yes to the file writes.
            raise InstallError("no terminal to ask on: run it in a terminal, or unattended with --defaults or "
                               "--config FILE")
        file_answers = load_answers_file(args.config) if args.config else {}
        saved = load_answers_file(ANSWERS_PATH) if ANSWERS_PATH.exists() and not args.config else {}
        if args.target:
            target = args.target
        elif interactive:
            OUT.say("\nWhich boards do you want to set up?")
            target = asker.choose("Boards", [("both", "Both: OAFE Drive (controller) and OAFE Link (ESP32)"),
                                             ("robin", "OAFE Drive (controller) only"), ("esp32", "OAFE Link (ESP32) only")], "both")
        else:
            target = file_answers.pop("target", "both")
        file_answers.pop("target", None)
        target = {"drive": "robin", "link": "esp32"}.get(target, target)  # the new names; robin/esp32 still work
        sides = ["robin", "esp32"] if target == "both" else [target]

        controller = file_answers.get("controller") or saved.get("controller") or "robin_e3"
        bridge = file_answers.get("bridge") or saved.get("bridge") or "esp32s3cam"
        if controller not in CONTROLLERS or bridge not in BRIDGES:
            raise InstallError(f"unknown board: controller {controller!r} (one of {', '.join(CONTROLLERS)}), "
                               f"bridge {bridge!r} (one of {', '.join(BRIDGES)})")

        if not tools_step(sides, controller, install=True, ask_yes=asker.sudo_ok):
            raise InstallError("fix the FAILED tools above, then run again (re-running is safe)")

        if args.release:
            return release_flow(sides, controller, asker, args)

        d = defaults_for(controller, bridge)
        for k in ("lat", "lon"):
            d[k] = saved.get(k)
        for k, v in file_answers.items():
            d[k] = v
        if file_answers.get("controller") and file_answers["controller"] != "robin_e3":
            d.update({k: v for k, v in defaults_for(file_answers["controller"], bridge).items() if k not in file_answers})
        raw = ask_answers(asker, d, sides)
        a, errors = validate(raw)
        if errors:
            raise InstallError("invalid answers:\n    " + "\n    ".join(errors))
        for k in SECRET_KEYS:
            OUT.secret(a[k])
        if not write_configs(a, sides, asker):
            return 1

        images = {}
        for side in sides:
            env = a["controller"] if side == "robin" else a["bridge"]
            images[side] = build(side, env)
        if args.build_only or (not interactive and not args.flash):
            OUT.say("\nBuilt" + (" (--build-only)" if args.build_only else " (unattended runs flash only with --flash)")
                    + ": " + ", ".join(str(p) for p in images.values()))
            return 0
        flash_sides = sides
        if interactive and len(sides) == 2:
            pick = asker.choose("Flash which board now?", [("both", "Both"), ("robin", "Controller only"),
                                                           ("esp32", "ESP32 only"), ("none", "None (built only)")], "both")
            flash_sides = [] if pick == "none" else ["robin", "esp32"] if pick == "both" else [pick]
        if "robin" in flash_sides:
            flash_robin(a["controller"], images["robin"], asker)
        if "esp32" in flash_sides:
            flash_esp(images["esp32"], asker, args.port)
            wifi_help(a)
        OUT.say("\nDone.")
        return 0
    except InstallError as e:
        OUT.say(f"\nFAILED: {e}")
        return 1
    except KeyboardInterrupt:
        OUT.say("\nStopped.")
        return 130


def release_flow(sides, controller, asker, args):
    """Latest GitHub release images instead of a build: stock configuration only."""
    OUT.say("\n== Latest release images")
    OUT.say("  Release images are built with the committed defaults: your config answers do NOT apply to them.")
    if "robin" in sides and controller != "robin_e3":
        raise InstallError(f"the release's controller image is for the Robin E3 only; build {controller} instead "
                           "(run without --release)")
    want = ([REL_ROBIN, REL_ROBIN + ".sig"] if "robin" in sides else []) + \
        ([REL_BRIDGE, REL_BRIDGE + ".sig"] if "esp32" in sides else [])
    files, tag = fetch_release(want)
    if not OUT.dry_run:
        try:
            checked = check_release(files, tag, sides)
        except InstallError as e:  # a damaged cache or download: once more from GitHub, then give up
            OUT.say(f"  {e}\n  downloading again")
            files, tag = fetch_release(want, fresh=True)
            checked = check_release(files, tag, sides)
        for name, ver in checked:
            OUT.step(f"{name} signature (version {ver})", "OK")
    if args.build_only or (not asker.interactive and not args.flash):
        OUT.say("  Downloaded and checked, not flashed (--build-only, or an unattended run without --flash).")
        return 0
    if "robin" in sides:
        flash_robin("robin_e3", files[REL_ROBIN], asker, from_release=True)
    if "esp32" in sides:
        OUT.say("  The release has the app image only: this works on an ESP32 that already runs OAFE Link (bootloader and\n"
                "  partition table in place). A new ESP32 needs one build-and-flash run first (without --release).")
        if not asker.yes("Does this ESP32 already run OAFE?", False):
            raise InstallError("build and flash the ESP32 once without --release")
        flash_esp(files[REL_BRIDGE], asker, args.port, from_release=True)
        a = defaults_for(controller, "esp32s3cam", bridge_local_text="")
        wifi_help(a)
    OUT.say("\nDone.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
