#!/usr/bin/env python3
"""
Analisis de la entrega final: lee datos/rep*/ y escribe datos/resultados.json.
Uso: python3 analisis.py [dir_datos]
"""
import csv, glob, json, os, statistics as st, sys

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DATOS = sys.argv[1] if len(sys.argv) > 1 else os.path.join(RAIZ, "datos")


def leer_csv(r):
    with open(r, newline="", encoding="utf-8", errors="replace") as f:
        return list(csv.DictReader(f))


def pct(xs, p):
    xs = sorted(xs); k = (len(xs) - 1) * p / 100; f = int(k)
    return xs[f] + (xs[min(f + 1, len(xs) - 1)] - xs[f]) * (k - f)


def resumen(xs):
    if not xs:
        return None
    return dict(n=len(xs), media=st.mean(xs), mediana=st.median(xs), min=min(xs), max=max(xs),
                p95=pct(xs, 95), desv=st.pstdev(xs))


def analizar(d):
    P = json.load(open(os.path.join(d, "peticiones.json")))
    T = json.load(open(os.path.join(d, "telemetria_recibida.json")))
    filas_pines = leer_csv(os.path.join(d, "pines.csv"))
    pines = [(float(r["t_real_ms"]) / 1000, r["pin"], int(r["valor"])) for r in filas_pines]
    pines_sim = [(float(r["t_sim_ms"]), r["pin"], int(r["valor"])) for r in filas_pines]
    mon = leer_csv(os.path.join(d, "monitor_serie.csv"))
    red = leer_csv(os.path.join(d, "red.csv"))
    cpu = leer_csv(os.path.join(d, "cpu_referencia.csv"))
    host = leer_csv(os.path.join(d, "host.csv"))
    res = json.load(open(os.path.join(d, "resumen.json")))
    out = {"resumen_banco": res}

    # F1: estado antes y despues de cada orden
    f1 = [p for p in P if p["fase"] == "F1_funcional"]
    filas, previo = [], None
    for p in f1:
        j = p.get("json", {})
        despues = (j.get("v"), j.get("r")) if j else None
        filas.append(dict(ruta=p["ruta"], codigo=p.get("codigo"), antes=previo, despues=despues,
                          orden=j.get("orden") if j else None, rtt_ms=p["rtt_ms"]))
        if despues and p.get("codigo") == 200:
            previo = despues
    out["F1"] = filas

    def rtts(fase, ruta=None):
        return [p["rtt_ms"] for p in P if p["fase"] == fase and p.get("codigo") == 200 and (ruta is None or p["ruta"] == ruta)]
    out["F2"] = dict(estado=resumen(rtts("F2_estado")), ambos=resumen(rtts("F2_ambos")),
                     muestras_estado=rtts("F2_estado"), muestras_ambos=rtts("F2_ambos"),
                     fallos=sum(1 for p in P if p["fase"].startswith("F2") and p.get("codigo") != 200))
    # Verificacion de /ambos en los pines: cada orden cambia los dos LED en la misma iteracion
    amb = [p for p in P if p["fase"] == "F2_ambos" and p.get("codigo") == 200]
    # desfase entre los flancos verde y rojo de cada orden /ambos, en tiempo
    # simulado (exacto); la ventana de la peticion se toma en tiempo real
    difs = []
    for p in amb:
        t0, t1 = p["t_ini_s"], p["t_ini_s"] + p["rtt_ms"] / 1000
        idx = [i for i, (t, pin, val) in enumerate(pines) if t0 <= t <= t1]
        v = [pines_sim[i][0] for i in idx if pines_sim[i][1] == "LED_VERDE"]
        r = [pines_sim[i][0] for i in idx if pines_sim[i][1] == "LED_ROJO"]
        if v and r:
            difs.append(abs(v[0] - r[0]) * 1e3)          # ms -> us
    out["F2"]["desfase_verde_rojo_us"] = resumen(difs)
    out["F2"]["ordenes_ambos_con_dos_flancos"] = len(difs)

    f3 = [p for p in P if p["fase"] == "F3_concurrencia"]
    out["F3"] = [dict(ruta=p["ruta"], codigo=p.get("codigo"), rtt_ms=p["rtt_ms"], error=p.get("error")) for p in f3]

    # Ordenes por el monitor serie USB
    ser = []
    for linea in mon:
        if linea["linea"].startswith("[ORDEN]") and 70 < float(linea["t_real_ms"]) / 1000 < 80:
            ser.append((round(float(linea["t_real_ms"]) / 1000, 3), linea["linea"]))
    out["serie"] = ser

    # Pulsador -> telemetria inmediata
    tb = next((float(r["t_real_ms"]) / 1000 for r in red if r["evento"] == "evento_2"), None)
    tel_btn = next((x for x in T if tb and x["t_real_s"] > tb), None)
    out["boton"] = dict(t_pulsacion=tb, t_telemetria=tel_btn["t_real_s"] if tel_btn else None,
                        latencia_s=(tel_btn["t_real_s"] - tb) if tel_btn else None,
                        btn_en_json=tel_btn.get("btn") if tel_btn else None)

    # Telemetria
    tt = [x["t_real_s"] for x in T]
    seqs = [x.get("seq") for x in T]
    out["telemetria"] = dict(recibidas=len(T), t=tt, seq=seqs, intervalos=resumen([b - a for a, b in zip(tt, tt[1:])]),
                             ultima=T[-1] if T else None)

    # Caida del Wi-Fi (100-114 s)
    f4 = [p for p in P if p["fase"] == "F4_wifi"]
    ok_antes = [p["t_ini_s"] for p in f4 if p.get("codigo") == 200 and p["t_ini_s"] < 100]
    primer_ok = next((p for p in f4 if p.get("codigo") == 200 and p["t_ini_s"] > 100), None)
    leds_off = [(round(t, 3), pin) for t, pin, val in pines if 99.9 < t < 114 and val == 0]
    out["wifi"] = dict(t_caida=100.0, t_retorno=114.0,
                       fallos=sum(1 for p in f4 if p.get("codigo") != 200),
                       primer_ok_s=primer_ok["t_ini_s"] if primer_ok else None,
                       estado_tras_volver=(primer_ok["json"]["v"], primer_ok["json"]["r"]) if primer_ok else None,
                       leds_apagados=leds_off,
                       telemetria_hueco=[t for t in tt if 95 < t < 130])

    # CPU del UNO (referencia exacta del simulador) y del anfitrion
    c = [float(r["cpu_pct"]) for r in cpu]
    out["cpu_uno"] = dict(media=st.mean(c), reposo=st.median(c), max=max(c), serie=c)
    hc = [float(r["cpu_proceso_pct"]) for r in host]
    out["anfitrion"] = dict(cpu_proceso=resumen(hc), rss_mb=resumen([float(r["rss_mb"]) for r in host]),
                            serie=[(float(r["t_s"]), float(r["cpu_proceso_pct"])) for r in host])
    out["peticiones_totales"] = len(P)
    out["exitos_totales"] = sum(1 for p in P if p.get("codigo") in (200, 404))
    return out


def main():
    reps = sorted(glob.glob(os.path.join(DATOS, "rep*")))
    R = {os.path.basename(r): analizar(r) for r in reps}
    agg = {}
    todas_e = [x for r in R.values() for x in r["F2"]["muestras_estado"]]
    todas_a = [x for r in R.values() for x in r["F2"]["muestras_ambos"]]
    agg["rtt_estado"] = resumen(todas_e); agg["rtt_ambos"] = resumen(todas_a)
    agg["cpu_proceso"] = resumen([r["anfitrion"]["cpu_proceso"]["media"] for r in R.values()])
    agg["rss"] = resumen([r["anfitrion"]["rss_mb"]["media"] for r in R.values()])
    agg["telemetrias"] = [r["telemetria"]["recibidas"] for r in R.values()]
    agg["recuperacion_wifi_s"] = [r["wifi"]["primer_ok_s"] - 114 if r["wifi"]["primer_ok_s"] else None for r in R.values()]
    agg["latencia_boton_s"] = [r["boton"]["latencia_s"] for r in R.values()]
    agg["cpu_uno_media"] = [r["cpu_uno"]["media"] for r in R.values()]
    with open(os.path.join(DATOS, "resultados.json"), "w") as f:
        json.dump({"repeticiones": R, "agregado": agg}, f, indent=1, ensure_ascii=False)
    print(json.dumps(agg, indent=1, ensure_ascii=False))


if __name__ == "__main__":
    main()
