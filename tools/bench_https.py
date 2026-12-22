#!/usr/bin/env python3
"""Bench check of Iris's HTTPS server, from a PC on Iris's network: STOP's latency beside idle, slow and hostile clients.

  python tools/bench_https.py <iris-ip> [test ...]    no test named: all of them (the names are in ALL, at the end)

Moves nothing: reads, STOP posts, and one control take for the live view (stream). BENCH_FILE=<path on the card> is the
file for download and longload; alerts2, purge, keepalive, busy, pipeline and linger need the cryptography package.
Iris's self-made certificate is not checked.
"""
import base64, gzip, hmac, os, re, select, socket, ssl, statistics, subprocess, sys, tempfile, threading, time, urllib.parse

HOST = sys.argv[1]
CTX = ssl.create_default_context(); CTX.check_hostname = False; CTX.verify_mode = ssl.CERT_NONE
CTX.maximum_version = ssl.TLSVersion.TLSv1_2
PID = "be0c0000000000ff"  # 16 hex digits

def conn(session=None):
    t = time.monotonic()
    s = CTX.wrap_socket(socket.create_connection((HOST, 443), 10), server_hostname="oac.local", session=session)
    s.settimeout(15)
    return s, (time.monotonic() - t) * 1000

def req(s, method, path, body=None, extra=""):
    b = body.encode() if body is not None else b""
    h = f"{method} {path} HTTP/1.1\r\nHost: {HOST}\r\nX-OAC-Tool: 1\r\nX-OAC-Id: {PID}\r\n{extra}"
    if body is not None:
        h += f"Content-Type: application/json\r\nContent-Length: {len(b)}\r\n"
    t = time.monotonic(); s.sendall(h.encode() + b"\r\n" + b)
    buf = b""
    while b"\r\n\r\n" not in buf:
        d = s.recv(4096)
        if not d: raise EOFError("closed")
        buf += d
    head, rest = buf.split(b"\r\n\r\n", 1)
    first = (time.monotonic() - t) * 1000
    hs = {k.lower(): v.strip() for k, v in (l.split(":", 1) for l in head.decode("latin1").split("\r\n")[1:])}
    st = int(head.split()[1])
    if "content-length" in hs:
        n = int(hs["content-length"])
        while len(rest) < n:
            d = s.recv(65536)
            if not d: break
            rest += d
    elif hs.get("transfer-encoding") == "chunked":
        while not rest.endswith(b"0\r\n\r\n"):
            d = s.recv(65536)
            if not d: break
            rest += d
    return st, hs, rest, first, (time.monotonic() - t) * 1000

def p(name, *v): print(f"{name:28}", *v, flush=True)
def stats(ms): return f"median {statistics.median(ms):.0f} ms, max {max(ms):.0f} ms, n {len(ms)}"

def stops(n=30):
    s, _ = conn(); out = []
    for _ in range(n):
        st, *_, total = req(s, "POST", "/api/stop", '{"stop":true}')
        assert st == 200, st
        out.append(total); time.sleep(0.1)
    s.close(); return out

def cert():
    pem = ssl.get_server_certificate((HOST, 443))
    t = subprocess.run(["openssl", "x509", "-noout", "-ext", "subjectAltName"], input=pem, text=True, capture_output=True).stdout
    p("cert SAN", "OK" if "DNS:oac.local" in t and "IP Address:192.168.4.1" in t else "FAIL", " ".join(t.split()))

def plain():
    for host, path in ((HOST, "/api/info"), ("oac.local", "/x?y=1"), ("evil.example", "/x"), (None, "/")):
        s = socket.create_connection((HOST, 80), 5)
        s.sendall((f"GET {path} HTTP/1.1\r\n" + (f"Host: {host}\r\n" if host else "") + "\r\n").encode())
        r = b""
        while d := s.recv(4096): r += d
        s.close()
        p(f"port 80 Host {host}", r.split(b"\r\n")[0].decode(), [l.decode() for l in r.split(b"\r\n") if l.lower().startswith(b"location")])

def handshakes():
    full, res = [], []
    for _ in range(8):
        s, ms = conn(); req(s, "GET", "/api/info"); sess = s.session; s.close(); full.append(ms); time.sleep(.2)
        s, ms = conn(sess); req(s, "GET", "/api/info"); ok = s.session_reused; s.close(); (res if ok else full).append(ms); time.sleep(.2)
    p("handshake cold", stats(full)); p("handshake resumed", stats(res) if res else "NEVER RESUMED")

def page():
    for name in ("cold", "resumed"):
        t = time.monotonic(); s, _ = conn(None if name == "cold" else page.sess); n = 0
        files = ["/"]
        for f in files:
            st, hs, b, *_ = req(s, "GET", f, extra="Accept-Encoding: gzip\r\n"); n += len(b)
            if f == "/":
                html = (gzip.decompress(b) if hs.get("content-encoding") == "gzip" else b).decode()
                files += ["/" + x for x in re.findall(r'(?:src|href)="([\w./-]+\.(?:js|css|json|png))"', html)]
            if st != 200: p("  page", f, st)
        page.sess = s.session; s.close(); p(f"page {name}", f"{(time.monotonic()-t)*1000:.0f} ms, {n} bytes")

def silent():
    p("STOP, nothing else", stats(stops()))
    for n in (1, 5):
        idle = [socket.create_connection((HOST, 443), 5) for _ in range(n)]; done = time.monotonic() + 8; ms = []
        while time.monotonic() < done:
            ms += stops(5)
            for i, s in enumerate(idle):  # keep the flood up: replace each one the door closed
                s.setblocking(False)
                try: gone = s.recv(1) == b""
                except BlockingIOError: gone = False
                except OSError: gone = True
                if gone: s.close(); idle[i] = socket.create_connection((HOST, 443), 5)
        p(f"STOP, {n} silent", stats(ms))
        t = []
        for _ in range(5):
            s, c = conn(); s.close(); t.append(c)
        p(f"new session, {n} silent", stats(t))
        for s in idle: s.close()

def ws():
    s, _ = conn(); key = base64.b64encode(os.urandom(16)).decode()
    s.sendall(f"GET /ws HTTP/1.1\r\nHost: {HOST}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\nX-OAC-Id: {PID}\r\n\r\n".encode())
    r = s.recv(1024); p("ws upgrade", r.split(b"\r\n")[0].decode())
    fr = lambda b: bytes([0x81, 0x80 | len(b)]) + b"\0\0\0\0" + b
    out = []
    for _ in range(20):  # two commands in one TLS record: both answers must come at once
        t = time.monotonic(); s.sendall(fr(b":GVP#") + fr(b":GVN#")); got = b""
        while got.count(b"#") < 2: got += s.recv(512)
        out.append((time.monotonic() - t) * 1000); time.sleep(.1)
    p("ws 2 commands, 1 record", stats(out)); s.close()

def download():
    s, _ = conn(); st, _, b, *_ = req(s, "GET", "/api/files?path=OAC"); p("files", st, b[:120])
    path = os.environ.get("BENCH_FILE")
    if path:
        st, _, b, first, total = req(s, "GET", "/api/cam/file?path=" + urllib.parse.quote(path))
        p("download", st, f"{len(b)} bytes, {len(b)/1024/(total/1000):.0f} KB/s")
    s.close()

def stream(sec=15):
    s, _ = conn(); req(s, "POST", "/api/prime", '{"take":true}'); st = req(s, "GET", "/api/prime")[2]; p("prime", st[:90])
    v, _ = conn(); v.sendall(f"GET /stream?id={PID} HTTP/1.1\r\nHost: {HOST}\r\n\r\n".encode())
    n = frames = 0; t = time.monotonic(); first = None
    while time.monotonic() - t < sec:
        d = v.recv(65536)
        if not d: break
        first = first or d[:60]; n += len(d); frames += d.count(b"--oacframe")
    p("stream", first, f"{frames/sec:.1f} fps, {n/1024/sec:.0f} KB/s")
    p("STOP beside the stream", stats(stops(10))); v.close(); s.close()

# ---- review round 1: what a hostile or unlucky client can do. STOP is measured beside each one. ----
class Probe:
    """POST /api/stop on one open connection, 5 a second, until stop(): the latencies, and every connection lost."""
    def __init__(self, name):
        self.name, self.ms, self.lost, self.on = name, [], [], True
        self.th = threading.Thread(target=self.run, daemon=True); self.th.start()
    def run(self):
        s = None
        while self.on:
            t = time.monotonic()
            try:
                if s is None: s, _ = conn()
                t = time.monotonic()
                st, *_ = req(s, "POST", "/api/stop", '{"stop":true}')
                self.ms.append((time.monotonic() - t) * 1000)
                if st != 200: self.lost.append(f"HTTP {st}")
            except (OSError, EOFError) as e:
                self.lost.append(f"{type(e).__name__} after {time.monotonic() - t:.1f} s"); s = None
            time.sleep(.2)
        if s: s.close()
    def stop(self, limit=None):
        self.on = False; self.th.join(30)
        if not self.ms: return p(f"STOP, {self.name}", "FAIL: none answered", self.lost[:5])
        bad = self.lost or (limit and max(self.ms) > limit)
        p(f"STOP, {self.name}", "FAIL" if bad else "OK", stats(self.ms), f"limit {limit} ms" if limit else "", "lost:", self.lost[:5])

def boots():  # the ticket key is new at every boot: a session ticket that no longer resumes means Iris restarted
    s, _ = conn(); sess = s.session; s.close()
    return sess

def check_boot(name, before):
    for _ in range(10):
        try: s, _ = conn(before)
        except OSError: time.sleep(2); continue
        ok = s.session_reused; s.close()
        return p(name, "OK, no restart" if ok else "FAIL: Iris RESTARTED (its ticket key is new)")
    p(name, "FAIL: Iris does not answer")

def flood(sec=60, n=8):
    """C1: full handshakes back to back from n clients."""
    b, pr, end, count, fail = boots(), Probe("handshake flood"), time.monotonic() + sec, [0] * n, [0] * n
    def run(i):
        while time.monotonic() < end:
            try: conn()[0].close(); count[i] += 1
            except OSError: fail[i] += 1
    ts = [threading.Thread(target=run, args=(i,)) for i in range(n)]
    for t in ts: t.start()
    for t in ts: t.join()
    pr.stop(1000); p("handshake flood", f"{sum(count)} full handshakes in {sec} s, {sum(fail)} refused"); check_boot("after the flood", b)

def stallers(sec=30):
    """3 clients that send a ClientHello and then nothing, again and again: what a STOP on a new connection waits."""
    c = ssl.create_default_context(); c.check_hostname = False; c.verify_mode = ssl.CERT_NONE
    i, o = ssl.MemoryBIO(), ssl.MemoryBIO(); t = c.wrap_bio(i, o, server_hostname="oac.local")
    try: t.do_handshake()
    except ssl.SSLWantReadError: pass
    hello, end, held, ms, lost = o.read(), time.monotonic() + sec, [], [], 0
    def run():
        while time.monotonic() < end:
            try:
                s = socket.create_connection((HOST, 443), 10); s.sendall(hello); s.settimeout(15); t = time.monotonic()
                while s.recv(8192): pass
            except OSError: pass
            held.append(time.monotonic() - t); s.close()
    b, pr = boots(), Probe("3 stallers"); ts = [threading.Thread(target=run) for _ in range(3)]
    for t in ts: t.start()
    time.sleep(1)
    while time.monotonic() < end:
        t = time.monotonic()
        try: s, _ = conn(); st, *_ = req(s, "POST", "/api/stop", '{"stop":true}'); s.close(); ms.append((time.monotonic() - t) * 1000)
        except (OSError, EOFError): lost += 1
        time.sleep(.3)
    for t in ts: t.join()
    pr.stop(); p("new STOP, 3 stallers", stats(ms) if ms else "FAIL: none answered", f"lost {lost}")
    p("stallers", f"{len(held)} connections, held {min(held):.1f}-{max(held):.1f} s"); check_boot("after the stallers", b)

def upgrade(s):
    key = base64.b64encode(os.urandom(16)).decode()
    s.sendall(f"GET /ws HTTP/1.1\r\nHost: {HOST}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\nX-OAC-Id: {PID}\r\n\r\n".encode())
    return b" 101 " in s.recv(1024).split(b"\r\n")[0]

def wsloop(sec=60):
    """I1: WebSockets that open and end, by a close frame and by a plain close, beside page loads."""
    b, pr, end, got = boots(), Probe("WebSocket loop + page loads"), time.monotonic() + sec, {"ws": 0, "ws refused": 0, "page": 0, "page cut": 0}
    def sockets(i):
        sess = None
        while time.monotonic() < end:
            try:
                s, _ = conn(sess); sess = s.session
                got["ws" if upgrade(s) else "ws refused"] += 1
                if i: s.sendall(b"\x88\x82\0\0\0\0\x03\xe8"); s.recv(64)
                s.close()
            except OSError: got["ws refused"] += 1
    def pages():
        sess = None
        while time.monotonic() < end:
            try:
                s, _ = conn(sess); sess = s.session
                st, hs, body, *_ = req(s, "GET", "/", extra="Accept-Encoding: gzip\r\n")
                ok = st == 200 and len(body) == int(hs["content-length"]) and gzip.decompress(body)
                got["page" if ok else "page cut"] += 1; s.close()
            except (OSError, EOFError): got["page cut"] += 1
    ts = [threading.Thread(target=sockets, args=(i,)) for i in range(2)] + [threading.Thread(target=pages) for _ in range(2)]
    for t in ts: t.start()
    for t in ts: t.join()
    pr.stop(1000); p("WebSocket loop", got); check_boot("after the loop", b)

def slowhead(n=1, limit=3500):
    """I2: a request head of 1 byte per 0.9 s on n finished sessions, each one opened again when it is closed."""
    pr, end, lives = Probe(f"{n} slow head(s)"), time.monotonic() + 30, []
    def run():
        while time.monotonic() < end:
            try:
                s, _ = conn(); t = time.monotonic()
                try:
                    for ch in b"GET /api/info HTTP/1.1\r\nHost: " + b"x" * 200:
                        s.sendall(bytes([ch])); s.settimeout(.9)
                        if time.monotonic() > end: break
                        try:
                            if not s.recv(512): break
                        except TimeoutError: pass
                finally: lives.append(time.monotonic() - t); s.close()
            except OSError: time.sleep(.2)
    ts = [threading.Thread(target=run) for _ in range(n)]
    for t in ts: t.start()
    for t in ts: t.join()
    pr.stop(limit)
    p(f"{n} slow head(s)", "OK" if lives and max(lives) <= 5 else "FAIL", f"{len(lives)} sessions, each open {min(lives):.1f}-{max(lives):.1f} s (limit 5)" if lives else "none opened")

def slowheads(): slowhead(6, 8500)

def full():
    """I5: 8 idle sessions, then full backlogs on 443 and 80; :4030 must still take a client and answer."""
    pr, idle, raw = Probe("8 idle sessions + full backlogs"), [], []
    for _ in range(8):
        try: idle.append(conn()[0])
        except OSError as e: p("  idle session", type(e).__name__)
    for port in (443,) * 12 + (80,) * 8:
        s = socket.socket(); s.setblocking(False); s.connect_ex((HOST, port)); raw.append(s)
    for i in range(5):
        t = time.monotonic()
        try:
            c = socket.create_connection((HOST, 4030), 5); c.settimeout(5); c.sendall(b":GVP#"); r = c.recv(64); c.close()
            p(f":4030 try {i + 1}", "OK" if r.endswith(b"#") else "FAIL", r, f"{(time.monotonic() - t) * 1000:.0f} ms")
        except OSError as e: p(f":4030 try {i + 1}", "FAIL", type(e).__name__, f"{(time.monotonic() - t) * 1000:.0f} ms")
        time.sleep(.5)
    pr.stop(1500)
    for s in idle + raw: s.close()

def longload():
    """I3: a download of well over 5 s on strong WiFi: BENCH_FILE = the path of a big file, sent again until 30 s are over."""
    path = os.environ.get("BENCH_FILE")
    if not path: return p("long download", "SKIPPED: set BENCH_FILE")
    b, pr, t, n = boots(), Probe("long download"), time.monotonic(), 0
    s, _ = conn()
    while time.monotonic() - t < 30:
        st, hs, body, *_ = req(s, "GET", "/api/cam/file?path=" + urllib.parse.quote(path)); n += len(body)
        if st != 200: p("  download", st, body[:80]); break
    dt = time.monotonic() - t; s.close(); pr.stop(1000)
    p("long download", f"{n} bytes in {dt:.0f} s, {n / 1024 / dt:.0f} KB/s"); check_boot("after the download", b)

def tls_pieces(first, second):
    """A finished session that sends `first` and `second` as one record of its own making."""
    s, more = keyed(23, first + second, 1); s.sendall(more()); s.settimeout(3); return s

def pipeline():
    """An upgrade that comes in the same record as a GET, beside an open WebSocket: never a 101, and no session is lost."""
    w, _ = conn(); ok = upgrade(w); w.settimeout(1); bad = 0
    ws_ = b"GET /ws HTTP/1.1\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: AAAA\r\n\r\n"
    get = f"GET /api/sd HTTP/1.1\r\nHost: {HOST}\r\n".encode(); get += b"X: " + b"x" * ((3 - len(get)) % 128) + b"\r\n\r\n"  # the server reads 128 bytes at a time: the upgrade must be whole in the GET's last ones
    assert len(get) % 128 + len(ws_) <= 128
    pr, keep = Probe("pipelined upgrades"), []
    for _ in range(12):  # the answers cannot be read here (raw records): a session that stays open is one that got its 101
        try: keep.append(tls_pieces(get, ws_))
        except OSError: bad += 1
        for _ in range(20): w.sendall(b"\x89\x80\0\0\0\0")  # pings: the server's last read is then the WebSocket's
        time.sleep(.2)
    time.sleep(1); held = 0
    for s in keep:
        try:
            while s.recv(4096): pass
        except TimeoutError: held += 1
        except OSError: pass
    pr.stop(1500); p("pipelined upgrades", "OK" if ok and not held else "FAIL", f"{held} of {len(keep)} sessions still open, {bad} refused")
    for s in keep + [w]: s.close()

def linger():
    """Refused images whose body never pauses: read on for up to 10 s in a page task. No restart."""
    head = f"POST /api/update?target=app HTTP/1.1\r\nHost: {HOST}\r\nX-OAC-Tool: 1\r\nContent-Length: 2000000000\r\n\r\n".encode()
    def start():
        s, more = keyed(23, b"x" * 16000, 2); s.sendall(more(head, 1)); return s, more
    b, pr, t = flood_with("refused uploads", start, 3)
    pr.stop(8500); p("refused uploads", t, "(a connection must end within ~11 s)"); check_boot("after them", b)

def busy():
    """R4: requests back to back and full handshakes at once: the idle task must still run (no restart)."""
    end = time.monotonic() + 32
    def shake():
        while time.monotonic() < end:
            try: conn()[0].close()
            except OSError: pass
    ts = [threading.Thread(target=shake, daemon=True) for _ in range(3)]
    for t in ts: t.start()
    keepalive()
    for t in ts: t.join()

def flood_with(name, start, n, sec=30):
    """n clients that each send what start() gives them again and again, on a new connection when Iris ends one."""
    b, pr, end, sent, ends = boots(), Probe(name), time.monotonic() + sec, [0] * n, []
    def run(i):
        while time.monotonic() < end:
            s = None
            try:
                s, more = start(); t = time.monotonic(); s.settimeout(2)
                try:
                    while time.monotonic() < end: d = more(); s.sendall(d); sent[i] += len(d)
                finally: ends.append(time.monotonic() - t)
            except OSError: time.sleep(.05)
            finally:
                if s: s.close()
    ts = [threading.Thread(target=run, args=(i,)) for i in range(n)]
    for t in ts: t.start()
    for t in ts: t.join()
    return b, pr, f"{sum(sent) / 1024 / sec:.0f} KB/s, {len(ends)} connections" + (f", longest {max(ends):.1f} s" if ends else "")

def alerts():
    """R1 before the handshake: plaintext warning alerts instead of a ClientHello."""
    block = b"\x15\x03\x03\x00\x02\x01\x5a" * 2000
    b, pr, t = flood_with("alert flood before the handshake", lambda: (socket.create_connection((HOST, 443), 5), lambda: block), 3)
    pr.stop(1000); p("alert flood, plain", t, "(a connection must end within ~11 s)"); check_boot("after the plain alerts", b)

def keyed(kind, payload, count):
    """A finished TLS 1.2 session whose client writes records of its own: (socket, more()), needs python cryptography."""
    from cryptography.hazmat.primitives.ciphers.aead import AESGCM
    c = ssl.create_default_context(); c.check_hostname = False; c.verify_mode = ssl.CERT_NONE
    c.maximum_version = ssl.TLSVersion.TLSv1_2; c.set_ciphers("ECDHE-ECDSA-AES128-GCM-SHA256")
    fd, log = tempfile.mkstemp(); os.close(fd); c.keylog_filename = log
    raw = socket.create_connection((HOST, 443), 5); i, o = ssl.MemoryBIO(), ssl.MemoryBIO(); got = b""
    tls = c.wrap_bio(i, o, server_hostname="oac.local")
    try:
        while True:
            try: tls.do_handshake(); done = True
            except ssl.SSLWantReadError: done = False
            raw.sendall(o.read())
            if done: break
            d = raw.recv(8192)
            if not d: raise EOFError("closed in the handshake")
            got += d; i.write(d)
        _, crand, master = next(l for l in open(log) if l.startswith("CLIENT_RANDOM")).split()
    finally: os.unlink(log)
    seed = b"key expansion" + got[11:43] + bytes.fromhex(crand)  # ServerHello: record 5, header 4, version 2, random 32
    mac = lambda d: hmac.new(bytes.fromhex(master), d, "sha256").digest()
    a1 = mac(seed); a2 = mac(a1); block = mac(a1 + seed) + mac(a2 + seed)
    key, iv, seq = AESGCM(block[:16]), block[32:36], [1]  # the Finished message was record 0
    def more(payload=payload, count=count):
        out = b""
        for _ in range(count):
            n = seq[0].to_bytes(8, "big"); seq[0] += 1
            out += bytes([kind]) + b"\3\3" + (len(payload) + 24).to_bytes(2, "big") + n + key.encrypt(iv + n, payload, n + bytes([kind]) + b"\3\3" + len(payload).to_bytes(2, "big"))
        return out
    return raw, more

def alerts2():
    """R1 after the handshake: encrypted warning alerts, then records full of refused renegotiations."""
    for name, kind, payload, count in (("encrypted alerts", 21, b"\x01\x5a", 500), ("renegotiations", 22, b"\x01\0\0\0" * 4000, 1)):
        b, pr, t = flood_with(name, lambda: keyed(kind, payload, count), 3)
        pr.stop(8500); p(f"flood, {name}", t, "(a connection must end within ~4 s)"); check_boot(f"after the {name}", b)

def purge():
    """R3: a GET with a huge Content-Length whose body never pauses: records of 32 bytes, then of 16 KB."""
    head = f"GET /api/info HTTP/1.1\r\nHost: {HOST}\r\nX-OAC-Tool: 1\r\nContent-Length: 2000000000\r\n\r\n".encode()
    for size, count in ((32, 500), (16000, 2)):
        def start():
            s, more = keyed(23, b"x" * size, count); s.sendall(more(head, 1)); return s, more
        b, pr, t = flood_with(f"endless body, {size} B records", start, 3)
        pr.stop(8500); p(f"endless body, {size} B", t, "(a connection must end within ~4 s)"); check_boot("after the endless body", b)

def keepalive():
    """Requests back to back on 4 connections, never waiting for an answer: STOP must get its turn, and no restart."""
    get = f"GET /api/info HTTP/1.1\r\nHost: {HOST}\r\nX-OAC-Tool: 1\r\n\r\n".encode()
    def start():
        s, more = keyed(23, get, 20)
        def next_():
            while select.select([s], [], [], 0)[0]:
                if not s.recv(65536): raise OSError("closed")
            return more()
        return s, next_
    b, pr, t = flood_with("requests back to back", start, 4)
    pr.stop(1500); p("requests back to back", t); check_boot("after them", b)

ALL = (cert, plain, handshakes, page, silent, ws, download, stream, flood, stallers, wsloop, slowhead, slowheads, alerts, alerts2, purge, keepalive, busy, pipeline, linger, full, longload)
for f in [f for f in ALL if len(sys.argv) < 3 or f.__name__ in sys.argv[2:]]:
    try: f()
    except Exception as e: p(f.__name__, "FAILED", type(e).__name__, e)
p("RAM", "read 'status' on the USB console: memory line (internal low, TLS arena low, alloc fails)")
