#!/usr/bin/env python3
"""Push a release image to a running OAC Iris over WiFi, or trigger its updates (docs/releasing.md "Developer flashing").

Iris takes only images it would take from the phone page: release-signed ones (the .bin with its .sig) on an
official Iris, and a Motus image only through the OAC loader (signed, for its board). A custom (unsigned)
build never goes this way: flash Iris over its USB port (pio run -e esp32s3cam -t upload) and Motus with the
ST-Link (tools/installer.py, or pio run -e robin_e3 -t upload). A custom Iris refuses every WiFi update ("custom").

  python tools/ota.py [--host oac.local] status
  python tools/ota.py iris iris-firmware.bin [--sig iris-firmware.bin.sig] [--downgrade]
  python tools/ota.py motus motus-robin_e3-firmware.bin [--sig ...sig] [--install] [--downgrade]
  python tools/ota.py github iris|motus [--downgrade]    the channel's latest release, downloaded by Iris
  python tools/ota.py channel stable|beta
  python tools/ota.py check

Standard library only. Uses plain HTTP to Iris (http://oac.local or the address the phone page shows).
"""
import argparse
import http.client
import json
import re
import sys
import time

SIG = re.compile(r"^\d{1,3}\.\d{1,3}\.\d{1,3}(?:-beta\.[1-9]\d{0,2})?:[0-9a-fA-F]{128}$")


class OtaError(Exception):
    pass


def request(host, method, path, body=None, ctype="application/json", timeout=120):
    c = http.client.HTTPConnection(host, 80, timeout=timeout)
    headers = {"Content-Type": ctype} if body is not None else {}
    c.request(method, path, body=body, headers=headers)
    r = c.getresponse()
    data = r.read()
    c.close()
    try:
        j = json.loads(data.decode("utf-8") or "{}")
    except ValueError:
        j = {}
    return r.status, j


def post_json(host, path, obj):
    return request(host, "POST", path, json.dumps(obj).encode())


def read_sig(path):
    text = open(path, encoding="ascii").read().strip()
    if not SIG.match(text):
        raise OtaError(f"{path}: not a release .sig file (<version>:<128 hex digits>)")
    return text


def check(status, j, what):
    if status not in (200, 202) or not j.get("ok", False):
        err = j.get("error", status)
        hint = {"custom": "Iris is a custom build: flash it over USB (pio run -e esp32s3cam -t upload)",
                "older": "not newer than the installed version: add --downgrade",
                "mount busy": "the mount moves or a session runs: stop it and try again",
                "offline": "Iris has no internet: join it to a hotspot first"}.get(str(err), "")
        raise OtaError(f"{what}: refused: {err}" + (f" ({hint})" if hint else ""))


def wait(host, path, running, label):
    while True:
        time.sleep(1)
        try:
            _, j = request(host, "GET", path, timeout=10)
        except OSError:
            print(f"{label}: no answer (rebooting?)")
            return {}
        phase = j.get("phase", "?")
        print(f"\r{label}: {phase} {j.get('percent', '')}  ", end="", flush=True)
        if phase not in running:
            print()
            return j


def cmd_status(a):
    for p in ("/api/update", "/api/motus/update"):
        s, j = request(a.host, "GET", p, timeout=10)
        print(p, s, json.dumps(j, indent=1))


def cmd_iris(a):
    sig = read_sig(a.sig or a.image + ".sig")
    data = open(a.image, "rb").read()
    q = "/api/update?target=app&sig=" + sig + ("&downgrade=1" if a.downgrade else "")
    print(f"uploading {len(data)} bytes to {a.host} ...")
    check(*request(a.host, "POST", q, data, "application/octet-stream", timeout=300), "Iris upload")
    print("Iris: signed and selected; it restarts once the mount is quiet")


def cmd_motus(a):
    sig = read_sig(a.sig or a.image + ".sig")
    data = open(a.image, "rb").read()
    print(f"saving {len(data)} bytes to Iris's card ...")
    check(*request(a.host, "POST", "/api/motus/update?sig=" + sig, data, "application/octet-stream", timeout=300),
          "Motus upload")
    j = wait(a.host, "/api/motus/update", ("verifying",), "Motus")
    if j.get("phase") == "failed":
        raise OtaError(f"Motus: {j.get('error')}")
    if not a.install:
        print("Motus: on the card; install it with --install or from the phone page (Settings > Update > OAC Motus)")
        return
    body = {"install": "card"}
    if a.downgrade:
        body["downgrade"] = True
    check(*post_json(a.host, "/api/motus/update", body), "Motus install")
    j = wait(a.host, "/api/motus/update",
             ("verifying", "backup", "entering", "sync", "writing", "finishing", "starting", "readback"), "Motus")
    print("Motus:", j.get("phase"), j.get("error", ""), "backup:", j.get("backup", ""), "diff:", j.get("diff", []))


def github_request(target, downgrade):
    """(API path, body) of a GitHub install for a part name: /api/update for Iris, /api/motus/update for Motus."""
    if target == "iris":
        body = {"github": "latest"}
        path = "/api/update"
    elif target == "motus":
        body = {"install": "github"}
        path = "/api/motus/update"
    else:
        raise OtaError(f"unknown part {target!r}")
    if downgrade:
        body["downgrade"] = True
    return path, body


def cmd_github(a):
    path, body = github_request(a.target, a.downgrade)
    if a.target == "iris":
        check(*post_json(a.host, path, body), "Iris install")
        wait(a.host, path, ("checking", "downloading", "verifying"), "Iris")
    else:
        check(*post_json(a.host, path, body), "Motus install")
        wait(a.host, path, ("checking", "downloading", "verifying", "backup", "entering", "sync",
                            "writing", "finishing", "starting", "readback"), "Motus")


def cmd_channel(a):
    s, j = post_json(a.host, "/api/update", {"channel": a.channel})
    check(s, j, "channel")
    print("channel:", a.channel)


def cmd_check(a):
    check(*post_json(a.host, "/api/update", {"check": True}), "check")
    j = wait(a.host, "/api/update", ("checking",), "Iris")
    print("Iris: current", j.get("current"), "latest", j.get("latest"), "channel", j.get("channel"))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--host", default="oac.local", help="Iris (default oac.local)")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("status")
    b = sub.add_parser("iris", help="upload a signed OAC Iris image (iris-firmware.bin)")
    b.add_argument("image")
    b.add_argument("--sig")
    b.add_argument("--downgrade", action="store_true")
    r = sub.add_parser("motus", help="upload a signed OAC Motus image to Iris's card")
    r.add_argument("image")
    r.add_argument("--sig")
    r.add_argument("--install", action="store_true")
    r.add_argument("--downgrade", action="store_true")
    g = sub.add_parser("github")
    g.add_argument("target", choices=("iris", "motus"))
    g.add_argument("--downgrade", action="store_true")
    c = sub.add_parser("channel")
    c.add_argument("channel", choices=("stable", "beta"))
    sub.add_parser("check")
    a = ap.parse_args(argv)
    try:
        cmds = {"status": cmd_status, "iris": cmd_iris, "motus": cmd_motus, "github": cmd_github, "channel": cmd_channel,
                "check": cmd_check}
        cmds[a.cmd](a)
    except (OtaError, OSError) as e:
        sys.exit(f"ota: {e}")


if __name__ == "__main__":
    main()
