#!/usr/bin/env python3
"""Draws the program icon (the Mbox from the hub's header) as mbox.ico and mbox.png, next to this file. Needs Pillow."""
import os

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
BACK, EDGE, FRONT = (23, 25, 28, 255), (51, 55, 61, 255), (60, 207, 180, 255)


def draw(size):
    s = size * 8
    image = Image.new("RGBA", (s, s))
    d = ImageDraw.Draw(image)
    u = lambda v: round(v * s)
    line = max(u(0.06), u(1.3 / size))
    d.rounded_rectangle((u(0.02), u(0.02), u(0.98), u(0.98)), u(0.2), fill=BACK, outline=EDGE, width=max(1, u(0.012)))
    d.rounded_rectangle((u(0.14), u(0.27), u(0.86), u(0.73)), u(0.1), outline=FRONT, width=line)
    for x in (0.355, 0.57):
        d.ellipse((u(x - 0.075), u(0.425), u(x + 0.075), u(0.575)), fill=FRONT)
    d.rectangle((u(0.7), u(0.41), u(0.7) + line, u(0.59)), fill=FRONT)
    return image.resize((size, size), Image.LANCZOS)


sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
images = [draw(n) for n in sizes]
images[-1].save(os.path.join(HERE, "mbox.ico"), sizes=[(n, n) for n in sizes], append_images=images[:-1])
images[-1].save(os.path.join(HERE, "mbox.png"), optimize=True)
