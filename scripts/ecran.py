"""Reads the console's text screen over the network, several times, and merges
the lines received: some datagrams are lost on the way when the console is
wired to a home router (docs/RESEAU.md), and one read is often incomplete.

    python scripts/ecran.py          four reads
    python scripts/ecran.py 2        two reads

Prints the screen lines as "Enn text". Standard library only.
"""
import os
import subprocess
import sys
import tempfile
import time

NETLOG = os.path.join(os.path.dirname(os.path.abspath(__file__)), "netlog.py")


def main():
    reads = int(sys.argv[1]) if len(sys.argv) > 1 else 4
    rows = {}
    for _ in range(reads):
        path = os.path.join(tempfile.gettempdir(), "xo-ecran-%d.txt" % os.getpid())
        if os.path.exists(path):
            os.remove(path)
        subprocess.run([sys.executable, NETLOG, "--seconds", "2", "--output", path, "TEXTE"],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        if os.path.exists(path):
            with open(path, encoding="ascii", errors="replace") as lines:
                for line in lines:
                    parts = line.rstrip("\n").split(" ", 2)
                    if len(parts) == 3 and parts[2][:1] == "E" and parts[2][1:3].isdigit():
                        rows[int(parts[2][1:3])] = parts[2][4:]     # The latest read wins.
            os.remove(path)
        time.sleep(2.5)                     # Let the path recover before the next read.
    for number in sorted(rows):
        print("E%02d %s" % (number, rows[number]))
    return 0 if rows else 1


if __name__ == "__main__":
    sys.exit(main())
