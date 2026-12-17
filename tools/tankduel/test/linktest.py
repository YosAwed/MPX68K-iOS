#!/usr/bin/env python3
"""Two emulated X68000s running TANK DUEL over one RS-232C cable.

Both pick VS CABLE on the title screen, then play with random inputs. The
script checks that both ran the same match: every 64 frames the game
records a hash of its whole state in its debug block, and the hashes for
the same frame must agree.

  ./linktest.py --rom /path/to/IPLROM.DAT [--frames 3000] [--delay 15]
                [--jitter 10] [--fps-b 60] [--join-b 330] [--cut-a F,N]

--delay/--jitter: milliseconds each cable byte is held (order kept), on top
of real-time pacing at 60 frames a second. --fps-b runs machine B at another
rate. --join-b: frame at which B chooses VS CABLE. --cut-a F,N: pull the
cable on A at frame F for N frames.
"""
import argparse, os, socket, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
GAME = os.path.dirname(HERE)


def run_pair(a):
    elf = os.path.join(GAME, "game.elf")
    nm = os.environ.get("PREFIX", "m68k-linux-gnu-") + "nm"
    dbg = [l.split()[0] for l in subprocess.check_output([nm, elf]).decode().splitlines() if l.endswith(" dbg")][0]
    sa, sb = socket.socketpair()
    procs = []
    for tag, s, seed, fps, join in (("A", sa, 5, 60, a.join_a), ("B", sb, 9, a.fps_b, a.join_b)):
        joy = os.path.join(HERE, f"link{tag}.joy")
        with open(joy, "w") as f:
            f.write(f"0 0\n{join} 20\n{join + 6} 0\n")
        cmd = [os.path.join(HERE, "harness"), "-rom", a.rom, "-xdf", os.path.join(GAME, "tankduel.xdf"),
               "-frames", str(a.frames), "-linkfd", str(s.fileno()), "-fps", str(fps),
               "-delay", str(a.delay), "-jitter", str(a.jitter), "-seed", str(seed), "-joy", joy,
               "-random", str(max(a.join_a, a.join_b) + 200), "-tag", tag,
               "-watch", dbg, "-log", os.path.join(HERE, f"link{tag}.log"),
               "-shot", str(a.frames - 1), os.path.join(HERE, f"link{tag}.ppm")]
        if tag == "A" and a.cut_a:
            cmd += ["-cut"] + a.cut_a.split(",")
        procs.append(subprocess.Popen(cmd, pass_fds=[s.fileno()], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
    for p in procs:
        p.wait()


def load(tag):
    # each line: host frame, then frame, hash, mode, phase, stall, net, extra
    rows = []
    with open(os.path.join(HERE, f"link{tag}.log")) as f:
        for line in f:
            v = line.split()
            rows.append([int(v[0])] + [int(x, 16) for x in v[1:]])
    return rows


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--rom", required=True)
    ap.add_argument("--frames", type=int, default=3000)
    ap.add_argument("--delay", type=float, default=15)
    ap.add_argument("--jitter", type=float, default=10)
    ap.add_argument("--fps-b", type=float, default=60)
    ap.add_argument("--join-a", type=int, default=330)
    ap.add_argument("--join-b", type=int, default=330)
    ap.add_argument("--cut-a", default="")
    a = ap.parse_args()
    run_pair(a)
    hashes, ok = {}, True
    for tag in "AB":
        rows = load(tag)
        h = {r[1]: r[2] for r in rows if r[3] == 0 and r[1] and (r[1] & 63) == 1}
        hashes[tag] = h
        game = [r for r in rows if r[3] == 0]
        desync = any(r[6] & 0x10 for r in game)
        last = rows[-1]
        print(f"{tag}: frames simulated {last[1]}, player {(last[6] & 1) + 1 if game else '-'}, "
              f"longest wait {max((r[5] for r in game), default=0)} frames, desync reported: {desync}")
        ok &= not desync and bool(game)
    common = sorted(set(hashes["A"]) & set(hashes["B"]))
    bad = [f for f in common if hashes["A"][f] != hashes["B"][f]]
    print(f"state hashes compared: {len(common)}, different: {len(bad)}")
    ok &= bool(common) and not bad
    print("PASS" if ok else "FAIL")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
