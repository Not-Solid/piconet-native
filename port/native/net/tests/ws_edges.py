#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""ws_edges.py PORT PROBE [PROBE_ARGS...]: the network thread's edges against a WebSocket server of its own (standard
library only, 127.0.0.1:PORT), with `lobby_probe --raw` as the client (started here, its log on stdout):

  link 1  a text in three fragments with a ping between them; a 300 KiB text written to the socket in small pieces
          (frames that come in parts: CURLE_AGAIN, bytesleft); a 1.5 MiB text (cut one byte past 1 MiB); a short text.
          The probe answers each text with "got LENGTH SHA1" and sends a 12 MiB text of its own while the server
          does not read for 1.5 s (sends in parts: CURLE_AGAIN, the rest again). The server waits for the probe's keep-alive ping (the probe's keep-alive is 2 s), then drops the
          TCP connection without a close frame.
  link 2  the probe connects again after its first wait (1 s, a fifth either way); the server drops it at once.
  link 3  after the doubled wait (2 s); the server sends a close frame.
Each check prints PASS or FAIL; the exit status is the number of failures. With WS_EDGES_CERT and WS_EDGES_KEY the
server speaks TLS (wss://, the probe given the certificate as PICONET_CA_BUNDLE); WS_EDGES_BIND another address than
127.0.0.1 (a Windows probe reaches WSL by its own address: the localhost forwarding stalls on a 12 MiB send).
"""
import base64
import hashlib
import os
import queue
import socket
import struct
import subprocess
import sys
import threading
import time

GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
fails = 0


def check(ok, what):
    global fails
    print(("PASS " if ok else "FAIL ") + what, flush=True)
    fails += 0 if ok else 1


def frame(opcode, payload, fin=True):
    head = bytes([(0x80 if fin else 0) | opcode])
    n = len(payload)
    if n < 126:
        head += bytes([n])
    elif n < 65536:
        head += bytes([126]) + struct.pack(">H", n)
    else:
        head += bytes([127]) + struct.pack(">Q", n)
    return head + payload


def read_exact(c, n):
    b, got = bytearray(n), 0
    view = memoryview(b)
    while got < n:
        k = c.recv_into(view[got:], n - got)
        if not k:
            raise ConnectionError("closed")
        got += k
    return bytes(b)


def read_frame(c):
    h = read_exact(c, 2)
    opcode, masked, n = h[0] & 0x0F, h[1] & 0x80, h[1] & 0x7F
    if n == 126:
        n = struct.unpack(">H", read_exact(c, 2))[0]
    elif n == 127:
        n = struct.unpack(">Q", read_exact(c, 8))[0]
    mask = read_exact(c, 4) if masked else b"\0\0\0\0"
    data = read_exact(c, n)
    if masked and n:
        m = (mask * (n // 4 + 1))[:n]
        data = (int.from_bytes(data, "big") ^ int.from_bytes(m, "big")).to_bytes(n, "big")
    return h[0] & 0x80, opcode, data


def read_message(c):
    """the next whole text (pings and pongs reported as ("ping", b"") / ("pong", b""); a ping is not answered: the
    reader is a thread of its own beside the writer, and the probe needs no pong)"""
    parts = b""
    while True:
        fin, op, data = read_frame(c)
        if op == 9:
            return "ping", data
        if op == 10:
            return "pong", data
        if op == 8:
            return "close", data
        parts += data
        if fin:
            return "text", parts


def tls(c):
    """the socket in TLS when WS_EDGES_CERT and WS_EDGES_KEY name a certificate and its key (wss://; the probe
    trusts the certificate through PICONET_CA_BUNDLE)"""
    cert, key = os.environ.get("WS_EDGES_CERT"), os.environ.get("WS_EDGES_KEY")
    if not cert:
        return c
    import ssl
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(cert, key)
    return ctx.wrap_socket(c, server_side=True)


def handshake(c):
    req = b""
    while b"\r\n\r\n" not in req:
        part = c.recv(4096)
        if not part:
            raise ConnectionError("closed in the handshake")
        req += part
    key = [l.split(b":", 1)[1].strip() for l in req.split(b"\r\n") if l.lower().startswith(b"sec-websocket-key:")][0]
    accept = base64.b64encode(hashlib.sha1(key + GUID.encode()).digest())
    c.sendall(b"HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
              b"Sec-WebSocket-Accept: " + accept + b"\r\n\r\n")


def main():
    port, probe = int(sys.argv[1]), sys.argv[2:]
    ls = socket.socket()
    ls.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    ls.bind((os.environ.get("WS_EDGES_BIND", "127.0.0.1"), port))   # (a Windows probe: WSL's own address)
    ls.listen(4)
    ls.settimeout(20)
    p = subprocess.Popen(probe, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    log = []
    threading.Thread(target=lambda: [log.append(l) or print("probe| " + l, end="", flush=True) for l in p.stdout],
                     daemon=True).start()
    texts = [
        ("fragments", None),
        ("300 KiB in pieces", os.urandom(150 * 1024).hex().encode()),
        ("1.5 MiB", b"y" * (3 << 19)),
        ("short", b"short"),
    ]
    texts[0] = ("fragments", b"one-" + b"two-" + b"three")
    expect = {name: (min(len(t), (1 << 20) + 1), hashlib.sha1(t[:(1 << 20) + 1]).hexdigest()) for name, t in texts}
    times = []
    try:
        # link 1
        c, _ = ls.accept()
        times.append(time.monotonic())
        c.settimeout(20)
        c = tls(c)
        handshake(c)
        # the reader: a thread of its own (a real server reads while it writes; Schannel's send waits until its
        # record is written whole, so a server that only writes would wait on it for ever), first idle for 1.5 s
        # (not reading: the probe's 12 MiB fills the socket and its sends wait)
        inbox = queue.Queue()

        def reader(sock):
            time.sleep(1.5)
            try:
                while True:
                    inbox.put(read_message(sock))
            except (ConnectionError, OSError, ValueError) as e:
                inbox.put(("gone", repr(e).encode()))
        threading.Thread(target=reader, args=(c,), daemon=True).start()
        c.sendall(frame(1, b"one-", fin=False) + frame(9, b"p") + frame(0, b"two-", fin=False) + frame(0, b"three"))
        big = frame(1, texts[1][1])
        for i in range(0, len(big), 7000):
            c.sendall(big[i:i + 7000])
            time.sleep(0.002)
        c.sendall(frame(1, texts[2][1]))
        c.sendall(frame(1, texts[3][1]))
        print("server: link 1's texts sent", flush=True)
        got, own, ping = [], None, False
        t_end = time.monotonic() + 20
        while time.monotonic() < t_end and (len(got) < 4 or own is None or not ping):
            try:
                kind, data = inbox.get(timeout=max(0.1, t_end - time.monotonic()))
            except queue.Empty:
                break
            if kind == "gone":
                break
            print(f"server: {kind} {len(data)} bytes", flush=True)
            if kind == "ping":
                ping = True
            elif kind == "text" and data.startswith(b"got "):
                got.append(data.decode())
            elif kind == "text":
                own = data
        for (name, _), line in zip(texts, got + [""] * 4):
            n, h = expect[name]
            check(line == f"got {n} {h}", f"{name}: the probe got {n} bytes, sha1 {h[:12]} ({line[:60]!r})")
        n = 12 << 20
        check(own is not None and len(own) == n and own == (b"0123456789" * (n // 10 + 1))[:n],
              "the probe's 12 MiB text came whole")
        check(ping, "the probe's keep-alive ping came")
        c.shutdown(socket.SHUT_RDWR)                 # (no close frame: a drop; the reader ends)
        c.close()
        dropped = time.monotonic()
        # link 2, after the first wait
        c, _ = ls.accept()
        times.append(time.monotonic())
        w1 = times[1] - dropped
        c = tls(c)
        handshake(c)
        c.close()
        # link 3, after the doubled wait
        c, _ = ls.accept()
        times.append(time.monotonic())
        c = tls(c)
        handshake(c)
        c.sendall(frame(8, struct.pack(">H", 1000)))
        time.sleep(0.5)
        c.close()
        w2 = times[2] - times[1]
        # the first wait 0.8..1.2 s from the drop, the second 1.6..2.4 s (link 2 dropped at once after its handshake)
        check(0.75 <= w1 <= 1.35, f"the first wait after the drop: {w1:.2f} s (0.8..1.2 s and the noticing)")
        check(1.55 <= w2 <= 2.6, f"the second wait, doubled: {w2:.2f} s (1.6..2.4 s and the handshake)")
    except (ConnectionError, socket.timeout, IndexError) as e:
        check(False, f"the server's script stopped: {e!r}")
    p.wait(timeout=30)
    text = "".join(log)
    check("link ended" in text and "connecting again in" in text, "the probe said it would connect again")
    check(text.count("connected to") >= 3, "the probe connected three times")
    if os.environ.get("WS_EDGES_CERT") and probe[0].endswith(".exe"):
        # curl's Schannel send waits inside until its TLS record is written whole (vtls/schannel.c, "send entire
        # message or fail"): the probe never sees a send wait there (net/README.md, Limits)
        print("NOTE Schannel: the sends waited inside curl (" + ("they also waited in the thread" if
              "its sends waited for the socket" in text else "not in the thread") + ")", flush=True)
    else:
        check("its sends waited for the socket" in text, "the probe's big text went in parts (its sends waited)")
    sys.exit(fails)


if __name__ == "__main__":
    main()
