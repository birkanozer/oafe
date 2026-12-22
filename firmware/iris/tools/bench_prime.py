#!/usr/bin/env python3
"""Bench check of the one-controlling-phone rule (m12, plans/m12-prime-phone/design.md) against a running Iris, from a PC
with no phones: each "phone" is its own id over HTTPS and WebSocket, the console over USB (tools/oac_console.py).

  python firmware/iris/tools/bench_prime.py --host <iris ip>               HTTP and WebSocket steps only
  python firmware/iris/tools/bench_prime.py --console /dev/ttyACM0 [--host <ip>]
                                                     also `prime` / `prime clear` on the USB console; the address
                                                     from its `status` when --host is not given

The console stays open for the whole run; it opens with RTS low first (dsrdtr, as tools/oac_console.py), so the open
no longer resets Iris (--boot waits anyway, for an Iris that was just flashed).

Forgets the stored prime at the start and the end (`prime clear` needs --console; without it, run the console command by
hand first, or the steps run against whatever phone Iris already stores). Moves nothing on the mount: the STOPs go
to an idle mount, the Stellarium step sends a zero-size step move (:MXr0#). Prints PASS/FAIL/SKIP lines and a summary.
Stdlib only (the console step runs tools/oac_console.py, which needs pyserial).
"""
import argparse
import base64
import json
import os
import queue
import select
import socket
import ssl
import struct
import sys
import threading
import time

A, B, C = "a0a1a2a3a4a5a6a7", "b0b1b2b3b4b5b6b7", "c0c1c2c3c4c5c6c7"
results = []


def rec(name, ok, detail=""):
    tag = "PASS" if ok is True else "SKIP" if ok is None else "FAIL"
    results.append(tag)
    print("%s %s %s" % (tag, name, detail), flush=True)


def connect(host):
    """An HTTPS connection to Iris; its certificate is self-made, so it is not checked."""
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    ctx.check_hostname = False
    ctx.verify_mode = ssl.CERT_NONE
    return ctx.wrap_socket(socket.create_connection((host, 443), timeout=10), server_hostname=host)


def http(host, *a, **k):
    """http1, tried again twice when the connection fails (the bench WiFi drops a connect now and then)."""
    for i in range(3):
        try:
            return http1(host, *a, **k)
        except OSError:
            if i == 2:
                raise
            time.sleep(2)


def http1(host, method, path, body=None, pid=None, origin=True, stream=False, raw=None):
    """One request on its own connection -> (status, parsed JSON or text)."""
    data = raw if raw is not None else (json.dumps(body).encode() if body is not None else b"")
    head = ["%s %s HTTP/1.1" % (method, path), "Host: %s" % host, "Connection: close"]
    if origin:
        head.append("Origin: https://%s" % host)
    if pid:
        head.append("X-OAC-Id: %s" % pid)
    if method == "POST":
        head += ["Content-Type: application/json", "Content-Length: %d" % len(data)]
    s = connect(host)
    try:
        s.sendall(("\r\n".join(head) + "\r\n\r\n").encode() + data)
        buf = b""
        while True:
            try:
                chunk = s.recv(4096)
            except socket.timeout:
                break
            if not chunk:
                break
            buf += chunk
            end = buf.find(b"\r\n\r\n")
            if end >= 0 and stream:  # the live view streams: the head is enough
                break
            if end >= 0:  # a whole body by Content-Length (the server may keep the socket open after it)
                for line in buf[:end].split(b"\r\n"):
                    if line.lower().startswith(b"content-length:") and len(buf) - end - 4 >= int(line.split(b":")[1]):
                        chunk = b""
                if not chunk:
                    break
    finally:
        s.close()
    head_end = buf.find(b"\r\n\r\n")
    status = int(buf[9:12]) if buf[:5] == b"HTTP/" else 0
    text = buf[head_end + 4:].decode("utf-8", "replace") if head_end >= 0 else ""
    if b"Transfer-Encoding: chunked" in buf[:head_end]:  # one JSON body in chunks: keep the JSON part
        text = text[text.find("{"):text.rfind("}") + 1] if "{" in text else text
    try:
        return status, json.loads(text)
    except ValueError:
        return status, text


class Ws:
    """A minimal WebSocket client: LX200 text frames out (masked), replies queued, pings answered, pushes ignored."""

    def __init__(self, host, pid=None, origin=True):
        self.q, self.closed, self.status = queue.Queue(), False, 0
        self.s, self.lock = connect(host), threading.Lock()  # one TLS session, two threads
        key = base64.b64encode(os.urandom(16)).decode()
        path = "/ws" + ("?id=" + pid if pid else "")
        req = ("GET %s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: %s\r\n"
               "Sec-WebSocket-Version: 13\r\n%s\r\n" % (path, host, key, "Origin: https://%s\r\n" % host if origin else ""))
        self.s.sendall(req.encode())
        head = b""
        while b"\r\n\r\n" not in head:
            chunk = self.s.recv(1)
            if not chunk:
                break
            head += chunk
        self.status = int(head[9:12]) if head[:5] == b"HTTP/" else 0
        if self.status == 101:
            threading.Thread(target=self._read, daemon=True).start()
        else:
            self.close()

    def _frame(self, op, payload=b""):
        mask = os.urandom(4)
        n = len(payload)
        head = bytes([0x80 | op]) + (bytes([0x80 | n]) if n < 126 else bytes([0x80 | 126]) + struct.pack(">H", n))
        with self.lock:
            self.s.sendall(head + mask + bytes(b ^ mask[i & 3] for i, b in enumerate(payload)))

    def _read(self):
        try:
            while True:
                h = self._exact(2)
                op, n = h[0] & 0x0F, h[1] & 0x7F
                if n == 126:
                    n = struct.unpack(">H", self._exact(2))[0]
                elif n == 127:
                    n = struct.unpack(">Q", self._exact(8))[0]
                data = self._exact(n)
                if op == 0x9:
                    self._frame(0xA, data)  # pong
                elif op == 0x1:
                    self.q.put(data.decode("utf-8", "replace"))
                elif op == 0x8:
                    break
        except (OSError, ValueError):  # ValueError: select on a socket close() has closed
            pass
        self.closed = True

    def _exact(self, n):
        buf = b""
        while len(buf) < n:
            if not self.s.pending() and not select.select([self.s], [], [], 0.2)[0]:
                continue
            with self.lock:
                chunk = self.s.recv(n - len(buf))
            if not chunk:
                raise ConnectionError("closed")
            buf += chunk
        return buf

    def send(self, text):
        self._frame(0x1, text.encode())

    def cmd(self, text, wait=4.0):
        """Sends one command; its first text reply, or None."""
        while not self.q.empty():
            self.q.get_nowait()
        self.send(text)
        try:
            return self.q.get(timeout=wait)
        except queue.Empty:
            return None

    def close(self):
        try:
            self.s.shutdown(socket.SHUT_RDWR)  # a plain close() under the reader thread's recv sends no FIN on Linux
        except OSError:
            pass
        try:
            self.s.close()
        except OSError:
            pass
        self.closed = True


PORT = None  # the console's serial port, open for the whole run


def console(args, cmd, quiet=1.5):
    """One console line; what came back until `quiet` s of silence (log lines included), or None without --console."""
    if PORT is None:
        return None
    PORT.reset_input_buffer()
    PORT.write((cmd + "\n").encode())
    out, last = b"", time.time()
    while time.time() - last < quiet:
        chunk = PORT.read(4096)
        if chunk:
            out, last = out + chunk, time.time()
    return out.decode("utf-8", "replace")


def open_console(name, boot):
    global PORT
    import serial  # pyserial (the project .venv has it)

    s = serial.Serial()
    s.port, s.baudrate, s.timeout = name, 115200, 0.2
    s.dtr = s.rts = False  # before open (firmware/iris/CLAUDE.md "Serial-read trap")
    s.dsrdtr = True  # RTS low first on Linux: no reset at open
    s.open()
    PORT = s
    time.sleep(boot)  # only after a fresh flash


def stops(ws):
    """Motus's STOP count (:XU# field 19, after pmEpoch), or None with an older Motus."""
    r = ws.cmd(":XU#")
    f = (r or "").rstrip("#").split(",")
    return int(f[18]) if len(f) >= 19 and f[18].isdigit() else None


def role(host, pid):
    st, j = http(host, "GET", "/api/prime", pid=pid, origin=False)
    return j if st == 200 and isinstance(j, dict) else {}


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--host", help="Iris's address (its IP); default: from the console's status")
    ap.add_argument("--console", metavar="PORT", help="Iris's USB console port (e.g. /dev/ttyACM0)")
    ap.add_argument("--boot", type=float, default=0, help="seconds to wait after opening the console (default 0; the open no longer resets Iris)")
    args = ap.parse_args()
    if args.console:
        open_console(args.console, args.boot)
    h = args.host
    if not h:
        st = console(args, "status", 2.5) or ""
        net = next((l for l in st.splitlines() if l.startswith("net")), "")
        ips = [w.strip(",") for w in net.split() if w.count(".") == 3 and w.strip(",").replace(".", "").isdigit()]
        if not ips:
            sys.exit("bench_prime: no --host and no address in the console status: " + net)
        h = ips[0]
    print("host %s" % h, flush=True)
    t0 = time.time()
    while True:  # reachable (an Iris just booted is still joining or busy with its release check)
        try:
            if http(h, "GET", "/api/info", origin=False)[0] == 200:
                break
        except OSError:
            pass
        if time.time() - t0 > 60:
            sys.exit("bench_prime: %s does not answer" % h)
        time.sleep(2)

    out = console(args, "prime clear")
    rec("console.clear", None if out is None else "forgotten" in out, (out or "no --console").strip()[:80])
    time.sleep(1)
    rec("none.stored", role(h, B).get("has") is False, json.dumps(role(h, B)))

    # Claim: the first socket with an id
    wa = Ws(h, A)
    time.sleep(0.5)
    rec("claim", wa.status == 101 and role(h, A).get("role") == "prime" and role(h, B).get("role") == "watch",
        "ws %d, A %s" % (wa.status, role(h, A).get("role")))
    out = console(args, "prime")
    rec("console.prime", None if out is None else "stored" in out and "connected" in out, (out or "").strip()[:80])

    # Watcher refusals (bodies that change nothing even when taken)
    st, j = http(h, "POST", "/api/optics", {"preset": 99}, pid=B)
    rec("watch.post.optics", st == 409 and isinstance(j, dict) and j.get("error") == "notprime", "%d %s" % (st, j))
    st, j = http(h, "POST", "/api/optics", {"preset": 99}, pid=A)
    rec("prime.post.optics", st in (400, 409) and isinstance(j, dict) and j.get("error") != "notprime", "%d %s" % (st, j))
    st, j = http(h, "POST", "/api/focus", {"bogus": 1}, pid=None)  # Origin, no id: a watcher
    rec("watch.post.noid", st == 409, "%d %s" % (st, j))

    wb = Ws(h, B)
    rec("watch.ws.slot", wb.status == 101, "status %d" % wb.status)
    wc = Ws(h, C)
    rec("watch.ws.second.refused", wc.status == 503, "status %d (watchers hold one slot)" % wc.status)
    wc.close()
    if wb.status == 101:
        rec("watch.ws.goto", wb.cmd(":MS#") == "1Not in control#", "")
        r = wb.cmd(":GR#")
        rec("watch.ws.read", bool(r) and r.endswith("#"), repr(r))

    # Watcher STOPs: over its socket and over HTTP (counted by Motus when it reports a STOP count)
    s0 = stops(wa)
    wb.send(":Q#")
    time.sleep(1.5)
    s1 = stops(wa)
    rec("watch.ws.stop", None if s0 is None or s1 is None else s1 != s0, "count %s -> %s" % (s0, s1))
    st, _ = http(h, "POST", "/api/stop", {"stop": True}, pid=B)
    time.sleep(1.5)
    s2 = stops(wa)
    rec("watch.http.stop", st == 200 and (s2 is None or s2 != s1), "%d, count %s -> %s" % (st, s1, s2))
    wb.send(":Qe#")  # a watcher's directional stop is dropped (Motus does not count :Qe# anyway: no error is enough)
    rec("watch.ws.qe", not wb.closed, "")

    # Stellarium: a zero-size step move (nothing turns) shows on the prime's state
    try:
        t = socket.create_connection((h, 4030), timeout=5)
        t.sendall(b":MXr0#")
        t.settimeout(4)
        try:
            t.recv(16)
        except socket.timeout:
            pass
        t.close()
        stel = role(h, A).get("stel") or {}
        rec("stellarium.notice", stel.get("k") == "move", json.dumps(stel))
    except OSError as e:
        rec("stellarium.notice", False, str(e))

    # Takeover with a live prime: refuse, then 30 s without an answer
    st, _ = http(h, "POST", "/api/prime", {"take": True}, pid=B)
    ra = role(h, A)
    rec("take.pending", st == 202 and ra.get("take", 0) > 0, "%d, prime sees take %s" % (st, ra.get("take")))
    st, _ = http(h, "POST", "/api/prime", {"keep": True}, pid=A)
    rec("take.keep", st == 200 and role(h, B).get("role") == "watch" and role(h, A).get("role") == "prime", "%d" % st)
    st, _ = http(h, "POST", "/api/prime", {"take": True}, pid=B)
    t0 = time.time()
    while time.time() - t0 < 34 and role(h, B).get("role") != "prime":  # B's GETs keep its request
        time.sleep(2)
    rec("take.timeout", role(h, B).get("role") == "prime", "after %.0f s" % (time.time() - t0))
    time.sleep(1)
    rec("take.oldsocket.kicked", wa.closed, "A's socket closed by Iris")

    # Takeover with no prime socket: at once
    wb.close()
    time.sleep(6.5)  # the reconnect gap (5 s)
    st, j = http(h, "POST", "/api/prime", {"take": True}, pid=A)
    rec("take.noprime.immediate", st == 200 and role(h, A).get("role") == "prime", "%d %s" % (st, j))

    # The built-in /update page's signed upload is open to a watcher (refused later: no signature or a custom build)
    st, j = http(h, "POST", "/api/update?target=app&sig=bad", pid=B, raw=b"x")
    rec("update.open.watcher", st != 200 and (not isinstance(j, dict) or j.get("error") != "notprime"), "%d %s" % (st, j))

    # Live view: the prime's stream, a watcher refused, closed by a handover
    wa = Ws(h, A)
    time.sleep(0.5)
    v = connect(h)
    v.sendall(("GET /stream?id=%s HTTP/1.1\r\nHost: %s\r\n\r\n" % (A, h)).encode())
    v.settimeout(8)
    try:
        first = v.recv(64)
    except socket.timeout:
        first = b""
    if not first.startswith(b"HTTP/1.1 200"):
        rec("live.prime", None, "no stream (%r): camera not ready?" % first[:30])
        v.close()
    else:
        rec("live.prime", True, "")
        st, _ = http(h, "GET", "/stream?id=%s" % B, origin=False, stream=True)
        rec("live.watcher.refused", st == 409, "status %d" % st)
        http(h, "POST", "/api/prime", {"take": True}, pid=B)
        http(h, "POST", "/api/prime", {"give": True}, pid=A)
        gone = False
        t0 = time.time()
        while time.time() - t0 < 5 and not gone:
            try:
                gone = v.recv(65536) == b""
            except socket.timeout:
                pass
            except OSError:
                gone = True
        rec("live.handover.closed", gone, "A's stream ended after the handover")
        v.close()
    wa.close()

    out = console(args, "prime clear")
    rec("console.clear.end", None if out is None else role(h, A).get("has") is False, (out or "").strip()[:80])
    print("SUMMARY %d pass, %d fail, %d skip" % (results.count("PASS"), results.count("FAIL"), results.count("SKIP")))
    return 1 if "FAIL" in results else 0


if __name__ == "__main__":
    sys.exit(main())
