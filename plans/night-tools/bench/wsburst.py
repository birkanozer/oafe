"""Hold a raw WebSocket to the Link, fire N parallel GETs, report whether the WS was closed and the GET timings."""
import base64, os, socket, sys, threading, time, urllib.request

HOST = sys.argv[1] if len(sys.argv) > 1 else "oafe.local"
N = int(sys.argv[2]) if len(sys.argv) > 2 else 8
PATH = sys.argv[3] if len(sys.argv) > 3 else "/api/info"


def ws_open():
    s = socket.create_connection((HOST, 80), timeout=5)
    key = base64.b64encode(os.urandom(16)).decode()
    s.sendall((f"GET /ws HTTP/1.1\r\nHost: {HOST}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
               f"Origin: http://{HOST}\r\nSec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n").encode())
    r = s.recv(1024)
    assert b" 101 " in r, r
    return s


def ws_send_text(s, txt):
    data = txt.encode()
    mask = os.urandom(4)
    hdr = bytes([0x81, 0x80 | len(data)]) + mask
    s.sendall(hdr + bytes(b ^ mask[i % 4] for i, b in enumerate(data)))


def ws_pong(s, payload=b""):
    mask = os.urandom(4)
    s.sendall(bytes([0x8A, 0x80 | len(payload)]) + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(payload)))


closed = {"at": None, "why": ""}


def reader(s, t0):
    s.settimeout(1)
    while True:
        try:
            h = s.recv(2)
            if not h:
                closed["at"] = time.time() - t0
                closed["why"] = "EOF"
                return
            op = h[0] & 0x0F
            ln = h[1] & 0x7F
            if ln == 126:
                ln = int.from_bytes(s.recv(2), "big")
            elif ln == 127:
                ln = int.from_bytes(s.recv(8), "big")
            p = b""
            while len(p) < ln:
                p += s.recv(ln - len(p))
            if op == 0x9:
                ws_pong(s, p)
            elif op == 0x8:
                closed["at"] = time.time() - t0
                closed["why"] = "CLOSE frame"
                return
        except socket.timeout:
            continue
        except Exception as e:
            closed["at"] = time.time() - t0
            closed["why"] = repr(e)
            return


s = ws_open()
t0 = time.time()
threading.Thread(target=reader, args=(s, t0), daemon=True).start()
time.sleep(2)
res = []


def get(i):
    a = time.time()
    try:
        with urllib.request.urlopen(f"http://{HOST}{PATH}", timeout=20) as r:
            r.read()
            res.append((i, r.status, round(time.time() - a, 2)))
    except Exception as e:
        res.append((i, repr(e)[:60], round(time.time() - a, 2)))


ths = [threading.Thread(target=get, args=(i,)) for i in range(N)]
tb = time.time() - t0
for t in ths:
    t.start()
for t in ths:
    t.join()
time.sleep(4)
try:
    ws_send_text(s, ":GVP#")
    time.sleep(1.5)
except Exception as e:
    closed["why"] = closed["why"] or ("send " + repr(e))
print("burst at", round(tb, 2), "results", sorted(res))
print("ws closed:", closed)
