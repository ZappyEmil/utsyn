"""Plays router for a display built with CONFIG_UTSYN_USB_NET, over the USB cable.

The board gets 10.77.0.2 and reaches the internet through this program: TCP is ended here and
carried on by ordinary sockets, names are looked up by the PC, and clock requests are passed on.
Nothing on the PC is reconfigured and no administrator rights are needed.
"""
import base64
import re
import socket
import struct
import threading
import time

from device import Device

PC, BOARD = bytes([10, 77, 0, 1]), bytes([10, 77, 0, 2])
PC_MAC, BOARD_MAC = bytes([2, 0, 0, 0x77, 0, 1]), bytes([2, 0, 0, 0x77, 0, 2])
FIN, SYN, RST, PSH, ACK = 1, 2, 4, 8, 16
MSS = 1400


def checksum(b):
    if len(b) & 1:
        b += b"\0"
    s = sum(struct.unpack(f"!{len(b) // 2}H", b))
    while s >> 16:
        s = (s & 0xFFFF) + (s >> 16)
    return ~s & 0xFFFF


class Tcp:
    """One connection with the board. `sock` is the other half, on the PC."""

    def __init__(self, net, key, sock, active):
        self.net, self.key, self.sock = net, key, sock          # key: (board port, peer ip, peer port)
        self.una = self.nxt = 1000                              # oldest unacknowledged, next to send
        self.rcv = 0
        self.window = 0
        self.buf = bytearray()                                  # bytes from una onwards
        self.fin = self.fin_sent = self.closed = False
        self.up = False
        self.cv = threading.Condition()
        self.moved = time.time()
        if active:
            self.send(SYN)
            self.nxt += 1

    def send(self, flags, data=b"", seq=None):
        port, ip, peer = self.key
        seq = self.nxt if seq is None else seq
        opt = struct.pack("!BBH", 2, 4, MSS) if flags & SYN else b""
        h = struct.pack("!HHIIBBHHH", peer, port, seq & 0xFFFFFFFF, self.rcv & 0xFFFFFFFF, (5 + len(opt) // 4) << 4, flags, 60000, 0, 0) + opt
        c = checksum(ip + BOARD + struct.pack("!BBH", 0, 6, len(h) + len(data)) + h + data)
        self.net.ip(6, ip, h[:16] + struct.pack("!H", c) + h[18:] + data)

    def input(self, seq, ack, flags, window, data):
        with self.cv:
            if flags & RST:
                return self.close()
            if flags & SYN:
                self.rcv = seq + 1
                if not flags & ACK:                             # the board is calling: answer
                    if self.nxt == self.una:
                        self.nxt += 1
                    self.send(SYN | ACK, seq=self.una)
                    self.window = window
                    return
            if flags & ACK:
                n = (ack - self.una) & 0xFFFFFFFF
                if 0 < n <= self.nxt - self.una:
                    if not self.up:                             # the handshake took one number
                        self.up, n = True, n - 1
                        self.una += 1
                    k = min(n, len(self.buf))
                    del self.buf[:k]
                    self.una += n
                    self.moved = time.time()
                self.window = window
            if data or flags & FIN:
                if seq == self.rcv & 0xFFFFFFFF:
                    self.rcv += len(data)
                    if data:
                        try:
                            self.sock.sendall(data)
                        except OSError:
                            pass
                    if flags & FIN:
                        self.rcv += 1
                        try:
                            self.sock.shutdown(socket.SHUT_WR)
                        except OSError:
                            pass
                self.send(ACK)
            elif flags & SYN:
                self.send(ACK)
            self.cv.notify_all()
        self.push()

    def push(self):
        with self.cv:
            if not self.up or self.closed:
                return
            while True:
                at = self.nxt - self.una
                room = min(self.window - at, MSS, len(self.buf) - at)
                if room <= 0:
                    break
                self.send(ACK | PSH, bytes(self.buf[at:at + room]))
                self.nxt += room
            if self.fin and not self.fin_sent and self.nxt - self.una == len(self.buf):
                self.send(FIN | ACK)
                self.nxt += 1
                self.fin_sent = True

    def pump(self):                                             # PC socket -> board
        try:
            while not self.closed:
                d = self.sock.recv(8192)
                if not d:
                    break
                with self.cv:
                    self.buf += d
                    self.push()
                    while len(self.buf) > 30000 and not self.closed:
                        self.cv.wait(1)
        except OSError:
            pass
        with self.cv:
            self.fin = True
            self.push()

    def tick(self):
        with self.cv:
            if self.nxt > self.una and time.time() - self.moved > 1.5 and not self.closed:   # say it again
                self.moved = time.time()
                if not self.up:
                    self.send(SYN if self.rcv == 0 else SYN | ACK, seq=self.una)
                else:
                    self.nxt, self.fin_sent = self.una, False
                    self.push()

    def close(self):
        self.closed = True
        self.net.conns.pop(self.key, None)
        try:
            self.sock.close()
        except OSError:
            pass
        self.cv.notify_all()


class Net(Device):
    def __init__(self, port, serve=8377, blocked=()):
        super().__init__(port)
        self.conns, self.log, self.blocked = {}, "", set(blocked)
        self.offline = False
        self.names = {}
        self.out = threading.Lock()
        self.eport = 40000
        self.last = b""
        threading.Thread(target=self._read, daemon=True).start()
        threading.Thread(target=self._tick, daemon=True).start()
        self.listener = socket.create_server(("127.0.0.1", serve))
        threading.Thread(target=self._serve, daemon=True).start()

    # ---- console, sharing the cable with the packets
    def _write(self, line):
        with self.out:
            self.s.write(line)

    def _read(self):
        rest = ""
        while True:
            try:
                b = self.s.read(max(1, self.s.in_waiting))
            except Exception:                                   # the board restarted
                time.sleep(0.5)
                try:
                    self.s.close(); self.s.open()
                except Exception:
                    pass
                continue
            if not b:
                continue
            rest += b.decode("latin-1")
            while (m := re.search(r"~([A-Za-z0-9+/=]*)\n", rest)):
                self.log += rest[:m.start()]
                rest = rest[m.end():]
                try:
                    self.frame(base64.b64decode(m[1]))
                except Exception as e:
                    self.log += f"[usbnet: {e!r}]\n"
            if "~" not in rest:
                self.log += rest
                rest = ""

    def ask(self, command, until=None, seconds=3):
        at = len(self.log)
        self._write((command + "\n").encode())
        end = time.time() + seconds
        while time.time() < end:
            if until and re.search(until, self.log[at:]):
                break
            time.sleep(0.02)
        return self.log[at:]

    def wait(self, pattern, seconds, since=0):
        end = time.time() + seconds
        while time.time() < end:
            if (m := re.search(pattern, self.log[since:])):
                return m
            time.sleep(0.05)
        return None

    # ---- packets
    def ether(self, kind, payload):
        if not self.offline:
            self._write(b"~" + base64.b64encode(BOARD_MAC + PC_MAC + struct.pack("!H", kind) + payload) + b"\n")

    def ip(self, proto, src, payload):
        h = struct.pack("!BBHHHBBH4s4s", 0x45, 0, 20 + len(payload), 0, 0x4000, 64, proto, 0, src, BOARD)
        self.ether(0x0800, h[:10] + struct.pack("!H", checksum(h)) + h[12:] + payload)

    def udp(self, src, sport, dport, data):
        self.ip(17, src, struct.pack("!HHHH", sport, dport, 8 + len(data), 0) + data)

    def frame(self, f):
        if self.offline or len(f) < 34:
            return
        kind = struct.unpack("!H", f[12:14])[0]
        if kind == 0x0806 and f[20:22] == b"\0\1" and f[38:42] == PC:
            return self.ether(0x0806, f[14:20] + b"\0\2" + PC_MAC + PC + BOARD_MAC + BOARD)
        if kind != 0x0800:
            return
        p = f[14:14 + struct.unpack("!H", f[16:18])[0]]
        ihl, dst = (p[0] & 15) * 4, p[16:20]
        b = p[ihl:]
        if p[9] == 17:
            sport, dport = struct.unpack("!HH", b[:4])
            job = self.dns if dport == 53 else self.relay if dport == 123 else None
            if job:
                threading.Thread(target=job, args=(dst, sport, dport, b[8:]), daemon=True).start()
        elif p[9] == 6:
            sport, dport, seq, ack, off, flags, window = struct.unpack("!HHIIBBH", b[:16])
            key, data = (sport, dst, dport), b[(off >> 4) * 4:]
            c = self.conns.get(key)
            if c:
                c.input(seq, ack, flags, window, data)
            elif flags & SYN and not flags & ACK:
                threading.Thread(target=self.connect, args=(key, seq, window), daemon=True).start()

    def connect(self, key, seq, window):
        _, dst, port = key
        host = "127.0.0.1" if dst == PC else socket.inet_ntoa(dst)
        try:
            if self.names.get(dst) in self.blocked:
                raise OSError("blocked by the test")
            s = socket.create_connection((host, port), 8)
        except OSError:                                         # refuse
            h = struct.pack("!HHIIBBHHH", port, key[0], 0, seq + 1 & 0xFFFFFFFF, 0x50, RST | ACK, 0, 0, 0)
            c = checksum(dst + BOARD + struct.pack("!BBH", 0, 6, 20) + h)
            return self.ip(6, dst, h[:16] + struct.pack("!H", c) + h[18:])
        s.settimeout(None)
        c = Tcp(self, key, s, False)
        self.conns[key] = c
        c.input(seq, 0, SYN, window, b"")
        c.pump()

    def dns(self, dst, sport, dport, q):
        i, labels = 12, []
        while q[i]:
            labels.append(q[i + 1:i + 1 + q[i]].decode()); i += q[i] + 1
        name, kind = ".".join(labels), struct.unpack("!H", q[i + 1:i + 3])[0]
        ans = []
        if kind == 1:
            try:
                ans = [socket.inet_aton(a[4][0]) for a in socket.getaddrinfo(name, None, socket.AF_INET, socket.SOCK_STREAM)][:1]
            except OSError:
                pass
        for a in ans:
            self.names[a] = name
        head = q[:2] + (b"\x81\x80" if ans or kind != 1 else b"\x81\x83") + struct.pack("!HHHH", 1, len(ans), 0, 0)
        self.udp(dst, 53, sport, head + q[12:i + 5] + b"".join(b"\xc0\x0c" + struct.pack("!HHIH", 1, 1, 60, 4) + a for a in ans))

    def relay(self, dst, sport, dport, data):
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            s.settimeout(3)
            try:
                s.sendto(data, (socket.inet_ntoa(dst), dport))
                self.udp(dst, dport, sport, s.recv(1500))
            except OSError:
                pass

    def _serve(self):                                           # http://127.0.0.1:8377 is the board's web page
        while True:
            s, _ = self.listener.accept()
            self.eport = 40000 + (self.eport - 39999) % 20000
            key = (80, PC, self.eport)
            c = Tcp(self, key, s, True)
            self.conns[key] = c
            threading.Thread(target=c.pump, daemon=True).start()

    def _tick(self):
        while True:
            time.sleep(0.5)
            for c in list(self.conns.values()):
                c.tick()
                if c.fin_sent and c.una == c.nxt and time.time() - c.moved > 5:
                    with c.cv:
                        c.close()


if __name__ == "__main__":
    import sys
    n = Net(sys.argv[1])
    print("The board's page is at http://127.0.0.1:8377/  Ctrl+C stops.")
    at = 0
    while True:
        time.sleep(0.3)
        print(n.log[at:], end="", flush=True); at = len(n.log)
