#!/usr/bin/env python3
"""Renderiza la salida real de demo_curl.sh como captura de terminal."""
import os, sys, textwrap
from PIL import Image, ImageDraw, ImageFont
RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
txt = open(os.path.join(RAIZ, "datos/demo_curl/salida_terminal.txt"), encoding="utf-8").read().rstrip("\n").split("\n")
lineas = ["$ ./scripts/demo_curl.sh"]
for l in txt:
    lineas += textwrap.wrap(l, 78, subsequent_indent="  ") or [""]
f = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf", 26)
alto = 36
W, H = 1460, 60 + alto * len(lineas) + 20
im = Image.new("RGB", (W, H), "#1e1e1e"); d = ImageDraw.Draw(im)
d.rectangle((0, 0, W, 44), fill="#3a3a3a")
for k, c in enumerate(("#ff5f56", "#ffbd2e", "#27c93f")):
    d.ellipse((18 + 34 * k, 12, 38 + 34 * k, 32), fill=c)
d.text((140, 8), "Terminal — banco simavr (iot-arduino-wifi-esp8266)", fill="#dddddd", font=f)
for i, l in enumerate(lineas):
    col = "#7ee787" if l.startswith("$") else ("#ffd866" if l.startswith("---") else "#e6e6e6")
    if '"v":1,"r":1' in l or "V=1 R=1" in l: col = "#ff9b73"
    d.text((20, 60 + alto * i), l, fill=col, font=f)
im.save(os.path.join(RAIZ, "figuras", "fig_terminal.png"))
