#!/bin/bash
# Demostracion de punta a punta: curl (computador) -> TCP -> modelo ESP-01 -> UART
# -> firmware del UNO en simavr -> LED. Uso: ./scripts/demo_curl.sh [dir_salida]
cd "$(dirname "$0")/.."
OUT=${1:-datos/demo_curl}; rm -rf "$OUT"; mkdir -p "$OUT"
python3 -c "
from http.server import BaseHTTPRequestHandler, HTTPServer
class H(BaseHTTPRequestHandler):
    def do_POST(s):
        s.rfile.read(int(s.headers.get('Content-Length', 0)))
        s.send_response(200); s.send_header('Content-Length', '0'); s.end_headers()
    def log_message(s, *a): pass
HTTPServer(('127.0.0.1', 9000), H).serve_forever()" &
SRV=$!
./testbench/tb_esp01 firmware/build_wifi_esp01/wifi_esp01.elf "$OUT" --dur 30 > "$OUT/consola.txt" 2>&1 &
TB=$!
until grep -q "servidor HTTP listo" "$OUT/monitor_serie.csv" 2>/dev/null; do sleep 0.2; done
sleep 1
for ruta in /estado /ambos/1 /ambos/0; do
  echo "\$ curl -s http://127.0.0.1:8080$ruta"
  curl -s --max-time 8 "http://127.0.0.1:8080$ruta"; echo
  sleep 1.5
done
wait $TB; kill $SRV
echo
echo "--- monitor serie del UNO (USB), lineas de las ordenes ---"
grep -a -E "\[HTTP\]|\[ORDEN\]" "$OUT/monitor_serie.csv" | cut -d, -f1,3- | tail -6
echo "--- pines.csv (t_sim_ms, pin, valor) ---"
awk -F, 'NR>1 && $1>1000 {print $1", "$3", "$4}' "$OUT/pines.csv"
