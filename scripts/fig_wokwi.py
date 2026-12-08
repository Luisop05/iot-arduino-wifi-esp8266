#!/usr/bin/env python3
"""Compone las capturas de Wokwi (chip ESP-01): filas [circuito | monitor serie]."""
import os
from PIL import Image, ImageDraw, ImageFont
RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
C = lambda n: os.path.join(RAIZ, "capturas", n)
F = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSerif-Bold.ttf", 20)


def fila(nombre, etiqueta):
    im = Image.open(C(nombre)).convert("RGB")
    circ = im.crop((95, 280, 445, 560))
    mon = im.crop((62, 590, 800, 778))
    h = 300
    circ = circ.resize((int(circ.width * h / circ.height), h), Image.LANCZOS)
    mon = mon.resize((int(mon.width * h / mon.height), h), Image.LANCZOS)
    p = Image.new("RGB", (circ.width + 12 + mon.width, h + 34), "white")
    ImageDraw.Draw(p).text((4, 4), etiqueta, fill="black", font=F)
    p.paste(circ, (0, 34)); p.paste(mon, (circ.width + 12, 34))
    return p


def figura(filas, salida):
    ps = [fila(n, e) for n, e in filas]
    W = max(p.width for p in ps); H = sum(p.height for p in ps) + 14 * (len(ps) - 1)
    out = Image.new("RGB", (W, H), "white"); y = 0
    for p in ps:
        out.paste(p, (0, y)); y += p.height + 14
    out.save(os.path.join(RAIZ, "figuras", salida))


figura([("wokwi_chip_antes.jpg", "(a) GET /estado: los dos LED apagados (v=0, r=0)"),
        ("wokwi_chip_A1.jpg", "(b) una sola petición, GET /ambos/1: orden A1, los dos LED encendidos"),
        ("wokwi_chip_A0.jpg", "(c) una sola petición, GET /ambos/0: orden A0, los dos LED apagados")], "fig_wokwi.png")
figura([("wokwi_chip_wifi_off.jpg", "(a) WIFI OFF con los LED encendidos: WIFI DISCONNECT y modo seguro (LED apagados)"),
        ("wokwi_chip_wifi_on.jpg", "(b) WIFI ON: el módulo se reconecta y vuelve a responder (wifi=1); los LED siguen apagados")], "fig_wokwi_wifi.png")
figura([("wokwi_chip_telemetria.jpg", "Telemetría: POST JSON del UNO por el enlace 4 y respuesta HTTP 200 leída con AT+CIPRECVDATA")], "fig_wokwi_telemetria.png")
