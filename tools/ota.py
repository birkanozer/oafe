#!/usr/bin/env python3
"""Push a release image to a running OAFE Link over WiFi, or trigger its updates (docs/releasing.md "Developer flashing").

The bridge takes only images it would take from the phone page: release-signed ones (the .bin with its .sig) on an
official bridge, and the Robin image only through the OAFE loader (signed, for the Robin's board). A custom (unsigned)
build never goes this way: flash the bridge over its USB port (pio run -e esp32s3cam -t upload) and the Robin with the
ST-Link (tools/installer.py, or pio run -e robin_e3 -t upload). A custom bridge refuses every WiFi update ("custom").

  python tools/ota.py [--host oafe.local] status
  python tools/ota.py bridge bridge-firmware.bin [--sig bridge-firmware.bin.sig] [--downgrade]
  python tools/ota.py robin robin-robin_e3-firmware.bin [--sig ...sig] [--install] [--downgrade]
  python tools/ota.py github bridge|robin [--downgrade]    the channel's latest release, downloaded by the bridge
  python tools/ota.py channel stable|beta
  python tools/ota.py check

Standard library only. Uses plain HTTP to the bridge (http://oafe.local or the address the phone page shows).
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
        hint = {"custom": "the Link is a custom build: flash it over USB (pio run -e esp32s3cam -t upload)",
                "older": "not newer than the installed version: add --downgrade",
                "mount busy": "the mount moves or a session runs: stop it and try again",
                "offline": "the Link has no internet: join it to a hotspot first"}.get(str(err), "")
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


# The two parts and their names: OAFE Link (was "bridge") and OAFE Drive (was "robin"). Every command maps its name here
# and nothing falls through to a default part.
PARTS = {"link": "link", "bridge": "link", "drive": "drive", "robin": "drive"}


def part(name):
    """"link" or "drive" for a part name (new or old); OtaError for anything else."""
    try:
        return PARTS[name]
    except KeyError:
        raise OtaError(f"unknown part {name!r} (link or drive)") from None


def cmd_status(a):
    for p in ("/api/update", "/api/robin/update"):
        s, j = request(a.host, "GET", p, timeout=10)
        print(p, s, json.dumps(j, indent=1))


def cmd_bridge(a):
    sig = read_sig(a.sig or a.image + ".sig")
    data = open(a.image, "rb").read()
    q = "/api/update?target=app&sig=" + sig + ("&downgrade=1" if a.downgrade else "")
    print(f"uploading {len(data)} bytes to {a.host} ...")
    check(*request(a.host, "POST", q, data, "application/octet-stream", timeout=300), "Link upload")
    print("Link: signed and selected; it restarts once the mount is quiet")


def cmd_robin(a):
    sig = read_sig(a.sig or a.image + ".sig")
    data = open(a.image, "rb").read()
    print(f"saving {len(data)} bytes to the Link's card ...")
    check(*request(a.host, "POST", "/api/robin/update?sig=" + sig, data, "application/octet-stream", timeout=300),
          "Drive upload")
    j = wait(a.host, "/api/robin/update", ("verifying",), "Drive")
    if j.get("phase") == "failed":
        raise OtaError(f"Drive: {j.get('error')}")
    if not a.install:
        print("Drive: on the card; install it with --install or from the phone page (Settings > Update > OAFE Drive)")
        return
    body = {"install": "card"}
    if a.downgrade:
        body["downgrade"] = True
    check(*post_json(a.host, "/api/robin/update", body), "Drive install")
    j = wait(a.host, "/api/robin/update",
             ("verifying", "backup", "entering", "sync", "writing", "finishing", "starting", "readback"), "Drive")
    print("Drive:", j.get("phase"), j.get("error", ""), "backup:", j.get("backup", ""), "diff:", j.get("diff", []))


def github_request(target, downgrade):
    """(API path, body) of a GitHub install for a part name: /api/update for the Link, /api/robin/update for the Drive."""
    p = part(target)
    if p == "link":
        body = {"github": "latest"}
        path = "/api/update"
    elif p == "drive":
        body = {"install": "github"}
        path = "/api/robin/update"
    else:  # PARTS holds only the two
        raise OtaError(f"unknown part {target!r}")
    if downgrade:
        body["downgrade"] = True
    return path, body


def cmd_github(a):
    path, body = github_request(a.target, a.downgrade)
    if part(a.target) == "link":
        check(*post_json(a.host, path, body), "Link install")
        wait(a.host, path, ("checking", "downloading", "verifying"), "Link")
    else:
        check(*post_json(a.host, path, body), "Drive install")
        wait(a.host, path, ("checking", "downloading", "verifying", "backup", "entering", "sync",
                            "writing", "finishing", "starting", "readback"), "Drive")


def cmd_channel(a):
    s, j = post_json(a.host, "/api/update", {"channel": a.channel})
    check(s, j, "channel")
    print("channel:", a.channel)


def cmd_check(a):
    check(*post_json(a.host, "/api/update", {"check": True}), "check")
    j = wait(a.host, "/api/update", ("checking",), "Link")
    print("Link: current", j.get("current"), "latest", j.get("latest"), "channel", j.get("channel"))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--host", default="oafe.local", help="the Link (default oafe.local)")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("status")
    b = sub.add_parser("link", aliases=["bridge"], help="upload a signed OAFE Link image (bridge-firmware.bin)")
    b.add_argument("image")
    b.add_argument("--sig")
    b.add_argument("--downgrade", action="store_true")
    r = sub.add_parser("drive", aliases=["robin"], help="upload a signed OAFE Drive image to the Link's card")
    r.add_argument("image")
    r.add_argument("--sig")
    r.add_argument("--install", action="store_true")
    r.add_argument("--downgrade", action="store_true")
    g = sub.add_parser("github")
    g.add_argument("target", choices=tuple(PARTS), help="link or drive (bridge / robin: the old names)")
    g.add_argument("--downgrade", action="store_true")
    c = sub.add_parser("channel")
    c.add_argument("channel", choices=("stable", "beta"))
    sub.add_parser("check")
    a = ap.parse_args(argv)
    try:
        cmds = {"status": cmd_status, "github": cmd_github, "channel": cmd_channel, "check": cmd_check}
        cmd = cmds.get(a.cmd) or {"link": cmd_bridge, "drive": cmd_robin}[part(a.cmd)]
        cmd(a)
    except (OtaError, OSError) as e:
        sys.exit(f"ota: {e}")


if __name__ == "__main__":
    main()
