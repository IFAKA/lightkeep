#!/usr/bin/env python3
"""playtest_report.py - PLAN 19.5 step 11: one table row per player, read from the trail (src/trail.c).

Called by ./playtest.sh (read its --help). Reads the trail blob 8: a Mac save folder or blob8.bin, or the board's
"blob 8" hex dump. Event numbers come from src/trail.h and src/lightkeep.h, so they cannot drift.
"""
import os, re, struct, sys, termios, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# Targets: minutes of play at which each first must be done (PLAN 19.8 table, rows 0-1, 1-3, 3-5, 3-5, 5-7; the same
# numbers as table_end in checks/hal_first.c). Night 1 survived and the first dawn: PLAN 19.2 "Decisive number" (3 of 3).
TARGET_MIN = [("wood", "G_LOG", 1), ("table", "G_TABLE", 3), ("pick", "G_PICK1", 5), ("stone", "G_STONE", 5), ("torch", "G_TORCH", 7)]
HINTS = ["wood", "craft", "stone", "dusk", "place"]   # TK_HINT arg & 3 (stuck.c); (arg >> 2) & 3 == 0: place


def enum(path, first):
    t = open(os.path.join(ROOT, path)).read()
    m = re.search(r"enum\s*\{\s*" + first + r"\b(.*?)\}", t, re.S)
    names = [first] + [n.strip() for n in re.sub(r"/\*.*?\*/", "", m.group(1), flags=re.S).split(",") if n.strip()]
    return {n.split("=")[0].strip(): i for i, n in enumerate(names)}


TK = enum("src/trail.h", "TK_NONE")
G = enum("src/lightkeep.h", "G_LOG")


def load(path):
    if os.path.isdir(path):
        path = os.path.join(path, "blob8.bin")
    d = open(path, "rb").read()
    if d[:5] == b"blob ":                                   # the board's dump: "blob 8: N bytes", hex lines, "end"
        hexs = "".join(l.strip() for l in d.decode("ascii", "ignore").splitlines()[1:] if re.fullmatch(r"[0-9a-fA-F]+", l.strip()))
        d = bytes.fromhex(hexs)
    magic, nxt, cap, _ = struct.unpack("<4I", d[:16])
    if magic != 0x31525254:
        raise SystemExit("%s: not a trail (magic %08x)" % (path, magic))
    have = (len(d) - 16) // 4
    n = min(nxt, cap, have)
    ev = [struct.unpack("<HBB", d[16 + 4 * i:20 + 4 * i]) for i in range(n)]
    if nxt > cap:                                           # the ring wrapped: the oldest is at next % cap
        k = nxt % cap
        ev = ev[k:] + ev[:k]
    return ev


def fmt(s):
    return "-" if s is None else "%d:%02d" % (s // 60, s % 60)


def analyse(ev, since):
    """Cumulative play seconds: a visit's events carry the second in that visit; a visit with the same seq goes on."""
    base, seq, last_t, cur_seq = 0, None, 0, None
    first, hints, deaths, bites, card_bites = {}, [0] * 5, 0, 0, None
    visits, longest, vstart = 0, 0, 0
    dawn_at = night_ok = None
    died_night_before_dawn = False
    keep = since is None
    after_dawn_start = None
    end_total = 0
    for t, k, a in ev:
        if k == TK["TK_VISIT"]:
            if cur_seq is not None and t != cur_seq:       # a new visit: add the last one's length
                base += last_t; longest = max(longest, last_t); last_t = 0
            if t != cur_seq:
                visits += 1
            cur_seq = t
            keep = since is None or t >= since
            continue
        if not keep:
            continue
        last_t = max(last_t, t)
        now = base + t
        end_total = base + last_t
        if k == TK["TK_GOAL"]:
            for name, g, _ in TARGET_MIN:
                if a == G[g] and name not in first: first[name] = now
        elif k == TK["TK_HINT"]:
            hints[4 if ((a >> 2) & 3) == 0 else a & 3] += 1
        elif k == TK["TK_DIED"]:
            deaths += 1
            if a & 0x40 and dawn_at is None: died_night_before_dawn = True
        elif k == TK["TK_HARM"] and (a & 7) == 2 and dawn_at is None:
            bites += 1
        elif k == TK["TK_SLEEP"] and (a & 3) in (0, 1) and dawn_at is None:
            dawn_at = now
            if (a & 3) == 1: card_bites = (a >> 2) & 3          # the dawn card's count (mobs.c dawn_card)
        elif k == TK["TK_HARM"] and (a & 7) == 4 and dawn_at is None and (a >> 6) == 0:
            pass                                            # a night's hunter ended with you alive; the dawn card comes next
    longest = max(longest, last_t)
    total = end_total
    if dawn_at is not None and not died_night_before_dawn:
        night = "yes"
    elif died_night_before_dawn:
        night = "NO (died)"
    else:
        night = "no dawn"
    return dict(first=first, hints=hints, deaths=deaths, bites=bites if card_bites is None else card_bites, night=night, dawn_at=dawn_at, total=total, longest=longest, visits=visits,
                after=(total - dawn_at) if dawn_at is not None else None)


def row(name, r):
    why = []
    for nm, _, m in TARGET_MIN:
        v = r["first"].get(nm)
        if v is None or v > m * 60: why.append("%s%s" % (nm, " never" if v is None else " " + fmt(v) + " > %d:00" % m))
    if r["night"] != "yes": why.append("night 1 " + r["night"])
    return why


def report(paths, since):
    cols = ["player", "wood", "table", "pick", "stone", "torch", "night 1", "bites", "sat", "after dawn", "hints w/c/s/d/p", "deaths", "verdict"]
    rows, ok, dawns = [], 0, 0
    for p in paths:
        name = os.path.basename(os.path.normpath(p))
        r = analyse(load(p), since)
        why = row(name, r)
        ok += not why
        dawns += r["dawn_at"] is not None and r["night"] == "yes"
        rows.append([name] + [fmt(r["first"].get(n)) for n, _, _ in TARGET_MIN] +
                    [r["night"], str(r["bites"]), fmt(r["total"]), fmt(r["after"]) if r["after"] is not None else "-",
                     "/".join(map(str, r["hints"])), str(r["deaths"]), "PASS" if not why else "FAIL: " + ", ".join(why)])
    w = [max(len(c), *(len(x[i]) for x in rows)) for i, c in enumerate(cols)]
    print("  ".join(c.ljust(w[i]) for i, c in enumerate(cols)))
    for x in rows:
        print("  ".join(c.ljust(w[i]) for i, c in enumerate(x)))
    n = len(rows)
    print("targets (minutes of play, PLAN 19.8): " + ", ".join("%s %d" % (a, m) for a, _, m in TARGET_MIN) +
          "; night 1 survived (PLAN 19.2: first dawn, target %d of %d players)" % (n, n))
    print("not judged, no target in the PLAN: bites, sitting length (PLAN 19.1: design for 10 min), time after dawn (a second day wanted: ask the player), hints, deaths")
    print("%s: %d of %d players pass; %d of %d reached the first dawn alive" % ("PASS" if ok == n else "FAIL", ok, n, dawns, n))
    return 0 if ok == n else 1


def board(name, port, outdir):
    import glob
    port = port or (glob.glob("/dev/cu.usbmodem*") or [None])[0]
    if not port: raise SystemExit("no /dev/cu.usbmodem* port: is the board plugged in and running the USB build?")
    fd = os.open(port, os.O_RDWR | os.O_NOCTTY)
    a = termios.tcgetattr(fd); a[0] = a[1] = a[3] = 0; a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL; a[4] = a[5] = termios.B115200
    termios.tcsetattr(fd, termios.TCSANOW, a)
    os.write(fd, b"\n"); time.sleep(0.2); os.read(fd, 65536) if False else None
    os.write(fd, b"blob 8\n")
    buf, t0 = b"", time.time()
    while time.time() - t0 < 180 and not buf.endswith(b"end\n") and b"\nend\n" not in buf:
        try: buf += os.read(fd, 65536)
        except BlockingIOError: time.sleep(0.05)
    os.close(fd)
    i = buf.find(b"blob 8:")
    if i < 0: raise SystemExit("the board did not answer 'blob 8' (the screen build needs KEYS_USB / the USB serial)")
    os.makedirs(outdir, exist_ok=True)
    out = os.path.join(outdir, name + ".hex")
    open(out, "wb").write(buf[i:])
    ev = load(out)
    seqs = [t for t, k, a in ev if k == TK["TK_VISIT"]]
    print("saved %s (%d events). Last visit number: %d. For the next player on this board: ./playtest.sh report --since %d <file>" % (out, len(ev), max(seqs or [0]), max(seqs or [0]) + 1))
    return 0


def main(argv):
    since, args = None, []
    it = iter(argv)
    for x in it:
        if x == "--since": since = int(next(it))
        else: args.append(x)
    if args and args[0] == "board":
        a = args[1:]
        port = a[a.index("--port") + 1] if "--port" in a else None
        a = [x for i, x in enumerate(a) if x != "--port" and (i == 0 or a[i - 1] != "--port")]
        return board(a[0], port, "playtest")
    return report(args or ["saves"], since)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
