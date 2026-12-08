#!/usr/bin/env python3
"""Esquema del montaje de la entrega final: Arduino UNO + ESP-01 (schemdraw)."""
import os
import schemdraw
import schemdraw.elements as elm

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
schemdraw.config(fontsize=10, font="DejaVu Serif", lw=1.2)

with schemdraw.Drawing(file=os.path.join(RAIZ, "figuras", "fig_esquema.png"), dpi=300, show=False) as d:
    # En schemdraw el slot 1 de los lados izquierdo/derecho es el de abajo
    uno = elm.Ic(pins=[
        elm.IcPin(name="D3 (TX sw)", side="left", slot="1/6", anchorname="D3"),
        elm.IcPin(name="D2 (RX sw)", side="left", slot="2/6", anchorname="D2"),
        elm.IcPin(name="5V", side="left", slot="5/6"),
        elm.IcPin(name="GND", side="left", slot="6/6"),
        elm.IcPin(name="D6", side="right", slot="4/4"),
        elm.IcPin(name="D7", side="right", slot="3/4"),
        elm.IcPin(name="D4", side="right", slot="2/4"),
        elm.IcPin(name="GND", side="right", slot="1/4", anchorname="GNDR"),
    ], size=(4.2, 6), pinspacing=1.0, edgepadW=0.5).anchor("center").at((0, 0))
    d += uno
    d += elm.Label().at((0, -3.6)).label("Arduino UNO (ATmega328P, 5 V)", fontsize=11)

    esp = elm.Ic(pins=[
        elm.IcPin(name="RX", side="right", slot="1/6"),
        elm.IcPin(name="TX", side="right", slot="2/6"),
        elm.IcPin(name="CH_PD", side="right", slot="3/6"),
        elm.IcPin(name="VCC", side="right", slot="4/6"),
        elm.IcPin(name="GND", side="right", slot="6/6"),
    ], size=(2.4, 6), pinspacing=1.0).anchor("center").at((-11.5, 0))
    d += esp
    d += elm.Label().at((-11.5, -3.6)).label("ESP-01 (ESP8266, 3,3 V)", fontsize=11)
    d += elm.Label().at((-11.5, -4.3)).label("firmware AT de Espressif", fontsize=9)

    # TX del ESP-01 -> D2 (3,3 V ya es un 1 logico para el AVR a 5 V)
    d += elm.Line().at(esp.TX).to(uno.D2)
    # D3 -> divisor 1 k / 2 k -> RX del ESP-01 (5 V -> 3,3 V)
    d += elm.Line().at(uno.D3).left().length(2.0)
    d += (r1 := elm.Resistor().left().label("1 kΩ", loc="bottom"))
    d += elm.Dot()
    pt = r1.end
    d += elm.Line().at(pt).to((esp.RX[0], pt[1]))
    d += elm.Resistor().at(pt).down().length(1.8).label("2 kΩ", loc="bottom", ofst=0.1)
    d += elm.Ground()

    # Regulador de 3,3 V alimentado desde 5 V (el pin 3,3 V del UNO no basta)
    x0, x1, y0, y1 = -7.2, -4.2, 4.3, 5.5
    ym = (y0 + y1) / 2
    for p_, q_ in (((x0, y0), (x1, y0)), ((x1, y0), (x1, y1)), ((x1, y1), (x0, y1)), ((x0, y1), (x0, y0))):
        d += elm.Line().at(p_).to(q_)
    d += elm.Label().at(((x0 + x1) / 2, y1 + 0.35)).label("regulador AMS1117-3.3", fontsize=9)
    d += elm.Label().at((x1 - 0.35, ym)).label("IN", fontsize=8)
    d += elm.Label().at((x0 + 0.45, ym)).label("OUT", fontsize=8)
    d += elm.Label().at(((x0 + x1) / 2, y0 + 0.3)).label("GND", fontsize=8)
    d += elm.Line().at(uno["5V"]).left().length(0.8)
    x5 = d.here
    d += elm.Line().at(x5).to((x5[0], ym))
    d += elm.Line().to((x1, ym))
    d += elm.Line().at(((x0 + x1) / 2, y0)).down().length(0.4)
    d += elm.Ground()
    d += elm.Line().at((x0, ym)).left().length(0.9)
    d += elm.Dot()
    n33 = d.here
    d += elm.Line().at(n33).left().length(1.0)
    d += elm.Capacitor().down().length(1.0).label("10 µF", loc="top")
    d += elm.Ground()
    d += elm.Line().at(n33).to((n33[0], esp.VCC[1]))
    d += elm.Dot()
    d += elm.Line().to(esp.VCC).label("3,3 V", loc="top", fontsize=9)
    d += elm.Line().at((n33[0], esp.VCC[1])).to((n33[0], esp.CH_PD[1]))
    d += elm.Line().to(esp.CH_PD)
    d += elm.Line().at(esp.GND).to(uno.GND)

    # LED verde D6, LED rojo D7
    for pin, nom in (("D6", "LED verde"), ("D7", "LED rojo")):
        d += elm.Line().at(uno[pin]).right().length(1.0)
        d += elm.Resistor().right().label("220 Ω", loc="top")
        d += elm.LED().right()
        d += elm.Line().right().length(2.4).label(nom, loc="top", fontsize=9)
        d += elm.Ground()
    # Pulsador D4 a GND (pull-up interno)
    d += elm.Line().at(uno.D4).right().length(1.0)
    d += elm.Button().right().label("pulsador", loc="bottom")
    d += elm.Line().right().length(5.4)
    d += elm.Ground()
    d += elm.Line().at(uno.GNDR).right().length(0.8)
    d += elm.Ground()
