#!/usr/bin/env python3
"""Write a QUEUE.DAT (docs/m5-queue.md section 5) for emulator tests: the frame is the ASCII body plus
"END <8 hex digits: sum of every byte above>". Stdlib only; writes only OUT.

  mkqueue.py [--mode A|M] [--mark FOLDER NUM] [--done N] [--bad-sum] OUT
"""
import argparse


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--mode", default="A", choices=["A", "M"])
    ap.add_argument("--mark", nargs=2, metavar=("FOLDER", "NUM"), default=["100CANON", "0"])
    ap.add_argument("--done", type=int, default=0)
    ap.add_argument("--bad-sum", action="store_true", help="write a wrong checksum (the damaged-file case)")
    ap.add_argument("out")
    a = ap.parse_args()
    body = "T3IQ 1\nMODE %s\nMARK %s %04d\nDONE %d\n" % (a.mode, a.mark[0], int(a.mark[1]), a.done)
    s = sum(body.encode("ascii")) & 0xFFFFFFFF
    if a.bad_sum:
        s ^= 0x5A5A
    with open(a.out, "w", newline="") as f:
        f.write(body + "END %08x\n" % s)


if __name__ == "__main__":
    main()
