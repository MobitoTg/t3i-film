#!/usr/bin/env python3
"""Turn a pmemsave of Canon's bitmap VRAM (960-byte pitch, 8-bit palette indices) into a PPM/PNG the way
tools/menu-preview.c colours it: 1 white, 2 black, 5 cyan, 38..79 grey ramp, anything else magenta.
  vram2png.py VRAM.BIN OUT.ppm
"""
import sys

PITCH, W, H = 960, 720, 480


def rgb(i):
    if i == 1:
        return (255, 255, 255)
    if i == 2:
        return (0, 0, 0)
    if i == 5:
        return (0, 190, 200)
    if 38 <= i <= 79:
        g = (i - 38) * 255 // 41
        return (g, g, g)
    return (255, 0, 255)


def main():
    data = open(sys.argv[1], "rb").read()
    out = bytearray(b"P6\n%d %d\n255\n" % (W, H))
    for y in range(H):
        for x in range(W):
            out += bytes(rgb(data[x + y * PITCH]))
    open(sys.argv[2], "wb").write(out)


if __name__ == "__main__":
    main()
