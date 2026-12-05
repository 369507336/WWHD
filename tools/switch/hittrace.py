#!/usr/bin/env python3
"""The hit trace: what happens in each presented frame around the hits of a fight (docs/debug-server.md).

  hittrace.py rec [N] [--out DIR]       record N presented frames (default 12000, about 100 s at 120 fps) with
                                        the console's "hittrace rec N"; the log streams to a file meanwhile.
                                        Writes DIR/trace_HHMMSS.txt and DIR/log_HHMMSS.log (default build/hittrace)
  hittrace.py analyse TRACE [--window W]
                                        each hit the game registered (its pause timer, dScnPly_ply_c::nextPauseTimer),
                                        the frames around it and what loaded there; then the slow frames and the
                                        files opened

Columns of a trace (one row per presented frame): t_us dt_us render_us main_us passes steps held hits hit_max pause
draws uploads upload_kib upload_us translations dksh_loads shader_us fs_calls fs_us fs_kib voices buttons.
steps: logic steps finished; held: of them, held by the game's pause timer (the world and camera stop, the frame
is still drawn); hit_max: the largest new pause value (a hit: 1 logic step per unit, 33 ms at 30 steps a second).
Lines "# open T PATH": files the game opened (T in us). The console's address as for wwhd_debug.py.
"""
import argparse
import datetime
import os
import sys
import threading

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import wwhd_debug as dbg  # noqa: E402

COLS = ("t dt render main passes steps held hits hitmax pause draws up upkib upus trans dksh shus "
        "fs fsus fskib voices buttons").split()
BUTTONS = (("A", 1), ("B", 2), ("X", 4), ("Y", 8), ("L", 64), ("R", 128), ("ZL", 256), ("ZR", 512))


def host_of(args):
    if args.host:
        return args.host
    if os.environ.get("WWHD_SWITCH_HOST"):
        return os.environ["WWHD_SWITCH_HOST"]
    with open(os.path.join("build", "switch_host.txt")) as f:
        return f.read().split()[0]


def rec(args):
    host = host_of(args)
    os.makedirs(args.out, exist_ok=True)
    stamp = datetime.datetime.now().strftime("%H%M%S")
    trace_path = os.path.join(args.out, f"trace_{stamp}.txt")
    log_path = os.path.join(args.out, f"log_{stamp}.log")
    stop = threading.Event()

    def stream():
        c = dbg.Conn(host, args.port, timeout=10.0)
        c.sock.sendall(b"log\n")
        c.sock.settimeout(0.5)
        with open(log_path, "wb") as f:
            while not stop.is_set():
                try:
                    d = c.sock.recv(65536)
                except OSError:
                    continue
                if not d:
                    break
                f.write(d)
        c.close()

    th = threading.Thread(target=stream, daemon=True)
    th.start()
    c = dbg.Conn(host, args.port, timeout=10.0)
    print(datetime.datetime.now().strftime("%H:%M:%S"), f"recording {args.frames} frames: start now", flush=True)
    text = c.command("hittrace", "rec", str(args.frames), timeout=args.frames / 20 + 60).decode(errors="replace")
    c.close()
    with open(trace_path, "w") as f:
        f.write(text)
    stop.set()
    th.join(2)
    print(datetime.datetime.now().strftime("%H:%M:%S"), f"done: {trace_path}, {log_path}")


def load(path):
    rows, opens = [], []
    with open(path) as f:
        for line in f:
            if line.startswith("# open"):
                p = line.split(None, 3)
                opens.append((int(p[2]), p[3].strip()))
            elif line.strip() and not line.startswith("#"):
                v = line.split()
                rows.append(dict(zip(COLS, [int(x) for x in v[:-1]] + [int(v[-1], 16)])))
    return rows, opens


def row_text(r, mark=""):
    bs = "".join(n for n, m in BUTTONS if r["buttons"] & m)
    return (f"{mark:2}{r['t'] / 1000:9.1f} {r['dt'] / 1000:6.2f} {r['render'] / 1000:6.2f} {r['main'] / 1000:6.2f} "
            f"{r['steps']:2} {r['held']:2} {r['hitmax'] or '':>3} {r['pause']:3} | up {r['up']:2} {r['upkib']:5} KiB "
            f"{r['upus'] / 1000:5.2f} ms | sh {r['trans']:2} {r['dksh']:2} {r['shus'] / 1000:5.2f} ms | fs {r['fs']:3} "
            f"{r['fskib']:5} KiB {r['fsus'] / 1000:5.2f} ms | vo {r['voices']:2} {bs}")


HEADER = ("    time_ms  dt_ms rend_ms main_ms st hd hit pse | uploads              | shaders: new, loads | files"
          "                 | voices buttons")


def analyse(args):
    rows, opens = load(args.trace)
    if not rows:
        sys.exit("no frames in " + args.trace)
    w = args.window
    print(f"{len(rows)} frames, {rows[-1]['t'] / 1e6:.1f} s, mean dt {sum(r['dt'] for r in rows) / len(rows) / 1000:.2f} ms, "
          f"logic steps {sum(r['steps'] for r in rows)}, held by the pause {sum(r['held'] for r in rows)}, "
          f"hits {sum(r['hits'] for r in rows)}")
    hits = [i for i, r in enumerate(rows) if r["hits"]]
    sizes = {}
    for i in hits:
        sizes[rows[i]["hitmax"]] = sizes.get(rows[i]["hitmax"], 0) + 1
    print("hits by pause value (logic steps held): " + ", ".join(f"{k}: {v}" for k, v in sorted(sizes.items())))
    for k, i in enumerate(hits):
        r = rows[i]
        print(f"\n=== hit {k + 1}: pause value {r['hitmax']} at {r['t'] / 1000:.0f} ms")
        print(HEADER)
        lo, hi = max(0, i - w), min(len(rows), i + w * 3)
        for j in range(lo, hi):
            print(row_text(rows[j], ">" if j == i else ""))
        for t, p in opens:
            if rows[lo]["t"] <= t <= rows[hi - 1]["t"]:
                print(f"   file opened at {t / 1000:.1f} ms: {p}")
    slow = [i for i, r in enumerate(rows) if r["dt"] > args.slow * 1000]
    near = [i for i in slow if any(abs(rows[i]["t"] - rows[h]["t"]) < 500000 for h in hits)]
    print(f"\nframes over {args.slow:g} ms: {len(slow)} ({len(near)} within 0.5 s of a hit); longest "
          f"{max(r['dt'] for r in rows) / 1000:.1f} ms")
    for i in slow[:40]:
        print(row_text(rows[i], "*" if i in near else ""))
    tot = lambda k: sum(r[k] for r in rows)  # noqa: E731
    print(f"\nin all: texture uploads {tot('up')} ({tot('upkib')} KiB, {tot('upus') / 1000:.1f} ms), new shaders "
          f"{tot('trans')}, shader loads {tot('dksh')}, file calls {tot('fs')} ({tot('fskib')} KiB), voices {tot('voices')}")
    print(f"files opened: {len(opens)}")
    for t, p in opens[:60]:
        print(f"  {t / 1000:9.1f} ms {p}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--host")
    ap.add_argument("--port", type=int, default=6543)
    sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("rec")
    r.add_argument("frames", type=int, nargs="?", default=12000)
    r.add_argument("--out", default=os.path.join("build", "hittrace"))
    a = sub.add_parser("analyse")
    a.add_argument("trace")
    a.add_argument("--window", type=int, default=8, help="frames shown before each hit (three times as many after)")
    a.add_argument("--slow", type=float, default=20.0, help="frames longer than this (ms) are listed")
    args = ap.parse_args()
    rec(args) if args.cmd == "rec" else analyse(args)


if __name__ == "__main__":
    main()
