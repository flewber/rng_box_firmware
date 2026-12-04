# Talk to a sketch over USB serial without pyserial.
# usage: tools/serial_talk.py <port> <seconds> [cmd ...]; "S" sends S<unix time> at a second boundary (rtc_check)
import os, sys, time, termios, select
port, dur, cmds = sys.argv[1], float(sys.argv[2]), sys.argv[3:]
fd = os.open(port, os.O_RDWR | os.O_NOCTTY)
a = termios.tcgetattr(fd); a[0] = a[1] = a[3] = 0; a[2] |= termios.CLOCAL | termios.CREAD
a[4] = a[5] = termios.B115200; termios.tcsetattr(fd, termios.TCSANOW, a)
time.sleep(1.0)
for c in cmds:
    if c == "S":
        time.sleep(1 - time.time() % 1)
        c = "S%d" % round(time.time())
    os.write(fd, (c + "\n").encode()); time.sleep(0.3)
end = time.time() + dur; buf = b""
while time.time() < end:
    r, _, _ = select.select([fd], [], [], 0.2)
    if r: buf += os.read(fd, 4096)
sys.stdout.write(buf.decode(errors="replace"))
