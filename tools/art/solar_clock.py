#!/usr/bin/env python3
"""Draw the source pixels for OptiCraft's nine original pocket clock icons."""
import argparse
import json
from pathlib import Path

from PIL import Image, ImageDraw


def sprite(phase):
    im = Image.new("RGBA", (16, 16))
    d = ImageDraw.Draw(im)
    d.rectangle((6, 0, 9, 2), fill="#352520")
    d.rectangle((7, 0, 8, 1), fill="#d49144")
    d.polygon([(3, 2), (12, 2), (14, 4), (14, 12), (12, 14),
               (3, 14), (1, 12), (1, 4)], fill="#33231f")
    d.polygon([(3, 3), (12, 3), (13, 5), (13, 11), (11, 13),
               (4, 13), (2, 11), (2, 5)], fill="#b56d35")
    d.line([(2, 6), (2, 5), (4, 3), (9, 3)], fill="#ffd38a")
    d.line([(13, 10), (13, 11), (11, 13), (7, 13)], fill="#824a31")
    d.rectangle((4, 5, 11, 11), fill="#281f32")
    if phase == 8:
        d.line([(6, 9), (9, 6)], fill="#957a75", width=2)
        return im
    sky = ["#bd725e", "#4f829a", "#67a5af", "#4f829a",
           "#994866", "#373551", "#262940", "#373551"][phase]
    d.rectangle((4, 5, 11, 10), fill=sky)
    d.line([(4, 10), (6, 10), (7, 9), (8, 9), (9, 10), (11, 10)],
           fill="#33494b" if phase < 5 else "#494060")
    x, y = [(4, 8), (6, 7), (8, 6), (9, 7), (10, 8),
            (6, 8), (8, 7), (10, 8)][phase]
    if phase < 5:
        d.rectangle((x, y, x + 1, y + 1), fill="#fff0a0")
        if phase == 2:
            d.point((7, 6), fill="#ffd574")
            d.point((10, 6), fill="#ffd574")
    else:
        d.line([(x, y), (x, y + 1), (x + 1, y + 1)], fill="#d5eaff")
        d.point((5 if phase != 5 else 10, 6), fill="#b2b7d2")
    return im


def main():
    p = argparse.ArgumentParser()
    p.add_argument("atlas", type=Path)
    p.add_argument("png", type=Path)
    args = p.parse_args()
    data = json.loads(args.atlas.read_text())["sprites"]
    im = Image.open(args.png).convert("RGBA")
    for phase in range(9):
        r = data[f"oc_solar_clock_{phase}"]
        assert (r["w"], r["h"]) == (16, 16)
        im.paste(sprite(phase), (r["x"], r["y"]))
    im.save(args.png)


if __name__ == "__main__":
    main()
