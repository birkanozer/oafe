"""Send LX200 commands to the Link over its /ws WebSocket; print each reply. Usage: lx.py HOST ':GVP#' ..."""
import base64, os, socket, sys, time

host = sys.argv[1]
s = socket.create_connection((host, 80), timeout=5)
key = base64.b64encode(os.urandom(16)).decode()
s.sendall((f"GET /ws HTTP/1.1\r\nHost: {host}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nOrigin: http://{host}\r\n"
           f"Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n").encode())
assert b" 101 " in s.recv(1024)
s.settimeout(0.3)


def send(txt):
    d = txt.encode()
    m = os.urandom(4)
    s.sendall(bytes([0x81, 0x80 | len(d)]) + m + bytes(b ^ m[i % 4] for i, b in enumerate(d)))


for c in sys.argv[2:]:
    send(c)
    out = b""
    t = time.time()
    while time.time() - t < 3:
        try:
            h = s.recv(2)
            if not h:
                break
            ln = h[1] & 0x7F
            if ln == 126:
                ln = int.from_bytes(s.recv(2), "big")
            p = b""
            while len(p) < ln:
                p += s.recv(ln - len(p))
            if (h[0] & 0x0F) == 1:
                out += p
                if out.endswith(b"#") or len(out) >= 1:
                    t = time.time() - 2.5  # short grace for the rest
        except socket.timeout:
            if out:
                break
    print(c, "->", out.decode("utf-8", "replace"))
