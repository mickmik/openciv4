#!/usr/bin/env python3
"""Two sides of a recorded multiplayer game (tools/mp-crosstest.sh), compared: what each was built
with, and every sync checksum both computed for the same frame. Says whether they stayed in sync
and, if not, the first frame they parted at (with the turn), which is where to look: the frames
before it and their orders in both mp.log files, and with --state the game's state there.

    python3 tools/mp_compare.py <host folder> <join folder>

Exit status: 0 in sync, 1 out of sync, 2 nothing to compare."""
import os
import re
import sys

LINE = re.compile(r"^frame (\d+) turn (-?\d+) slice (-?\d+)(?: checksum ([0-9A-F]{8}))?(.*)$")


def read_env(folder):
    env = {}
    try:
        with open(os.path.join(folder, "env.txt"), encoding="utf-8") as f:
            for line in f:
                key, _, value = line.partition(":")
                env[key.strip()] = value.strip()
    except OSError:
        pass
    return env


def read_log(folder):
    checks, orders = {}, {}
    path = os.path.join(folder, "mp.log")
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            for line in f:
                m = LINE.match(line.strip())
                if not m:
                    continue
                frame, turn = int(m.group(1)), int(m.group(2))
                if m.group(4):
                    checks[frame] = (turn, m.group(4))
                if m.group(5).strip():
                    orders[frame] = m.group(5).strip()
    except OSError:
        print("no mp.log in %s" % folder)
    return checks, orders


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    a, b = sys.argv[1], sys.argv[2]
    env_a, env_b = read_env(a), read_env(b)
    print("%-10s %-40s %s" % ("", "first: " + env_a.get("role", "?"), "second: " + env_b.get("role", "?")))
    for key in ("commit", "gamecore", "system", "compiler", "python", "timeout", "exit"):
        va, vb = env_a.get(key, "?"), env_b.get(key, "?")
        mark = "" if va == vb or key in ("system", "compiler", "exit", "timeout") else "   <- differs"
        print("%-10s %-40s %s%s" % (key, va, vb, mark))
    if env_a.get("commit") != env_b.get("commit"):
        print("\nThe two sides ran different commits: a desync is expected; build the same one on both.")

    checks_a, orders_a = read_log(a)
    checks_b, orders_b = read_log(b)
    common = sorted(set(checks_a) & set(checks_b))
    if not common:
        print("\nNo frame checked on both sides: nothing to compare (did both play, with the same build?).")
        return 2
    last_turn = max(checks_a[f][0] for f in common)
    print("\n%d checks on both sides, frames %d to %d, up to turn %d." % (len(common), common[0], common[-1], last_turn))
    for f in common:
        if checks_a[f][1] != checks_b[f][1]:
            print("OUT OF SYNC first at frame %d (turn %d): %s against %s." % (f, checks_a[f][0], checks_a[f][1], checks_b[f][1]))
            before = [g for g in common if g < f]
            print("Last check in sync: frame %s." % (before[-1] if before else "none"))
            lo = before[-1] if before else 0
            parted = [g for g in sorted(set(orders_a) | set(orders_b)) if lo <= g <= f]
            if parted:
                print("Orders between the two (frame: first | second):")
                for g in parted:
                    print("  %d: %s | %s" % (g, orders_a.get(g, "-"), orders_b.get(g, "-")))
            return 1
    print("IN SYNC: every checksum the same.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
