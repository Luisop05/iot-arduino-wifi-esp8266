#!/usr/bin/env python3
"""Figuras del articulo final a partir de datos/rep*/ y datos/resultados.json."""
import csv, glob, json, os
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import FancyBboxPatch
import numpy as np

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DATOS = os.path.join(RAIZ, "datos")
FIG = os.path.join(RAIZ, "figuras")
os.makedirs(FIG, exist_ok=True)

AZUL, NARANJA, AQUA, AMARILLO = "#2a78d6", "#eb6834", "#1baf7a", "#eda100"
VERDE_LED, ROJO_LED, VIOLETA = "#008300", "#e34948", "#6250d6"
TINTA, TINTA2, REJILLA, FONDO = "#0b0b0b", "#52514e", "#e4e3df", "#f1f0ec"

plt.rcParams.update({
    "font.family": "DejaVu Serif", "font.size": 8, "axes.titlesize": 8.5,
    "axes.labelsize": 8, "xtick.labelsize": 7, "ytick.labelsize": 7, "legend.fontsize": 7,
    "axes.edgecolor": TINTA2, "axes.labelcolor": TINTA, "xtick.color": TINTA2, "ytick.color": TINTA2,
    "axes.grid": True, "grid.color": REJILLA, "grid.linewidth": 0.6, "axes.axisbelow": True,
    "axes.spines.top": False, "axes.spines.right": False, "lines.linewidth": 1.4,
    "legend.frameon": False, "savefig.dpi": 300, "savefig.bbox": "tight",
})
ANCHO = 3.5
REP1 = os.path.join(DATOS, "rep1")


def leer(nombre, d=REP1):
    with open(os.path.join(d, nombre), newline="", encoding="utf-8", errors="replace") as f:
        return list(csv.DictReader(f))


def guardar(fig, nombre):
    fig.savefig(os.path.join(FIG, nombre)); plt.close(fig)


# ------------------------------------------------------------------ banco
def fig_banco():
    fig, ax = plt.subplots(figsize=(ANCHO, 2.6))
    ax.set_xlim(0, 10.4); ax.set_ylim(0, 7.4); ax.axis("off"); ax.grid(False)

    def caja(x, y, w, h, titulo, sub, color):
        ax.add_patch(FancyBboxPatch((x, y), w, h, boxstyle="round,pad=0.05,rounding_size=0.15",
                                    fc="white", ec=color, lw=1.2))
        ax.text(x + w / 2, y + h - 0.3, titulo, ha="center", va="top", fontsize=6.8, weight="bold", color=TINTA)
        ax.text(x + w / 2, y + h - 0.95, sub, ha="center", va="top", fontsize=6.0, color=TINTA2, linespacing=1.3)

    def flecha(a, b):
        ax.annotate("", xy=b, xytext=a, arrowprops=dict(arrowstyle="<|-|>", color=TINTA2, lw=0.9, shrinkA=0, shrinkB=0))

    caja(0.1, 4.4, 2.9, 2.8, "Clientes HTTP", "prueba_ip.py\n(urllib, hilos)\ny curl", AZUL)
    caja(0.1, 0.4, 2.9, 2.8, "Servidor HTTP", "telemetría\n127.0.0.1:9000\nresponde 200", AQUA)
    caja(4.0, 1.6, 2.6, 4.2, "Modelo ESP-01", "comandos AT\nCIPMUX=1\nrecepción\npasiva\nenlaces 0–4\ncaída del AP", NARANJA)
    caja(7.6, 1.6, 2.7, 4.2, "simavr", "ATmega328P\na 16 MHz\nfirmware .elf\n(mismo código\nque en Wokwi)", VIOLETA)
    flecha((3.05, 5.8), (3.95, 5.0)); ax.text(3.45, 5.75, "TCP :8080", ha="left", va="bottom", fontsize=5.8)
    flecha((3.05, 1.8), (3.95, 2.4)); ax.text(3.45, 1.6, "TCP", ha="left", va="top", fontsize=5.8)
    flecha((6.65, 3.7), (7.55, 3.7))
    ax.text(7.1, 3.55, "UART\n9600\nD2/D3", ha="center", va="top", fontsize=5.6)
    ax.text(8.95, 1.35, "pines.csv\nmonitor_serie.csv", ha="center", va="top", fontsize=5.6, color=TINTA2)
    ax.text(5.3, 1.35, "trafico_at.csv\nred.csv", ha="center", va="top", fontsize=5.6, color=TINTA2)
    guardar(fig, "fig_banco.png")


# ------------------------------------------------------------------ secuencia AT de una peticion
def fig_secuencia():
    P = json.load(open(os.path.join(REP1, "peticiones.json")))
    p = next(x for x in P if x["fase"] == "F1_funcional" and x["ruta"] == "/ambos/1")
    t0 = p["t_ini_s"] * 1000; t1 = t0 + p["rtt_ms"]
    tr = [r for r in leer("trafico_at.csv") if t0 - 5 <= float(r["t_real_ms"]) <= t1 + 5]
    pins = [r for r in leer("pines.csv") if t0 <= float(r["t_real_ms"]) <= t1]
    red = [r for r in leer("red.csv") if t0 - 5 <= float(r["t_real_ms"]) <= t1 + 5]
    # agrupa lineas consecutivas para que el diagrama sea legible
    filas = []
    claves = ("AT", "+", "OK", "SEND", "Recv", "ERROR", ">", "HTTP/")
    nresp = next((r["linea"].split(",")[1] for r in tr if r["linea"].startswith("AT+CIPSEND=")), "?")
    for r in tr:
        t = float(r["t_real_ms"]) - t0
        lin = r["linea"].replace("'", '"').strip()
        if not lin:
            continue
        es_clave = lin.startswith(claves) or (len(lin) > 1 and lin[0].isdigit() and lin[1] == ",")
        if not es_clave or (lin == "OK" and filas and filas[-1][2].endswith("…")):
            if filas and not filas[-1][2].endswith("…"):     # lineas de datos: se resumen
                filas[-1] = (filas[-1][0], filas[-1][1], filas[-1][2] + " …")
            if lin != "OK":
                continue
        if lin.startswith("+CIPRECVDATA"):
            lin = lin.split(":")[0] + ": GET /ambos/1"
        if lin.startswith("{"):
            lin = "JSON del estado"
        if lin == ">":                                   # el aviso '>' llega justo tras el OK
            if filas and filas[-1][2] == "OK":
                filas[-1] = (filas[-1][0], filas[-1][1], "OK  >")
            continue
        if lin.startswith("HTTP/"):
            lin = f"respuesta HTTP + JSON ({nresp} B)"
        if len(lin) > 30:
            lin = lin[:28] + "…"
        filas.append((t, r["sentido"], lin))
    fig, ax = plt.subplots(figsize=(ANCHO, 3.9))
    ax.set_xlim(0, 10); ax.invert_yaxis(); ax.grid(False)
    for s in ("left", "bottom"):
        ax.spines[s].set_visible(False)
    ax.set_xticks([]); ax.set_ylabel("tiempo desde el envío de la petición [ms]")
    xU, xE = 2.2, 7.8
    for x, n in ((xU, "UNO"), (xE, "ESP-01")):
        ax.plot([x, x], [-10, p["rtt_ms"] + 10], color=TINTA2, lw=0.8)
        ax.text(x, -14, n, ha="center", va="bottom", fontsize=7.5, weight="bold")
    ult = -99
    for t, s, lin in filas:
        if not lin.strip():
            continue
        y = max(t, ult + 17); ult = y
        a, b = (xU, xE) if s == "UNO>ESP" else (xE, xU)
        col = VIOLETA if s == "UNO>ESP" else NARANJA
        ax.annotate("", xy=(b, y), xytext=(a, y), arrowprops=dict(arrowstyle="-|>", color=col, lw=0.8))
        ax.text(5.0, y - 1.5, lin, ha="center", va="bottom", fontsize=5.4, color=TINTA, family="DejaVu Sans Mono")
    ax.set_ylim(max(p["rtt_ms"], ult) + 20, -25)
    ini = next((t for t, sn, l in filas if l.startswith("respuesta HTTP")), None)
    fin = next((t for t, sn, l in filas if l.startswith("Recv")), None)
    if ini is not None and fin is not None:
        ax.add_patch(plt.Rectangle((xU + 0.05, ini), 0.25, fin - ini, color=VIOLETA, alpha=0.25, lw=0))
        ax.text(xU + 0.4, (ini + fin) / 2, f"{fin - ini:.0f} ms enviando\n(~1 ms por byte\na 9600 bit/s)",
                fontsize=5.8, va="center", color=VIOLETA)
    for r in pins:
        t = float(r["t_real_ms"]) - t0
        dy = -4 if r["pin"] == "LED_VERDE" else 4
        ax.plot([0.3, xU], [t + dy, t + dy], color=VERDE_LED if r["pin"] == "LED_VERDE" else ROJO_LED, lw=1.6)
    if pins:
        ax.text(0.2, float(pins[0]["t_real_ms"]) - t0 - 8, "LED V y R\n→ 1", fontsize=5.8, va="bottom", color=TINTA)
    ax.annotate("", xy=(9.8, 0), xytext=(9.8, p["rtt_ms"]), arrowprops=dict(arrowstyle="<->", color=AZUL, lw=0.8))
    ax.text(9.85, p["rtt_ms"] / 2, f"RTT {p['rtt_ms']:.0f} ms", rotation=90, va="center", fontsize=6.5, color=AZUL)
    guardar(fig, "fig_secuencia.png")


# ------------------------------------------------------------------ RTT
def fig_rtt(R):
    e = [x for r in R["repeticiones"].values() for x in r["F2"]["muestras_estado"]]
    a = [x for r in R["repeticiones"].values() for x in r["F2"]["muestras_ambos"]]
    f3 = [[q["rtt_ms"] for q in r["F3"]] for r in R["repeticiones"].values()]
    fig, ax = plt.subplots(1, 2, figsize=(ANCHO, 1.9), gridspec_kw={"width_ratios": [1.5, 1]})
    rng = np.random.default_rng(1)
    for k, (xs, col, n) in enumerate(((e, AZUL, "/estado"), (a, NARANJA, "/ambos/{0,1}"))):
        ax[0].scatter(k + rng.uniform(-0.18, 0.18, len(xs)), xs, s=6, color=col, alpha=0.7, lw=0)
        ax[0].plot([k - 0.28, k + 0.28], [np.median(xs)] * 2, color=TINTA, lw=1.2)
    ax[0].set_xticks([0, 1]); ax[0].set_xticklabels([f"/estado\n(n={len(e)})", f"/ambos/x\n(n={len(a)})"])
    ax[0].set_ylabel("RTT HTTP [ms]"); ax[0].set_xlim(-0.6, 1.6)
    ax[0].set_title("(a) peticiones de una en una", loc="left")
    for f in f3:
        ax[1].plot(range(1, len(f) + 1), sorted(f), marker="o", ms=3, color=VIOLETA, alpha=0.8, lw=1)
    ax[1].set_xticks(range(1, 5)); ax[1].set_xlabel("orden de servicio"); ax[1].set_ylabel("RTT [ms]")
    ax[1].set_title("(b) 4 simultáneas", loc="left")
    fig.tight_layout(w_pad=1.2)
    guardar(fig, "fig_rtt.png")


# ------------------------------------------------------------------ linea de tiempo
def fig_linea_tiempo():
    P = json.load(open(os.path.join(REP1, "peticiones.json")))
    T = json.load(open(os.path.join(REP1, "telemetria_recibida.json")))
    pins = leer("pines.csv"); red = leer("red.csv")
    fig, ax = plt.subplots(figsize=(7.16, 2.2))
    tfin = 150
    ax.axvspan(100, 114, color="#fde2dc", lw=0, zorder=0)
    ax.text(107, 5.55, "AP caído", ha="center", fontsize=6.5, color=ROJO_LED)
    for (a, b, n) in ((8, 22, "F1 funcional"), (25, 62, "F2 latencia"), (65, 68, "F3"), (115, 135, "F4 Wi-Fi")):
        ax.text((a + b) / 2, 5.55, n, ha="center", fontsize=6.3, color=TINTA2)
    for y, pin, col in ((4, "LED_VERDE", VERDE_LED), (3, "LED_ROJO", ROJO_LED)):
        t = [0]; v = [0]
        for r in pins:
            if r["pin"] == pin:
                ti = float(r["t_real_ms"]) / 1000; t += [ti, ti]; v += [v[-1], int(r["valor"])]
        t.append(tfin); v.append(v[-1])
        ax.fill_between(t, y, y + 0.7 * np.array(v), color=col, lw=0, alpha=0.9)
    P = [p for p in P if p["fase"] != "arranque"]       # sondeo de espera inicial
    ok = [p["t_ini_s"] for p in P if p.get("codigo") in (200, 404)]
    ko = [p["t_ini_s"] for p in P if p.get("codigo") not in (200, 404)]
    ax.scatter(ok, [2.35] * len(ok), marker="|", s=40, color=AZUL, lw=0.8)
    ax.scatter(ko, [2.35] * len(ko), marker="x", s=14, color=ROJO_LED, lw=0.8)
    tt = [x["t_real_s"] for x in T]
    ax.scatter(tt, [1.35] * len(tt), marker="v", s=18, color=AQUA)
    for r in red:
        if r["evento"] == "evento_4":
            t = float(r["t_real_ms"]) / 1000
            ax.scatter([t], [0.35], marker="s", s=14, color=VIOLETA)
            ax.text(t, 0.62, r["enlace"], ha="center", fontsize=5.5, color=VIOLETA)
    tb = next((float(r["t_real_ms"]) / 1000 for r in red if r["evento"] == "evento_2"), None)
    if tb:
        ax.scatter([tb], [0.35], marker="D", s=14, color=AMARILLO)
        ax.text(tb, 0.62, "botón", ha="center", fontsize=5.5, color=TINTA2)
    ax.set_yticks([4.35, 3.35, 2.35, 1.35, 0.35])
    ax.set_yticklabels(["LED verde", "LED rojo", "HTTP (| ok, × fallo)", "telemetría recibida", "serie / botón"])
    ax.set_xlim(0, tfin); ax.set_ylim(0, 6.3); ax.set_xlabel("tiempo [s]"); ax.grid(axis="y", visible=False)
    guardar(fig, "fig_linea_tiempo.png")


# ------------------------------------------------------------------ CPU
def fig_cpu(R):
    fig, ax = plt.subplots(2, 1, figsize=(ANCHO, 2.5), sharex=True)
    c = leer("cpu_referencia.csv")
    t = [float(r["t_s"]) for r in c]; v = [float(r["cpu_pct"]) for r in c]
    ax[0].plot(t, v, color=VIOLETA, lw=0.9)
    ax[0].axvspan(100, 114, color="#fde2dc", lw=0, zorder=0)
    ax[0].set_ylabel("CPU UNO [%]"); ax[0].set_ylim(0, 100)
    ax[0].set_title("(a) uso real de CPU del ATmega328P (referencia del simulador, ventanas de 1 s)", loc="left", fontsize=7)
    h = leer("host.csv")
    ax[1].plot([float(r["t_s"]) for r in h], [float(r["cpu_proceso_pct"]) for r in h], color=AZUL, lw=0.9)
    ax[1].axvspan(100, 114, color="#fde2dc", lw=0, zorder=0)
    ax[1].set_ylabel("CPU simavr [%]"); ax[1].set_xlabel("tiempo [s]")
    ax[1].set_title("(b) proceso tb_esp01 en el computador (1 núcleo = 100 %)", loc="left", fontsize=7)
    fig.tight_layout(h_pad=0.6)
    guardar(fig, "fig_cpu.png")


if __name__ == "__main__":
    R = json.load(open(os.path.join(DATOS, "resultados.json")))
    fig_banco(); fig_secuencia(); fig_rtt(R); fig_linea_tiempo(); fig_cpu(R)
    print("figuras listas")
