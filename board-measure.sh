#!/bin/bash
# board-measure.sh - reads the measuring build's output (src/measure.c, lightkeep_measure.uf2) from the board's USB serial.
# Only listens: it never writes to the port, never touches BOOTSEL or the flash. Waits for /dev/cu.usbmodem*, follows the port
# across the board's one self-reset (the port goes away and comes back), stops at the line MEASURE DONE (180 s at most).
# Output: the lines on screen and in build/log/board-measure.log.  Usage: ./board-measure.sh [timeout_s]
cd "$(dirname "$0")" || exit 2
mkdir -p build/log
exec python3 -I - "${1:-180}" build/log/board-measure.log <<'PY'
import glob, os, sys, time, termios
limit, log = float(sys.argv[1]), sys.argv[2]
t0 = time.time(); lines = []; fd = None; buf = b""
def close():
    global fd
    if fd is not None:
        try: os.close(fd)
        except OSError: pass
    fd = None
while time.time() - t0 < limit:
    if fd is None:
        ports = glob.glob("/dev/cu.usbmodem*")
        if not ports: time.sleep(0.2); continue
        try:
            fd = os.open(ports[0], os.O_RDONLY | os.O_NOCTTY | os.O_NONBLOCK)
            a = termios.tcgetattr(fd); a[0] = a[1] = a[3] = 0; a[2] |= termios.CLOCAL | termios.CREAD; a[6][termios.VMIN] = 0
            termios.tcsetattr(fd, termios.TCSANOW, a)       # raw, read only (opening the port raises DTR: the board sees a terminal)
            print("(port open %s at %.1f s)" % (ports[0], time.time() - t0), flush=True)
        except OSError: close(); time.sleep(0.3); continue
    try: d = os.read(fd, 4096)
    except BlockingIOError: time.sleep(0.02); continue
    except OSError: close(); print("(port gone: waiting for it)", flush=True); continue
    if not d: time.sleep(0.02); continue
    buf += d
    while b"\n" in buf:
        l, buf = buf.split(b"\n", 1)
        l = l.decode("ascii", "replace").strip()
        if l.startswith("M ") or l == "MEASURE DONE":
            lines.append(l); print(l, flush=True)
        if l == "MEASURE DONE":
            open(log, "w").write("\n".join(lines) + "\n"); print("saved " + log); sys.exit(0)
open(log, "w").write("\n".join(lines) + "\n")
print("TIMEOUT after %d s, %d lines (saved %s)" % (limit, len(lines), log)); sys.exit(1)
PY
