#!/usr/bin/env python3
"""
Prueba de conectividad IP de la entrega final (Arduino UNO + ESP-01 en simavr).

Lanza el banco de pruebas (tb_esp01) y, desde el anfitrion, habla con el
Arduino simulado por TCP/IP real:
  - un servidor HTTP propio (127.0.0.1:9000) recibe la telemetria que el UNO
    envia con AT+CIPSTART / AT+CIPSEND;
  - un cliente HTTP hace peticiones al "puerto 80 del ESP-01" (127.0.0.1:8080).

Guion (segundos desde el arranque; el simulador sigue al reloj real):
  F1   8 s  prueba funcional: cada orden con el estado ANTES y DESPUES
  F2  25 s  latencia: 40 consultas /estado y 20 ordenes /ambos alternas
  F3  65 s  concurrencia: 4 peticiones simultaneas
  serie 72/75/78 s  ordenes A1, A0 y S por el monitor serie USB
  boton 85 s        pulsacion con rebotes -> telemetria inmediata
  Wi-Fi 100-114 s   caida del punto de acceso; a los 95 s se encienden los LED
  Durante todo el tiempo se muestrean CPU y memoria del proceso simulador.

Uso: python3 prueba_ip.py dir_salida [--dur 150]
"""
import argparse, csv, json, os, subprocess, sys, threading, time, urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import psutil

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TB = os.path.join(RAIZ, "testbench", "tb_esp01")
FW = os.path.join(RAIZ, "firmware", "build_wifi_esp01", "wifi_esp01.elf")
URL = "http://127.0.0.1:8080"

T0 = None
def t():
    return time.monotonic() - T0

# ------------------------------------------------------------- telemetria
TELEMETRIA = []
class Receptor(BaseHTTPRequestHandler):
    def do_POST(self):
        n = int(self.headers.get("Content-Length", 0))
        cuerpo = self.rfile.read(n).decode(errors="replace")
        try:
            datos = json.loads(cuerpo)
        except ValueError:
            datos = {"error_json": cuerpo}
        TELEMETRIA.append({"t_real_s": round(t(), 3), "ruta": self.path, **datos})
        self.send_response(200); self.send_header("Content-Length", "0"); self.end_headers()
    def log_message(self, *a):
        pass

# ------------------------------------------------------------- cliente HTTP
PETICIONES = []
def pedir(ruta, fase, plazo=8.0):
    t_ini = t()
    reg = {"fase": fase, "ruta": ruta, "t_ini_s": round(t_ini, 3)}
    try:
        with urllib.request.urlopen(URL + ruta, timeout=plazo) as r:
            reg["codigo"] = r.status; reg["json"] = json.loads(r.read().decode())
    except urllib.error.HTTPError as e:
        reg["codigo"] = e.code
        try:
            reg["json"] = json.loads(e.read().decode())
        except ValueError:
            pass
    except Exception as e:                                   # conexion rechazada, plazo...
        reg["codigo"] = None; reg["error"] = type(e).__name__
    reg["rtt_ms"] = round((t() - t_ini) * 1000, 1)
    PETICIONES.append(reg)
    return reg

def esperar_hasta(s):
    while t() < s:
        time.sleep(0.05)

def main():
    global T0
    ap = argparse.ArgumentParser()
    ap.add_argument("salida"); ap.add_argument("--dur", type=float, default=150)
    a = ap.parse_args()
    os.makedirs(a.salida, exist_ok=True)

    srv = ThreadingHTTPServer(("127.0.0.1", 9000), Receptor)
    threading.Thread(target=srv.serve_forever, daemon=True).start()

    args = [TB, FW, a.salida, "--dur", str(a.dur), "--caida", "100,114", "--pulsar", "85",
            "--serie", "72:A1", "--serie", "75:A0", "--serie", "78:S"]
    T0 = time.monotonic()
    log = open(os.path.join(a.salida, "consola.txt"), "w")
    p = subprocess.Popen(args, stdout=log, stderr=subprocess.STDOUT)
    proc = psutil.Process(p.pid); proc.cpu_percent(None); psutil.cpu_percent(None)

    muestras = []
    def muestrear():
        while p.poll() is None:
            time.sleep(0.5)
            try:
                muestras.append([round(t(), 2), proc.cpu_percent(None), psutil.cpu_percent(None),
                                 round(proc.memory_info().rss / 2**20, 2)])
            except psutil.Error:
                break
    threading.Thread(target=muestrear, daemon=True).start()

    # Espera a que el servidor del ESP-01 responda
    listo = None
    while t() < 40:
        r = pedir("/estado", "arranque", plazo=2)
        if r.get("codigo") == 200:
            listo = t(); break
        time.sleep(0.5)
    print(f"servidor listo a los {listo:.1f} s", flush=True)

    # F1: prueba funcional con estado antes y despues
    esperar_hasta(8)
    for ruta in ["/estado", "/ambos/1", "/estado", "/ambos/0", "/estado", "/v/1", "/r/1", "/v/0", "/r/0",
                 "/ambos/1", "/ambos/0", "/xyz", "/v/2", "/estado"]:
        pedir(ruta, "F1_funcional"); time.sleep(0.3)

    # F2: latencia
    esperar_hasta(25)
    for i in range(40):
        pedir("/estado", "F2_estado")
    for i in range(20):
        pedir("/ambos/1" if i % 2 == 0 else "/ambos/0", "F2_ambos")

    # F3: concurrencia
    esperar_hasta(65)
    hilos = [threading.Thread(target=pedir, args=(r, "F3_concurrencia", 15)) for r in ["/v/1", "/r/1", "/estado", "/ambos/0"]]
    for h in hilos: h.start()
    for h in hilos: h.join()

    # Antes de la caida del Wi-Fi: LED encendidos para comprobar el modo seguro
    esperar_hasta(95)
    pedir("/ambos/1", "F4_previo")
    # Sondeo cada segundo durante la caida y la reconexion
    while t() < 135:
        pedir("/estado", "F4_wifi", plazo=1.5)
        time.sleep(max(0, 1 - (PETICIONES[-1]["rtt_ms"] / 1000)))

    esperar_hasta(a.dur + 1)
    p.wait(timeout=30)
    srv.shutdown()

    with open(os.path.join(a.salida, "peticiones.json"), "w") as f:
        json.dump(PETICIONES, f, indent=1, ensure_ascii=False)
    with open(os.path.join(a.salida, "telemetria_recibida.json"), "w") as f:
        json.dump(TELEMETRIA, f, indent=1, ensure_ascii=False)
    with open(os.path.join(a.salida, "host.csv"), "w", newline="") as f:
        w = csv.writer(f); w.writerow(["t_s", "cpu_proceso_pct", "cpu_total_pct", "rss_mb"]); w.writerows(muestras)
    print(f"peticiones: {len(PETICIONES)}, telemetrias recibidas: {len(TELEMETRIA)}")

if __name__ == "__main__":
    main()
