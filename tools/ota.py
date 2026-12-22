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

Standard library only. Talks HTTPS to Iris (oac.local or the address the phone page shows) without checking its
self-made certificate, or plain HTTP to one from before HTTPS (v0.24.0-beta.2 and older): the image's signature, which
Iris checks, is the protection. The first line says which one is used.
"""
import argparse
import http.client
import json
import re
import socket
import ssl
import sys
import time

SIG = re.compile(r"^\d{1,3}\.\d{1,3}\.\d{1,3}(?:-beta\.[1-9]\d{0,2})?:[0-9a-fA-F]{128}$")


class OtaError(Exception):
    pass


def device_tls():
    """For Iris only, never for a download: its certificate is self-made, so nothing could vouch for it."""
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    ctx.check_hostname = False
    ctx.verify_mode = ssl.CERT_NONE
    return ctx


SCHEME = {}  # host -> "https" or "http", found once per run


def scheme(host, port=443):
    """https when the host completes a TLS handshake, else http: tried without a request, so nothing is sent twice."""
    if host not in SCHEME:
        try:
            with socket.create_connection((host, port), timeout=10) as s, device_tls().wrap_socket(s, server_hostname=host):
                SCHEME[host] = "https"
        except socket.gaierror:
            raise  # no such name: http would not find it either
        except OSError:
            SCHEME[host] = "http"
        print(f"{host}: using {SCHEME[host]}" + ("" if SCHEME[host] == "https" else " (no answer on port 443: an Iris from before HTTPS?)"))
    return SCHEME[host]


def request(host, method, path, body=None, ctype="application/json", timeout=120):
    if scheme(host) == "https":
        c = http.client.HTTPSConnection(host, 443, timeout=timeout, context=device_tls())
    else:
        c = http.client.HTTPConnection(host, 80, timeout=timeout)
    headers = {"Content-Type": ctype} if body is not None else {}
    c.request(method, path, body=body, headers=headers)
    r = c.getresponse()
    data = r.read()
    c.close()
    if r.status == 302:  # an update to an HTTPS build finished meanwhile, or port 443 failed only for a moment
        raise OSError(f"{host} answers over https only: run the command again")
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
